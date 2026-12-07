// SPDX-License-Identifier: MIT
#include "lumira/vmm.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../arch/x86_64/paging.h"
#include "../runtime/bytes.h"
#include "lumira/pmm.h"

enum {
  VMM_ENTRIES = 512,
  VMM_USER_ENTRIES = VMM_ENTRIES / 2,
  VMM_LEVELS = 4,
  VMM_PAT_ENTRIES = 8,
  VMM_PAT_UC = 0,
  VMM_PAT_WC = 1,
  VMM_PAT_WB = 6,
};
static const uint64_t k_present = 1;
static const uint64_t k_write = 2;
static const uint64_t k_user = 4;
static const uint64_t k_user_last = UINT64_C(0x00007fffffffffff);
static const uint64_t k_accessed = 32;
static const uint64_t k_dirty = 64;
static const uint64_t k_cache_mask = 0x98;  // PAT, PCD and PWT in a 4 KiB leaf.
static const uint64_t k_no_execute = UINT64_C(1) << 63U;
static const uint64_t k_signature = UINT64_C(0x4c554d495241564d);

struct Vmm {
  uint64_t signature;
  Pmm* physical;
  Vmm* kernel;
  size_t children;
  bool lending;
  uint64_t direct_map;
  uint64_t address_mask;
  uint64_t self;
  uint64_t root;
  uint64_t table_pages;
  uint64_t mapped_pages;
  uint64_t pat;
  uint64_t uncacheable_flags;
  uint64_t write_combining_flags;
  VmmShootdown shootdown;
  unsigned int physical_bits;
  bool active;
};

typedef struct VmmPath {
  volatile uint64_t* slots[VMM_LEVELS];
  uint64_t tables[VMM_LEVELS];
  unsigned int level;
} VmmPath;

typedef struct VmmCopy {
  void* head;
  void* tail;
  size_t head_bytes;
} VmmCopy;

static_assert(sizeof(Vmm) <= PMM_PAGE_SIZE, "Handle fits one owned page");
static bool canonical(uint64_t address);
static bool valid_handle(const Vmm* vmm);
static bool valid_access(VmmAccess access);
static bool valid_physical(const Vmm* vmm, uint64_t physical);
static VmmStatus can_modify(const Vmm* vmm, uint64_t address);
static uint64_t user_flag(const Vmm* vmm, uint64_t address);
static VmmStatus map_page(Vmm* vmm, uint64_t address, uint64_t physical, uint64_t flags);
static uint64_t cache_flags(uint64_t pat, uint64_t type);
static VmmStatus map_device(Vmm* vmm, uint64_t address, uint64_t physical, VmmMemoryType type);
static volatile uint64_t* table_pointer(const Vmm* vmm, uint64_t physical);
static VmmStatus allocate_table(Vmm* vmm, uint64_t* out_physical);
static VmmStatus release_page(Vmm* vmm, uint64_t physical);
static VmmStatus walk(const Vmm* vmm, uint64_t address, VmmPath* out_path);
static VmmStatus
prepare_copy(const Vmm* user, uint64_t address, size_t bytes, bool writable, VmmCopy* out_copy);
static VmmStatus
resolve_user_ram(const Vmm* user, uint64_t address, bool writable, void** out_alias);
static uint64_t leaf_flags(VmmAccess access);
static VmmStatus attach_chain(Vmm* vmm, uint64_t address, uint64_t leaf, const VmmPath* path);
static VmmStatus discard_chain(Vmm* vmm, const uint64_t* pages, unsigned int count);
static bool table_empty(const volatile uint64_t* table);
static VmmStatus destroy_table(Vmm* vmm, uint64_t physical, unsigned int level, size_t entries);
static void invalidate(const Vmm* vmm, uint64_t address, bool was_present);

