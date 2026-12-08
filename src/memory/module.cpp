#include "memory/module.h"

#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#include <elf.h>
#include <link.h>

#include <fstream>
#endif

namespace hbf::memory {

#if defined(_WIN32)

std::optional<Module> Module::Find(std::string_view module_name) {
  std::string name_str(module_name);
  HMODULE handle = GetModuleHandleA(name_str.c_str());
  if (!handle) {
    return std::nullopt;
  }
  return FromAddress(reinterpret_cast<const void*>(handle));
}

std::optional<Module> Module::FromAddress(const void* address) {
  if (!address) {
    return std::nullopt;
  }

  HMODULE handle = nullptr;
  if (!GetModuleHandleExA(
          GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
          reinterpret_cast<LPCSTR>(address), &handle) ||
      !handle) {
    return std::nullopt;
  }

  auto* base = reinterpret_cast<const uint8_t*>(handle);
  const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
  if (dos->e_magic != IMAGE_DOS_SIGNATURE) {
    return std::nullopt;
  }

  const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  if (nt->Signature != IMAGE_NT_SIGNATURE) {
    return std::nullopt;
  }

  Module result;
  result.base_ = base;
  result.size_ = static_cast<size_t>(nt->OptionalHeader.SizeOfImage);
  result.native_handle_ = handle;

  char path_buf[MAX_PATH] = {};
  if (GetModuleFileNameA(handle, path_buf, sizeof(path_buf)) > 0) {
    const char* slash = std::strrchr(path_buf, '\\');
    result.name_ = slash ? (slash + 1) : path_buf;
  }

  const IMAGE_SECTION_HEADER* section = IMAGE_FIRST_SECTION(nt);
  for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section) {
    char sec_name[IMAGE_SIZEOF_SHORT_NAME + 1] = {};
    std::memcpy(sec_name, section->Name, IMAGE_SIZEOF_SHORT_NAME);
    const size_t sec_size =
        section->Misc.VirtualSize != 0 ? section->Misc.VirtualSize : section->SizeOfRawData;
    result.sections_.push_back({base + section->VirtualAddress, sec_size, sec_name});
  }

  return result;
}

void* Module::FindExport(const char* symbol_name) const {
  if (!native_handle_ || !symbol_name) {
    return nullptr;
  }
  return reinterpret_cast<void*>(
      GetProcAddress(reinterpret_cast<HMODULE>(native_handle_), symbol_name));
}

#else

namespace {

struct PhdrSearchContext {
  std::string_view target_name;
  uintptr_t target_addr = 0;
  bool found = false;
  const uint8_t* base = nullptr;
  size_t size = 0;
  uintptr_t load_bias = 0;
  std::string name;
  std::string full_path;
  std::vector<MemoryRegion> regions;
};

int PhdrCallback(struct dl_phdr_info* info, size_t /*size*/, void* data) {
  auto* ctx = static_cast<PhdrSearchContext*>(data);
  if (!info || !info->dlpi_name) {
    return 0;
  }

  const char* full_name = info->dlpi_name;
  const char* slash = std::strrchr(full_name, '/');
  std::string_view base_name = slash ? std::string_view(slash + 1) : std::string_view(full_name);

  bool match = false;
  if (!ctx->target_name.empty()) {
    match = (base_name == ctx->target_name) || (std::string_view(full_name) == ctx->target_name);
  } else if (ctx->target_addr != 0) {
    for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
      const auto& ph = info->dlpi_phdr[i];
      if (ph.p_type != PT_LOAD) {
        continue;
      }
      const uintptr_t seg_start = info->dlpi_addr + ph.p_vaddr;
      const uintptr_t seg_end = seg_start + ph.p_memsz;
      if (ctx->target_addr >= seg_start && ctx->target_addr < seg_end) {
        match = true;
        break;
      }
    }
  }

  if (!match) {
    return 0;
  }

  uintptr_t min_addr = UINTPTR_MAX;
  uintptr_t max_addr = 0;
  for (ElfW(Half) i = 0; i < info->dlpi_phnum; ++i) {
    const auto& ph = info->dlpi_phdr[i];
    if (ph.p_type != PT_LOAD) {
      continue;
    }
    const uintptr_t seg_start = info->dlpi_addr + ph.p_vaddr;
    const uintptr_t seg_end = seg_start + ph.p_memsz;
    if (seg_start < min_addr) {
      min_addr = seg_start;
    }
    if (seg_end > max_addr) {
      max_addr = seg_end;
    }

    std::string seg_name =
        (ph.p_flags & PF_X) ? ".text" : ((ph.p_flags & PF_W) ? ".data" : ".rdata");
    ctx->regions.push_back(
        {reinterpret_cast<const uint8_t*>(seg_start), static_cast<size_t>(ph.p_memsz), seg_name});
  }

  if (min_addr < max_addr) {
    ctx->found = true;
    ctx->base = reinterpret_cast<const uint8_t*>(min_addr);
    ctx->size = static_cast<size_t>(max_addr - min_addr);
    ctx->load_bias = static_cast<uintptr_t>(info->dlpi_addr);
    ctx->name = std::string(base_name);
    ctx->full_path = std::string(full_name);
    return 1;
  }
  return 0;
}

