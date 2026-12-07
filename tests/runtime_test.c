// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdio.h>

void* test_memcpy(void* destination, const void* source, size_t count);
void* test_memset(void* destination, int value, size_t count);

int main(void) {
  unsigned char source[64];
  unsigned char destination[64];
  // Volatile pointers force calls to our linked MASM symbols, even with /O2.
  void* (*volatile copy)(void*, const void*, size_t) = test_memcpy;
  void* (*volatile fill)(void*, int, size_t) = test_memset;
  for (size_t i = 0; i < sizeof source; ++i) {
    source[i] = (unsigned char)i;
  }
  for (size_t count = 0; count <= 62; ++count) {
    if (fill(destination, 0xa5, sizeof destination) != destination ||
        copy(destination + 1, source + 1, count) != destination + 1 || destination[0] != 0xa5 ||
        destination[count + 1] != 0xa5) {
      return 1;
    }
    for (size_t i = 0; i < count; ++i) {
      if (destination[i + 1] != source[i + 1]) {
        return 1;
      }
    }
  }
  puts("MASM memcpy/memset: PASS (zero, unaligned, ranges and sentinels)");
  return 0;
}
