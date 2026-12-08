#include "lagcomp/compensator.h"

// clang-format off
#ifndef USERCMD_H
#define USERCMD_H
#endif
#include <pm_defs.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/logger.h"

namespace hbf::lagcomp {

namespace {

studio::Vec3 ToVec3(const vec_t* v) {
  return {v[0], v[1], v[2]};
}

void CopyVec3(const studio::Vec3& src, vec_t* dst) {
  dst[0] = src.x;
  dst[1] = src.y;
  dst[2] = src.z;
}

bool IsValidBounds(const studio::Vec3& mins, const studio::Vec3& maxs) {
  return std::isfinite(mins.x) && std::isfinite(mins.y) && std::isfinite(mins.z) &&
         std::isfinite(maxs.x) && std::isfinite(maxs.y) && std::isfinite(maxs.z) &&
         mins.x <= maxs.x && mins.y <= maxs.y && mins.z <= maxs.z;
}

EntitySnapshot SnapshotFromEdict(const edict_t* edict, bool quantize_network) {
  EntitySnapshot snap;
  snap.origin =
      quantize_network ? studio::QuantizeOrigin(ToVec3(edict->v.origin)) : ToVec3(edict->v.origin);
  snap.angles = ToVec3(edict->v.angles);
  if (quantize_network) {
    snap.angles.x = studio::BitAngle(snap.angles.x, 16);
    snap.angles.y = studio::BitAngle(snap.angles.y, 16);
    snap.angles.z = studio::BitAngle(snap.angles.z, 16);
  }
  snap.mins = ToVec3(edict->v.mins);
  snap.maxs = ToVec3(edict->v.maxs);
  snap.view_ofs = ToVec3(edict->v.view_ofs);
  snap.flags = edict->v.flags;
  snap.usehull = (edict->v.flags & FL_DUCKING) ? 1 : 0;
  snap.health = static_cast<int>(edict->v.health);
  snap.effects = edict->v.effects;
  snap.gamestate = edict->v.gamestate;

  snap.sequence = edict->v.sequence;
  snap.gaitsequence = edict->v.gaitsequence;
  snap.frame = edict->v.frame;
  snap.animtime =
      quantize_network ? studio::QuantizeAnimTime(edict->v.animtime) : edict->v.animtime;
  snap.framerate = edict->v.framerate;

  for (int i = 0; i < 4; ++i) {
    snap.controller[i] = edict->v.controller[i];
  }
  snap.blending[0] = edict->v.blending[0];
  snap.blending[1] = edict->v.blending[1];
  return snap;
}

// Recomputes CS 1.6 yaw blending[0] from (angles[kYaw] - gaityaw) without running
// CsStudioEstimateGait (used when skipping gait step on same-tick or backwards-time jitter).
void RecomputeCsYawBlendFromGaitYaw(studio::PlayerAnimState& state) {
  double fl_yaw = std::fmod(static_cast<double>(state.angles[studio::kYaw]) - state.gaityaw, 360.0);
  if (fl_yaw < -180.0) {
    fl_yaw += 360.0;
  } else if (fl_yaw > 180.0) {
    fl_yaw -= 360.0;
  }

  double blend_yaw = (fl_yaw / 90.0) * 128.0 + 127.0;
  blend_yaw = std::clamp(blend_yaw, 0.0, 255.0);

  state.blending[0] = static_cast<uint8_t>(static_cast<int64_t>(255.0 - blend_yaw));
  state.prev_blending[0] = state.blending[0];
  state.prev_seq_blending[0] = state.blending[0];

  state.angles[studio::kYaw] = state.gaityaw;
  if (state.angles[studio::kYaw] < 0.0f) {
    state.angles[studio::kYaw] += 360.0f;
  }
}

}  // namespace

void LagCompensator::ResetAll() {
  for (int i = 0; i < kMaxPlayers; ++i) {
    ResetPlayer(i);
  }
  player_alive_.fill(false);
  last_server_time_ = 0.0;
  compensating_host_ = -1;
  broadphase_active_ = false;
}

void LagCompensator::ResetPlayer(int player_index) {
  if (player_index < 0 || player_index >= kMaxPlayers) {
    return;
  }
  hosts_[player_index].sent_frames.Reset();
  for (auto& buf : hosts_[player_index].target_history) {
    buf.Reset();
  }
  hosts_[player_index].target_anim.fill({});
  hosts_[player_index].last_cmd_time = 0.0;
  hosts_[player_index].ex_interp = 0.0f;
  hosts_[player_index].use_legacy_yaw_truncation = true;

  for (int h = 0; h < kMaxPlayers; ++h) {
    hosts_[h].target_history[player_index].Reset();
    hosts_[h].target_anim[player_index] = {};
  }

  server_anim_[player_index] = {};
  active_anim_[player_index] = {};
  active_anim_valid_[player_index] = false;
  player_alive_[player_index] = false;
  saved_entities_[player_index] = {};
  broadphase_backups_[player_index] = {};
}

void LagCompensator::ResetPlayerRespawn(int player_index) {
  if (player_index < 0 || player_index >= kMaxPlayers) {
    return;
  }
  // On respawn, clear lagcomp history and death-sequence transition blending, while preserving
  // gaityaw / gaitframe / prev_gait_origin / yaw_modifier
  for (int h = 0; h < kMaxPlayers; ++h) {
    hosts_[h].target_history[player_index].Reset();
    auto& ta = hosts_[h].target_anim[player_index];
    ta.sequence_time = 0.0f;
    ta.prev_frame = 0.0f;
  }
  server_anim_[player_index].sequence_time = 0.0f;
  server_anim_[player_index].prev_frame = 0.0f;
  saved_entities_[player_index] = {};
  broadphase_backups_[player_index] = {};
}

void LagCompensator::SetHostLegacyYawTruncation(int host_index, bool use_legacy) {
  if (host_index < 0 || host_index >= kMaxPlayers) {
    return;
  }
  hosts_[host_index].use_legacy_yaw_truncation = use_legacy;
  for (auto& ta : hosts_[host_index].target_anim) {
    ta.use_legacy_yaw_truncation = use_legacy;
  }
}

void LagCompensator::SetHostExInterp(int host_index, float ex_interp) {
  if (host_index < 0 || host_index >= kMaxPlayers) {
    return;
  }
  hosts_[host_index].ex_interp =
      (ex_interp > 0.0f) ? std::clamp(ex_interp, 0.001f, 0.1f) : 0.0f;
}

void LagCompensator::OnAddToFullPack(const engine::EngineBridge& engine,
                                     const entity_state_t* state, const edict_t* target_edict,
                                     const edict_t* host_edict) {
  if (!state || !target_edict || !host_edict) {
    return;
  }

  const int host_index = ENTINDEX(host_edict) - 1;
  const int target_index = ENTINDEX(target_edict) - 1;
  if (host_index < 0 || host_index >= kMaxPlayers || target_index < 0 ||
      target_index >= kMaxPlayers) {
    return;
  }

  client_t* host_client = engine.GetClient(host_index);
  if (!host_client || !host_client->active || host_client->fakeclient) {
    return;
  }

  const uint32_t out_seq = static_cast<uint32_t>(host_client->netchan.outgoing_sequence);
  const double sent_time = engine.GetRealTime();
  // Always record the host's outgoing frame timestamp (even when target_edict == host_edict
  // and all other players are out of PVS) so Sample() can detect PVS gaps accurately.
  hosts_[host_index].sent_frames.Record(out_seq, sent_time);

  if (target_edict == host_edict) {
    return;
  }

  EntitySnapshot snap;
  snap.origin = studio::QuantizeOrigin(ToVec3(state->origin));
  snap.angles = {
      studio::BitAngle(state->angles[0], 16),
      studio::BitAngle(state->angles[1], 16),
      studio::BitAngle(state->angles[2], 16),
  };
  snap.mins = ToVec3(state->mins);
  snap.maxs = ToVec3(state->maxs);
  snap.view_ofs = ToVec3(target_edict->v.view_ofs);
  snap.flags = target_edict->v.flags;
  snap.usehull = state->usehull;
  snap.health = state->health;
  snap.effects = state->effects;
  snap.gamestate = target_edict->v.gamestate;

  const double sv_time = engine.GetServerTime();
  snap.sequence = state->sequence;
  snap.gaitsequence = state->gaitsequence;
  snap.frame = static_cast<float>(static_cast<uint8_t>(std::clamp(state->frame, 0.0f, 255.0f)));
  snap.animtime = studio::QuantizeAnimTimeDelta(state->animtime, sv_time);
  snap.framerate = state->framerate;
  snap.server_time = static_cast<double>(static_cast<float>(sv_time));

  for (int i = 0; i < 4; ++i) {
    snap.controller[i] = state->controller[i];
  }
  snap.blending[0] = state->blending[0];
  snap.blending[1] = state->blending[1];

  hosts_[host_index].target_history[target_index].Record(out_seq, sent_time, snap);
}

void LagCompensator::AdvanceAnimState(const engine::EngineBridge& engine,
                                      const engine::GameDllBridge& gamedll, int target_index,
                                      const EntitySnapshot& snap, double cl_time, double frame_dt,
                                      studio::PlayerAnimState& state) {
  client_t* target_client = engine.GetClient(target_index);
  if (!target_client || !target_client->edict) {
    return;
  }

  const int new_seq = (snap.sequence < 0) ? 0 : snap.sequence;
  const int cur_model_index = target_client->edict->v.modelindex;

  // Reset sequence blending state when player changes model/skin (prevents cross-model bone crash).
  if (state.initialized && state.model_index != cur_model_index) {
    state.model_index = cur_model_index;
    state.sequence = new_seq;
    state.prev_sequence = new_seq;
    state.prev_frame = 0.0f;
    state.sequence_time = 0.0f;
    state.prev_gait_sequence = snap.gaitsequence;
    state.gaitframe = 0.0f;
  }

  bool skip_gait_step = false;
  const bool just_initialized = !state.initialized;
  if (just_initialized) {
    state.initialized = true;
    state.model_index = cur_model_index;
    state.prev_gait_origin = {0.0f, 0.0f, 0.0f};
    state.gaityaw = 0.0f;
    state.yaw_modifier = 0.0f;
    state.cl_old_time = cl_time - ((frame_dt > 0.0) ? frame_dt : 0.01);
    state.cl_time = cl_time;
    state.sequence = new_seq;
    state.prev_sequence = new_seq;
    state.gaitsequence = snap.gaitsequence;
    state.prev_gait_sequence = snap.gaitsequence;
    state.animtime = snap.animtime;
    state.prev_animtime = snap.animtime;
    for (int i = 0; i < 4; ++i) {
      state.controller[i] = snap.controller[i];
      state.prev_controller[i] = snap.controller[i];
    }
    state.blending[0] = snap.blending[0];
    state.blending[1] = snap.blending[1];
    state.prev_blending[0] = snap.blending[0];
    state.prev_blending[1] = snap.blending[1];
    state.prev_seq_blending[0] = snap.blending[0];
    state.prev_seq_blending[1] = snap.blending[1];
  } else if (frame_dt >= 0.0) {
    if (frame_dt < 1e-6) {
      skip_gait_step = true;
    }
  } else if (std::abs(cl_time - state.cl_time) < 1e-6) {
    // Same-tick update (identical server_time): preserve gaityaw/gaitframe/gait_movement
    // without stepping dt == 0, while still refreshing angles, sequence, frame, and blends.
    skip_gait_step = true;
  } else if (cl_time < state.cl_time) {
    // Backwards target_time jump due to upward latency spike: resync clock so animation never
    // freezes for the duration of the spike, while preserving gaityaw/gaitframe without dt <= 0.
    state.cl_old_time = cl_time;
    state.cl_time = cl_time;
    skip_gait_step = true;
  }

  // On teleport / respawn (> 128u), only cancel sequence-transition blending
  if (IsTeleportDistance(snap.origin, state.prev_gait_origin)) {
    state.sequence = new_seq;
    state.prev_sequence = new_seq;
    state.prev_frame = 0.0f;
    state.sequence_time = 0.0f;
  }

  if (!skip_gait_step && !just_initialized) {
    if (frame_dt > 0.0) {
      // Use host global frame dt to avoid large dt snaps on PVS re-entry.
      state.cl_old_time = cl_time - frame_dt;
      state.cl_time = cl_time;
    } else {
      state.cl_old_time = state.cl_time;
      state.cl_time = cl_time;
    }
  }

  if (snap.animtime != state.animtime) {
    state.prev_animtime = state.animtime;
    state.animtime = snap.animtime;
  }
  state.framerate = snap.framerate;
  state.frame = snap.frame;
  state.origin = snap.origin;
  state.angles = snap.angles;
  state.gaitsequence = snap.gaitsequence;

  if (new_seq != state.sequence) {
    state.sequence_time = static_cast<float>(state.cl_time);
    state.prev_seq_blending[0] = state.blending[0];
    state.prev_seq_blending[1] = state.blending[1];
    state.prev_sequence = state.sequence;
    state.prev_frame = state.estimated_frame;
  }
  state.sequence = new_seq;

  for (int i = 0; i < 4; ++i) {
    if (snap.controller[i] != state.controller[i]) {
      state.prev_controller[i] = state.controller[i];
    }
    state.controller[i] = snap.controller[i];
  }
  state.prev_blending[0] = state.blending[0];
  state.prev_blending[1] = state.blending[1];
  state.blending[0] = snap.blending[0];
  state.blending[1] = snap.blending[1];

  model_t* model = engine.GetModel(target_client->edict->v.modelindex);
  studiohdr_t* hdr = nullptr;
  if (model && model->type == mod_studio && gamedll.studio_api().Mod_Extradata) {
    hdr = static_cast<studiohdr_t*>(gamedll.studio_api().Mod_Extradata(model));
  }
  if (!hdr || hdr->numseq <= 0) {
    state.final_angles = state.angles;
    return;
  }

  if (state.sequence >= hdr->numseq) {
    state.sequence = 0;
  }
  if (state.gaitsequence < 0 || state.gaitsequence >= hdr->numseq) {
    state.gaitsequence = 0;
  }

  const auto* seqs =
      reinterpret_cast<const mstudioseqdesc_t*>(reinterpret_cast<const byte*>(hdr) + hdr->seqindex);
  const mstudioseqdesc_t& cur_seq = seqs[state.sequence];
  const mstudioseqdesc_t& gait_seq = seqs[state.gaitsequence];

  if (gamedll.IsCounterStrike()) {
    if (skip_gait_step) {
      // Preserve existing gaityaw/gaitframe/gait_movement on same-tick or backwards jitter,
      // while recomputing both yaw blend (from client gaityaw, not server m_flGaityaw) and pitch
      // blend.
      if (state.gaitsequence == 0) {
        for (int i = 0; i < 4; ++i) {
          state.controller[i] = 127;
          state.prev_controller[i] = 127;
        }
      }
      const studio::Vec3 saved_angles = state.angles;
      studio::CsCalculatePitchBlend(state);
      RecomputeCsYawBlendFromGaitYaw(state);
      state.final_angles = state.angles;
      if (state.gaitsequence != 0) {
        state.final_angles[studio::kPitch] = -state.final_angles[studio::kPitch];
      }
      state.angles = saved_angles;
    } else if (state.gaitsequence != 0) {
      const studio::Vec3 saved_angles = state.angles;
      studio::CsStudioProcessGait(state, gait_seq.linearmovement[0], gait_seq.fps,
                                  gait_seq.numframes);
      state.final_angles = state.angles;
      state.final_angles[studio::kPitch] = -state.final_angles[studio::kPitch];
      state.angles = saved_angles;
    } else {
      for (int i = 0; i < 4; ++i) {
        state.controller[i] = 127;
        state.prev_controller[i] = 127;
      }
      const studio::Vec3 saved_angles = state.angles;
      studio::CsCalculatePitchBlend(state);
      studio::CsCalculateYawBlend(state);
      state.final_angles = state.angles;
      state.angles = saved_angles;
    }

    studio::ApplyCsSequenceAdjustments(state, cur_seq.fps, cur_seq.numframes, cur_seq.flags);

    // Update prev_frame when not inside a 0.2s transition window.
    if (state.sequence_time == 0.0f ||
        (static_cast<double>(state.sequence_time) + 0.2 <= state.cl_time)) {
      state.prev_frame = state.estimated_frame;
    }
  } else {
    const studio::Vec3 saved_angles = state.angles;
    if (state.gaitsequence != 0 && !skip_gait_step) {
      studio::Hl1StudioProcessGait(state, cur_seq.blendstart[0], cur_seq.blendend[0],
                                   gait_seq.linearmovement[0], gait_seq.fps, gait_seq.numframes);
      state.final_angles = state.angles;
      state.final_angles[studio::kPitch] = -state.final_angles[studio::kPitch];
    } else {
      int blend = 127;
      studio::Hl1StudioPlayerBlend(cur_seq.blendstart[0], cur_seq.blendend[0], &blend,
                                   &state.angles[studio::kPitch]);
      state.blending[0] = static_cast<uint8_t>(blend);
      state.prev_blending[0] = state.blending[0];
      state.prev_seq_blending[0] = state.blending[0];
      state.final_angles = state.angles;
      state.final_angles[studio::kPitch] = -state.final_angles[studio::kPitch];
    }
    state.angles = saved_angles;
    state.estimated_frame =
        studio::StudioEstimateFrame(state, cur_seq.fps, cur_seq.numframes, cur_seq.flags);
    if (state.sequence_time == 0.0f ||
        (static_cast<double>(state.sequence_time) + 0.2 <= state.cl_time)) {
      state.prev_frame = state.estimated_frame;
    }
  }
}

void LagCompensator::OnStartFrame(const engine::EngineBridge& engine,
                                  const engine::GameDllBridge& gamedll) {
  if (HasPendingRestore()) {
    EndCompensation(engine, nullptr);
  }

  const int max_clients = std::min(engine.GetMaxClients(), kMaxPlayers);
  const double now = engine.GetServerTime();
  last_server_time_ = now;

  for (int i = 0; i < max_clients; ++i) {
    client_t* cl = engine.GetClient(i);
    if (!cl || !cl->active || !cl->edict || cl->edict->free) {
      player_alive_[i] = false;
      active_anim_valid_[i] = false;
      continue;
    }

    const bool is_alive = (cl->edict->v.deadflag == DEAD_NO && cl->edict->v.health > 0.0f);
    if (is_alive && !player_alive_[i]) {
      ResetPlayerRespawn(i);
    }
    player_alive_[i] = is_alive;

    if (!server_anim_[i].initialized || (now - server_anim_[i].cl_time >= 0.01) ||
        (now < server_anim_[i].cl_time)) {
      const EntitySnapshot snap = SnapshotFromEdict(cl->edict, /*quantize_network=*/false);
      AdvanceAnimState(engine, gamedll, i, snap, now, /*frame_dt=*/-1.0, server_anim_[i]);
    }
    if (compensating_host_ < 0) {
      active_anim_[i] = server_anim_[i];
      active_anim_valid_[i] = server_anim_[i].initialized;
    }
  }
}

void LagCompensator::SanitizeUserCmdAngles(const core::Config& config, const edict_t* host_edict,
                                           usercmd_t* cmd) {
  if (!config.IsEnabled() || !config.FixAngles() || !host_edict || !cmd) {
    return;
  }
  if (host_edict->v.deadflag == DEAD_NO && host_edict->v.health > 0.0f) {
    studio::Vec3 va = ToVec3(cmd->viewangles);
    studio::SanitizeViewAngles(va);
    CopyVec3(va, cmd->viewangles);
  }
}

void LagCompensator::SanitizePMoveAngles(const core::Config& config, struct playermove_s* ppmove) {
  if (!config.IsEnabled() || !config.FixAngles() || !ppmove) {
    return;
  }
  if (!ppmove->dead && ppmove->deadflag == DEAD_NO) {
    studio::Vec3 va = ToVec3(ppmove->cmd.viewangles);
    studio::SanitizeViewAngles(va);
    CopyVec3(va, ppmove->cmd.viewangles);
  }
}

void LagCompensator::SanitizePlayerAngles(const core::Config& config, edict_t* host_edict) {
  if (!config.IsEnabled() || !config.FixAngles() || !host_edict) {
    return;
  }
  if (host_edict->v.deadflag == DEAD_NO && host_edict->v.health > 0.0f) {
    studio::Vec3 va = ToVec3(host_edict->v.v_angle);
    studio::SanitizeViewAngles(va);
    CopyVec3(va, host_edict->v.v_angle);
  }
}

void LagCompensator::BeginCompensation(const engine::EngineBridge& engine,
                                       const engine::GameDllBridge& gamedll,
                                       const core::Config& config, edict_t* host_edict) {
  if (HasPendingRestore()) {
    EndCompensation(engine, nullptr);
  }
  saved_entities_.fill({});
  compensating_host_ = -1;

  if (!config.IsEnabled() || !host_edict) {
    return;
  }

  const int host_index = ENTINDEX(host_edict) - 1;
  const int max_clients = std::min(engine.GetMaxClients(), kMaxPlayers);
  if (host_index < 0 || host_index >= max_clients || max_clients <= 1) {
    return;
  }

  client_t* host_client = engine.GetClient(host_index);
  if (!host_client || !host_client->active) {
    return;
  }

  const bool unlag_allowed = !host_client->fakeclient && config.FixLagcomp() &&
                             MDLL_AllowLagCompensation() && config.sv_unlag &&
                             config.sv_unlag->value != 0.0f && host_client->lw && host_client->lc;

  if (!unlag_allowed) {
    const double frame_time =
        (last_server_time_ > 0.0) ? last_server_time_ : engine.GetServerTime();
    for (int i = 0; i < max_clients; ++i) {
      if (i == host_index) {
        continue;
      }
      client_t* target = engine.GetClient(i);
      if (!target || !target->active || !target->edict || target->edict->free) {
        continue;
      }
      const EntitySnapshot snap = SnapshotFromEdict(target->edict, /*quantize_network=*/false);
      active_anim_[i] = server_anim_[i];
      AdvanceAnimState(engine, gamedll, i, snap, frame_time, /*frame_dt=*/-1.0, active_anim_[i]);
      active_anim_valid_[i] = true;
    }
    return;
  }

  compensating_host_ = host_index;
  const double realtime = engine.GetRealTime();
  // Track host frame dt to avoid large dt jumps after PVS gaps.
  double host_frame_dt = 0.01;
  if (hosts_[host_index].last_cmd_time > 0.0 && realtime >= hosts_[host_index].last_cmd_time) {
    host_frame_dt = std::clamp(realtime - hosts_[host_index].last_cmd_time, 0.0, 0.1);
  }
  hosts_[host_index].last_cmd_time = realtime;
  const float sv_maxunlag = config.sv_maxunlag ? config.sv_maxunlag->value : 0.5f;
  const float sv_unlagpush = config.sv_unlagpush ? config.sv_unlagpush->value : 0.0f;
  const double target_time = ComputeUnlagTargetTime(
      realtime, host_client->latency, sv_maxunlag, host_client->lastcmd.lerp_msec,
      host_client->next_messageinterval, sv_unlagpush, hosts_[host_index].ex_interp);

  const uint32_t latest_out_seq = static_cast<uint32_t>(host_client->netchan.outgoing_sequence - 1);
  // Skip gait updates for the player being spectated in first-person.
  constexpr int kObsInEye = 4;
  const int in_eye_target_index =
      (host_edict->v.iuser1 == kObsInEye) ? (host_edict->v.iuser2 - 1) : -1;

  for (int i = 0; i < max_clients; ++i) {
    if (i == host_index || i == in_eye_target_index) {
      continue;
    }

    client_t* target = engine.GetClient(i);
    if (!target || !target->active || !target->edict || target->edict->free) {
      continue;
    }
    if (target->edict->v.deadflag != DEAD_NO || target->edict->v.health <= 0.0f ||
        target->edict->v.solid == SOLID_NOT) {
      continue;
    }

    EntitySnapshot sampled;
    float frac = 0.0f;
    float older_yaw = 0.0f;
    if (!hosts_[host_index].target_history[i].Sample(latest_out_seq, target_time, &sampled, &frac,
                                                     &hosts_[host_index].sent_frames, &older_yaw)) {
      if (const EntitySnapshot* latest =
              hosts_[host_index].target_history[i].FindBySequence(latest_out_seq)) {
        auto& ta = hosts_[host_index].target_anim[i];
        ta.use_legacy_yaw_truncation = hosts_[host_index].use_legacy_yaw_truncation;
        AdvanceAnimState(engine, gamedll, i, *latest, latest->server_time, host_frame_dt, ta);
        active_anim_[i] = ta;
        active_anim_valid_[i] = true;
      } else {
        const double frame_time =
            (last_server_time_ > 0.0) ? last_server_time_ : engine.GetServerTime();
        const EntitySnapshot snap = SnapshotFromEdict(target->edict, /*quantize_network=*/false);
        active_anim_[i] = server_anim_[i];
        AdvanceAnimState(engine, gamedll, i, snap, frame_time, /*frame_dt=*/-1.0, active_anim_[i]);
        active_anim_valid_[i] = true;
      }
      continue;
    }

    // Latch yaw_modifier if the bracketing older snapshot crossed +/-90 deg.
    auto& target_state = hosts_[host_index].target_anim[i];
    target_state.use_legacy_yaw_truncation = hosts_[host_index].use_legacy_yaw_truncation;
    if (target_state.initialized) {
      double older_mod_yaw =
          std::fmod(static_cast<double>(older_yaw) - static_cast<double>(target_state.gaityaw),
                    360.0);
      if (older_mod_yaw < -180.0) {
        older_mod_yaw += 360.0;
      } else if (older_mod_yaw > 180.0) {
        older_mod_yaw -= 360.0;
      }
      if (older_mod_yaw < -90.0 || older_mod_yaw > 90.0) {
        target_state.yaw_modifier = 3.5f;
      }
    }

    AdvanceAnimState(engine, gamedll, i, sampled, sampled.server_time, host_frame_dt,
                     target_state);
    active_anim_[i] = target_state;
    active_anim_valid_[i] = true;

    edict_t* ent = target->edict;
    SavedEntityState& saved = saved_entities_[i];
    saved.saved = true;
    saved.orig_origin = ToVec3(ent->v.origin);
    saved.orig_angles = ToVec3(ent->v.angles);
    saved.orig_mins = ToVec3(ent->v.mins);
    saved.orig_maxs = ToVec3(ent->v.maxs);
    saved.orig_flags = ent->v.flags;
    saved.orig_gamestate = ent->v.gamestate;
    saved.orig_sequence = ent->v.sequence;
    saved.orig_gaitsequence = ent->v.gaitsequence;
    saved.orig_frame = ent->v.frame;
    saved.orig_animtime = ent->v.animtime;
    saved.orig_framerate = ent->v.framerate;
    saved.orig_blending[0] = ent->v.blending[0];
    saved.orig_blending[1] = ent->v.blending[1];
    for (int c = 0; c < 4; ++c) {
      saved.orig_controller[c] = ent->v.controller[c];
    }

    if (!studio::VectorCompare(sampled.origin, saved.orig_origin)) {
      CopyVec3(sampled.origin, ent->v.origin);
      saved.relinked_origin = true;
    }
    saved.applied_origin = ToVec3(ent->v.origin);

    CopyVec3(sampled.angles, ent->v.angles);
    saved.applied_angles = sampled.angles;

    ent->v.gamestate = sampled.gamestate;
    saved.applied_gamestate = sampled.gamestate;

    ent->v.sequence = sampled.sequence;
    saved.applied_sequence = sampled.sequence;

    ent->v.gaitsequence = sampled.gaitsequence;
    saved.applied_gaitsequence = sampled.gaitsequence;

    ent->v.frame = sampled.frame;
    saved.applied_frame = sampled.frame;

    ent->v.animtime = sampled.animtime;
    saved.applied_animtime = sampled.animtime;

    ent->v.framerate = sampled.framerate;
    saved.applied_framerate = sampled.framerate;

    ent->v.blending[0] = sampled.blending[0];
    ent->v.blending[1] = sampled.blending[1];
    saved.applied_blending[0] = sampled.blending[0];
    saved.applied_blending[1] = sampled.blending[1];

    for (int c = 0; c < 4; ++c) {
      ent->v.controller[c] = sampled.controller[c];
      saved.applied_controller[c] = sampled.controller[c];
    }

    // Rewind duck/crouch hull & FL_DUCKING so broadphase SV_ClipToLinks matches hitboxes.
    if (config.FixDuck()) {
      const bool was_ducking = (sampled.flags & FL_DUCKING) != 0 || sampled.usehull == 1;
      const bool now_ducking = (ent->v.flags & FL_DUCKING) != 0;
      if (was_ducking != now_ducking || !studio::VectorCompare(sampled.mins, saved.orig_mins) ||
          !studio::VectorCompare(sampled.maxs, saved.orig_maxs)) {
        if (was_ducking != now_ducking) {
          if (was_ducking) {
            ent->v.flags |= FL_DUCKING;
          } else {
            ent->v.flags &= ~FL_DUCKING;
          }
          saved.duck_flag_modified = true;
          saved.applied_ducking = was_ducking;
        }
        if (IsValidBounds(sampled.mins, sampled.maxs)) {
          float mins_arr[3] = {sampled.mins.x, sampled.mins.y, sampled.mins.z};
          float maxs_arr[3] = {sampled.maxs.x, sampled.maxs.y, sampled.maxs.z};
          g_engfuncs.pfnSetSize(ent, mins_arr, maxs_arr);
          saved.applied_mins = sampled.mins;
          saved.applied_maxs = sampled.maxs;
          saved.relinked_size = true;
        }
      }
    }

    // pfnSetSize already invokes SV_LinkEdict(ent, FALSE), so only call pfnSetOrigin if needed.
    if (saved.relinked_origin && !saved.relinked_size) {
      g_engfuncs.pfnSetOrigin(ent, ent->v.origin);
    }
  }
}

void LagCompensator::ExpandBroadphaseForTraces(const engine::EngineBridge& engine,
                                               const core::Config& config, edict_t* host_edict) {
  if (broadphase_active_) {
    RestoreBroadphase(engine, nullptr);
  }
  broadphase_backups_.fill({});
  if (!config.FixBroadphase() || !host_edict) {
    return;
  }

  const int host_index = ENTINDEX(host_edict) - 1;
  const int max_clients = std::min(engine.GetMaxClients(), kMaxPlayers);
  if (host_index < 0 || host_index >= max_clients) {
    return;
  }

  // Pad absmin/absmax to cover protruding head/shoulder/elbow hitboxes during crouch/plant/reload.
  constexpr float kPadXY = 14.0f;
  constexpr float kPadZDown = 8.0f;
  constexpr float kPadZUp = 14.0f;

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

    const studio::Vec3 orig_mins = ToVec3(ent->v.mins);
    const studio::Vec3 orig_maxs = ToVec3(ent->v.maxs);
    const studio::Vec3 orig_size = ToVec3(ent->v.size);
    if (!IsValidBounds(orig_mins, orig_maxs)) {
      continue;
    }

    BroadphaseBackup& backup = broadphase_backups_[i];
    backup.expanded = true;
    broadphase_active_ = true;
    backup.orig_absmin = ToVec3(ent->v.absmin);
    backup.orig_absmax = ToVec3(ent->v.absmax);

    // Temporarily pad mins/maxs so pfnSetOrigin -> SV_LinkEdict(ent, FALSE) recomputes expanded
    // absmin/absmax AND relinks `ent->area` into the sv_areanodes node spanning any split plane.
    ent->v.mins[0] = orig_mins.x - kPadXY;
    ent->v.mins[1] = orig_mins.y - kPadXY;
    ent->v.mins[2] = orig_mins.z - kPadZDown;
    ent->v.maxs[0] = orig_maxs.x + kPadXY;
    ent->v.maxs[1] = orig_maxs.y + kPadXY;
    ent->v.maxs[2] = orig_maxs.z + kPadZUp;

    float cur_origin[3] = {ent->v.origin[0], ent->v.origin[1], ent->v.origin[2]};
    g_engfuncs.pfnSetOrigin(ent, cur_origin);

    // Immediately restore physical hull mins/maxs/size without relinking so knife TraceHull
    // (SV_HullForBox) and EndCompensation untouched checks still see the exact player hull,
    // while ent->area and absmin/absmax remain expanded for SV_ClipToLinks.
    CopyVec3(orig_mins, ent->v.mins);
    CopyVec3(orig_maxs, ent->v.maxs);
    CopyVec3(orig_size, ent->v.size);

    backup.applied_absmin = ToVec3(ent->v.absmin);
    backup.applied_absmax = ToVec3(ent->v.absmax);
  }
}

