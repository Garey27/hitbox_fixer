#include "core/config.h"

#include <cctype>
#include <cstdio>
#include <cstring>

namespace hbf::core {

namespace {

char kVal0[] = "0";
char kVal1[] = "1";
char kVal2[] = "2";

cvar_t kCvarEnabled = {"hbf_enabled", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f, nullptr};
cvar_t kCvarFixGait = {"hbf_fix_gait", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f, nullptr};
cvar_t kCvarFixLagcomp = {"hbf_fix_lagcomp", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f, nullptr};
cvar_t kCvarFixDuck = {"hbf_fix_duck", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f, nullptr};
cvar_t kCvarFixBroadphase = {"hbf_fix_broadphase", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f,
                             nullptr};
cvar_t kCvarFixAngles = {"hbf_fix_angles", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f, nullptr};
cvar_t kCvarFixStudioCache = {"hbf_fix_studio_cache", kVal1, FCVAR_SERVER | FCVAR_PROTECTED, 1.0f,
                              nullptr};
cvar_t kCvarDebug = {"hbf_debug", kVal0, FCVAR_SERVER | FCVAR_PROTECTED, 0.0f, nullptr};
cvar_t kCvarLogLevel = {"hbf_log_level", kVal2, FCVAR_SERVER | FCVAR_PROTECTED, 2.0f, nullptr};

void NormalizeSlashes(std::string& path) {
  for (char& ch : path) {
    if (ch == '\\') {
      ch = '/';
    }
  }
}

bool StartsWithPath(const std::string& full, const std::string& prefix) {
  if (full.size() <= prefix.size()) {
    return false;
  }
  for (size_t i = 0; i < prefix.size(); ++i) {
#if defined(_WIN32)
    if (std::tolower(static_cast<unsigned char>(full[i])) !=
        std::tolower(static_cast<unsigned char>(prefix[i]))) {
      return false;
    }
#else
    if (full[i] != prefix[i]) {
      return false;
    }
#endif
  }
  return full[prefix.size()] == '/';
}

}  // namespace

void Config::Register() {
  sv_unlag = g_engfuncs.pfnCVarGetPointer("sv_unlag");
  sv_maxunlag = g_engfuncs.pfnCVarGetPointer("sv_maxunlag");
  sv_unlagpush = g_engfuncs.pfnCVarGetPointer("sv_unlagpush");
  r_cachestudio = g_engfuncs.pfnCVarGetPointer("r_cachestudio");

  CVAR_REGISTER(&kCvarEnabled);
  CVAR_REGISTER(&kCvarFixGait);
  CVAR_REGISTER(&kCvarFixLagcomp);
  CVAR_REGISTER(&kCvarFixDuck);
  CVAR_REGISTER(&kCvarFixBroadphase);
  CVAR_REGISTER(&kCvarFixAngles);
  CVAR_REGISTER(&kCvarFixStudioCache);
  CVAR_REGISTER(&kCvarDebug);
  CVAR_REGISTER(&kCvarLogLevel);

  enabled = CVAR_GET_POINTER(kCvarEnabled.name);
  fix_gait = CVAR_GET_POINTER(kCvarFixGait.name);
  fix_lagcomp = CVAR_GET_POINTER(kCvarFixLagcomp.name);
  fix_duck = CVAR_GET_POINTER(kCvarFixDuck.name);
  fix_broadphase = CVAR_GET_POINTER(kCvarFixBroadphase.name);
  fix_angles = CVAR_GET_POINTER(kCvarFixAngles.name);
  fix_studio_cache = CVAR_GET_POINTER(kCvarFixStudioCache.name);
  debug = CVAR_GET_POINTER(kCvarDebug.name);
  log_level = CVAR_GET_POINTER(kCvarLogLevel.name);

  const char* game_dir = GET_GAME_INFO(PLID, GINFO_GAMEDIR);
  const char* plugin_path = GET_PLUGIN_PATH(PLID);
  if (game_dir && plugin_path) {
    std::string norm_game(game_dir);
    std::string norm_plugin(plugin_path);
    NormalizeSlashes(norm_game);
    NormalizeSlashes(norm_plugin);
    while (!norm_game.empty() && norm_game.back() == '/') {
      norm_game.pop_back();
    }
    if (StartsWithPath(norm_plugin, norm_game)) {
      std::string rel = norm_plugin.substr(norm_game.size() + 1);
      const size_t slash = rel.rfind('/');
      if (slash != std::string::npos) {
        rel.resize(slash + 1);
      } else {
        rel.clear();
      }
      exec_cfg_cmd = "exec \"" + rel + "hbf.cfg\"\n";
    }
  }
}

void Config::ExecConfigFile() const {
  if (exec_cfg_cmd.empty()) {
    return;
  }
  g_engfuncs.pfnServerCommand(exec_cfg_cmd.c_str());
  g_engfuncs.pfnServerExecute();
}

}  // namespace hbf::core
