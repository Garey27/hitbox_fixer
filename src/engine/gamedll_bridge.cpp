#include "engine/gamedll_bridge.h"

#include <cstring>

#include "core/logger.h"
#include "memory/module.h"
#include "memory/pattern.h"

namespace hbf::engine {

#if defined(_WIN32)
namespace {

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

}  // namespace
#endif

GameDllBridge* GameDllBridge::active_instance_ = nullptr;

bool GameDllBridge::DetectGameType() {
  char game_dir[512] = {};
  GET_GAME_DIR(game_dir);

  const char* mod_name = game_dir;
  for (const char* p = game_dir; *p != '\0'; ++p) {
    if (*p == '/' || *p == '\\') {
      mod_name = p + 1;
    }
  }

  if (std::strcmp(mod_name, "cstrike") == 0 || std::strcmp(mod_name, "cstrike_beta") == 0) {
    game_type_ = GameType::kCStrike;
  } else if (std::strcmp(mod_name, "czero") == 0) {
    game_type_ = GameType::kCZero;
  } else if (std::strcmp(mod_name, "ag") == 0 || std::strcmp(mod_name, "agmini") == 0 ||
             std::strcmp(mod_name, "ag2") == 0 || std::strcmp(mod_name, "agctf") == 0 ||
             std::strcmp(mod_name, "hl_ag") == 0) {
    game_type_ = GameType::kAdrenalineGamer;
  } else if (std::strcmp(mod_name, "valve") == 0 || std::strcmp(mod_name, "valve_hd") == 0) {
    game_type_ = GameType::kHalfLife;
  } else {
    HBF_LOG_INFO("Unknown mod '{}'; running in Half-Life 1 compatibility mode", mod_name);
    game_type_ = GameType::kHalfLife;
  }

  return true;
}

std::optional<memory::Module> GameDllBridge::FindGameModule() const {
  if (gpGamedllFuncs && gpGamedllFuncs->dllapi_table && gpGamedllFuncs->dllapi_table->pfnGameInit) {
    if (auto mod = memory::Module::FromAddress(
            reinterpret_cast<const void*>(gpGamedllFuncs->dllapi_table->pfnGameInit))) {
      return mod;
    }
  }

  if (gpMetaUtilFuncs && gpMetaUtilFuncs->pfnGetGameInfo) {
    const char* dll_path = GET_GAME_INFO(PLID, GINFO_DLL_FULLPATH);
    if (dll_path && dll_path[0] != '\0') {
      if (auto mod = memory::Module::Find(dll_path)) {
        return mod;
      }
      const char* base_name = dll_path;
      for (const char* p = dll_path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') {
          base_name = p + 1;
        }
      }
      if (base_name[0] != '\0') {
        if (auto mod = memory::Module::Find(base_name)) {
          return mod;
        }
      }
    }
  }

  if (IsHalfLifeFamily()) {
#if defined(_WIN32)
    constexpr const char* kCandidates[] = {"ag.dll", "hl.dll"};
#else
    constexpr const char* kCandidates[] = {"ag_i386.so", "ag.so", "hl.so", "hl_i386.so"};
#endif
    for (const char* name : kCandidates) {
      if (auto mod = memory::Module::Find(name)) {
        return mod;
      }
    }
  } else {
#if defined(_WIN32)
    constexpr const char* kCandidates[] = {"mp.dll"};
#else
    constexpr const char* kCandidates[] = {"cs.so", "cs_i386.so"};
#endif
    for (const char* name : kCandidates) {
      if (auto mod = memory::Module::Find(name)) {
        return mod;
      }
    }
  }

  return std::nullopt;
}

void GameDllBridge::TryInitReGameDll(const memory::Module& game_module) {
  auto factory =
      reinterpret_cast<CreateInterfaceFn>(game_module.FindExport(CREATEINTERFACE_PROCNAME));
  if (!factory) {
    return;
  }
  int ret_code = 0;
  auto* api = reinterpret_cast<IReGameApi*>(factory(VRE_GAMEDLL_API_VERSION, &ret_code));
  if (!api) {
    return;
  }
  if (api->GetMajorVersion() != REGAMEDLL_API_VERSION_MAJOR ||
      api->GetMinorVersion() < REGAMEDLL_API_VERSION_MINOR) {
    HBF_LOG_WARN("ReGameDLL API version {}.{} does not match expected {}.x", api->GetMajorVersion(),
                 api->GetMinorVersion(), REGAMEDLL_API_VERSION_MAJOR);
    return;
  }
  regame_api_ = api;
  HBF_LOG_DEBUG("Attached to ReGameDLL API v{}.{}", api->GetMajorVersion(),
                api->GetMinorVersion());
}