void LagCompensator::RestoreBroadphase(const engine::EngineBridge& engine,
                                       const std::array<bool, kMaxPlayers>* relinked_by_saved) {
  const int max_clients = std::min(engine.GetMaxClients(), kMaxPlayers);
  for (int i = 0; i < max_clients; ++i) {
    if (!broadphase_backups_[i].expanded) {
      continue;
    }
    if (!relinked_by_saved || !(*relinked_by_saved)[i]) {
      client_t* target = engine.GetClient(i);
      if (target && target->active && target->edict && !target->edict->free) {
        edict_t* ent = target->edict;
        if (studio::VectorCompare(ToVec3(ent->v.absmin), broadphase_backups_[i].applied_absmin) &&
            studio::VectorCompare(ToVec3(ent->v.absmax), broadphase_backups_[i].applied_absmax)) {
          float cur_origin[3] = {ent->v.origin[0], ent->v.origin[1], ent->v.origin[2]};
          g_engfuncs.pfnSetOrigin(ent, cur_origin);
        }
      }
    }
    broadphase_backups_[i].expanded = false;
  }
  broadphase_active_ = false;
}

void LagCompensator::EndCompensation(const engine::EngineBridge& engine, edict_t* /*host_edict*/) {
  const int max_clients = std::min(engine.GetMaxClients(), kMaxPlayers);
  std::array<bool, kMaxPlayers> relinked_by_saved{};

  if (compensating_host_ >= 0) {
    for (int i = 0; i < max_clients; ++i) {
      const SavedEntityState& saved = saved_entities_[i];
      if (!saved.saved) {
        continue;
      }

      client_t* target = engine.GetClient(i);
      if (!target || !target->active || !target->edict || target->edict->free) {
        continue;
      }

      edict_t* ent = target->edict;
      const bool died_during_think = (ent->v.deadflag != DEAD_NO || ent->v.health <= 0.0f);

      // Restore targets killed during PlayerPostThink while keeping death anim fields intact.
      const bool origin_untouched =
          studio::VectorCompare(ToVec3(ent->v.origin), saved.applied_origin);
      if (origin_untouched) {
        CopyVec3(saved.orig_origin, ent->v.origin);
      }

      if (studio::VectorCompare(ToVec3(ent->v.angles), saved.applied_angles)) {
        CopyVec3(saved.orig_angles, ent->v.angles);
      }
      if (saved.duck_flag_modified) {
        const bool current_ducking = (ent->v.flags & FL_DUCKING) != 0;
        if (current_ducking == saved.applied_ducking) {
          if ((saved.orig_flags & FL_DUCKING) != 0) {
            ent->v.flags |= FL_DUCKING;
          } else {
            ent->v.flags &= ~FL_DUCKING;
          }
        }
      }
      if (!died_during_think) {
        if (ent->v.gamestate == saved.applied_gamestate) {
          ent->v.gamestate = saved.orig_gamestate;
        }
        if (ent->v.sequence == saved.applied_sequence) {
          ent->v.sequence = saved.orig_sequence;
        }
        if (ent->v.gaitsequence == saved.applied_gaitsequence) {
          ent->v.gaitsequence = saved.orig_gaitsequence;
        }
        if (ent->v.frame == saved.applied_frame) {
          ent->v.frame = saved.orig_frame;
        }
        if (ent->v.animtime == saved.applied_animtime) {
          ent->v.animtime = saved.orig_animtime;
        }
        if (ent->v.framerate == saved.applied_framerate) {
          ent->v.framerate = saved.orig_framerate;
        }
        if (ent->v.blending[0] == saved.applied_blending[0]) {
          ent->v.blending[0] = saved.orig_blending[0];
        }
        if (ent->v.blending[1] == saved.applied_blending[1]) {
          ent->v.blending[1] = saved.orig_blending[1];
        }
        for (int c = 0; c < 4; ++c) {
          if (ent->v.controller[c] == saved.applied_controller[c]) {
            ent->v.controller[c] = saved.orig_controller[c];
          }
        }
      }

      bool size_relinked = false;
      if (saved.relinked_size && studio::VectorCompare(ToVec3(ent->v.mins), saved.applied_mins) &&
          studio::VectorCompare(ToVec3(ent->v.maxs), saved.applied_maxs) &&
          IsValidBounds(saved.orig_mins, saved.orig_maxs)) {
        float mins_arr[3] = {saved.orig_mins.x, saved.orig_mins.y, saved.orig_mins.z};
        float maxs_arr[3] = {saved.orig_maxs.x, saved.orig_maxs.y, saved.orig_maxs.z};
        g_engfuncs.pfnSetSize(ent, mins_arr, maxs_arr);
        size_relinked = true;
      }
      if (saved.relinked_origin && origin_untouched && !size_relinked) {
        float cur_origin[3] = {ent->v.origin[0], ent->v.origin[1], ent->v.origin[2]};
        g_engfuncs.pfnSetOrigin(ent, cur_origin);
        relinked_by_saved[i] = true;
      } else if (size_relinked) {
        relinked_by_saved[i] = true;
      }

      // Switch back to current server-frame anim state outside lagcomp window.
      if (server_anim_[i].initialized) {
        active_anim_[i] = server_anim_[i];
        active_anim_valid_[i] = true;
      } else {
        active_anim_valid_[i] = false;
      }
    }

    saved_entities_.fill({});
    compensating_host_ = -1;
  }

  // Restore broadphase absmin/absmax and sv_areanodes placement (applies even when lagcomp was
  // inactive or did not relink this target).
  if (broadphase_active_) {
    RestoreBroadphase(engine, &relinked_by_saved);
  }
}

const studio::PlayerAnimState* LagCompensator::GetActiveAnimState(int target_index) const {
  if (target_index < 0 || target_index >= kMaxPlayers || !active_anim_valid_[target_index]) {
    return nullptr;
  }
  return &active_anim_[target_index];
}

}  // namespace hbf::lagcomp
