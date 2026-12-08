#include "memory/pattern.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>

namespace hbf::memory {
namespace {

TEST(PatternTest, FindsExactAndWildcardMatchesWithCaptureOffset) {
  const std::array<uint8_t, 16> buf = {
      0x90, 0x55, 0x8B, 0xEC, 0xA1, 0x78, 0x56, 0x34,
      0x12, 0x85, 0xC0, 0x74, 0x05, 0xC3, 0x90, 0x90,
  };

  const uint8_t* hit = FindPattern(buf.data(), buf.size(), "55 8B EC A1 ? ? ? ? 85 C0");
  ASSERT_NE(hit, nullptr);
  EXPECT_EQ(hit, buf.data() + 1);

  const uint8_t* captured = FindPattern(buf.data(), buf.size(), "A1 *? ? ? ? 85 C0 74 ?");
  ASSERT_NE(captured, nullptr);
  EXPECT_EQ(captured, buf.data() + 5);
  EXPECT_EQ(ReadImm32Ptr<uintptr_t>(captured), 0x12345678u);
}

TEST(PatternTest, ReturnsNullOnMismatchOrInvalidSyntax) {
  const std::array<uint8_t, 8> buf = {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x10, 0x56, 0x57};
  EXPECT_EQ(FindPattern(buf.data(), buf.size(), "55 8B EC FF"), nullptr);
  EXPECT_FALSE(ParsePattern("55 8B G0").has_value());
  EXPECT_FALSE(ParsePattern("").has_value());
}

TEST(PatternTest, ResolvesRel32CallTarget) {
  // E8 10 00 00 00 -> next_ip + 0x10
  const std::array<uint8_t, 5> insn = {0xE8, 0x10, 0x00, 0x00, 0x00};
  const uintptr_t resolved = ResolveRel32(insn.data(), 1);
  EXPECT_EQ(resolved, reinterpret_cast<uintptr_t>(insn.data()) + 5 + 0x10);
}

}  // namespace
}  // namespace hbf::memory
