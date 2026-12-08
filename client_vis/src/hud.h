#ifndef HBF_CLIENT_VIS_HUD_H_
#define HBF_CLIENT_VIS_HUD_H_

#include <array>

#include "client_sdk.h"
#include "state.h"

namespace hbf::vis {

class VisHud {
 public:
  static void Draw(const cl_enginefunc_t& engine,
                   const std::array<PlayerVisData, kMaxVisPlayers>& players,
                   int active_target_index, const VisCvars& cvars, uint32_t packets_received,
                   bool shm_active);
};

}  // namespace hbf::vis

#endif  // HBF_CLIENT_VIS_HUD_H_
