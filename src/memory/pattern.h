#ifndef HBF_MEMORY_PATTERN_H_
#define HBF_MEMORY_PATTERN_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "memory/module.h"

namespace hbf::memory {

struct CompiledPattern {
  std::vector<uint8_t> bytes;
  std::vector<uint8_t> mask;             // 0xFF = exact match, 0x00 = wildcard
  std::optional<size_t> capture_offset;  // Set when '*' precedes a token

  bool IsValid() const { return !bytes.empty() && bytes.size() == mask.size(); }
};

// Parses an IDA-style signature such as "55 8B EC ? ? 83 EC *" or "A1 *? ? ? ? 85 C0".
// A '*' marker before a byte/wildcard records capture_offset at that byte index.
std::optional<CompiledPattern> ParsePattern(std::string_view ida_pattern);

// Scans a raw memory buffer and returns a pointer to the first match (or captured offset).
const uint8_t* FindPattern(const uint8_t* data, size_t size, const CompiledPattern& pattern);
const uint8_t* FindPattern(const uint8_t* data, size_t size, std::string_view ida_pattern);
const uint8_t* FindPattern(const MemoryRegion& region, std::string_view ida_pattern);

// Resolves a 32-bit relative call/jmp (E8 / E9 / 0F 8x) at `instruction_addr`.
// `disp_offset` is the byte offset to the rel32 displacement (1 for E8/E9, 2 for 0F 8x).
uintptr_t ResolveRel32(const uint8_t* instruction_addr, size_t disp_offset = 1);

// Reads an absolute 32-bit pointer embedded at `addr` (e.g. `A1 <imm32>`).
template <typename T>
T ReadImm32Ptr(const uint8_t* addr) {
  uint32_t value = 0;
  for (size_t i = 0; i < sizeof(uint32_t); ++i) {
    value |= static_cast<uint32_t>(addr[i]) << (i * 8);
  }
  return reinterpret_cast<T>(static_cast<uintptr_t>(value));
}

}  // namespace hbf::memory

#endif  // HBF_MEMORY_PATTERN_H_
