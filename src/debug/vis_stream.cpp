#include "debug/vis_stream.h"

#if defined(_WIN32)
#include <windows.h>
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/logger.h"
#include "protocol/vis_protocol.h"
#include "studio/bones.h"

namespace hbf::debug {

namespace {

void ComputeVanillaTracePose(const studiohdr_t* hdr, const edict_t* edict, float out_angles[3],
                             byte out_controller[4], byte out_blending[2]) {
  out_angles[0] = edict->v.angles[0];
  out_angles[1] = edict->v.angles[1];
  out_angles[2] = edict->v.angles[2];

  int blend = 127;
  if (hdr && edict->v.sequence >= 0 && edict->v.sequence < hdr->numseq) {
    const auto* seqs = reinterpret_cast<const mstudioseqdesc_t*>(
        reinterpret_cast<const byte*>(hdr) + hdr->seqindex);
    const mstudioseqdesc_t& seq = seqs[edict->v.sequence];

    const float pitch3 = out_angles[0] * 3.0f;
    if (pitch3 <= seq.blendstart[0]) {
      blend = 0;
      out_angles[0] = out_angles[0] - seq.blendstart[0] / 3.0f;
    } else if (pitch3 < seq.blendend[0]) {
      const float span = seq.blendend[0] - seq.blendstart[0];
      if (span != 0.0f) {
        blend = static_cast<int>(255.0f * (pitch3 - seq.blendstart[0]) / span);
      }
      out_angles[0] = 0.0f;
    } else {
      blend = 255;
      out_angles[0] = out_angles[0] - seq.blendend[0] / 3.0f;
    }
  }

  out_blending[0] = static_cast<byte>(std::clamp(blend, 0, 255));
  out_blending[1] = 0;
  out_controller[0] = out_controller[1] = out_controller[2] = out_controller[3] = 0x7F;
}

std::vector<uint8_t> CollectHitboxBones(const studiohdr_t* hdr) {
  std::array<bool, MAXSTUDIOBONES> seen{};
  std::vector<uint8_t> bones;
  if (!hdr || hdr->numhitboxes <= 0 || hdr->numbones <= 0) {
    return bones;
  }

  const auto* hitboxes =
      reinterpret_cast<const mstudiobbox_t*>(reinterpret_cast<const byte*>(hdr) + hdr->hitboxindex);
  const int max_bone = std::min(hdr->numbones, MAXSTUDIOBONES);
  for (int i = 0; i < hdr->numhitboxes; ++i) {
    const int bone = hitboxes[i].bone;
    if (bone >= 0 && bone < max_bone && !seen[bone]) {
      seen[bone] = true;
      bones.push_back(static_cast<uint8_t>(bone));
      if (bones.size() >= protocol::kVisMaxBonesPerSet) {
        break;
      }
    }
  }
  return bones;
}

void ExtractBoneEntries(const std::vector<uint8_t>& bone_indices,
                        const float (*bone_transform)[128][3][4],
                        std::vector<protocol::VisBoneEntry>* out_entries) {
  out_entries->clear();
  out_entries->reserve(bone_indices.size());
  for (uint8_t idx : bone_indices) {
    protocol::VisBoneEntry entry{};
    entry.bone_index = idx;
    std::memcpy(entry.matrix, (*bone_transform)[idx], sizeof(entry.matrix));
    out_entries->push_back(entry);
  }
}

void SendCompressedVisPacket(int user_msg_id, edict_t* host_edict,
                             const std::vector<uint8_t>& compressed) {
  if (user_msg_id <= 0 || !host_edict || compressed.empty() ||
      compressed.size() > protocol::kVisMaxCompressedPayload) {
    return;
  }

  MESSAGE_BEGIN(MSG_ONE_UNRELIABLE, user_msg_id, nullptr, host_edict);
  for (uint8_t b : compressed) {
    WRITE_BYTE(b);
  }
  MESSAGE_END();
}

}  // namespace

VisStreamer::~VisStreamer() {
  CloseSharedMemory();
}

bool VisStreamer::EnsureSharedMemory() {
#if defined(_WIN32)
  if (shm_view_) {
    return true;
  }
  HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0,
                                static_cast<DWORD>(sizeof(VisShmBuffer)), kVisShmName);
  if (!h) {
    return false;
  }
  void* view = MapViewOfFile(h, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(VisShmBuffer));
  if (!view) {
    CloseHandle(h);
    return false;
  }
  shm_handle_ = h;
  shm_view_ = static_cast<VisShmBuffer*>(view);
  std::memset(shm_view_, 0, sizeof(VisShmBuffer));
  shm_view_->magic = kVisShmMagic;
  shm_view_->version = kVisShmVersion;
  shm_view_->write_seq.store(0, std::memory_order_release);
  return true;
#else
  return false;
#endif
}

