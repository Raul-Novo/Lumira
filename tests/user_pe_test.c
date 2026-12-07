// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../kernel/loader/user_pe.h"
#include "lumira/vmm.h"

enum {
  FILE_BYTES = 1536,
  PE = 64,
  OPTIONAL = PE + 24,
  SECTIONS = OPTIONAL + 240,
  DATA_SECTION = SECTIONS + 40,
  DIRECTORIES = OPTIONAL + 112,
  EXCEPTION_ENTRY = DIRECTORIES + (3 * 8),
  DEBUG_ENTRY = DIRECTORIES + (6 * 8),
};
static int s_failures;

typedef struct Mutation {
  size_t offset;
  size_t width;
  uint64_t value;
  const char* label;
} Mutation;

static void check(bool condition, const char* label);
static void write_le(unsigned char* destination, size_t width, uint64_t value);
static void make_file(unsigned char file[FILE_BYTES]);
static void test_layout(void);
static void test_malformed(void);
static void test_directories(void);

int main(void) {
  test_layout();
  test_malformed();
  test_directories();
  printf("User PE32+ file parser: %s\n", s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

static void check(bool condition, const char* label) {
  if (!condition) {
    printf("FAIL: %s\n", label);
    ++s_failures;
  }
}

static void write_le(unsigned char* destination, size_t width, uint64_t value) {
  for (size_t i = 0; i < width; ++i) {
    destination[i] = (unsigned char)(value >> (i * 8U));
  }
}

static void make_file(unsigned char file[FILE_BYTES]) {
  for (size_t i = 0; i < FILE_BYTES; ++i) {
    file[i] = 0;
  }
  static const Mutation k_fields[] = {
      {0, 2, 0x5a4d, NULL},
      {0x3c, 4, PE, NULL},
      {PE, 4, 0x4550, NULL},
      {PE + 4, 2, 0x8664, NULL},
      {PE + 6, 2, 2, NULL},
      {PE + 20, 2, 240, NULL},
      {PE + 22, 2, 3, NULL},
      {OPTIONAL, 2, 0x20b, NULL},
      {OPTIONAL + 16, 4, 0x1000, NULL},
      {OPTIONAL + 24, 8, UINT64_C(0x140000000), NULL},
      {OPTIONAL + 32, 4, 4096, NULL},
      {OPTIONAL + 36, 4, 512, NULL},
      {OPTIONAL + 56, 4, 0x4000, NULL},
      {OPTIONAL + 60, 4, 512, NULL},
      {OPTIONAL + 68, 2, 1, NULL},
      {OPTIONAL + 70, 2, 0x100, NULL},
      {OPTIONAL + 72, 8, 65536, NULL},
      {OPTIONAL + 80, 8, 4096, NULL},
      {OPTIONAL + 108, 4, 16, NULL},
      {SECTIONS + 8, 4, 64, NULL},
      {SECTIONS + 12, 4, 0x1000, NULL},
      {SECTIONS + 16, 4, 512, NULL},
      {SECTIONS + 20, 4, 512, NULL},
      {SECTIONS + 36, 4, 0x60000020, NULL},
      {DATA_SECTION + 8, 4, 0x1200, NULL},
      {DATA_SECTION + 12, 4, 0x2000, NULL},
      {DATA_SECTION + 16, 4, 512, NULL},
      {DATA_SECTION + 20, 4, 1024, NULL},
      {DATA_SECTION + 36, 4, 0xc0000040, NULL},
  };
  for (size_t i = 0; i < sizeof k_fields / sizeof k_fields[0]; ++i) {
    const Mutation* field = &k_fields[i];
    write_le(file + field->offset, field->width, field->value);
  }
}

static void test_layout(void) {
  unsigned char file[FILE_BYTES];
  make_file(file);
  UserPeLayout layout = {0};
  check(user_pe_layout(file, sizeof file, &layout), "valid PE32+");
  check((layout.base == UINT64_C(0x140000000) && layout.entry == layout.base + 0x1000 &&
         layout.count == 3 && layout.stack_span == 65536 && layout.stack_top % 4096 == 0) != 0,
        "launch addresses");
  const UserPeRegion* header = &layout.regions[0];
  const UserPeRegion* code = &layout.regions[1];
  const UserPeRegion* data = &layout.regions[2];
  check((header->offset == 0 && header->source == 0 && header->bytes == 512 &&
         header->span == 4096 && header->access == VMM_READ_ONLY) != 0,
        "read-only header");
  check((code->source == 512 && code->bytes == 64 && code->span == 4096 &&
         code->access == VMM_READ_EXECUTE) != 0,
        "RX code clips file alignment padding");
  check((data->source == 1024 && data->bytes == 512 && data->span == 8192 &&
         data->access == VMM_READ_WRITE) != 0,
        "RW data has a zero-filled tail");
  write_le(file + SECTIONS + 8, 4, 0);
  check((user_pe_layout(file, sizeof file, &layout) && layout.regions[1].bytes == 512) != 0,
        "zero VirtualSize falls back to raw size");
  write_le(file + DATA_SECTION + 16, 4, 0);
  write_le(file + DATA_SECTION + 20, 4, 0);
  check((user_pe_layout(file, sizeof file, &layout) && layout.regions[2].bytes == 0) != 0,
        "entirely uninitialized section");
}

static void test_malformed(void) {
  static const Mutation k_cases[] = {
      {0, 2, 0, "DOS magic"},
      {0x3c, 4, UINT32_MAX, "PE offset past the file"},
      {PE + 4, 2, 0xaa64, "wrong machine"},
      {PE + 6, 2, 33, "section count limit"},
      {PE + 20, 2, 111, "truncated optional prefix"},
      {PE + 22, 2, 2, "relocations allowed by file"},
      {PE + 22, 2, 0x2003, "DLL"},
      {OPTIONAL, 2, 0x10b, "PE32"},
      {OPTIONAL + 16, 4, 0x1040, "entry in padding"},
      {OPTIONAL + 16, 4, 0x2000, "entry in NX data"},
      {OPTIONAL + 24, 8, UINT64_C(0x140000001), "unaligned base"},
      {OPTIONAL + 24, 8, UINT64_C(0xffff800000000000), "supervisor base"},
      {OPTIONAL + 24, 8, UINT64_C(0x00007ffffffd0000), "image collides with stack"},
      {OPTIONAL + 32, 4, 512, "non-page section alignment"},
      {OPTIONAL + 36, 4, 768, "non-power-of-two file alignment"},
      {OPTIONAL + 56, 4, 0x3000, "virtual section crosses image boundary"},
      {OPTIONAL + 60, 4, 256, "headers fail to cover section table"},
      {OPTIONAL + 68, 2, 2, "wrong subsystem"},
      {OPTIONAL + 70, 2, 0x4140, "ASLR or CFG"},
      {OPTIONAL + 72, 8, UINT64_MAX, "stack reserve limit"},
      {OPTIONAL + 80, 8, 65537, "stack commit exceeds reserve"},
      {OPTIONAL + 108, 4, 17, "directory count limit"},
      {DATA_SECTION + 12, 4, 0x1000, "overlapping virtual addresses"},
      {DATA_SECTION + 16, 4, UINT32_MAX, "raw size past file"},
      {DATA_SECTION + 20, 4, 0, "raw data aliases headers"},
      {DATA_SECTION + 20, 4, 512, "overlapping raw ranges"},
      {DATA_SECTION + 36, 4, 0xe0000040, "writable executable region"},
      {DATA_SECTION + 36, 4, 0x80000040, "section lacks read access"},
      {DIRECTORIES + 8, 8, UINT64_C(0x0000000800002000), "imports"},
      {DIRECTORIES + (5 * 8), 8, UINT64_C(0x0000000800002000), "base relocations"},
      {DIRECTORIES + (9 * 8), 8, UINT64_C(0x0000000800002000), "TLS"},
  };
  unsigned char file[FILE_BYTES];
  for (size_t i = 0; i < sizeof k_cases / sizeof k_cases[0]; ++i) {
    const Mutation* test = &k_cases[i];
    make_file(file);
    write_le(file + test->offset, test->width, test->value);
    UserPeLayout output = {.base = 42};
    check((!user_pe_layout(file, sizeof file, &output) && output.base == 42) != 0, test->label);
  }
  make_file(file);
  UserPeLayout output = {.base = 42};
  for (size_t length = 0; length < sizeof file; ++length) {
    if (user_pe_layout(file, length, &output) || output.base != 42) {
      check(false, "all proper file prefixes are rejected without changing output");
      break;
    }
  }
}

static void test_directories(void) {
  unsigned char file[FILE_BYTES];
  make_file(file);
  write_le(file + EXCEPTION_ENTRY, 8, UINT64_C(0x0000000c00002000));
  UserPeLayout result;
  check(!user_pe_layout(file, sizeof file, &result) != 0, "metadata in a writable section");
  write_le(file + DATA_SECTION + 36, 4, 0x40000040);
  check(user_pe_layout(file, sizeof file, &result), "passive exception metadata");
  write_le(file + DEBUG_ENTRY, 8, UINT64_C(0x0000001c000021f0));
  check(!user_pe_layout(file, sizeof file, &result) != 0, "metadata crosses into zero-filled data");
  write_le(file + DEBUG_ENTRY, 8, UINT64_C(0x0000001c000021e0));
  check(user_pe_layout(file, sizeof file, &result), "passive debug metadata");
}
