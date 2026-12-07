// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "lumira/pmm.h"

typedef struct Vmm Vmm;
typedef void (*VmmShootdown)(uint64_t root, uint64_t address);
typedef void (*VmmUserRoutine)(void* context);

typedef enum VmmAccess {
  VMM_READ_ONLY,
  VMM_READ_WRITE,
  VMM_READ_EXECUTE,
} VmmAccess;

typedef enum VmmMemoryType {
  VMM_WRITE_BACK,
  VMM_UNCACHEABLE,
  VMM_WRITE_COMBINING,
} VmmMemoryType;

typedef enum VmmStatus {
  VMM_OK,
  VMM_INVALID_ARGUMENT,
  VMM_OUT_OF_MEMORY,
  VMM_ALREADY_MAPPED,
  VMM_NOT_MAPPED,
  VMM_ACTIVE,
  VMM_UNSUPPORTED,
  VMM_CORRUPT,
  VMM_ACCESS_DENIED,
} VmmStatus;

typedef struct VmmMapping {
  uint64_t physical;  // Includes the byte offset of the queried address.
  VmmAccess access;
  VmmMemoryType type;
  bool user;
} VmmMapping;

typedef struct VmmStats {
  uint64_t root_physical;
  uint64_t table_pages;  // Includes PML4; excludes the one-page handle.
  uint64_t mapped_pages;
  bool active;
} VmmStats;

// x64 4-level. Caller serializes all operations on one
// CPU with IF=0. PMM and direct mappings of ALL its pages outlive this handle.
// Outputs are accessible, disjoint from private storage; unchanged on failure.
// Creates an empty inactive root. Owns table/handle pages, never mapped data pages.
[[nodiscard]] VmmStatus
vmm_create(Pmm* physical, uint64_t direct_map, unsigned int physical_bits, Vmm** out_vmm);
[[nodiscard]] VmmStatus vmm_destroy(Vmm* vmm);  // Inactive only; invalidates handle.

// Owns its low half and borrows the active kernel root's supervisor high half.
// High-half entries are borrowed only during vmm_with_user_root.
[[nodiscard]] VmmStatus vmm_create_user(Vmm* kernel, Vmm** out_user);
// Execute synchronously on the caller's kernel stack under the child CR3, then
// restore the kernel root before returning. The high half must contain
// all live kernel dependencies. The callback retains IF=0 and returns normally.
[[nodiscard]] VmmStatus vmm_with_user_root(Vmm* user, VmmUserRoutine routine, void* context);

// Exactly one aligned 4 KiB page. No implicit overwrite or RWX. User roots
// map only the lower half above page zero, with user permissions at all levels.
// Callers must supply data pages they own and initialize before user exposure.
// An active child and its kernel root reject mutations during that scope.
// Map allocation failure leaves the tree unchanged; protect/unmap do not allocate.
// Active changes invalidate locally. Protect/unmap also wait for a bound remote
// shootdown before returning or releasing any detached table pages.
[[nodiscard]] VmmStatus vmm_map(Vmm* vmm, uint64_t address, uint64_t physical, VmmAccess access);
// One supervisor device page, RW/NX and strong UC. Caller establishes ownership and
// forbids aliases with inconsistent memory types. Data remains externally owned.
[[nodiscard]] VmmStatus vmm_map_mmio(Vmm* vmm, uint64_t address, uint64_t physical);
// One scanout page, RW/NX with the boot framebuffer's WC cache type.
[[nodiscard]] VmmStatus vmm_map_framebuffer(Vmm* vmm, uint64_t address, uint64_t physical);
// Device pages retain their cache type and RW/NX permissions.
[[nodiscard]] VmmStatus vmm_protect(Vmm* vmm, uint64_t address, VmmAccess access);
[[nodiscard]] VmmStatus vmm_unmap(Vmm* vmm, uint64_t address);
[[nodiscard]] VmmStatus vmm_query(const Vmm* vmm, uint64_t address, VmmMapping* out_mapping);
// The caller holds the kernel root with IF=0. Copy 1..PMM_PAGE_SIZE bytes
// to or from an inactive child. A range may span two pages. Both pages are
// validated before either buffer is touched. Kernel buffers are live for the
// call, accessible for the requested access, and disjoint from user backing.
// Copy-out requires a writable user mapping for every byte.
[[nodiscard]] VmmStatus
vmm_copy_from_user(const Vmm* user, void* destination, uint64_t source, size_t bytes);
[[nodiscard]] VmmStatus
vmm_copy_to_user(const Vmm* user, uint64_t destination, const void* source, size_t bytes);
[[nodiscard]] VmmStatus vmm_get_stats(const Vmm* vmm, VmmStats* out_stats);

// Once per BSP. Caller must map its code/stack/descriptors/direct-map dependencies
// first. Requires NX, 4-level paging, PCID off. Does not reclaim the former root.
[[nodiscard]] VmmStatus vmm_activate(Vmm* vmm);

// Once on the active root, before other CPUs can access mutable mappings.
// The synchronous callback runs with IF=0 after local invalidation. It may
// only return after all consumers of the root have invalidated the address.
// The callback stays resident and may neither reenter VMM nor allocate.
[[nodiscard]] VmmStatus vmm_bind_shootdown(Vmm* vmm, VmmShootdown shootdown);
