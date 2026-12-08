#ifndef HBF_CORE_CONFIG_H_
#define HBF_CORE_CONFIG_H_

#include <string>

#include "core/sdk.h"

namespace hbf::core {

struct Config {
  cvar_t* sv_unlag = nullptr;
  cvar_t* sv_maxunlag = nullptr;
  cvar_t* sv_unlagpush = nullptr;
  cvar_t* r_cachestudio = nullptr;

  cvar_t* enabled = nullptr;
  cvar_t* fix_gait = nullptr;
  cvar_t* fix_lagcomp = nullptr;
  cvar_t* fix_duck = nullptr;
  cvar_t* fix_broadphase = nullptr;
  cvar_t* fix_angles = nullptr;
  cvar_t* fix_studio_cache = nullptr;
  cvar_t* debug = nullptr;
  cvar_t* log_level = nullptr;

  std::string exec_cfg_cmd;

  void Register();
  void ExecConfigFile() const;

  bool IsEnabled() const { return enabled && enabled->value != 0.0f; }
  bool FixGait() const { return IsEnabled() && fix_gait && fix_gait->value != 0.0f; }
  bool FixLagcomp() const { return IsEnabled() && fix_lagcomp && fix_lagcomp->value != 0.0f; }
  bool FixDuck() const { return IsEnabled() && fix_duck && fix_duck->value != 0.0f; }
  bool FixBroadphase() const {
    return IsEnabled() && fix_broadphase && fix_broadphase->value != 0.0f;
  }
  bool FixAngles() const { return IsEnabled() && fix_angles && fix_angles->value != 0.0f; }
  bool FixStudioCache() const {
    return IsEnabled() && fix_studio_cache && fix_studio_cache->value != 0.0f;
  }
  int DebugMode() const { return debug ? static_cast<int>(debug->value) : 0; }
  int LogLevel() const { return log_level ? static_cast<int>(log_level->value) : 2; }
};

}  // namespace hbf::core

#endif  // HBF_CORE_CONFIG_H_