bool GameDllBridge::TryResolveEngineBlendingSymbols() {
#if defined(_WIN32)
  constexpr const char* kEngineMods[] = {"swds.dll", "hw.dll", "sw.dll"};
#else
  constexpr const char* kEngineMods[] = {"engine_i486.so", "hw.so"};
#endif

  std::optional<memory::Module> eng;
  for (const char* name : kEngineMods) {
    eng = memory::Module::Find(name);
    if (eng) {
      break;
    }
  }
  if (!eng) {
    return false;
  }

#if defined(_WIN32)
  const auto text = eng->FindSection(".text").value_or(eng->FullRegion());
  const auto rdata = eng->FindSection(".rdata").value_or(eng->FullRegion());
  constexpr char kSym[] = "Server_GetBlendingInterface";
  const uint8_t* str_addr = FindBytesInRegion(rdata, kSym, sizeof(kSym));
  if (!str_addr) {
    str_addr = FindBytesInRegion(eng->FullRegion(), kSym, sizeof(kSym));
  }
  if (!str_addr) {
    return false;
  }

  uint8_t push_str[5];
  push_str[0] = 0x68;
  const uint32_t str_va = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(str_addr));
  std::memcpy(push_str + 1, &str_va, sizeof(str_va));
  const uint8_t* ref = FindBytesInRegion(text, push_str, sizeof(push_str));
  if (!ref) {
    return false;
  }

  const size_t avail = static_cast<size_t>((text.base + text.size) - ref);
  const memory::MemoryRegion window{ref, std::min<size_t>(avail, 96), "blending_window"};
  const uint8_t* pushes =
      memory::FindPattern(window, "68 *? ? ? ? 68 ? ? ? ? 68 ? ? ? ? 68 ? ? ? ? 6A 01 FF D0");
  if (!pushes) {
    return false;
  }

  bone_transform_ = memory::ReadImm32Ptr<float (*)[128][3][4]>(pushes);
  rotation_matrix_ = memory::ReadImm32Ptr<float (*)[3][4]>(pushes + 5);
  engine_studio_api_ptr_ = memory::ReadImm32Ptr<server_studio_api_t*>(pushes + 10);
  pp_interface_ = memory::ReadImm32Ptr<sv_blending_interface_t**>(pushes + 15);
#else
  bone_transform_ = reinterpret_cast<float (*)[128][3][4]>(eng->FindExport("bonetransform"));
  rotation_matrix_ = reinterpret_cast<float (*)[3][4]>(eng->FindExport("rotationmatrix"));
  void* studio_sym = eng->FindExport("server_studio_api");
  if (!studio_sym) {
    studio_sym = eng->FindExport("sv_studioapi");
  }
  engine_studio_api_ptr_ = reinterpret_cast<server_studio_api_t*>(studio_sym);
  void* blend_sym = eng->FindExport("g_pSvBlendingAPI");
  if (!blend_sym) {
    blend_sym = eng->FindExport("pBlendingAPI");
  }
  pp_interface_ = reinterpret_cast<sv_blending_interface_t**>(blend_sym);
#endif

  if (!bone_transform_ || !rotation_matrix_ || !engine_studio_api_ptr_ || !pp_interface_) {
    return false;
  }

  using_engine_blending_ = true;
  HBF_LOG_DEBUG("Resolved engine blending globals in '{}'", eng->name());
  EnsureBlendingHooked();
  return true;
}