VmmStatus
vmm_create(Pmm* physical, uint64_t direct_map, unsigned int physical_bits, Vmm** out_vmm) {
  if (physical == NULL || out_vmm == NULL || physical_bits < 36 || physical_bits > 52 ||
      direct_map % PMM_PAGE_SIZE != 0) {
    return VMM_INVALID_ARGUMENT;
  }
  uint64_t pat = x64_paging_pat();
  if ((pat & 0xffU) != VMM_PAT_WB) {
    return VMM_UNSUPPORTED;
  }
  Vmm initial = {.signature = k_signature,
                 .physical = physical,
                 .direct_map = direct_map,
                 .address_mask = ((UINT64_C(1) << physical_bits) - 1) & ~UINT64_C(0xfff),
                 .pat = pat,
                 .uncacheable_flags = cache_flags(pat, VMM_PAT_UC),
                 .write_combining_flags = cache_flags(pat, VMM_PAT_WC),
                 .physical_bits = physical_bits};
  VmmStatus status = allocate_table(&initial, &initial.self);
  if (status != VMM_OK) {
    return status;
  }
  status = allocate_table(&initial, &initial.root);
  if (status != VMM_OK) {
    return release_page(&initial, initial.self) == VMM_OK ? status : VMM_CORRUPT;
  }
  initial.table_pages = 1;
  Vmm* vmm = (Vmm*)(uintptr_t)(direct_map + initial.self);
  *vmm = initial;
  *out_vmm = vmm;
  return VMM_OK;
}

VmmStatus vmm_create_user(Vmm* kernel, Vmm** out_user) {
  if (!valid_handle(kernel) || kernel->kernel != NULL || !kernel->active ||
      x64_paging_root() != kernel->root || out_user == NULL || kernel->children == SIZE_MAX) {
    return VMM_INVALID_ARGUMENT;
  }
  Vmm* user;
  VmmStatus status = vmm_create(kernel->physical, kernel->direct_map, kernel->physical_bits, &user);
  if (status != VMM_OK) {
    return status;
  }
  if (user->pat != kernel->pat) {
    return vmm_destroy(user) == VMM_OK ? VMM_UNSUPPORTED : VMM_CORRUPT;
  }
  user->kernel = kernel;
  ++kernel->children;
  *out_user = user;
  return VMM_OK;
}

