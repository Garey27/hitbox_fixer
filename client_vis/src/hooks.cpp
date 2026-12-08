#include "hooks.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <vector>

#include "core/version.h"
#include "hud.h"
#include "memory/module.h"
#include "memory/pattern.h"
#include "protocol/vis_protocol.h"

namespace hbf::vis {

namespace {

double SteadySeconds() {
  using Clock = std::chrono::steady_clock;
  return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}

bool WriteProtectedPtr(void** slot, void* new_value, void** out_old) {
  if (!slot) {
    return false;
  }
  DWORD old_protect = 0;
  if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &old_protect)) {
    return false;
  }
  if (out_old) {
    *out_old = *slot;
  }
  *slot = new_value;
  DWORD dummy = 0;
  VirtualProtect(slot, sizeof(void*), old_protect, &dummy);
  return true;
}

const uint8_t* FindBytesInRegion(memory::MemoryRegion region, const void* needle,
                                 size_t needle_size) {
  if (!region.base || region.size < needle_size || needle_size == 0) {
    return nullptr;
  }
  const auto* pat = static_cast<const uint8_t*>(needle);
  for (size_t i = 0; i + needle_size <= region.size; ++i) {
    if (std::memcmp(region.base + i, pat, needle_size) == 0) {
      return region.base + i;
    }
  }
  return nullptr;
}

const uint8_t* FindPushImm32(memory::MemoryRegion text, uint32_t imm32) {
  uint8_t needle[5];
  needle[0] = 0x68;
  std::memcpy(needle + 1, &imm32, sizeof(imm32));
  return FindBytesInRegion(text, needle, sizeof(needle));
}

}  // namespace

ClientVisualizer& ClientVisualizer::Instance() {
  static ClientVisualizer instance;
  return instance;
}

bool ClientVisualizer::ResolveHwSymbols() {
  auto hw = memory::Module::Find("hw.dll");
  if (!hw) {
    hw = memory::Module::Find("sw.dll");
  }
  if (!hw) {
    return false;
  }

  const auto text = hw->FindSection(".text").value_or(hw->FullRegion());
  const auto rdata = hw->FindSection(".rdata").value_or(hw->FullRegion());

  constexpr char kScreenFade[] = "ScreenFade";
  const uint8_t* str_sf = FindBytesInRegion(rdata, kScreenFade, sizeof(kScreenFade));
  if (!str_sf) {
    str_sf = FindBytesInRegion(hw->FullRegion(), kScreenFade, sizeof(kScreenFade));
  }
  if (!str_sf) {
    return false;
  }

  const uint8_t* ref_sf =
      FindPushImm32(text, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(str_sf)));
  if (!ref_sf) {
    return false;
  }
  if (ref_sf[10] != 0x6A || ref_sf[12] != 0x68 || ref_sf[17] != 0xFF || ref_sf[18] != 0x15) {
    return false;
  }

  engine_ptr_ = memory::ReadImm32Ptr<cl_enginefunc_t*>(ref_sf + 0x0D);
  client_dll_ptr_ = memory::ReadImm32Ptr<cldll_func_t*>(ref_sf + 0x13);
  if (!engine_ptr_ || !client_dll_ptr_) {
    return false;
  }
  std::memcpy(&orig_engine_, engine_ptr_, sizeof(orig_engine_));
  std::memcpy(&orig_client_dll_, client_dll_ptr_, sizeof(orig_client_dll_));
  return orig_engine_.pfnHookUserMsg != nullptr && orig_client_dll_.pHudRedrawFunc != nullptr;
}

bool ClientVisualizer::ResolveClientSymbols() {
  auto client = memory::Module::Find("client.dll");
  if (!client) {
    return false;
  }

  void* export_fn = client->FindExport("HUD_GetStudioModelInterface");
  if (export_fn) {
    const memory::MemoryRegion fn_span{static_cast<const uint8_t*>(export_fn), 64, "export"};
    const uint8_t* studio_ref = memory::FindPattern(fn_span, "B9 2E 00 00 00 BF *? ? ? ?");
    if (studio_ref) {
      studio_api_ = memory::ReadImm32Ptr<engine_studio_api_t*>(studio_ref);
    }
    const uint8_t* renderer_ref = memory::FindPattern(fn_span, "F3 A5 B9 *? ? ? ? E8");
    if (renderer_ref) {
      studio_renderer_ = memory::ReadImm32Ptr<StudioModelRenderer*>(renderer_ref);
    }
  }

  const auto text = client->FindSection(".text").value_or(client->FullRegion());
  if (!studio_renderer_) {
    const uint8_t* r =
        memory::FindPattern(text, "B9 *? ? ? ? E9 ? ? ? ? 90 90 90 90 90 90 83 7C 24 04 ?");
    if (r) {
      studio_renderer_ = memory::ReadImm32Ptr<StudioModelRenderer*>(r);
    }
  }

  return studio_api_ != nullptr && studio_api_->IsHardware != nullptr &&
         studio_renderer_ != nullptr;
}

