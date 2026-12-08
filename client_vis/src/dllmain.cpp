#include <atomic>
#include <cstdint>

#include "client_sdk.h"
#include "hooks.h"

namespace {

std::atomic<bool> g_init_started{false};
std::atomic<bool> g_stop_requested{false};
HANDLE g_init_thread = nullptr;

DWORD WINAPI InitThread(LPVOID /*param*/) {
  for (int attempt = 0; attempt < 600 && !g_stop_requested.load(std::memory_order_acquire);
       ++attempt) {
    if (hbf::vis::ClientVisualizer::Instance().Init()) {
      return 0;
    }
    Sleep(100);
  }
  return 0;
}

void StartInitThreadOnce() {
  bool expected = false;
  if (!g_init_started.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
    return;
  }
  g_stop_requested.store(false, std::memory_order_release);
  g_init_thread = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
}

void StopAndShutdown() {
  g_stop_requested.store(true, std::memory_order_release);
  if (g_init_thread) {
    WaitForSingleObject(g_init_thread, 1000);
    CloseHandle(g_init_thread);
    g_init_thread = nullptr;
  }
  hbf::vis::ClientVisualizer::Instance().Shutdown();
}

}  // namespace

extern "C" BOOL __stdcall RIB_Main(uintptr_t /*provider_handle*/, uint32_t up_down,
                                   uint32_t /*application_controlled*/, uint32_t /*reserved1*/,
                                   uint32_t /*reserved2*/) {
  if (up_down != 0) {
    StartInitThreadOnce();
  } else {
    StopAndShutdown();
  }
  return TRUE;
}

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(hinst);
    StartInitThreadOnce();
  } else if (reason == DLL_PROCESS_DETACH && reserved == nullptr) {
    StopAndShutdown();
  }
  return TRUE;
}
