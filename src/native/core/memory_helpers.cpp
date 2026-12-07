/**
 * @file    core/memory_helpers.cpp
 * @brief   The validating half of the Xbox 360 address space accessor.
 * @license BSD 3-Clause, see LICENSE
 */
#include "core/memory_helpers.h"

#include <rex/runtime.h>
#include <rex/system/xmemory.h>

namespace mgrn::mem {

bool ready() {
  auto *rt = rex::Runtime::instance();
  return rt && rt->memory();
}

namespace {
bool readable(rex::memory::Memory* memory, u32 va) {
  auto* heap = memory->LookupHeap(va);
  u32 protect = 0;
  return heap && heap->QueryProtect(va, &protect) && (protect & rex::memory::kMemoryProtectRead);
}
}  // namespace

void* try_translate(u32 va, u32 align, u32 size) {
  // The guarded Runtime map, not REX_KERNEL_MEMORY: the checked accessors run
  // off the guest thread, where the kernel state pointer that macro chases is
  // not guaranteed to be there.
  auto *rt = rex::Runtime::instance();
  auto *memory = rt ? rt->memory() : nullptr;
  if (!memory || !va || (va & (align - 1)))
    return nullptr;

  if (!readable(memory, va)) return nullptr;
  // The guest page size is 4 KiB at most; a read that ends on a later page
  // needs that page mapped as well.
  const u64 last = u64(va) + (size ? size : 1) - 1;
  if (last > 0xFFFFFFFFull) return nullptr;
  if ((last >> 12) != (va >> 12) && !readable(memory, u32(last))) return nullptr;
  return memory->TranslateVirtual<void *>(va);
}

} // namespace mgrn::mem