void ClientVisualizer::RegisterCvars() {
  if (!orig_engine_.pfnRegisterVariable) {
    return;
  }
  auto reg = [&](const char* name, const char* val) {
    return orig_engine_.pfnRegisterVariable(const_cast<char*>(name), const_cast<char*>(val), 0);
  };
  cvars_.debug_vis = reg("hbf_debug_vis", "1");
  cvars_.show_fixed = reg("hbf_vis_fixed", "1");
  cvars_.show_vanilla = reg("hbf_vis_vanilla", "1");
  cvars_.show_client = reg("hbf_vis_client", "0");
  cvars_.wireframe = reg("hbf_vis_wireframe", "1");
  cvars_.xray = reg("hbf_vis_xray", "1");
  cvars_.show_hud = reg("hbf_vis_hud", "1");
  cvars_.alpha = reg("hbf_vis_alpha", "0.28");
}

bool ClientVisualizer::InstallHooks() {
  orig_engine_.pfnHookUserMsg(const_cast<char*>(protocol::kVisUserMsgName),
                              &ClientVisualizer::HbfVisUserMsgHook);

  client_dll_ptr_->pHudRedrawFunc = &ClientVisualizer::HudRedrawHook;

  const size_t vtable_index = (studio_api_->IsHardware && studio_api_->IsHardware() != 0) ? 21 : 20;
  void** vtable = *reinterpret_cast<void***>(studio_renderer_);
  render_final_slot_ = vtable + vtable_index;
  if (!WriteProtectedPtr(render_final_slot_,
                         reinterpret_cast<void*>(&ClientVisualizer::StudioRenderFinalHook),
                         &orig_render_final_)) {
    return false;
  }

  return true;
}

bool ClientVisualizer::Init() {
  if (initialized_) {
    return true;
  }

  if (!ResolveHwSymbols() || !ResolveClientSymbols()) {
    return false;
  }

  RegisterCvars();
  if (!InstallHooks()) {
    Shutdown();
    return false;
  }

  initialized_ = true;
  if (orig_engine_.Con_Printf) {
    char msg[128];
    std::snprintf(msg, sizeof(msg), "Visualizer initialized. (v%s, hbf_vis_*)\n",
                  core::kPluginVersion);
    orig_engine_.Con_Printf(msg);
  }
  return true;
}

void ClientVisualizer::Shutdown() {
  if (render_final_slot_ && orig_render_final_) {
    WriteProtectedPtr(render_final_slot_, orig_render_final_, nullptr);
    render_final_slot_ = nullptr;
    orig_render_final_ = nullptr;
  }
  if (client_dll_ptr_ && orig_client_dll_.pHudRedrawFunc) {
    client_dll_ptr_->pHudRedrawFunc = orig_client_dll_.pHudRedrawFunc;
  }
  CloseSharedMemory();
  renderer_.Reset();
  initialized_ = false;
}

bool ClientVisualizer::TryOpenSharedMemory(double now) {
  if (shm_view_) {
    return true;
  }
  if (now - last_shm_open_attempt_ < 0.5) {
    return false;
  }
  last_shm_open_attempt_ = now;

  HANDLE h = OpenFileMappingA(FILE_MAP_READ, FALSE, debug::kVisShmName);
  if (!h) {
    return false;
  }
  const void* view = MapViewOfFile(h, FILE_MAP_READ, 0, 0, sizeof(debug::VisShmBuffer));
  if (!view) {
    CloseHandle(h);
    return false;
  }
  shm_handle_ = h;
  shm_view_ = static_cast<const debug::VisShmBuffer*>(view);
  return true;
}

void ClientVisualizer::CloseSharedMemory() {
  if (shm_view_) {
    UnmapViewOfFile(shm_view_);
    shm_view_ = nullptr;
  }
  if (shm_handle_) {
    CloseHandle(static_cast<HANDLE>(shm_handle_));
    shm_handle_ = nullptr;
  }
  shm_active_ = false;
}

