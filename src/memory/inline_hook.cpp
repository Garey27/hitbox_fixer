#include "memory/inline_hook.h"

#include <Zydis/Zydis.h>

#include <cstring>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace hbf::memory {

namespace {

constexpr size_t kJmpRel32Size = 5;
constexpr uint8_t kJmpRel32Opcode = 0xE9;
constexpr uint8_t kNopOpcode = 0x90;

void* AllocExecutable(size_t size) {
#if defined(_WIN32)
  return VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
#else
  void* ptr =
      mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  return (ptr == MAP_FAILED) ? nullptr : ptr;
#endif
}

void FreeExecutable(void* ptr, size_t size) {
  if (!ptr) {
    return;
  }
#if defined(_WIN32)
  (void)size;
  VirtualFree(ptr, 0, MEM_RELEASE);
#else
  munmap(ptr, size);
#endif
}

bool WriteProtectedMemory(void* dst, const void* src, size_t size) {
#if defined(_WIN32)
  DWORD old_protect = 0;
  if (!VirtualProtect(dst, size, PAGE_EXECUTE_READWRITE, &old_protect)) {
    return false;
  }
  std::memcpy(dst, src, size);
  DWORD dummy = 0;
  VirtualProtect(dst, size, old_protect, &dummy);
  FlushInstructionCache(GetCurrentProcess(), dst, size);
  return true;
#else
  const long page_size = sysconf(_SC_PAGESIZE);
  if (page_size <= 0) {
    return false;
  }
  const uintptr_t start =
      reinterpret_cast<uintptr_t>(dst) & ~(static_cast<uintptr_t>(page_size) - 1);
  const uintptr_t end = (reinterpret_cast<uintptr_t>(dst) + size + page_size - 1) &
                        ~(static_cast<uintptr_t>(page_size) - 1);
  if (mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_WRITE | PROT_EXEC) !=
      0) {
    return false;
  }
  std::memcpy(dst, src, size);
  mprotect(reinterpret_cast<void*>(start), end - start, PROT_READ | PROT_EXEC);
  __builtin___clear_cache(static_cast<char*>(dst), static_cast<char*>(dst) + size);
  return true;
#endif
}

// Detects Linux x86 PIC thunk: `mov reg32, [esp]; ret` (8B <modrm> 24 C3).
// Returns the 3-bit register index (0=EAX..7=EDI), or -1 if not a get_pc_thunk.
int DetectX86GetPcThunkReg(uintptr_t target_addr) {
  const auto* code = reinterpret_cast<const uint8_t*>(target_addr);
  if (code[0] == 0x8B && code[2] == 0x24 && code[3] == 0xC3 && (code[1] & 0xC7) == 0x04) {
    return (code[1] >> 3) & 0x07;
  }
  return -1;
}

void WriteRel32Jump(uint8_t* from, uintptr_t to) {
  from[0] = kJmpRel32Opcode;
  const int32_t rel =
      static_cast<int32_t>(to - (reinterpret_cast<uintptr_t>(from) + kJmpRel32Size));
  std::memcpy(from + 1, &rel, sizeof(rel));
}

}  // namespace

InlineHook::~InlineHook() {
  Remove();
}

InlineHook::InlineHook(InlineHook&& other) noexcept
    : target_(std::exchange(other.target_, nullptr)),
      detour_(std::exchange(other.detour_, nullptr)),
      trampoline_(std::exchange(other.trampoline_, nullptr)),
      trampoline_alloc_size_(std::exchange(other.trampoline_alloc_size_, 0)),
      original_bytes_(std::move(other.original_bytes_)),
      installed_(std::exchange(other.installed_, false)) {}

InlineHook& InlineHook::operator=(InlineHook&& other) noexcept {
  if (this != &other) {
    Remove();
    target_ = std::exchange(other.target_, nullptr);
    detour_ = std::exchange(other.detour_, nullptr);
    trampoline_ = std::exchange(other.trampoline_, nullptr);
    trampoline_alloc_size_ = std::exchange(other.trampoline_alloc_size_, 0);
    original_bytes_ = std::move(other.original_bytes_);
    installed_ = std::exchange(other.installed_, false);
  }
  return *this;
}