void* FindElfSymtabSymbol(const char* file_path, uintptr_t load_bias, const char* symbol_name) {
  if (!file_path || file_path[0] == '\0' || !symbol_name || symbol_name[0] == '\0') {
    return nullptr;
  }
  std::ifstream file(file_path, std::ios::binary);
  if (!file) {
    return nullptr;
  }

  Elf32_Ehdr ehdr{};
  if (!file.read(reinterpret_cast<char*>(&ehdr), sizeof(ehdr))) {
    return nullptr;
  }
  if (std::memcmp(ehdr.e_ident, ELFMAG, SELFMAG) != 0 || ehdr.e_ident[EI_CLASS] != ELFCLASS32 ||
      ehdr.e_shoff == 0 || ehdr.e_shnum == 0 || ehdr.e_shentsize != sizeof(Elf32_Shdr)) {
    return nullptr;
  }

  std::vector<Elf32_Shdr> shdrs(ehdr.e_shnum);
  file.seekg(static_cast<std::streamoff>(ehdr.e_shoff));
  if (!file.read(reinterpret_cast<char*>(shdrs.data()),
                 static_cast<std::streamsize>(shdrs.size() * sizeof(Elf32_Shdr)))) {
    return nullptr;
  }

  for (const auto& sh : shdrs) {
    if (sh.sh_type != SHT_SYMTAB || sh.sh_entsize != sizeof(Elf32_Sym) ||
        sh.sh_link >= shdrs.size() || sh.sh_size == 0) {
      continue;
    }
    const auto& str_sh = shdrs[sh.sh_link];
    if (str_sh.sh_size == 0) {
      continue;
    }

    std::vector<char> strtab(str_sh.sh_size);
    file.seekg(static_cast<std::streamoff>(str_sh.sh_offset));
    if (!file.read(strtab.data(), static_cast<std::streamsize>(strtab.size()))) {
      continue;
    }

    const size_t sym_count = sh.sh_size / sizeof(Elf32_Sym);
    std::vector<Elf32_Sym> syms(sym_count);
    file.seekg(static_cast<std::streamoff>(sh.sh_offset));
    if (!file.read(reinterpret_cast<char*>(syms.data()),
                   static_cast<std::streamsize>(syms.size() * sizeof(Elf32_Sym)))) {
      continue;
    }

    for (const auto& sym : syms) {
      if (sym.st_value == 0 || sym.st_name == 0 || sym.st_name >= strtab.size()) {
        continue;
      }
      if (std::strcmp(&strtab[sym.st_name], symbol_name) == 0) {
        return reinterpret_cast<void*>(load_bias + static_cast<uintptr_t>(sym.st_value));
      }
    }
  }
  return nullptr;
}

}  // namespace

std::optional<Module> Module::Find(std::string_view module_name) {
  PhdrSearchContext ctx;
  ctx.target_name = module_name;
  dl_iterate_phdr(PhdrCallback, &ctx);
  if (!ctx.found) {
    return std::nullopt;
  }

  Module result;
  result.base_ = ctx.base;
  result.size_ = ctx.size;
  result.load_bias_ = ctx.load_bias;
  result.name_ = std::move(ctx.name);
  result.full_path_ = std::move(ctx.full_path);
  result.sections_ = std::move(ctx.regions);
  return result;
}

std::optional<Module> Module::FromAddress(const void* address) {
  if (!address) {
    return std::nullopt;
  }
  PhdrSearchContext ctx;
  ctx.target_addr = reinterpret_cast<uintptr_t>(address);
  dl_iterate_phdr(PhdrCallback, &ctx);
  if (!ctx.found) {
    return std::nullopt;
  }

  Module result;
  result.base_ = ctx.base;
  result.size_ = ctx.size;
  result.load_bias_ = ctx.load_bias;
  result.name_ = std::move(ctx.name);
  result.full_path_ = std::move(ctx.full_path);
  result.sections_ = std::move(ctx.regions);
  return result;
}

void* Module::FindExport(const char* symbol_name) const {
  if (!symbol_name) {
    return nullptr;
  }
  const char* lookup_path = full_path_.empty() ? name_.c_str() : full_path_.c_str();
  if (!lookup_path || lookup_path[0] == '\0') {
    return nullptr;
  }
  void* sym = nullptr;
  if (void* handle = dlopen(lookup_path, RTLD_NOLOAD | RTLD_LAZY)) {
    sym = dlsym(handle, symbol_name);
    dlclose(handle);
  }
  if (!sym) {
    sym = FindElfSymtabSymbol(lookup_path, load_bias_, symbol_name);
  }
  return sym;
}

#endif

std::optional<MemoryRegion> Module::FindSection(std::string_view section_name) const {
  for (const auto& sec : sections_) {
    if (sec.name == section_name) {
      return sec;
    }
  }
  return std::nullopt;
}

}  // namespace hbf::memory