void ClientVisualizer::PollSharedMemory(double now) {
  if (!TryOpenSharedMemory(now)) {
    shm_active_ = false;
    return;
  }

  // Lock-free seqlock read (at most 3 retries if server is mid-write).
  for (int attempt = 0; attempt < 3; ++attempt) {
    const uint32_t seq1 = shm_view_->write_seq.load(std::memory_order_acquire);
    if ((seq1 & 1u) != 0) {
      continue;  // Writer active.
    }
    if (shm_view_->magic != debug::kVisShmMagic || shm_view_->version != debug::kVisShmVersion) {
      shm_active_ = false;
      return;
    }

    const uint32_t frame_counter = shm_view_->frame_counter;
    if (frame_counter == last_shm_frame_counter_) {
      shm_active_ = (now - last_shm_update_time_) < 0.5;
      return;
    }

    const int max_players = std::min<int>(shm_view_->max_players, kMaxVisPlayers);
    static debug::VisShmPlayer local_copy[kMaxVisPlayers];
    std::memcpy(local_copy, shm_view_->players,
                static_cast<size_t>(max_players) * sizeof(debug::VisShmPlayer));

    std::atomic_thread_fence(std::memory_order_acquire);
    const uint32_t seq2 = shm_view_->write_seq.load(std::memory_order_acquire);
    if (seq1 != seq2) {
      continue;  // Torn read, retry.
    }

    last_shm_frame_counter_ = frame_counter;
    last_shm_update_time_ = now;
    shm_active_ = true;
    ++packets_received_;

    for (int i = 0; i < max_players; ++i) {
      const debug::VisShmPlayer& src = local_copy[i];
      if (!src.active) {
        continue;
      }
      PlayerVisData& dst = players_[i];
      dst.server_anim.valid = true;
      dst.server_anim.received_time = now;
      dst.server_anim.sequence = src.sequence;
      dst.server_anim.gaitsequence = src.gaitsequence;
      dst.server_anim.blending[0] = src.blending[0];
      dst.server_anim.blending[1] = src.blending[1];
      dst.server_anim.gaitframe = src.gaitframe;
      dst.server_anim.gaityaw = src.gaityaw;
      dst.server_anim.gait_movement = src.gait_movement;
      dst.server_anim.cl_time = src.cl_time;
      std::memcpy(dst.server_anim.origin, src.origin, sizeof(dst.server_anim.origin));

      if (src.has_fixed && src.fixed_count > 0) {
        dst.fixed_bones.has_bone.fill(false);
        const int cnt = std::min<int>(src.fixed_count, debug::kVisShmMaxBones);
        for (int b = 0; b < cnt; ++b) {
          const uint8_t bidx = src.fixed_bones[b].bone_index;
          if (bidx < MAXSTUDIOBONES) {
            dst.fixed_bones.has_bone[bidx] = true;
            std::memcpy(dst.fixed_bones.matrices[bidx], src.fixed_bones[b].matrix,
                        sizeof(dst.fixed_bones.matrices[bidx]));
          }
        }
        dst.fixed_bones.valid = true;
        dst.fixed_bones.received_time = now;
      }

      if (src.has_vanilla && src.vanilla_count > 0) {
        dst.vanilla_bones.has_bone.fill(false);
        const int cnt = std::min<int>(src.vanilla_count, debug::kVisShmMaxBones);
        for (int b = 0; b < cnt; ++b) {
          const uint8_t bidx = src.vanilla_bones[b].bone_index;
          if (bidx < MAXSTUDIOBONES) {
            dst.vanilla_bones.has_bone[bidx] = true;
            std::memcpy(dst.vanilla_bones.matrices[bidx], src.vanilla_bones[b].matrix,
                        sizeof(dst.vanilla_bones.matrices[bidx]));
          }
        }
        dst.vanilla_bones.valid = true;
        dst.vanilla_bones.received_time = now;
      }
    }
    return;
  }
}

int ClientVisualizer::HbfVisUserMsgHook(const char* /*name*/, int size, void* buf) {
  if (size > 0 && buf) {
    Instance().HandleVisPacket(static_cast<const uint8_t*>(buf), static_cast<size_t>(size));
  }
  return 1;
}

