#ifndef HBF_MEMORY_INLINE_HOOK_H_
#define HBF_MEMORY_INLINE_HOOK_H_

#include <cstddef>
#include <cstdint>
#include <vector>

namespace hbf::memory {

class InlineHook {
 public:
  InlineHook() = default;
  ~InlineHook();

  InlineHook(const InlineHook&) = delete;
  InlineHook& operator=(const InlineHook&) = delete;
  InlineHook(InlineHook&& other) noexcept;
  InlineHook& operator=(InlineHook&& other) noexcept;

  bool Install(void* target, void* detour);
  void Remove();

  bool IsInstalled() const { return installed_; }
  void* target() const { return target_; }
  void* trampoline() const { return trampoline_; }

  template <typename Fn>
  Fn Original() const {
    return reinterpret_cast<Fn>(trampoline_);
  }

 private:
  void* target_ = nullptr;
  void* detour_ = nullptr;
  void* trampoline_ = nullptr;
  size_t trampoline_alloc_size_ = 0;
  std::vector<uint8_t> original_bytes_;
  bool installed_ = false;
};

}  // namespace hbf::memory

#endif  // HBF_MEMORY_INLINE_HOOK_H_