VmmStatus vmm_with_user_root(Vmm* user, VmmUserRoutine routine, void* context) {
  if (!valid_handle(user) || user->kernel == NULL || routine == NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  Vmm* kernel = user->kernel;
  if (user->active || kernel->lending || x64_paging_root() != kernel->root) {
    return VMM_ACTIVE;
  }
  // Borrow current supervisor entries only while this CR3 can be installed.
  // A dormant child never keeps pointers to kernel tables that may be freed.
  volatile uint64_t* destination = table_pointer(user, user->root);
  const volatile uint64_t* source = table_pointer(kernel, kernel->root);
  for (size_t i = VMM_USER_ENTRIES; i < VMM_ENTRIES; ++i) {
    destination[i] = source[i];
  }
  kernel->lending = true;
  user->active = true;
  x64_paging_switch(user->root);
  bool selected = (x64_paging_root() == user->root) != 0;
  if (selected) {
    routine(context);
  }
  bool retained = (x64_paging_root() == user->root) != 0;
  x64_paging_switch(kernel->root);
  if (x64_paging_root() != kernel->root) {
    return VMM_CORRUPT;
  }
  for (size_t i = VMM_USER_ENTRIES; i < VMM_ENTRIES; ++i) {
    destination[i] = 0;
  }
  user->active = false;
  kernel->lending = false;
  return selected && retained ? VMM_OK : VMM_CORRUPT;
}

VmmStatus vmm_destroy(Vmm* vmm) {
  if (!valid_handle(vmm)) {
    return VMM_INVALID_ARGUMENT;
  }
  if (vmm->active || vmm->children != 0) {
    return VMM_ACTIVE;
  }
  Vmm* kernel = vmm->kernel;
  size_t entries = kernel == NULL ? VMM_ENTRIES : VMM_USER_ENTRIES;
  VmmStatus status = destroy_table(vmm, vmm->root, VMM_LEVELS - 1, entries);
  if (status != VMM_OK) {
    return status;
  }
  Pmm* physical = vmm->physical;
  uint64_t self = vmm->self;
  vmm->signature = 0;
  if (pmm_free(physical, self) != PMM_OK) {
    return VMM_CORRUPT;
  }
  if (kernel != NULL) {
    --kernel->children;
  }
  return VMM_OK;
}

VmmStatus vmm_map(Vmm* vmm, uint64_t address, uint64_t physical, VmmAccess access) {
  if (!valid_access(access)) {
    return VMM_INVALID_ARGUMENT;
  }
  return map_page(vmm, address, physical, leaf_flags(access));
}

VmmStatus vmm_map_mmio(Vmm* vmm, uint64_t address, uint64_t physical) {
  return map_device(vmm, address, physical, VMM_UNCACHEABLE);
}

VmmStatus vmm_map_framebuffer(Vmm* vmm, uint64_t address, uint64_t physical) {
  return map_device(vmm, address, physical, VMM_WRITE_COMBINING);
}

static VmmStatus map_device(Vmm* vmm, uint64_t address, uint64_t physical, VmmMemoryType type) {
  if (!valid_handle(vmm) || vmm->kernel != NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  uint64_t flags =
      type == VMM_WRITE_COMBINING ? vmm->write_combining_flags : vmm->uncacheable_flags;
  if (flags == 0) {
    return VMM_UNSUPPORTED;
  }
  return map_page(vmm, address, physical, leaf_flags(VMM_READ_WRITE) | flags);
}

static VmmStatus map_page(Vmm* vmm, uint64_t address, uint64_t physical, uint64_t flags) {
  VmmStatus status = can_modify(vmm, address);
  if (status != VMM_OK) {
    return status;
  }
  if (!valid_physical(vmm, physical)) {
    return VMM_INVALID_ARGUMENT;
  }
  VmmPath path;
  status = walk(vmm, address, &path);
  if (status != VMM_OK) {
    return status;
  }
  if (path.level == 0 && (*path.slots[0] & k_present) != 0) {
    return VMM_ALREADY_MAPPED;
  }
  status = attach_chain(vmm, address, physical | flags | user_flag(vmm, address), &path);
  if (status == VMM_OK) {
    ++vmm->mapped_pages;
    // A newly present translation cannot have a stale remote entry. A previous
    // unmap, if any, completed its invalidation before this map could begin.
    invalidate(vmm, address, false);
  }
  return status;
}

VmmStatus vmm_protect(Vmm* vmm, uint64_t address, VmmAccess access) {
  if (!valid_access(access)) {
    return VMM_INVALID_ARGUMENT;
  }
  VmmStatus status = can_modify(vmm, address);
  if (status != VMM_OK) {
    return status;
  }
  VmmPath path;
  status = walk(vmm, address, &path);
  if (status != VMM_OK) {
    return status;
  }
  if (path.level != 0) {
    return VMM_NOT_MAPPED;
  }
  volatile uint64_t* slot = path.slots[0];
  uint64_t previous = *slot;
  if ((previous & k_present) == 0) {
    return VMM_NOT_MAPPED;
  }
  if ((previous & k_cache_mask) != 0 && access != VMM_READ_WRITE) {
    return VMM_UNSUPPORTED;
  }
  // Hardware can set A/D between a read and write, even with a single writer.
  const uint64_t preserve = vmm->address_mask | k_accessed | k_dirty | k_cache_mask | k_user;
  for (;;) {
    uint64_t observed =
        x64_paging_compare_exchange(slot, previous, (previous & preserve) | leaf_flags(access));
    if (observed == previous) {
      break;
    }
    previous = observed;
  }
  invalidate(vmm, address, true);
  return VMM_OK;
}

VmmStatus vmm_unmap(Vmm* vmm, uint64_t address) {
  VmmStatus status = can_modify(vmm, address);
  if (status != VMM_OK) {
    return status;
  }
  VmmPath path;
  status = walk(vmm, address, &path);
  if (status != VMM_OK) {
    return status;
  }
  if (path.level != 0 || (*path.slots[0] & k_present) == 0) {
    return VMM_NOT_MAPPED;
  }
  *path.slots[0] = 0;
  unsigned int reclaimed = 0;
  for (unsigned int level = 0; level < VMM_LEVELS - 1; ++level) {
    if (!table_empty(table_pointer(vmm, path.tables[level]))) {
      break;
    }
    *path.slots[level + 1] = 0;
    ++reclaimed;
  }
  // Flush after unlinking every empty ancestor, before PMM can reuse any page.
  invalidate(vmm, address, true);
  --vmm->mapped_pages;
  for (unsigned int level = 0; level < reclaimed; ++level) {
    if (release_page(vmm, path.tables[level]) != VMM_OK) {
      return VMM_CORRUPT;
    }
    --vmm->table_pages;
  }
  return VMM_OK;
}

VmmStatus vmm_query(const Vmm* vmm, uint64_t address, VmmMapping* out_mapping) {
  if (!valid_handle(vmm) || !canonical(address) || out_mapping == NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  if (vmm->kernel != NULL && address > k_user_last && !vmm->active) {
    vmm = vmm->kernel;
  }
  VmmPath path;
  VmmStatus status = walk(vmm, address, &path);
  if (status != VMM_OK) {
    return status;
  }
  if (path.level != 0 || (*path.slots[0] & k_present) == 0) {
    return VMM_NOT_MAPPED;
  }
  uint64_t entry = *path.slots[0];
  VmmAccess access = VMM_READ_ONLY;
  if ((entry & k_write) != 0) {
    access = VMM_READ_WRITE;
  } else if ((entry & k_no_execute) == 0) {
    access = VMM_READ_EXECUTE;
  }
  uint64_t cache = entry & k_cache_mask;
  VmmMemoryType type = VMM_WRITE_BACK;
  if (cache != 0) {
    type = cache == vmm->write_combining_flags ? VMM_WRITE_COMBINING : VMM_UNCACHEABLE;
  }
  *out_mapping = (VmmMapping){(entry & vmm->address_mask) | (address & 0xfffU),
                              access,
                              type,
                              (entry & k_user) != 0};
  return VMM_OK;
}

VmmStatus vmm_copy_from_user(const Vmm* user, void* destination, uint64_t source, size_t bytes) {
  if (destination == NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  VmmCopy copy;
  VmmStatus status = prepare_copy(user, source, bytes, false, &copy);
  if (status != VMM_OK) {
    return status;
  }
  copy_disjoint_bytes(destination, copy.head, copy.head_bytes);
  if (copy.tail != NULL) {
    copy_disjoint_bytes((unsigned char*)destination + copy.head_bytes,
                        copy.tail,
                        bytes - copy.head_bytes);
  }
  return VMM_OK;
}

VmmStatus
vmm_copy_to_user(const Vmm* user, uint64_t destination, const void* source, size_t bytes) {
  if (source == NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  VmmCopy copy;
  VmmStatus status = prepare_copy(user, destination, bytes, true, &copy);
  if (status != VMM_OK) {
    return status;
  }
  copy_disjoint_bytes(copy.head, source, copy.head_bytes);
  if (copy.tail != NULL) {
    copy_disjoint_bytes(copy.tail,
                        (const unsigned char*)source + copy.head_bytes,
                        bytes - copy.head_bytes);
  }
  return VMM_OK;
}

static VmmStatus
prepare_copy(const Vmm* user, uint64_t address, size_t bytes, bool writable, VmmCopy* out_copy) {
  if (!valid_handle(user) || user->kernel == NULL || bytes == 0 || bytes > PMM_PAGE_SIZE ||
      address < PMM_PAGE_SIZE || address > k_user_last || bytes - 1U > k_user_last - address) {
    return VMM_INVALID_ARGUMENT;
  }
  if (user->active || user->kernel->lending || x64_paging_root() != user->kernel->root) {
    return VMM_ACTIVE;
  }
  size_t head_bytes = PMM_PAGE_SIZE - (size_t)(address % PMM_PAGE_SIZE);
  if (head_bytes > bytes) {
    head_bytes = bytes;
  }
  VmmCopy copy = {.head_bytes = head_bytes};
  VmmStatus status = resolve_user_ram(user, address, writable, &copy.head);
  if (status == VMM_OK && head_bytes < bytes) {
    status = resolve_user_ram(user, address + head_bytes, writable, &copy.tail);
  }
  if (status == VMM_OK) {
    *out_copy = copy;
  }
  return status;
}

static VmmStatus
resolve_user_ram(const Vmm* user, uint64_t address, bool writable, void** out_alias) {
  VmmMapping leaf;
  VmmStatus status = vmm_query(user, address, &leaf);
  if (status != VMM_OK) {
    return status;
  }
  if (!leaf.user || leaf.type != VMM_WRITE_BACK || (writable && leaf.access != VMM_READ_WRITE)) {
    return VMM_ACCESS_DENIED;
  }
  // Only accept an exact supervisor RAM alias in the installed kernel root.
  // Never access the requested virtual address with kernel privilege.
  if (user->direct_map > UINT64_MAX - leaf.physical) {
    return VMM_CORRUPT;
  }
  uint64_t alias = user->direct_map + leaf.physical;
  VmmMapping direct;
  if (alias == 0 || vmm_query(user->kernel, alias, &direct) != VMM_OK || direct.user ||
      direct.physical != leaf.physical || direct.type != VMM_WRITE_BACK ||
      (writable && direct.access != VMM_READ_WRITE)) {
    return VMM_CORRUPT;
  }
  *out_alias = (void*)(uintptr_t)alias;
  return VMM_OK;
}

VmmStatus vmm_get_stats(const Vmm* vmm, VmmStats* out_stats) {
  if (!valid_handle(vmm) || out_stats == NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  *out_stats = (VmmStats){vmm->root, vmm->table_pages, vmm->mapped_pages, vmm->active};
  return VMM_OK;
}

VmmStatus vmm_activate(Vmm* vmm) {
  if (!valid_handle(vmm) || vmm->kernel != NULL) {
    return VMM_INVALID_ARGUMENT;
  }
  if (vmm->active) {
    return VMM_ACTIVE;
  }
  if (x64_paging_capabilities() != vmm->physical_bits || x64_paging_pat() != vmm->pat) {
    return VMM_UNSUPPORTED;
  }
  x64_paging_switch(vmm->root);
  vmm->active = true;  // It is now unsafe to destroy, even on readback mismatch.
  return x64_paging_root() == vmm->root ? VMM_OK : VMM_CORRUPT;
}

VmmStatus vmm_bind_shootdown(Vmm* vmm, VmmShootdown shootdown) {
  if (!valid_handle(vmm) || vmm->kernel != NULL || shootdown == NULL || !vmm->active ||
      x64_paging_root() != vmm->root) {
    return VMM_INVALID_ARGUMENT;
  }
  if (vmm->shootdown != NULL) {
    return VMM_ACTIVE;
  }
  vmm->shootdown = shootdown;
  return VMM_OK;
}

static bool canonical(uint64_t address) {
  return (address <= k_user_last || address >= UINT64_C(0xffff800000000000)) != 0;
}

static bool valid_handle(const Vmm* vmm) {
  return (vmm != NULL && vmm->signature == k_signature) != 0;
}

static bool valid_access(VmmAccess access) {
  return (access == VMM_READ_ONLY || access == VMM_READ_WRITE || access == VMM_READ_EXECUTE) != 0;
}

static bool valid_physical(const Vmm* vmm, uint64_t physical) {
  return (physical & ~vmm->address_mask) == 0;
}

static VmmStatus can_modify(const Vmm* vmm, uint64_t address) {
  if (!valid_handle(vmm) || !canonical(address) || address % PMM_PAGE_SIZE != 0 ||
      (vmm->kernel != NULL && (address < PMM_PAGE_SIZE || address > k_user_last))) {
    return VMM_INVALID_ARGUMENT;
  }
  if (vmm->lending || (vmm->kernel != NULL && vmm->active)) {
    return VMM_ACTIVE;
  }
  return VMM_OK;
}

static uint64_t user_flag(const Vmm* vmm, uint64_t address) {
  return vmm->kernel != NULL && address <= k_user_last ? k_user : 0;
}

static uint64_t cache_flags(uint64_t pat, uint64_t type) {
  for (unsigned int i = 1; i < VMM_PAT_ENTRIES; ++i) {
    if (((pat >> (8U * i)) & 0xffU) == type) {
      // PAT index[2:0] is assembled from PTE bits 7, 4, 3.
      return ((uint64_t)(i & 4U) << 5U) | ((uint64_t)(i & 3U) << 3U);
    }
  }
  return 0;
}

static volatile uint64_t* table_pointer(const Vmm* vmm, uint64_t physical) {
  return (volatile uint64_t*)(uintptr_t)(vmm->direct_map + physical);
}

static VmmStatus allocate_table(Vmm* vmm, uint64_t* out_physical) {
  uint64_t physical;
  PmmStatus status = pmm_allocate(vmm->physical, &physical);
  if (status != PMM_OK) {
    return status == PMM_OUT_OF_MEMORY ? VMM_OUT_OF_MEMORY : VMM_CORRUPT;
  }
  if (!valid_physical(vmm, physical) || vmm->direct_map > UINT64_MAX - physical ||
      PMM_PAGE_SIZE - 1U > UINT64_MAX - vmm->direct_map - physical) {
    return release_page(vmm, physical) == VMM_OK ? VMM_INVALID_ARGUMENT : VMM_CORRUPT;
  }
  volatile uint64_t* table = table_pointer(vmm, physical);
  for (size_t i = 0; i < VMM_ENTRIES; ++i) {
    table[i] = 0;
  }
  *out_physical = physical;
  return VMM_OK;
}

static VmmStatus release_page(Vmm* vmm, uint64_t physical) {
  return pmm_free(vmm->physical, physical) == PMM_OK ? VMM_OK : VMM_CORRUPT;
}

static VmmStatus walk(const Vmm* vmm, uint64_t address, VmmPath* out_path) {
  uint64_t physical = vmm->root;
  uint64_t privilege = user_flag(vmm, address);
  for (unsigned int depth = VMM_LEVELS; depth > 0; --depth) {
    unsigned int level = depth - 1;
    volatile uint64_t* table = table_pointer(vmm, physical);
    size_t index = (size_t)((address >> (12U + (9U * level))) & 0x1ffU);
    out_path->tables[level] = physical;
    out_path->slots[level] = &table[index];
    out_path->level = level;
    uint64_t entry = table[index];
    if (entry == 0) {
      return VMM_OK;
    }
    uint64_t allowed = vmm->address_mask | k_present | k_write | k_accessed | privilege;
    if (level == 0) {
      allowed |= k_dirty | k_no_execute | vmm->uncacheable_flags | vmm->write_combining_flags;
    }
    if ((entry & k_present) == 0 || (entry & ~allowed) != 0 || (entry & k_user) != privilege ||
        (level != 0 && (entry & k_write) == 0) ||
        (level == 0 && (entry & k_write) != 0 && (entry & k_no_execute) == 0)) {
      return VMM_CORRUPT;
    }
    if (level == 0) {
      uint64_t cache = entry & k_cache_mask;
      if (cache != 0 && ((cache != vmm->uncacheable_flags && cache != vmm->write_combining_flags) ||
                         (entry & (k_write | k_no_execute)) != (k_write | k_no_execute))) {
        return VMM_CORRUPT;
      }
      return VMM_OK;
    }
    physical = entry & vmm->address_mask;
  }
  return VMM_CORRUPT;
}

static uint64_t leaf_flags(VmmAccess access) {
  uint64_t flags = k_present;
  if (access != VMM_READ_EXECUTE) {
    flags |= k_no_execute;
  }
  if (access == VMM_READ_WRITE) {
    flags |= k_write;
  }
  return flags;
}

static VmmStatus attach_chain(Vmm* vmm, uint64_t address, uint64_t leaf, const VmmPath* path) {
  uint64_t created[VMM_LEVELS - 1];
  unsigned int count = 0;
  for (; count < path->level; ++count) {
    VmmStatus status = allocate_table(vmm, &created[count]);
    if (status != VMM_OK) {
      return discard_chain(vmm, created, count) == VMM_OK ? status : VMM_CORRUPT;
    }
  }
  // Build the entire branch off-tree. Nothing visible changes until the last store.
  uint64_t branch = k_present | k_write | (leaf & k_user);
  for (unsigned int i = 0; i < count; ++i) {
    unsigned int level = path->level - i - 1;
    size_t index = (size_t)((address >> (12U + (9U * level))) & 0x1ffU);
    table_pointer(vmm, created[i])[index] = level == 0 ? leaf : created[i + 1] | branch;
  }
  *path->slots[path->level] = count == 0 ? leaf : created[0] | branch;
  vmm->table_pages += count;
  return VMM_OK;
}

static VmmStatus discard_chain(Vmm* vmm, const uint64_t* pages, unsigned int count) {
  VmmStatus status = VMM_OK;
  while (count > 0) {
    if (release_page(vmm, pages[--count]) != VMM_OK) {
      status = VMM_CORRUPT;
    }
  }
  return status;
}

static bool table_empty(const volatile uint64_t* table) {
  for (size_t i = 0; i < VMM_ENTRIES; ++i) {
    if (table[i] != 0) {
      return false;
    }
  }
  return true;
}

static VmmStatus destroy_table(Vmm* vmm, uint64_t physical, unsigned int level, size_t entries) {
  volatile uint64_t* table = table_pointer(vmm, physical);
  if (level != 0) {
    for (size_t i = 0; i < entries; ++i) {
      if (table[i] != 0 &&
          destroy_table(vmm, table[i] & vmm->address_mask, level - 1, VMM_ENTRIES) != VMM_OK) {
        return VMM_CORRUPT;
      }
    }
  }
  return release_page(vmm, physical);
}

static void invalidate(const Vmm* vmm, uint64_t address, bool was_present) {
  if (vmm->active) {
    x64_paging_invalidate(address);
    if (was_present && vmm->shootdown != NULL) {
      vmm->shootdown(vmm->root, address);
    }
  }
}
