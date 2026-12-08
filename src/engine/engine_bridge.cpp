#include "engine/engine_bridge.h"

#include <chrono>
#include <cstddef>

#include "core/logger.h"
#include "memory/module.h"
#include "memory/pattern.h"

namespace hbf::engine {

bool EngineBridge::Init() {
  if (TryInitRehlds()) {
    HBF_LOG_DEBUG("Attached to ReHLDS API v{}.{}", rehlds_api_->GetMajorVersion(),
                  rehlds_api_->GetMinorVersion());
    return true;
  }

  if (TryInitVanillaHlds()) {
    HBF_LOG_DEBUG("Attached to vanilla HLDS via pattern scan");
    return true;
  }

  HBF_LOG_ERROR("Failed to locate ReHLDS API or vanilla HLDS symbols");
  return false;
}

bool EngineBridge::TryInitRehlds() {
#if defined(_WIN32)
  constexpr const char* kCandidates[] = {"swds.dll", "hw.dll", "sw.dll"};
#else
  constexpr const char* kCandidates[] = {"engine_i486.so", "hw.so"};
#endif

  std::optional<memory::Module> engine_module;
  for (const char* name : kCandidates) {
    engine_module = memory::Module::Find(name);
    if (engine_module) {
      break;
    }
  }
  if (!engine_module) {
    return false;
  }

  auto factory =
      reinterpret_cast<CreateInterfaceFn>(engine_module->FindExport(CREATEINTERFACE_PROCNAME));
  if (!factory) {
    return false;
  }

  int ret_code = 0;
  auto* api = reinterpret_cast<IRehldsApi*>(factory(VREHLDS_HLDS_API_VERSION, &ret_code));
  if (!api) {
    return false;
  }

  if (api->GetMajorVersion() != REHLDS_API_VERSION_MAJOR ||
      api->GetMinorVersion() < REHLDS_API_VERSION_MINOR) {
    HBF_LOG_WARN("Incompatible ReHLDS API version {}.{} (expected {}.x >= {})",
                 api->GetMajorVersion(), api->GetMinorVersion(), REHLDS_API_VERSION_MAJOR,
                 REHLDS_API_VERSION_MINOR);
    return false;
  }

  auto* svs = api->GetServerStatic();
  const auto* funcs = api->GetFuncs();
  if (!svs || !funcs) {
    return false;
  }

  rehlds_api_ = api;
  rehlds_hookchains_ = api->GetHookchains();
  rehlds_svs_ = svs;
  rehlds_funcs_ = funcs;
  return true;
}

bool EngineBridge::TryInitVanillaHlds() {
#if defined(_WIN32)
  constexpr const char* kCandidates[] = {"swds.dll", "hw.dll", "sw.dll"};
#else
  constexpr const char* kCandidates[] = {"engine_i486.so", "hw.so"};
#endif

  std::optional<memory::Module> mod;
  for (const char* name : kCandidates) {
    mod = memory::Module::Find(name);
    if (mod) {
      break;
    }
  }
  if (!mod) {
    return false;
  }

#if defined(_WIN32)
  const auto text = mod->FindSection(".text").value_or(mod->FullRegion());
  const uint8_t* svs_ref = memory::FindPattern(
      text, "A1 *? ? ? ? 83 C4 ? 85 C0 74 ? 68 ? ? ? ? E8 ? ? ? ? 83 C4 ? C3 8B 0D ? ? ? ?");
  const uint8_t* sv_ref =
      memory::FindPattern(text, "A1 *? ? ? ? 85 C0 74 ? DD ? ? ? ? ? A1 ? ? ? ?");
  const uint8_t* rt_ref = memory::FindPattern(text, "DD ? *? ? ? ? 8B 45 08 D9 ?");

  if (!svs_ref || !sv_ref) {
    return false;
  }

  hlds_svs_ = memory::ReadImm32Ptr<server_static_t*>(svs_ref);
  hlds_sv_ = memory::ReadImm32Ptr<server_t*>(sv_ref);
  if (rt_ref) {
    hlds_realtime_ = memory::ReadImm32Ptr<double*>(rt_ref);
  }
#else
  hlds_svs_ = reinterpret_cast<server_static_t*>(mod->FindExport("svs"));
  hlds_sv_ = reinterpret_cast<server_t*>(mod->FindExport("sv"));
  hlds_realtime_ = reinterpret_cast<double*>(mod->FindExport("realtime"));

  if (!hlds_svs_ || !hlds_sv_) {
    const auto text = mod->FindSection(".text").value_or(mod->FullRegion());
    static_assert(offsetof(server_static_t, dll_initialized) == 0,
                  "server_static_t::dll_initialized must be at offset 0");
    // Host_InitializeGameDLL: NET_Config(svs.maxclients > 1); if (svs.dll_initialized) ...
    const uint8_t* svs_ref =
        memory::FindPattern(text, "83 3D ? ? ? ? ? 0F 9F C0 89 04 24 E8 ? ? ? ? A1 *? ? ? ?");
    const uint8_t* sv_ref = memory::FindPattern(text, "A1 *? ? ? ? 85 C0 75 ? 83 C4 ? 5B 5E");
    if (!hlds_svs_ && svs_ref) {
      hlds_svs_ = memory::ReadImm32Ptr<server_static_t*>(svs_ref);
    }
    if (!hlds_sv_ && sv_ref) {
      hlds_sv_ = memory::ReadImm32Ptr<server_t*>(sv_ref);
    }
  }
#endif
  return hlds_svs_ != nullptr && hlds_sv_ != nullptr;
}

int EngineBridge::GetMaxClients() const {
  if (rehlds_svs_) {
    return rehlds_svs_->GetMaxClients();
  }
  return hlds_svs_ ? hlds_svs_->maxclients : 0;
}

client_t* EngineBridge::GetClient(int index) const {
  if (index < 0 || index >= GetMaxClients()) {
    return nullptr;
  }
  if (rehlds_svs_) {
    return rehlds_svs_->GetClient_t(index);
  }
  return (hlds_svs_ && hlds_svs_->clients) ? &hlds_svs_->clients[index] : nullptr;
}

model_t* EngineBridge::GetModel(int model_index) const {
  if (model_index <= 0 || model_index >= MAX_MODELS) {
    return nullptr;
  }
  if (rehlds_api_) {
    return rehlds_api_->GetServerData()->GetModel(model_index);
  }
  return hlds_sv_ ? hlds_sv_->models[model_index] : nullptr;
}

double EngineBridge::GetRealTime() const {
  if (rehlds_funcs_) {
    return rehlds_funcs_->GetRealTime();
  }
  if (hlds_realtime_) {
    return *hlds_realtime_;
  }
  // Avoid 32-bit float pfnTime() precision loss (~7.8ms ULP after 24h uptime).
  static const auto kEpoch = std::chrono::steady_clock::now();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - kEpoch).count();
}

double EngineBridge::GetServerTime() const {
  if (rehlds_api_) {
    if (IRehldsServerData* sv = rehlds_api_->GetServerData()) {
      return sv->GetTime();
    }
  }
  if (hlds_sv_) {
    return hlds_sv_->time;
  }
  return gpGlobals ? static_cast<double>(gpGlobals->time) : 0.0;
}

}  // namespace hbf::engine
