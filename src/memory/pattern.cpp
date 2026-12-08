#include "memory/pattern.h"

#include <cctype>
#include <cstring>

namespace hbf::memory {

namespace {

int HexValue(char c) {
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return 10 + (c - 'a');
  }
  if (c >= 'A' && c <= 'F') {
    return 10 + (c - 'A');
  }
  return -1;
}

}  // namespace

std::optional<CompiledPattern> ParsePattern(std::string_view ida_pattern) {
  CompiledPattern result;
  size_t i = 0;
  const size_t n = ida_pattern.size();

  while (i < n) {
    while (i < n && std::isspace(static_cast<unsigned char>(ida_pattern[i]))) {
      ++i;
    }
    if (i >= n) {
      break;
    }

    if (ida_pattern[i] == '*') {
      result.capture_offset = result.bytes.size();
      ++i;
      continue;
    }

    if (ida_pattern[i] == '?') {
      result.bytes.push_back(0x00);
      result.mask.push_back(0x00);
      ++i;
      if (i < n && ida_pattern[i] == '?') {
        ++i;
      }
      continue;
    }

    if (i + 1 >= n) {
      return std::nullopt;
    }

    const int hi = HexValue(ida_pattern[i]);
    const int lo = HexValue(ida_pattern[i + 1]);
    if (hi < 0 || lo < 0) {
      return std::nullopt;
    }

    result.bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    result.mask.push_back(0xFF);
    i += 2;
  }

  if (!result.IsValid()) {
    return std::nullopt;
  }
  return result;
}

const uint8_t* FindPattern(const uint8_t* data, size_t size, const CompiledPattern& pattern) {
  if (!data || !pattern.IsValid() || size < pattern.bytes.size()) {
    return nullptr;
  }

  const size_t pat_len = pattern.bytes.size();
  const size_t scan_end = size - pat_len;
  const uint8_t* pat_bytes = pattern.bytes.data();
  const uint8_t* pat_mask = pattern.mask.data();

  // Anchor on the first non-wildcard byte for fast memchr-assisted scanning.
  size_t anchor = 0;
  while (anchor < pat_len && pat_mask[anchor] == 0x00) {
    ++anchor;
  }

  if (anchor == pat_len) {
    return data + pattern.capture_offset.value_or(0);
  }

  const uint8_t anchor_byte = pat_bytes[anchor];
  size_t pos = 0;
  while (pos <= scan_end) {
    const void* found = std::memchr(data + pos + anchor, anchor_byte, (scan_end - pos) + 1);
    if (!found) {
      return nullptr;
    }

    const size_t candidate = static_cast<const uint8_t*>(found) - data - anchor;
    bool matched = true;
    for (size_t j = 0; j < pat_len; ++j) {
      if ((data[candidate + j] & pat_mask[j]) != pat_bytes[j]) {
        matched = false;
        break;
      }
    }

    if (matched) {
      return data + candidate + pattern.capture_offset.value_or(0);
    }
    pos = candidate + 1;
  }

  return nullptr;
}

const uint8_t* FindPattern(const uint8_t* data, size_t size, std::string_view ida_pattern) {
  const auto compiled = ParsePattern(ida_pattern);
  if (!compiled) {
    return nullptr;
  }
  return FindPattern(data, size, *compiled);
}

const uint8_t* FindPattern(const MemoryRegion& region, std::string_view ida_pattern) {
  if (!region.IsValid()) {
    return nullptr;
  }
  return FindPattern(region.base, region.size, ida_pattern);
}

uintptr_t ResolveRel32(const uint8_t* instruction_addr, size_t disp_offset) {
  int32_t rel = 0;
  std::memcpy(&rel, instruction_addr + disp_offset, sizeof(rel));
  const uintptr_t next_ip =
      reinterpret_cast<uintptr_t>(instruction_addr) + disp_offset + sizeof(int32_t);
  return static_cast<uintptr_t>(static_cast<intptr_t>(next_ip) + rel);
}

}  // namespace hbf::memory
