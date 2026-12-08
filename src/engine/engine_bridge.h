#ifndef HBF_ENGINE_ENGINE_BRIDGE_H_
#define HBF_ENGINE_ENGINE_BRIDGE_H_

#include <cstddef>
#include <cstdint>

#include "core/sdk.h"

namespace hbf::engine {

class EngineBridge {
 public:
  bool Init();

  bool IsRehlds() const { return rehlds_api_ != nullptr; }
  IRehldsHookchains* RehldsHookchains() const { return rehlds_hookchains_; }

  int GetMaxClients() const;
  client_t* GetClient(int index) const;
  model_t* GetModel(int model_index) const;
  double GetRealTime() const;
  double GetServerTime() const;

 private:
  bool TryInitRehlds();
  bool TryInitVanillaHlds();

  IRehldsApi* rehlds_api_ = nullptr;
  IRehldsHookchains* rehlds_hookchains_ = nullptr;
  IRehldsServerStatic* rehlds_svs_ = nullptr;
  const RehldsFuncs_t* rehlds_funcs_ = nullptr;

  server_static_t* hlds_svs_ = nullptr;
  server_t* hlds_sv_ = nullptr;
  double* hlds_realtime_ = nullptr;
};

}  // namespace hbf::engine

#endif  // HBF_ENGINE_ENGINE_BRIDGE_H_
