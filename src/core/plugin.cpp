#include "core/plugin.h"

#include <cmath>
#include <cstdlib>

#include "core/logger.h"
#include "core/version.h"
#include "studio/bones.h"

namespace hbf::core {

Plugin& Plugin::Instance() {
  static Plugin instance;
  return instance;
}

bool Plugin::OnMetaAttach() {
  if (initialized_) {
    return true;
  }

  InitLogger(2);
  config_.Register();
  config_.ExecConfigFile();

  last_log_level_ = config_.LogLevel();
  SetLogLevel(last_log_level_);

  if (!engine_.Init()) {
    HBF_LOG_ERROR("Engine initialization failed; aborting attach");
    ShutdownLogger();
    return false;
  }

  if (!gamedll_.Init(&Plugin::StudioSetupBonesCallback)) {
    HBF_LOG_ERROR("GameDLL initialization failed; aborting attach");
    ShutdownLogger();
    return false;
  }

  compensator_.ResetAll();
  was_enabled_ = false;
  studio_cache_overridden_ = false;
  initialized_ = true;
  HBF_LOG_INFO("Initialized (v{}, {})", kPluginVersion, gamedll_.GameTypeTag());
  return true;
}

void Plugin::RestoreStudioCacheCvar() {
  if (!studio_cache_overridden_) {
    return;
  }
  if (config_.r_cachestudio && config_.r_cachestudio->value == 0.0f) {
    g_engfuncs.pfnCvar_DirectSet(config_.r_cachestudio, "1");
  }
  studio_cache_overridden_ = false;
}

void Plugin::OnMetaDetach() {
  if (!initialized_) {
    return;
  }
  if (compensator_.HasPendingRestore()) {
    compensator_.EndCompensation(engine_, nullptr);
  }
  RestoreStudioCacheCvar();
  gamedll_.Shutdown();
  compensator_.ResetAll();
  was_enabled_ = false;
  initialized_ = false;
  ShutdownLogger();
}

void Plugin::OnSpawn(edict_t* edict) {
  if (!initialized_ || !edict) {
    return;
  }
  const int ent_index = ENTINDEX(edict);
  // Safe precache window during map entity spawn (before ServerActivate closes precache).
  if (ent_index == 0) {
    visualizer_.OnPrecache();
    vis_streamer_.OnRegisterUserMsg();
  } else if (ent_index >= 1 && ent_index <= engine_.GetMaxClients()) {
    // Reset lagcomp history and death-sequence blend on respawn while preserving gaityaw/gaitframe
    compensator_.ResetPlayerRespawn(ent_index - 1);
  }
}

void Plugin::OnServerActivate() {
  gamedll_.EnsureBlendingHooked();
  compensator_.ResetAll();
  vis_streamer_.ResetAll();
  for (auto& q : pending_cvar_queries_) {
    q.clear();
  }
  next_ex_interp_query_.fill(0.0);
}

void Plugin::OnServerDeactivate() {
  if (compensator_.HasPendingRestore()) {
    compensator_.EndCompensation(engine_, nullptr);
  }
  compensator_.ResetAll();
  visualizer_.Reset();
  vis_streamer_.ResetAll();
  for (auto& q : pending_cvar_queries_) {
    q.clear();
  }
  next_ex_interp_query_.fill(0.0);
}

void Plugin::QueryClientCvar(edict_t* edict, CvarQueryKind kind) {
  if (!edict || !g_engfuncs.pfnQueryClientCvarValue) {
    return;
  }
  const int index = ENTINDEX(edict) - 1;
  if (index < 0 || index >= lagcomp::kMaxPlayers) {
    return;
  }
  client_t* cl = engine_.GetClient(index);
  if (!cl || !cl->active || cl->fakeclient) {
    return;
  }
  const char* cvar_name = "hbf_debug_vis";
  if (kind == CvarQueryKind::kSvVersion) {
    cvar_name = "sv_version";
  } else if (kind == CvarQueryKind::kExInterp) {
    cvar_name = "ex_interp";
  }
  if (pending_cvar_queries_[index].size() >= 8) {
    pending_cvar_queries_[index].pop_front();
  }
  pending_cvar_queries_[index].push_back(kind);
  g_engfuncs.pfnQueryClientCvarValue(edict, cvar_name);
}

void Plugin::OnClientPutInServer(edict_t* edict) {
  if (!edict) {
    return;
  }
  const int index = ENTINDEX(edict) - 1;
  compensator_.ResetPlayer(index);
  vis_streamer_.ResetPlayer(index);
  const double now = engine_.GetRealTime();
  if (index >= 0 && index < lagcomp::kMaxPlayers) {
    pending_cvar_queries_[index].clear();
    next_ex_interp_query_[index] = now + 5.0;
  }
  QueryClientCvar(edict, CvarQueryKind::kSvVersion);
  QueryClientCvar(edict, CvarQueryKind::kExInterp);
  if (config_.DebugMode() >= 1 && index >= 0 && index < lagcomp::kMaxPlayers) {
    vis_streamer_.MarkClientQueried(index, now);
    QueryClientCvar(edict, CvarQueryKind::kDebugVis);
  }
}

void Plugin::OnClientDisconnect(edict_t* edict) {
  if (!edict) {
    return;
  }
  const int index = ENTINDEX(edict) - 1;
  if (compensator_.HasPendingRestore()) {
    compensator_.EndCompensation(engine_, edict);
  }
  compensator_.ResetPlayer(index);
  vis_streamer_.ResetPlayer(index);
  if (index >= 0 && index < lagcomp::kMaxPlayers) {
    pending_cvar_queries_[index].clear();
    next_ex_interp_query_[index] = 0.0;
  }
}

void Plugin::OnCvarValue(const edict_t* edict, const char* value) {
  if (!initialized_ || !edict) {
    return;
  }
  const int index = ENTINDEX(edict) - 1;
  if (index < 0 || index >= lagcomp::kMaxPlayers || pending_cvar_queries_[index].empty()) {
    return;
  }

  const CvarQueryKind kind = pending_cvar_queries_[index].front();
  pending_cvar_queries_[index].pop_front();

  if (kind == CvarQueryKind::kSvVersion) {
    const int build = studio::ParseClientBuildFromSvVersion(value);
    if (build > 0) {
      const bool use_legacy = (build < studio::kClient25thAnniversaryBuild);
      compensator_.SetHostLegacyYawTruncation(index, use_legacy);
      HBF_LOG_DEBUG("Client #{} sv_version='{}' (build={}, gait={})", index + 1,
                    value ? value : "null", build, use_legacy ? "legacy" : "25th");
    }
  } else if (kind == CvarQueryKind::kExInterp) {
    if (value && value[0] != '\0') {
      char* endptr = nullptr;
      const float parsed = std::strtof(value, &endptr);
      if (endptr != value && std::isfinite(parsed) && parsed > 0.0f) {
        compensator_.SetHostExInterp(index, parsed);
      }
    }
  } else if (kind == CvarQueryKind::kDebugVis) {
    if (config_.DebugMode() >= 1) {
      vis_streamer_.OnDebugVisValue(edict, value);
    }
  }
}

void Plugin::OnStartFramePost() {
  if (!initialized_) {
    return;
  }

  const int current_log_level = config_.LogLevel();
  if (current_log_level != last_log_level_) {
    last_log_level_ = current_log_level;
    SetLogLevel(current_log_level);
  }

  if (!config_.IsEnabled()) {
    if (compensator_.HasPendingRestore()) {
      compensator_.EndCompensation(engine_, nullptr);
    }
    if (was_enabled_) {
      RestoreStudioCacheCvar();
      compensator_.ResetAll();
      was_enabled_ = false;
    }
    return;
  }

  was_enabled_ = true;
  if (config_.FixStudioCache()) {
    if (config_.r_cachestudio && config_.r_cachestudio->value != 0.0f) {
      g_engfuncs.pfnCvar_DirectSet(config_.r_cachestudio, "0");
      studio_cache_overridden_ = true;
      HBF_LOG_DEBUG("Disabled broken engine r_cachestudio to prevent stale hitbox hulls");
    }
  } else {
    RestoreStudioCacheCvar();
  }

  compensator_.OnStartFrame(engine_, gamedll_);
}

void Plugin::OnCmdStartPre(const edict_t* edict, usercmd_t* cmd) {
  if (!initialized_ || !config_.IsEnabled()) {
    return;
  }
  compensator_.SanitizeUserCmdAngles(config_, edict, cmd);
}

void Plugin::OnPMMovePre(struct playermove_s* ppmove) {
  if (!initialized_ || !config_.IsEnabled()) {
    return;
  }
  compensator_.SanitizePMoveAngles(config_, ppmove);
}

void Plugin::OnPlayerPreThinkPre(edict_t* edict) {
  if (!initialized_ || !config_.IsEnabled()) {
    return;
  }
  compensator_.SanitizePlayerAngles(config_, edict);
}

void Plugin::OnPlayerPostThinkPre(edict_t* edict) {
  if (!initialized_ || !config_.IsEnabled()) {
    return;
  }
  compensator_.BeginCompensation(engine_, gamedll_, config_, edict);
  const int host_index = ENTINDEX(edict) - 1;
  const double now = engine_.GetRealTime();
  if (host_index >= 0 && host_index < lagcomp::kMaxPlayers &&
      now >= next_ex_interp_query_[host_index]) {
    next_ex_interp_query_[host_index] = now + 5.0;
    QueryClientCvar(edict, CvarQueryKind::kExInterp);
  }
  if (config_.DebugMode() >= 1) {
    if (vis_streamer_.ShouldQueryClient(host_index, now)) {
      vis_streamer_.MarkClientQueried(host_index, now);
      QueryClientCvar(edict, CvarQueryKind::kDebugVis);
    }
    vis_streamer_.StreamForHost(engine_, gamedll_, compensator_, edict);
  }
  compensator_.ExpandBroadphaseForTraces(engine_, config_, edict);
}

void Plugin::OnPlayerPostThinkPost(edict_t* edict) {
  if (!initialized_) {
    return;
  }
  compensator_.EndCompensation(engine_, edict);
}

void Plugin::OnAddToFullPackPost(const entity_state_t* state, const edict_t* ent,
                                 const edict_t* host, int is_player) {
  if (!initialized_ || !is_player || !config_.IsEnabled()) {
    return;
  }
  compensator_.OnAddToFullPack(engine_, state, ent, host);
}

void Plugin::StudioSetupBonesCallback(const model_t* model, float frame, int sequence,
                                      const vec_t* angles, const vec_t* origin,
                                      const byte* controller, const byte* blending, int bone,
                                      const edict_t* edict) {
  Instance().HandleStudioSetupBones(model, frame, sequence, angles, origin, controller, blending,
                                    bone, edict);
}

void Plugin::HandleStudioSetupBones(const model_t* model, float frame, int sequence,
                                    const vec_t* angles, const vec_t* origin,
                                    const byte* controller, const byte* blending, int bone,
                                    const edict_t* edict) {
  auto call_orig = [&]() {
    if (gamedll_.orig_blending_interface().SV_StudioSetupBones) {
      gamedll_.orig_blending_interface().SV_StudioSetupBones(const_cast<model_t*>(model), frame,
                                                             sequence, angles, origin, controller,
                                                             blending, bone, edict);
    }
  };

  if (!initialized_ || !config_.IsEnabled() || !config_.FixGait() || !edict) {
    call_orig();
    return;
  }

  const int ent_index = ENTINDEX(edict);
  const int max_clients = engine_.GetMaxClients();
  if (ent_index <= 0 || ent_index > max_clients) {
    // Non-player studio entities (hostages, NPCs, animated props): use client-matched
    // StudioEstimateFrame + 2-way blending instead of stock raw frame evaluation.
    if (gamedll_.rotation_matrix() && gamedll_.bone_transform() && model &&
        model->type == mod_studio) {
      studio::StudioBoneSolver::SetupNonPlayerBones(
          gamedll_.studio_api(), model, frame, sequence, angles, origin, controller, blending, bone,
          edict, engine_.GetServerTime(), gamedll_.rotation_matrix(), gamedll_.bone_transform());
      return;
    }
    call_orig();
    return;
  }

  const studio::PlayerAnimState* anim_state = compensator_.GetActiveAnimState(ent_index - 1);
  if (!anim_state || !anim_state->initialized) {
    call_orig();
    return;
  }

  studio::StudioBoneSolver::SetupBones(gamedll_.studio_api(), model, *anim_state, bone,
                                       gamedll_.rotation_matrix(), gamedll_.bone_transform(),
                                       origin, gamedll_.IsCounterStrike());

  if (config_.DebugMode() >= 1 && compensator_.IsCompensating() && model &&
      model->type == mod_studio && gamedll_.studio_api().Mod_Extradata) {
    client_t* host = engine_.GetClient(compensator_.CompensatingHost());
    if (host && host->edict && (host->edict->v.button & IN_ATTACK) != 0) {
      const auto* hdr = static_cast<const studiohdr_t*>(
          gamedll_.studio_api().Mod_Extradata(const_cast<model_t*>(model)));
      visualizer_.DrawPlayerHitboxes(host->edict, hdr, gamedll_.bone_transform(),
                                     config_.DebugMode(), /*life_tenths=*/5);
      HBF_LOG_DEBUG("Hitbox trace target={} seq={} gaitseq={} gaitframe={:.2f} blend=({},{})",
                    ent_index, anim_state->sequence, anim_state->gaitsequence,
                    anim_state->gaitframe, anim_state->blending[0], anim_state->blending[1]);
    }
  }
}

}  // namespace hbf::core