void ClientVisualizer::HandleVisPacket(const uint8_t* data, size_t size) {
  if (shm_active_) {
    return;
  }
  std::vector<protocol::VisPlayerPacket> packets;
  if (!protocol::UnpackVisFrame(data, size, &packets)) {
    return;
  }
  ++packets_received_;

  const double now = SteadySeconds();
  for (const auto& pkt : packets) {
    if (pkt.player_index >= kMaxVisPlayers) {
      continue;
    }
    PlayerVisData& dst = players_[pkt.player_index];
    dst.server_anim.valid = true;
    dst.server_anim.received_time = now;
    dst.server_anim.sequence = pkt.sequence;
    dst.server_anim.gaitsequence = pkt.gaitsequence;
    dst.server_anim.blending[0] = pkt.blending[0];
    dst.server_anim.blending[1] = pkt.blending[1];
    dst.server_anim.gaitframe = pkt.gaitframe;
    dst.server_anim.gaityaw = pkt.gaityaw;
    dst.server_anim.gait_movement = pkt.gait_movement;
    dst.server_anim.cl_time = pkt.cl_time;
    std::memcpy(dst.server_anim.origin, pkt.origin, sizeof(dst.server_anim.origin));

    const bool append = (pkt.flags & protocol::kVisFlagAppend) != 0;
    const bool is_final = (pkt.flags & protocol::kVisFlagFinal) != 0;
    if (!pkt.fixed_bones.empty()) {
      if (!append) {
        dst.staging_fixed.has_bone.fill(false);
        dst.staging_fixed_started = true;
      }
      if (dst.staging_fixed_started) {
        for (const auto& b : pkt.fixed_bones) {
          if (b.bone_index < MAXSTUDIOBONES) {
            dst.staging_fixed.has_bone[b.bone_index] = true;
            std::memcpy(dst.staging_fixed.matrices[b.bone_index], b.matrix, sizeof(b.matrix));
          }
        }
        if (is_final) {
          dst.staging_fixed.valid = true;
          dst.staging_fixed.received_time = now;
          dst.fixed_bones = dst.staging_fixed;
          dst.staging_fixed_started = false;
        }
      }
    }

    if (!pkt.vanilla_bones.empty()) {
      if (!append) {
        dst.staging_vanilla.has_bone.fill(false);
        dst.staging_vanilla_started = true;
      }
      if (dst.staging_vanilla_started) {
        for (const auto& b : pkt.vanilla_bones) {
          if (b.bone_index < MAXSTUDIOBONES) {
            dst.staging_vanilla.has_bone[b.bone_index] = true;
            std::memcpy(dst.staging_vanilla.matrices[b.bone_index], b.matrix, sizeof(b.matrix));
          }
        }
        if (is_final) {
          dst.staging_vanilla.valid = true;
          dst.staging_vanilla.received_time = now;
          dst.vanilla_bones = dst.staging_vanilla;
          dst.staging_vanilla_started = false;
        }
      }
    }
  }
}

void __fastcall ClientVisualizer::StudioRenderFinalHook(StudioModelRenderer* self, void* /*edx*/) {
  auto& inst = Instance();
  using OrigFn = void(__thiscall*)(StudioModelRenderer*);
  if (inst.orig_render_final_) {
    reinterpret_cast<OrigFn>(inst.orig_render_final_)(self);
  }
  inst.HandleStudioRenderFinal(self);
}

