#ifndef HBF_CLIENT_VIS_HOOKS_H_
#define HBF_CLIENT_VIS_HOOKS_H_

#include <array>
#include <cstdint>

#include "client_sdk.h"
#include "debug/vis_shm.h"
#include "renderer.h"
#include "state.h"

namespace hbf::vis {

class ClientVisualizer {
 public:
  static ClientVisualizer& Instance();

  bool Init();
  void Shutdown();

 private:
  ClientVisualizer() = default;

  bool ResolveHwSymbols();
  bool ResolveClientSymbols();
  bool InstallHooks();
  void RegisterCvars();

  static int HbfVisUserMsgHook(const char* name, int size, void* buf);
  static int HudRedrawHook(float time, int intermission);
  static void __fastcall StudioRenderFinalHook(StudioModelRenderer* self, void* edx);

  void HandleVisPacket(const uint8_t* data, size_t size);
  void HandleStudioRenderFinal(StudioModelRenderer* renderer);
  bool TryOpenSharedMemory(double now);
  void CloseSharedMemory();
  void PollSharedMemory(double now);

  bool initialized_ = false;

  cl_enginefunc_t* engine_ptr_ = nullptr;
  cl_enginefunc_t orig_engine_{};

  cldll_func_t* client_dll_ptr_ = nullptr;
  cldll_func_t orig_client_dll_{};

  engine_studio_api_t* studio_api_ = nullptr;
  StudioModelRenderer* studio_renderer_ = nullptr;

  void** render_final_slot_ = nullptr;
  void* orig_render_final_ = nullptr;

  VisCvars cvars_{};
  HitboxRenderer renderer_;
  std::array<PlayerVisData, kMaxVisPlayers> players_{};
  int active_target_index_ = -1;
  float best_target_screen_dist_sq_ = 1e9f;
  uint32_t packets_received_ = 0;

  void* shm_handle_ = nullptr;
  const debug::VisShmBuffer* shm_view_ = nullptr;
  double last_shm_open_attempt_ = 0.0;
  double last_shm_update_time_ = 0.0;
  uint32_t last_shm_frame_counter_ = 0;
  bool shm_active_ = false;
};

}  // namespace hbf::vis

#endif  // HBF_CLIENT_VIS_HOOKS_H_