void GameDllBridge::EnsureBlendingHooked() {
  if (!using_engine_blending_ || !pp_interface_ || !engine_studio_api_ptr_ || !*pp_interface_) {
    return;
  }
  if (*pp_interface_ == &custom_blending_interface_) {
    return;
  }

  orig_interface_ptr_ = *pp_interface_;
  orig_blending_interface_ = **pp_interface_;
  custom_blending_interface_ = orig_blending_interface_;
  if (custom_setup_bones_) {
    custom_blending_interface_.SV_StudioSetupBones =
        reinterpret_cast<decltype(custom_blending_interface_.SV_StudioSetupBones)>(
            custom_setup_bones_);
    *pp_interface_ = &custom_blending_interface_;
  }

  studio_api_.Mem_Calloc = engine_studio_api_ptr_->Mem_Calloc;
  studio_api_.Cache_Check = engine_studio_api_ptr_->Cache_Check;
  studio_api_.LoadCacheFile = engine_studio_api_ptr_->LoadCacheFile;
  studio_api_.Mod_Extradata = engine_studio_api_ptr_->Mod_Extradata;
  blending_installed_ = true;

  HBF_LOG_DEBUG("Installed custom engine SV_StudioSetupBones blending interface");
}

bool GameDllBridge::Init(StudioSetupBonesFn custom_setup_bones) {
  custom_setup_bones_ = custom_setup_bones;

  if (!DetectGameType()) {
    return false;
  }

  auto mod = FindGameModule();
  if (!mod) {
    HBF_LOG_ERROR("Could not locate loaded game DLL module");
    return false;
  }

  TryInitReGameDll(*mod);

  void* sym = mod->FindExport("Server_GetBlendingInterface");
  if (!sym) {
    if (TryResolveEngineBlendingSymbols()) {
      return true;
    }
    HBF_LOG_ERROR("Export Server_GetBlendingInterface not found in '{}' and engine scan failed",
                  mod->name());
    return false;
  }

  active_instance_ = this;
  if (!blending_iface_hook_.Install(sym,
                                    reinterpret_cast<void*>(&HookedServerGetBlendingInterface))) {
    active_instance_ = nullptr;
    HBF_LOG_ERROR("Failed to install hook on Server_GetBlendingInterface");
    return false;
  }

  HBF_LOG_DEBUG("Hooked Server_GetBlendingInterface in '{}'", mod->name());
  return true;
}

void GameDllBridge::Shutdown() {
  if (blending_installed_ && pp_interface_ && orig_interface_ptr_) {
    *pp_interface_ = orig_interface_ptr_;
  }
  blending_iface_hook_.Remove();
  blending_installed_ = false;
  pp_interface_ = nullptr;
  orig_interface_ptr_ = nullptr;
  active_instance_ = nullptr;
}

int GameDllBridge::HookedServerGetBlendingInterface(int version,
                                                    sv_blending_interface_t** ppinterface,
                                                    engine_studio_api_t* pstudio,
                                                    float* rotationmatrix, float* bonetransform) {
  auto* self = active_instance_;
  if (!self) {
    return 0;
  }

  using OrigFn = int (*)(int, sv_blending_interface_t**, engine_studio_api_t*, float*, float*);
  auto orig = self->blending_iface_hook_.Original<OrigFn>();
  const int result = orig ? orig(version, ppinterface, pstudio, rotationmatrix, bonetransform) : 0;

  if (version != SV_BLENDING_INTERFACE_VERSION || !ppinterface || !*ppinterface || !pstudio) {
    return result;
  }

  self->pp_interface_ = ppinterface;
  if (*ppinterface != &self->custom_blending_interface_) {
    self->orig_interface_ptr_ = *ppinterface;
    self->orig_blending_interface_ = **ppinterface;
  }

  self->custom_blending_interface_ = self->orig_blending_interface_;
  if (self->custom_setup_bones_) {
    self->custom_blending_interface_.SV_StudioSetupBones =
        reinterpret_cast<decltype(self->custom_blending_interface_.SV_StudioSetupBones)>(
            self->custom_setup_bones_);
    *ppinterface = &self->custom_blending_interface_;
  }

  auto* sv_studio = reinterpret_cast<server_studio_api_t*>(pstudio);
  self->studio_api_.Mem_Calloc = sv_studio->Mem_Calloc;
  self->studio_api_.Cache_Check = sv_studio->Cache_Check;
  self->studio_api_.LoadCacheFile = sv_studio->LoadCacheFile;
  self->studio_api_.Mod_Extradata = sv_studio->Mod_Extradata;

  self->rotation_matrix_ = reinterpret_cast<float (*)[3][4]>(rotationmatrix);
  self->bone_transform_ = reinterpret_cast<float (*)[128][3][4]>(bonetransform);
  self->blending_installed_ = true;

  HBF_LOG_DEBUG("Installed custom SV_StudioSetupBones blending interface");
  return 1;
}

}  // namespace hbf::engine
