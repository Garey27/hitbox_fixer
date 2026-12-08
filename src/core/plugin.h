#ifndef HBF_CORE_PLUGIN_H_
#define HBF_CORE_PLUGIN_H_

#include <array>
#include <deque>

#include "core/config.h"
#include "core/sdk.h"
#include "debug/vis_stream.h"
#include "debug/visualizer.h"
#include "engine/engine_bridge.h"
#include "engine/gamedll_bridge.h"
#include "lagcomp/compensator.h"

namespace hbf::core {

class Plugin {
 public:
  static Plugin& Instance();

  bool OnMetaAttach();
  void OnMetaDetach();

  void OnSpawn(edict_t* edict);
  void OnServerActivate();
  void OnServerDeactivate();
  void OnClientPutInServer(edict_t* edict);
  void OnClientDisconnect(edict_t* edict);
  void OnCvarValue(const edict_t* edict, const char* value);
  void OnStartFramePost();
  void OnCmdStartPre(const edict_t* edict, usercmd_t* cmd);
  void OnPMMovePre(struct playermove_s* ppmove);
  void OnPlayerPreThinkPre(edict_t* edict);
  void OnPlayerPostThinkPre(edict_t* edict);
  void OnPlayerPostThinkPost(edict_t* edict);
  void OnAddToFullPackPost(const entity_state_t* state, const edict_t* ent, const edict_t* host,
                           int is_player);

 private:
  Plugin() = default;

  static void StudioSetupBonesCallback(const model_t* model, float frame, int sequence,
                                       const vec_t* angles, const vec_t* origin,
                                       const byte* controller, const byte* blending, int bone,
                                       const edict_t* edict);

  void HandleStudioSetupBones(const model_t* model, float frame, int sequence, const vec_t* angles,
                              const vec_t* origin, const byte* controller, const byte* blending,
                              int bone, const edict_t* edict);

  enum class CvarQueryKind {
    kSvVersion,
    kExInterp,
    kDebugVis,
  };

  void QueryClientCvar(edict_t* edict, CvarQueryKind kind);
  void RestoreStudioCacheCvar();

  bool initialized_ = false;
  bool was_enabled_ = false;
  bool studio_cache_overridden_ = false;
  int last_log_level_ = -1;
  std::array<std::deque<CvarQueryKind>, lagcomp::kMaxPlayers> pending_cvar_queries_{};
  std::array<double, lagcomp::kMaxPlayers> next_ex_interp_query_{};

  Config config_;
  engine::EngineBridge engine_;
  engine::GameDllBridge gamedll_;
  lagcomp::LagCompensator compensator_;
  debug::HitboxVisualizer visualizer_;
  debug::VisStreamer vis_streamer_;
};

}  // namespace hbf::core

#endif  // HBF_CORE_PLUGIN_H_
