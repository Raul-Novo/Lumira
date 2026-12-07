// SPDX-License-Identifier: MIT
#pragma once

#include <intrin.h>

typedef struct X64SpinLock {
  volatile long word;
} X64SpinLock;

static_assert(sizeof(long) == 4, "Interlocked lock word uses the Microsoft x64 ABI");

// Zero-initialized and naturally aligned in WB memory. IF must remain clear
// from before acquire until after release. Both intrinsics provide a compiler
// and processor barrier. The lock is non-recursive.
static inline void x64_spin_acquire(X64SpinLock* lock) {
  while (_InterlockedCompareExchange(&lock->word, 1, 0) != 0) {
    _mm_pause();
  }
}

static inline void x64_spin_release(X64SpinLock* lock) {
  (void)_InterlockedExchange(&lock->word, 0);
}