void ClientVisualizer::HandleStudioRenderFinal(StudioModelRenderer* r) {
  if (!r || !r->m_pPlayerInfo || !r->m_pCurrentEntity || !r->m_pStudioHeader ||
      !r->m_pbonetransform || !cvars_.debug_vis || cvars_.debug_vis->value == 0.0f) {
    return;
  }

  if (orig_engine_.GetLocalPlayer && r->m_pCurrentEntity == orig_engine_.GetLocalPlayer()) {
    return;
  }

  const int idx = r->m_nPlayerIndex;
  if (idx < 0 || idx >= kMaxVisPlayers) {
    return;
  }

  const double now = SteadySeconds();
  PollSharedMemory(now);
  PlayerVisData& p = players_[idx];
  p.last_rendered_time = now;

  // Track the player closest to the center of the screen (crosshair) for the HUD.
  if (orig_engine_.pTriAPI && orig_engine_.pTriAPI->WorldToScreen) {
    float screen[3] = {};
    float world[3] = {
        r->m_pCurrentEntity->origin[0],
        r->m_pCurrentEntity->origin[1],
        r->m_pCurrentEntity->origin[2] + 16.0f,
    };
    if (orig_engine_.pTriAPI->WorldToScreen(world, screen) == 0) {
      const float dist_sq = screen[0] * screen[0] + screen[1] * screen[1];
      if (dist_sq < best_target_screen_dist_sq_) {
        best_target_screen_dist_sq_ = dist_sq;
        active_target_index_ = idx;
      }
    }
  } else {
    active_target_index_ = idx;
  }

  // Capture local client bone transforms and animation state.
  p.client_anim.valid = true;
  p.client_anim.gaitframe = r->m_pPlayerInfo->gaitframe;
  p.client_anim.gaityaw = r->m_pPlayerInfo->gaityaw;
  p.client_anim.gait_movement = r->m_flGaitMovement;
  p.client_anim.cl_time = static_cast<float>(r->m_clTime);
  p.client_anim.sequence = r->m_pCurrentEntity->curstate.sequence;
  p.client_anim.gaitsequence = r->m_pPlayerInfo->gaitsequence;
  std::memcpy(p.client_anim.angles, r->m_pCurrentEntity->curstate.angles,
              sizeof(p.client_anim.angles));
  std::memcpy(p.client_anim.origin, r->m_pCurrentEntity->origin, sizeof(p.client_anim.origin));

  p.client_bones.valid = true;
  p.client_bones.received_time = now;
  p.client_bones.has_bone.fill(false);
  const int num_bones = std::min(r->m_pStudioHeader->numbones, MAXSTUDIOBONES);
  for (int b = 0; b < num_bones; ++b) {
    p.client_bones.has_bone[b] = true;
    std::memcpy(p.client_bones.matrices[b], (*r->m_pbonetransform)[b],
                sizeof(p.client_bones.matrices[b]));
  }

  const float alpha = cvars_.alpha ? cvars_.alpha->value : 0.28f;
  const bool wireframe = !cvars_.wireframe || cvars_.wireframe->value != 0.0f;
  const bool xray = !cvars_.xray || cvars_.xray->value != 0.0f;

  // Expire stale server packets (> 2.5s without update) so round-robin peripheral bots never blink.
  const bool fixed_fresh = p.fixed_bones.valid && (now - p.fixed_bones.received_time) < 2.5;
  const bool vanilla_fresh = p.vanilla_bones.valid && (now - p.vanilla_bones.received_time) < 2.5;

  p.fixed_head_delta = fixed_fresh ? HitboxRenderer::ComputeHeadDelta(r->m_pStudioHeader,
                                                                      p.client_bones, p.fixed_bones)
                                   : -1.0f;
  p.vanilla_head_delta = vanilla_fresh ? HitboxRenderer::ComputeHeadDelta(
                                             r->m_pStudioHeader, p.client_bones, p.vanilla_bones)
                                       : -1.0f;

  // Red = vanilla server hitboxes (slightly inset to avoid Z-fighting).
  if (vanilla_fresh && cvars_.show_vanilla && cvars_.show_vanilla->value != 0.0f) {
    renderer_.DrawBoneSet(orig_engine_, *studio_api_, r->m_pStudioHeader, p.vanilla_bones, 1.0f,
                          0.15f, 0.15f, alpha, wireframe, xray, /*inflate=*/-0.08f);
  }

  // Green = fixed server hitboxes.
  if (fixed_fresh && cvars_.show_fixed && cvars_.show_fixed->value != 0.0f) {
    renderer_.DrawBoneSet(orig_engine_, *studio_api_, r->m_pStudioHeader, p.fixed_bones, 0.15f,
                          1.0f, 0.35f, alpha, wireframe, xray, /*inflate=*/0.0f);
  }

  // Cyan = local client hitboxes (slightly outset to avoid Z-fighting).
  if (cvars_.show_client && cvars_.show_client->value != 0.0f) {
    renderer_.DrawBoneSet(orig_engine_, *studio_api_, r->m_pStudioHeader, p.client_bones, 0.15f,
                          0.85f, 1.0f, alpha, wireframe, xray, /*inflate=*/0.10f);
  }
}

int ClientVisualizer::HudRedrawHook(float time, int intermission) {
  auto& inst = Instance();
  int ret = 0;
  if (inst.orig_client_dll_.pHudRedrawFunc) {
    ret = inst.orig_client_dll_.pHudRedrawFunc(time, intermission);
  }
  if (inst.cvars_.debug_vis && inst.cvars_.debug_vis->value != 0.0f) {
    VisHud::Draw(inst.orig_engine_, inst.players_, inst.active_target_index_, inst.cvars_,
                 inst.packets_received_, inst.shm_active_);
  }
  // Reset per-frame crosshair target selection for the next 3D render pass.
  inst.best_target_screen_dist_sq_ = 1e9f;
  return ret;
}

}  // namespace hbf::vis
