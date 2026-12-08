#ifndef HBF_MEMORY_MODULE_H_
#define HBF_MEMORY_MODULE_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace hbf::memory {

struct MemoryRegion {
  const uint8_t* base = nullptr;
  size_t size = 0;
  std::string name;

  bool IsValid() const { return base != nullptr && size > 0; }
};

class Module {
 public:
  Module() = default;

  static std::optional<Module> Find(std::string_view module_name);
  static std::optional<Module> FromAddress(const void* address);

  bool IsValid() const { return base_ != nullptr && size_ > 0; }
  uintptr_t base_address() const { return reinterpret_cast<uintptr_t>(base_); }
  const uint8_t* base() const { return base_; }
  size_t size() const { return size_; }
  const std::string& name() const { return name_; }

  std::optional<MemoryRegion> FindSection(std::string_view section_name) const;
  MemoryRegion FullRegion() const { return {base_, size_, name_}; }

  void* FindExport(const char* symbol_name) const;

 private:
  const uint8_t* base_ = nullptr;
  size_t size_ = 0;
#if defined(_WIN32)
  void* native_handle_ = nullptr;
#else
  uintptr_t load_bias_ = 0;
#endif
  std::string name_;
  std::string full_path_;
  std::vector<MemoryRegion> sections_;
};

}  // namespace hbf::memory

#endif  // HBF_MEMORY_MODULE_H_