void VisStreamer::CloseSharedMemory() {
#if defined(_WIN32)
  if (shm_view_) {
    UnmapViewOfFile(shm_view_);
    shm_view_ = nullptr;
  }
  if (shm_handle_) {
    CloseHandle(static_cast<HANDLE>(shm_handle_));
    shm_handle_ = nullptr;
  }
#endif
}

void VisStreamer::OnRegisterUserMsg() {
  if (g_engfuncs.pfnRegUserMsg) {
    user_msg_id_ = g_engfuncs.pfnRegUserMsg(protocol::kVisUserMsgName, -1);
  }
}

void VisStreamer::ResetAll() {
  clients_.fill({});
}

void VisStreamer::ResetPlayer(int player_index) {
  if (player_index >= 0 && player_index < lagcomp::kMaxPlayers) {
    clients_[player_index] = {};
  }
}

bool VisStreamer::IsSubscribed(int player_index) const {
  if (player_index < 0 || player_index >= lagcomp::kMaxPlayers) {
    return false;
  }
  return clients_[player_index].subscribed;
}

bool VisStreamer::ShouldQueryClient(int host_index, double now) const {
  if (host_index < 0 || host_index >= lagcomp::kMaxPlayers) {
    return false;
  }
  const ClientVisState& st = clients_[host_index];
  if (st.subscribed) {
    return false;
  }
  return !st.queried || (now - st.last_query_time >= 2.0);
}

void VisStreamer::MarkClientQueried(int host_index, double now) {
  if (host_index < 0 || host_index >= lagcomp::kMaxPlayers) {
    return;
  }
  clients_[host_index].queried = true;
  clients_[host_index].last_query_time = now;
}

void VisStreamer::OnDebugVisValue(const edict_t* client_edict, const char* value) {
  if (!client_edict) {
    return;
  }
  const int index = ENTINDEX(client_edict) - 1;
  if (index < 0 || index >= lagcomp::kMaxPlayers) {
    return;
  }

  ClientVisState& st = clients_[index];
  const bool enabled = value && value[0] != '\0' && std::strcmp(value, "Bad CVAR request") != 0 &&
                       std::atoi(value) != 0;
  if (enabled != st.subscribed) {
    HBF_LOG_INFO("Client #{} hbf_debug_vis='{}' (streaming {})", index + 1, value ? value : "null",
                 enabled ? "ON" : "OFF");
  }
  st.subscribed = enabled;
}