bool InlineHook::Install(void* target, void* detour) {
  if (installed_ || !target || !detour) {
    return false;
  }

  ZydisDecoder decoder;
  if (!ZYAN_SUCCESS(
          ZydisDecoderInit(&decoder, ZYDIS_MACHINE_MODE_LONG_COMPAT_32, ZYDIS_STACK_WIDTH_32))) {
    return false;
  }

  const auto* src = static_cast<const uint8_t*>(target);
  size_t stolen_len = 0;

  struct DecodedInsn {
    ZydisDecodedInstruction insn;
    ZydisDecodedOperand operands[ZYDIS_MAX_OPERAND_COUNT];
    size_t src_offset;
  };
  std::vector<DecodedInsn> insns;

  while (stolen_len < kJmpRel32Size) {
    DecodedInsn item{};
    item.src_offset = stolen_len;
    if (!ZYAN_SUCCESS(
            ZydisDecoderDecodeFull(&decoder, src + stolen_len, 32, &item.insn, item.operands))) {
      return false;
    }
    if (item.insn.length == 0) {
      return false;
    }
    stolen_len += item.insn.length;
    insns.push_back(item);
  }

  // Allocate trampoline with room for expanded short branches + trailing jmp.
  const size_t alloc_size = 64 + stolen_len * 2;
  auto* tramp = static_cast<uint8_t*>(AllocExecutable(alloc_size));
  if (!tramp) {
    return false;
  }

  size_t tramp_pos = 0;
  for (const auto& item : insns) {
    const uint8_t* insn_src = src + item.src_offset;
    const uintptr_t insn_addr = reinterpret_cast<uintptr_t>(insn_src);
    const uintptr_t dst_addr = reinterpret_cast<uintptr_t>(tramp + tramp_pos);

    if (item.insn.meta.branch_type == ZYDIS_BRANCH_TYPE_NEAR && item.insn.raw.imm[0].is_relative &&
        item.insn.raw.imm[0].size == 32) {
      const uintptr_t branch_target =
          static_cast<uintptr_t>(insn_addr + item.insn.length + item.insn.raw.imm[0].value.s);
      const uintptr_t orig_next_ip = insn_addr + item.insn.length;

      // On Linux x86 PIC code, `call __x86.get_pc_thunk.<reg>` loads the return address into <reg>
      // so the caller can add the GOT offset. Calling it from the trampoline would return the
      // trampoline address and corrupt EBX/GOT; rewrite it to `mov <reg>, orig_next_ip`.
      const int pic_reg = (insn_src[0] == 0xE8) ? DetectX86GetPcThunkReg(branch_target) : -1;
      if (pic_reg >= 0) {
        tramp[tramp_pos] = static_cast<uint8_t>(0xB8 + pic_reg);
        const uint32_t imm = static_cast<uint32_t>(orig_next_ip);
        std::memcpy(tramp + tramp_pos + 1, &imm, sizeof(imm));
        tramp_pos += 5;
      } else {
        // Relocate rel32 CALL / JMP / Jcc.
        std::memcpy(tramp + tramp_pos, insn_src, item.insn.length);
        const int32_t new_rel = static_cast<int32_t>(branch_target - (dst_addr + item.insn.length));
        std::memcpy(tramp + tramp_pos + item.insn.raw.imm[0].offset, &new_rel, sizeof(new_rel));
        tramp_pos += item.insn.length;
      }
    } else if (item.insn.meta.branch_type == ZYDIS_BRANCH_TYPE_SHORT &&
               item.insn.raw.imm[0].is_relative && item.insn.raw.imm[0].size == 8) {
      const uintptr_t branch_target =
          static_cast<uintptr_t>(insn_addr + item.insn.length + item.insn.raw.imm[0].value.s);
      if (insn_src[0] == 0xEB) {
        // Short JMP -> near JMP rel32.
        WriteRel32Jump(tramp + tramp_pos, branch_target);
        tramp_pos += kJmpRel32Size;
      } else if (insn_src[0] >= 0x70 && insn_src[0] <= 0x7F) {
        // Short Jcc (70..7F) -> near Jcc (0F 80..8F rel32).
        tramp[tramp_pos] = 0x0F;
        tramp[tramp_pos + 1] = static_cast<uint8_t>(0x80 + (insn_src[0] - 0x70));
        const int32_t new_rel = static_cast<int32_t>(branch_target - (dst_addr + 6));
        std::memcpy(tramp + tramp_pos + 2, &new_rel, sizeof(new_rel));
        tramp_pos += 6;
      } else {
        // LOOP/JECXZ cannot be trivially widened.
        FreeExecutable(tramp, alloc_size);
        return false;
      }
    } else {
      std::memcpy(tramp + tramp_pos, insn_src, item.insn.length);
      tramp_pos += item.insn.length;
    }
  }

  // Jump back to the original function right after the stolen prologue.
  WriteRel32Jump(tramp + tramp_pos, reinterpret_cast<uintptr_t>(src) + stolen_len);

  original_bytes_.assign(src, src + stolen_len);

  std::vector<uint8_t> patch(stolen_len, kNopOpcode);
  patch[0] = kJmpRel32Opcode;
  const int32_t detour_rel = static_cast<int32_t>(
      reinterpret_cast<uintptr_t>(detour) - (reinterpret_cast<uintptr_t>(target) + kJmpRel32Size));
  std::memcpy(patch.data() + 1, &detour_rel, sizeof(detour_rel));

  if (!WriteProtectedMemory(target, patch.data(), patch.size())) {
    FreeExecutable(tramp, alloc_size);
    original_bytes_.clear();
    return false;
  }

  target_ = target;
  detour_ = detour;
  trampoline_ = tramp;
  trampoline_alloc_size_ = alloc_size;
  installed_ = true;
  return true;
}

void InlineHook::Remove() {
  if (!installed_) {
    return;
  }
  WriteProtectedMemory(target_, original_bytes_.data(), original_bytes_.size());
  FreeExecutable(trampoline_, trampoline_alloc_size_);
  target_ = nullptr;
  detour_ = nullptr;
  trampoline_ = nullptr;
  trampoline_alloc_size_ = 0;
  original_bytes_.clear();
  installed_ = false;
}

}  // namespace hbf::memory
