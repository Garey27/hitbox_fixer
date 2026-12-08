#ifndef HBF_DEBUG_VIS_STREAM_H_
#define HBF_DEBUG_VIS_STREAM_H_

#include <array>
#include <cstdint>

#include "core/sdk.h"
#include "debug/vis_shm.h"
#include "engine/engine_bridge.h"
#include "engine/gamedll_bridge.h"
#include "lagcomp/compensator.h"

namespace hbf::debug {

class VisStreamer {
 public:
  VisStreamer() = default;
  ~VisStreamer();

  VisStreamer(const VisStreamer&) = delete;
  VisStreamer& operator=(const VisStreamer&) = delete;

  void OnRegisterUserMsg();
  void ResetAll();
  void ResetPlayer(int player_index);

  bool ShouldQueryClient(int host_index, double now) const;
  void MarkClientQueried(int host_index, double now);
  void OnDebugVisValue(const edict_t* client_edict, const char* value);

  void StreamForHost(const engine::EngineBridge& engine, const engine::GameDllBridge& gamedll,
                     const lagcomp::LagCompensator& compensator, edict_t* host_edict);

  bool IsSubscribed(int player_index) const;

 private:
  struct ClientVisState {
    bool subscribed = false;
    bool queried = false;
    double last_query_time = 0.0;
    double last_send_time = 0.0;
    int round_robin_cursor = 0;
  };

  bool EnsureSharedMemory();
  void CloseSharedMemory();

  std::array<ClientVisState, lagcomp::kMaxPlayers> clients_{};
  int user_msg_id_ = 0;
#if defined(_WIN32)
  void* shm_handle_ = nullptr;
#endif
  VisShmBuffer* shm_view_ = nullptr;
  uint32_t shm_frame_counter_ = 0;
};

}  // namespace hbf::debug

#endif  // HBF_DEBUG_VIS_STREAM_H_