void VisStreamer::StreamForHost(const engine::EngineBridge& engine,
                                const engine::GameDllBridge& gamedll,
                                const lagcomp::LagCompensator& compensator, edict_t* host_edict) {
  if (!host_edict || !gpGlobals || !gamedll.rotation_matrix() || !gamedll.bone_transform() ||
      !gamedll.studio_api().Mod_Extradata) {
    return;
  }

  const int host_index = ENTINDEX(host_edict) - 1;
  const int max_clients = std::min(engine.GetMaxClients(), lagcomp::kMaxPlayers);
  if (host_index < 0 || host_index >= max_clients) {
    return;
  }

  client_t* host_client = engine.GetClient(host_index);
  if (!host_client || !host_client->active || host_client->fakeclient) {
    return;
  }

  const double now = engine.GetRealTime();
  ClientVisState& host_vis = clients_[host_index];

  if (EnsureSharedMemory()) {
    const uint32_t seq = shm_view_->write_seq.load(std::memory_order_relaxed);
    shm_view_->write_seq.store(seq + 1, std::memory_order_release);  // Odd = writing.
    shm_view_->magic = kVisShmMagic;
    shm_view_->version = kVisShmVersion;
    shm_view_->frame_counter = ++shm_frame_counter_;
    shm_view_->server_realtime = now;
    shm_view_->host_index = host_index;
    shm_view_->max_players = max_clients;

    for (int i = 0; i < max_clients; ++i) {
      VisShmPlayer& dst = shm_view_->players[i];
      dst.active = 0;
      dst.has_fixed = 0;
      dst.has_vanilla = 0;
      dst.fixed_count = 0;
      dst.vanilla_count = 0;

      if (i == host_index) {
        continue;
      }
      client_t* target = engine.GetClient(i);
      if (!target || !target->active || !target->edict || target->edict->free) {
        continue;
      }
      edict_t* ent = target->edict;
      if (ent->v.deadflag != DEAD_NO || ent->v.health <= 0.0f || ent->v.solid == SOLID_NOT) {
        continue;
      }

      const studio::PlayerAnimState* anim = compensator.GetActiveAnimState(i);
      if (!anim || !anim->initialized) {
        continue;
      }
      model_t* model = engine.GetModel(ent->v.modelindex);
      if (!model || model->type != mod_studio) {
        continue;
      }
      const auto* hdr = static_cast<const studiohdr_t*>(gamedll.studio_api().Mod_Extradata(model));
      if (!hdr || hdr->numbones <= 0 || hdr->numhitboxes <= 0) {
        continue;
      }
      const std::vector<uint8_t> hitbox_bones = CollectHitboxBones(hdr);
      if (hitbox_bones.empty()) {
        continue;
      }

      dst.active = 1;
      dst.sequence = static_cast<int16_t>(anim->sequence);
      dst.gaitsequence = static_cast<int16_t>(anim->gaitsequence);
      dst.blending[0] = anim->blending[0];
      dst.blending[1] = anim->blending[1];
      dst.gaitframe = anim->gaitframe;
      dst.gaityaw = anim->gaityaw;
      dst.gait_movement = anim->gait_movement;
      dst.cl_time = static_cast<float>(anim->cl_time);
      dst.origin[0] = ent->v.origin[0];
      dst.origin[1] = ent->v.origin[1];
      dst.origin[2] = ent->v.origin[2];

      // Fixed server bones.
      studio::StudioBoneSolver::SetupBones(gamedll.studio_api(), model, *anim, -1,
                                           gamedll.rotation_matrix(), gamedll.bone_transform(),
                                           ent->v.origin, gamedll.IsCounterStrike());
      const size_t bone_count = std::min<size_t>(hitbox_bones.size(), kVisShmMaxBones);
      for (size_t b = 0; b < bone_count; ++b) {
        const uint8_t bone_idx = hitbox_bones[b];
        dst.fixed_bones[b].bone_index = bone_idx;
        std::memcpy(dst.fixed_bones[b].matrix, (*gamedll.bone_transform())[bone_idx],
                    sizeof(dst.fixed_bones[b].matrix));
      }
      dst.fixed_count = static_cast<uint8_t>(bone_count);
      dst.has_fixed = 1;

      // Vanilla server bones.
      if (gamedll.orig_blending_interface().SV_StudioSetupBones) {
        float vanilla_angles[3] = {};
        byte vanilla_ctrl[4] = {};
        byte vanilla_blend[2] = {};
        ComputeVanillaTracePose(hdr, ent, vanilla_angles, vanilla_ctrl, vanilla_blend);
        float angles2[3] = {-vanilla_angles[0], vanilla_angles[1], vanilla_angles[2]};
        gamedll.orig_blending_interface().SV_StudioSetupBones(
            model, ent->v.frame, ent->v.sequence, angles2, ent->v.origin, vanilla_ctrl,
            vanilla_blend, -1, ent);
        for (size_t b = 0; b < bone_count; ++b) {
          const uint8_t bone_idx = hitbox_bones[b];
          dst.vanilla_bones[b].bone_index = bone_idx;
          std::memcpy(dst.vanilla_bones[b].matrix, (*gamedll.bone_transform())[bone_idx],
                      sizeof(dst.vanilla_bones[b].matrix));
        }
        dst.vanilla_count = static_cast<uint8_t>(bone_count);
        dst.has_vanilla = 1;
      }
    }

    shm_view_->write_seq.store(seq + 2, std::memory_order_release);  // Even = consistent.
  }

  if (!host_vis.subscribed) {
    return;
  }

  if (now - host_vis.last_send_time < 0.015 && now >= host_vis.last_send_time) {
    return;
  }
  host_vis.last_send_time = now;

  if (user_msg_id_ <= 0) {
    OnRegisterUserMsg();
  }
  if (user_msg_id_ <= 0) {
    return;
  }

  // Send compact quaternion-packed bones in 5-bone chunks (guaranteed <= 188 bytes even on
  // incompressible floats) with kVisFlagFinal on the last chunk for atomic swap.
  auto send_chunked_bones = [&](const protocol::VisPlayerPacket& base_pkt,
                                const std::vector<protocol::VisBoneEntry>& bones, bool is_fixed) {
    constexpr size_t kChunkBones = 5;
    for (size_t offset = 0; offset < bones.size(); offset += kChunkBones) {
      const size_t end = std::min(offset + kChunkBones, bones.size());
      protocol::VisPlayerPacket chunk = base_pkt;
      chunk.flags = 0;
      if (offset > 0) {
        chunk.flags |= protocol::kVisFlagAppend;
      }
      if (end >= bones.size()) {
        chunk.flags |= protocol::kVisFlagFinal;
      }
      if (is_fixed) {
        chunk.fixed_bones.assign(bones.begin() + static_cast<ptrdiff_t>(offset),
                                 bones.begin() + static_cast<ptrdiff_t>(end));
        chunk.vanilla_bones.clear();
      } else {
        chunk.vanilla_bones.assign(bones.begin() + static_cast<ptrdiff_t>(offset),
                                   bones.begin() + static_cast<ptrdiff_t>(end));
        chunk.fixed_bones.clear();
      }
      std::vector<uint8_t> compressed;
      if (protocol::PackVisFrame({chunk}, &compressed)) {
        SendCompressedVisPacket(user_msg_id_, host_edict, compressed);
      }
    }
  };

  // Pick up to 2 targets prioritized by aim direction & distance so the player you are looking at
  // gets full 60-100 Hz real-time hitbox streaming without datagram bloat.
  const float pitch_rad = host_edict->v.v_angle[0] * 0.0174532925f;
  const float yaw_rad = host_edict->v.v_angle[1] * 0.0174532925f;
  const float fwd_x = std::cos(pitch_rad) * std::cos(yaw_rad);
  const float fwd_y = std::cos(pitch_rad) * std::sin(yaw_rad);
  const float fwd_z = -std::sin(pitch_rad);

  struct ScoredTarget {
    int index;
    float score;
  };
  std::vector<ScoredTarget> candidates;
  candidates.reserve(max_clients);

  for (int i = 0; i < max_clients; ++i) {
    if (i == host_index) {
      continue;
    }
    client_t* target = engine.GetClient(i);
    if (!target || !target->active || !target->edict || target->edict->free) {
      continue;
    }
    edict_t* ent = target->edict;
    if (ent->v.deadflag != DEAD_NO || ent->v.health <= 0.0f || ent->v.solid == SOLID_NOT) {
      continue;
    }
    const float dx = ent->v.origin[0] - host_edict->v.origin[0];
    const float dy = ent->v.origin[1] - host_edict->v.origin[1];
    const float dz = ent->v.origin[2] - host_edict->v.origin[2];
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (dist > 2500.0f) {
      continue;
    }
    const float inv_dist = (dist > 1.0f) ? (1.0f / dist) : 1.0f;
    const float dot = (dx * fwd_x + dy * fwd_y + dz * fwd_z) * inv_dist;
    if (dot < 0.1f && dist > 200.0f) {
      continue;  // Behind the viewer.
    }
    // Higher score = closer to crosshair and nearer.
    const float score = dot * 1000.0f - dist * 0.25f;
    candidates.push_back({i, score});
  }

  std::sort(candidates.begin(), candidates.end(),
            [](const ScoredTarget& a, const ScoredTarget& b) { return a.score > b.score; });

  // Select up to 2 targets per tick without datagram overflow:
  // - Slot 0: primary crosshair target (highest score) gets full ~66 Hz real-time updates.
  // - Slot 1: round-robin across ALL other visible bots so every bot on screen has hitboxes.
  std::vector<int> targets_to_send;
  if (!candidates.empty()) {
    targets_to_send.push_back(candidates[0].index);
    if (candidates.size() > 1) {
      const size_t peripheral_count = candidates.size() - 1;
      const size_t rr_idx =
          1 + (static_cast<size_t>(host_vis.round_robin_cursor++) % peripheral_count);
      targets_to_send.push_back(candidates[rr_idx].index);
    }
  }

  for (int target_index : targets_to_send) {
    client_t* target = engine.GetClient(target_index);
    edict_t* ent = target->edict;

    const studio::PlayerAnimState* anim = compensator.GetActiveAnimState(target_index);
    if (!anim || !anim->initialized) {
      continue;
    }

    model_t* model = engine.GetModel(ent->v.modelindex);
    if (!model || model->type != mod_studio) {
      continue;
    }
    const auto* hdr = static_cast<const studiohdr_t*>(gamedll.studio_api().Mod_Extradata(model));
    if (!hdr || hdr->numbones <= 0 || hdr->numhitboxes <= 0) {
      continue;
    }

    const std::vector<uint8_t> hitbox_bones = CollectHitboxBones(hdr);
    if (hitbox_bones.empty()) {
      continue;
    }

    protocol::VisPlayerPacket pkt;
    pkt.player_index = static_cast<uint8_t>(target_index);
    pkt.sequence = static_cast<int16_t>(anim->sequence);
    pkt.gaitsequence = static_cast<int16_t>(anim->gaitsequence);
    pkt.blending[0] = anim->blending[0];
    pkt.blending[1] = anim->blending[1];
    pkt.gaitframe = anim->gaitframe;
    pkt.gaityaw = anim->gaityaw;
    pkt.gait_movement = anim->gait_movement;
    pkt.cl_time = static_cast<float>(anim->cl_time);
    pkt.origin[0] = ent->v.origin[0];
    pkt.origin[1] = ent->v.origin[1];
    pkt.origin[2] = ent->v.origin[2];

    // 1. Fixed server bones.
    studio::StudioBoneSolver::SetupBones(gamedll.studio_api(), model, *anim, -1,
                                         gamedll.rotation_matrix(), gamedll.bone_transform(),
                                         ent->v.origin, gamedll.IsCounterStrike());
    std::vector<protocol::VisBoneEntry> fixed_bones;
    ExtractBoneEntries(hitbox_bones, gamedll.bone_transform(), &fixed_bones);
    send_chunked_bones(pkt, fixed_bones, /*is_fixed=*/true);

    // 2. Vanilla server bones for side-by-side comparison.
    if (gamedll.orig_blending_interface().SV_StudioSetupBones) {
      float vanilla_angles[3] = {};
      byte vanilla_ctrl[4] = {};
      byte vanilla_blend[2] = {};
      ComputeVanillaTracePose(hdr, ent, vanilla_angles, vanilla_ctrl, vanilla_blend);
      float angles2[3] = {-vanilla_angles[0], vanilla_angles[1], vanilla_angles[2]};
      gamedll.orig_blending_interface().SV_StudioSetupBones(model, ent->v.frame, ent->v.sequence,
                                                            angles2, ent->v.origin, vanilla_ctrl,
                                                            vanilla_blend, -1, ent);
      std::vector<protocol::VisBoneEntry> vanilla_bones;
      ExtractBoneEntries(hitbox_bones, gamedll.bone_transform(), &vanilla_bones);
      send_chunked_bones(pkt, vanilla_bones, /*is_fixed=*/false);
    }
  }
}

}  // namespace hbf::debug
