#include "memory/inline_hook.h"

#include <gtest/gtest.h>

namespace hbf::memory {
namespace {

InlineHook g_test_hook;
int g_detour_calls = 0;

#if defined(_MSC_VER)
__declspec(noinline)
#elif defined(__GNUC__) && !defined(__clang__)
__attribute__((noinline, noipa))
#else
__attribute__((noinline))
#endif
int TargetAddFunction(int a, int b) {
  volatile int x = a;
  volatile int y = b;
  return x + y;
}

int DetourAddFunction(int a, int b) {
  ++g_detour_calls;
  using Fn = int (*)(int, int);
  auto orig = g_test_hook.Original<Fn>();
  return orig(a, b) + 100;
}

TEST(InlineHookTest, InstallsCallsTrampolineAndRestoresCleanly) {
  using Fn = int (*)(int, int);
  Fn volatile target_fn = &TargetAddFunction;

  g_detour_calls = 0;
  ASSERT_EQ(target_fn(3, 4), 7);

  ASSERT_TRUE(g_test_hook.Install(reinterpret_cast<void*>(&TargetAddFunction),
                                  reinterpret_cast<void*>(&DetourAddFunction)));
  EXPECT_TRUE(g_test_hook.IsInstalled());

  EXPECT_EQ(target_fn(3, 4), 107);
  EXPECT_EQ(g_detour_calls, 1);

  g_test_hook.Remove();
  EXPECT_FALSE(g_test_hook.IsInstalled());
  EXPECT_EQ(target_fn(3, 4), 7);
}

}  // namespace
}  // namespace hbf::memory
