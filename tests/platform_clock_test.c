// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#include "../kernel/arch/x86_64/smp_state.h"
#include "../kernel/time/clock_math.h"
#include "lumira/acpi.h"
#include "lumira/clock.h"
#include "lumira/cpu.h"
#include "lumira/hpet.h"
#include "lumira/irq_state.h"
#include "lumira/local_apic.h"
#include "lumira/local_timer.h"
#include "lumira/timer.h"

enum {
  FIXTURE_SIZE = 512,
  FIXTURE_RSDP = 0x20,
  FIXTURE_XSDT = 0x80,
  FIXTURE_OTHER = 0x100,
  FIXTURE_HPET = 0x180,
  RSDP_BYTES = 36,
  XSDT_BYTES = 52,
  HPET_BYTES = 56,
  FADT_BYTES = 116,
  FADT_BOOT_ARCH = 109,
  MADT_FIXED = 44,
  MADT_IO_APIC = 12,
  MADT_ISO = 10,
  MADT_BYTES = MADT_FIXED + (2 * MADT_IO_APIC) + MADT_ISO + 2,
};

typedef struct FirmwareFixture {
  unsigned char bytes[FIXTURE_SIZE];
  size_t available;
} FirmwareFixture;

static const uint64_t k_base = UINT64_C(0x100000000);
static const uint32_t k_block_id = 0x8086a201U;
static const uint32_t k_period_fs = 10000000U;
static int s_failures;
static uint64_t s_ticks;
static bool s_readable = true;
static bool s_irq_enabled;
static bool s_timer_armed;
static uint32_t s_initial_count;
static unsigned int s_idle_calls;
static unsigned int s_timer_stops;
static HalTimerCallback s_tick_callback;
static void* s_tick_argument;

// Independent register offsets from the xAPIC register map. The hosted
// fixture checks command construction; QEMU verifies actual delivery.
enum {
  APIC_FIXTURE_SIZE = 4096,
  APIC_FIXTURE_ID = 0x020 / sizeof(uint32_t),
  APIC_FIXTURE_VERSION = 0x030 / sizeof(uint32_t),
  APIC_FIXTURE_EOI = 0x0b0 / sizeof(uint32_t),
  APIC_FIXTURE_SVR = 0x0f0 / sizeof(uint32_t),
  APIC_FIXTURE_ICR_LOW = 0x300 / sizeof(uint32_t),
  APIC_FIXTURE_ICR_HIGH = 0x310 / sizeof(uint32_t),
  APIC_FIXTURE_LVT_TIMER = 0x320 / sizeof(uint32_t),
};
__declspec(align(4096)) static uint32_t s_apic[APIC_FIXTURE_SIZE / sizeof(uint32_t)];
static CpuInterruptHandler s_bound_ipi;
static CpuInterruptHandler s_bound_tlb;
static CpuInterruptHandler s_bound_wake;
static unsigned int s_deliveries;
static unsigned int s_tlb_deliveries;
static const uint32_t k_fixture_cpu = 7;
static uint32_t s_cpu_id = 7;
static const uint64_t k_apic_physical = 0xfee00000;

static void check(bool condition, const char* test);
static void expect_acpi(FirmwareFixture* fixture, AcpiStatus expected, const char* test);
static const unsigned char* firmware_view(const void* context, uint64_t physical, size_t size);
static void build_tables(FirmwareFixture* fixture);
static void store_le(unsigned char* bytes, size_t width, uint64_t value);
static void store_text(unsigned char* bytes, const char* text, size_t size);
static void fix_checksum(unsigned char* bytes, size_t size, size_t position);
static void test_acpi_roots(void);
static void test_acpi_hpet(void);
static void test_acpi_i8042(void);
static void test_acpi_interrupts(void);
static void build_madt(FirmwareFixture* fixture);
static void test_math(void);
static void test_monotonic(void);
static void test_deadline(void);
static void test_periodic(void);
static void record_tick(void* argument, bool from_user);
static void test_local_apic(void);
static void record_ipi(uint32_t receiver);
static void record_tlb(uint32_t receiver);

int main(void) {
  test_acpi_roots();
  test_acpi_hpet();
  test_acpi_i8042();
  test_acpi_interrupts();
  test_math();
  test_monotonic();
  test_deadline();
  test_periodic();
  test_local_apic();
  printf("platform clock: %s (ACPI MADT, monotonic clock, timers and xAPIC commands)\n",
         s_failures == 0 ? "PASS" : "FAIL");
  return s_failures == 0 ? 0 : 1;
}

// The same clock object uses MMIO in QEMU. These hooks only control the source
// sequence in this hosted executable, including hardware failure and rollback.
bool hal_hpet_initialize(uintptr_t mapping, uint32_t block_id, uint32_t* out_period) {
  if (mapping != 0x4000 || block_id != k_block_id || out_period == NULL) {
    return false;
  }
  *out_period = k_period_fs;
  return true;
}

bool hal_hpet_read(uint64_t* out_ticks) {
  if (!s_readable || out_ticks == NULL) {
    return false;
  }
  *out_ticks = s_ticks;
  return true;
}

uint32_t cpu_xapic_id(void) {
  return s_cpu_id;
}

bool cpu_irq_enabled(void) {
  return s_irq_enabled;
}

bool cpu_bind_ipis(CpuInterruptHandler probe, CpuInterruptHandler tlb, CpuInterruptHandler wake) {
  if (probe == NULL || tlb == NULL || wake == NULL || s_bound_ipi != NULL || s_irq_enabled) {
    return false;
  }
  s_bound_ipi = probe;
  s_bound_tlb = tlb;
  s_bound_wake = wake;
  return true;
}

void x64_cpu_relax(void) {
  // The hosted fixture drives register changes explicitly between calls.
}

uint64_t hal_local_apic_physical(void) {
  return k_apic_physical;
}

void cpu_irq_idle_once(void) {
  check((!s_irq_enabled && s_timer_armed) != 0, "idle with a masked BSP and an armed timer");
  ++s_idle_calls;
  if (s_tick_callback != NULL) {
    s_tick_callback(s_tick_argument, false);
  }
  // An unrelated IRQ can wake the CPU without advancing the HPET fixture.
}

bool hal_local_timer_start_once(uint32_t initial_count) {
  if (s_timer_armed || initial_count == 0) {
    return false;
  }
  s_timer_armed = true;
  s_initial_count = initial_count;
  return true;
}

bool hal_local_timer_start_periodic(uint32_t initial_count,
                                    HalTimerCallback callback,
                                    void* argument) {
  if (!hal_local_timer_start_once(initial_count)) {
    return false;
  }
  s_tick_callback = callback;
  s_tick_argument = argument;
  return true;
}

void hal_local_timer_stop(void) {
  check(s_timer_armed, "disarm only the owned timer");
  s_timer_armed = false;
  s_tick_callback = NULL;
  s_tick_argument = NULL;
  ++s_timer_stops;
}

static void check(bool condition, const char* test) {
  if (!condition) {
    fprintf_s(stderr, "platform clock: %s failed\n", test);
    ++s_failures;
  }
}

static void expect_acpi(FirmwareFixture* fixture, AcpiStatus expected, const char* test) {
  AcpiReader reader = {firmware_view, fixture};
  AcpiHpet hpet = {7, 9};
  AcpiStatus status = acpi_find_hpet(&reader, k_base + FIXTURE_RSDP, &hpet);
  if (status != expected) {
    fprintf_s(stderr,
              "platform clock: %s expected %d, received %d\n",
              test,
              (int)expected,
              (int)status);
    ++s_failures;
  }
  if (status == ACPI_OK) {
    check((hpet.physical == 0xfed00000U && hpet.block_id == k_block_id) != 0, "HPET value record");
  } else {
    check((hpet.physical == 7 && hpet.block_id == 9) != 0, "ACPI output unchanged on failure");
  }
}

static const unsigned char* firmware_view(const void* context, uint64_t physical, size_t size) {
  const FirmwareFixture* fixture = context;
  if (physical < k_base || physical - k_base > fixture->available) {
    return NULL;
  }
  size_t offset = (size_t)(physical - k_base);
  if (size > fixture->available - offset) {
    return NULL;
  }
  return fixture->bytes + offset;
}

static void build_tables(FirmwareFixture* fixture) {
  *fixture = (FirmwareFixture){.available = FIXTURE_SIZE};
  unsigned char* rsdp = fixture->bytes + FIXTURE_RSDP;
  store_text(rsdp, "RSD PTR ", 8);
  rsdp[15] = 2;
  store_le(rsdp + 20, 4, RSDP_BYTES);
  store_le(rsdp + 24, 8, k_base + FIXTURE_XSDT);
  fix_checksum(rsdp, 20, 8);
  fix_checksum(rsdp, RSDP_BYTES, 32);

  unsigned char* xsdt = fixture->bytes + FIXTURE_XSDT;
  store_text(xsdt, "XSDT", 4);
  store_le(xsdt + 4, 4, XSDT_BYTES);
  store_le(xsdt + 36, 8, k_base + FIXTURE_OTHER);
  store_le(xsdt + 44, 8, k_base + FIXTURE_HPET);
  fix_checksum(xsdt, XSDT_BYTES, 9);

  store_text(fixture->bytes + FIXTURE_OTHER, "APIC", 4);
  unsigned char* hpet = fixture->bytes + FIXTURE_HPET;
  store_text(hpet, "HPET", 4);
  store_le(hpet + 4, 4, HPET_BYTES);
  hpet[8] = 1;
  store_le(hpet + 36, 4, k_block_id);
  store_le(hpet + 44, 8, 0xfed00000U);
  fix_checksum(hpet, HPET_BYTES, 9);
}

static void store_le(unsigned char* bytes, size_t width, uint64_t value) {
  for (size_t i = 0; i < width; ++i) {
    bytes[i] = (unsigned char)(value & 0xffU);
    value >>= 8U;
  }
}

static void store_text(unsigned char* bytes, const char* text, size_t size) {
  for (size_t i = 0; i < size; ++i) {
    bytes[i] = (unsigned char)text[i];
  }
}

static void fix_checksum(unsigned char* bytes, size_t size, size_t position) {
  bytes[position] = 0;
  uint32_t sum = 0;
  for (size_t i = 0; i < size; ++i) {
    sum += bytes[i];
  }
  bytes[position] = (unsigned char)((0U - sum) & 0xffU);
}

static void test_acpi_roots(void) {
  FirmwareFixture fixture;
  build_tables(&fixture);
  expect_acpi(&fixture, ACPI_OK, "valid XSDT pointers above 4 GiB");
  unsigned char* rsdp = fixture.bytes + FIXTURE_RSDP;
  unsigned char* xsdt = fixture.bytes + FIXTURE_XSDT;
  rsdp[8] ^= 1U;
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "RSDP legacy checksum");
  build_tables(&fixture);
  rsdp[32] ^= 1U;
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "RSDP extended checksum");
  build_tables(&fixture);
  rsdp[15] = 0;
  fix_checksum(rsdp, 20, 8);
  expect_acpi(&fixture, ACPI_UNSUPPORTED, "RSDT-only revision");
  build_tables(&fixture);
  store_le(rsdp + 20, 4, UINT32_MAX);
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "bounded RSDP length");
  build_tables(&fixture);
  fixture.available = FIXTURE_XSDT + XSDT_BYTES - 1;
  expect_acpi(&fixture, ACPI_NOT_READABLE, "XSDT body unavailable");
  build_tables(&fixture);
  store_le(xsdt + 4, 4, 43);
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "partial XSDT pointer");
  build_tables(&fixture);
  xsdt[9] ^= 1U;
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "XSDT checksum");
  build_tables(&fixture);
  store_le(xsdt + 44, 8, UINT64_MAX - 3);
  fix_checksum(xsdt, XSDT_BYTES, 9);
  expect_acpi(&fixture, ACPI_NOT_READABLE, "physical span overflow");
}

static void test_acpi_hpet(void) {
  FirmwareFixture fixture;
  build_tables(&fixture);
  unsigned char* table = fixture.bytes + FIXTURE_HPET;
  unsigned char* xsdt = fixture.bytes + FIXTURE_XSDT;
  fixture.available = FIXTURE_HPET + HPET_BYTES - 1;
  expect_acpi(&fixture, ACPI_NOT_READABLE, "HPET body unavailable");
  build_tables(&fixture);
  table[9] ^= 1U;
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "HPET checksum");
  build_tables(&fixture);
  table[40] = 1;
  fix_checksum(table, HPET_BYTES, 9);
  expect_acpi(&fixture, ACPI_UNSUPPORTED, "HPET uses I/O GAS");
  build_tables(&fixture);
  table[44] = 1;
  fix_checksum(table, HPET_BYTES, 9);
  expect_acpi(&fixture, ACPI_UNSUPPORTED, "HPET unaligned address");
  build_tables(&fixture);
  table[52] = 1;
  fix_checksum(table, HPET_BYTES, 9);
  expect_acpi(&fixture, ACPI_NOT_FOUND, "only a secondary block");
  build_tables(&fixture);
  store_le(xsdt + 36, 8, k_base + FIXTURE_HPET);
  fix_checksum(xsdt, XSDT_BYTES, 9);
  expect_acpi(&fixture, ACPI_INVALID_TABLE, "duplicate primary HPET");
}

static void test_acpi_i8042(void) {
  FirmwareFixture fixture;
  build_tables(&fixture);
  AcpiReader reader = {firmware_view, &fixture};
  uint64_t rsdp = k_base + FIXTURE_RSDP;
  bool present = true;
  check((acpi_find_i8042(&reader, rsdp, &present) == ACPI_NOT_FOUND && present) != 0,
        "missing FADT leaves capability unchanged");
  unsigned char* fadt = fixture.bytes + FIXTURE_OTHER;
  store_text(fadt, "FACP", 4);
  store_le(fadt + 4, 4, FADT_BYTES);
  fadt[8] = 3;
  fix_checksum(fadt, FADT_BYTES, 9);
  check((acpi_find_i8042(&reader, rsdp, &present) == ACPI_OK && !present) != 0, "clear 8042 bit");
  fadt[FADT_BOOT_ARCH] = 2;
  check((acpi_find_i8042(&reader, rsdp, &present) == ACPI_INVALID_TABLE && !present) != 0,
        "corrupt FADT cannot advertise I/O");
  fix_checksum(fadt, FADT_BYTES, 9);
  check((acpi_find_i8042(&reader, rsdp, &present) == ACPI_OK && present) != 0, "advertised 8042");
  unsigned char* xsdt = fixture.bytes + FIXTURE_XSDT;
  store_le(xsdt + 44, 8, k_base + FIXTURE_OTHER);
  fix_checksum(xsdt, XSDT_BYTES, 9);
  check(acpi_find_i8042(&reader, rsdp, &present) == ACPI_INVALID_TABLE, "duplicate FADT");
}

static void build_madt(FirmwareFixture* fixture) {
  build_tables(fixture);
  unsigned char* madt = fixture->bytes + FIXTURE_OTHER;
  store_le(madt + 4, 4, MADT_BYTES);
  madt[8] = 5;
  unsigned char* first = madt + MADT_FIXED;
  first[0] = 1;
  first[1] = MADT_IO_APIC;
  first[2] = 2;
  store_le(first + 4, 4, 0xfec00000U);
  unsigned char* second = first + MADT_IO_APIC;
  second[0] = 1;
  second[1] = MADT_IO_APIC;
  second[2] = 3;
  store_le(second + 4, 4, 0xfec01000U);
  store_le(second + 8, 4, 24);
  unsigned char* route = second + MADT_IO_APIC;
  route[0] = 2;
  route[1] = MADT_ISO;
  route[3] = 12;
  store_le(route + 4, 4, 29);
  store_le(route + 8, 2, 15);  // Active low, level-triggered.
  route[MADT_ISO] = 0x7e;
  route[MADT_ISO + 1] = 2;  // A bounded, unrecognized record.
  fix_checksum(madt, MADT_BYTES, 9);
}

static void test_acpi_interrupts(void) {
  FirmwareFixture fixture;
  build_madt(&fixture);
  AcpiReader reader = {firmware_view, &fixture};
  AcpiInterrupts result = {0};
  uint64_t rsdp = k_base + FIXTURE_RSDP;
  check((acpi_find_interrupts(&reader, rsdp, &result) == ACPI_OK && result.count == 2 &&
         result.io_apics[0].physical == 0xfec00000U && result.io_apics[0].id == 2 &&
         result.io_apics[1].gsi_base == 24 && result.isa[1].gsi == 1 && !result.isa[1].active_low &&
         !result.isa[1].level && result.isa[12].gsi == 29 && result.isa[12].active_low &&
         result.isa[12].level) != 0,
        "MADT controller values, defaults and override flags");

  unsigned char* madt = fixture.bytes + FIXTURE_OTHER;
  unsigned char* route = madt + MADT_FIXED + ((size_t)2 * MADT_IO_APIC);
  route[1] = 0;
  fix_checksum(madt, MADT_BYTES, 9);
  check((acpi_find_interrupts(&reader, rsdp, &result) == ACPI_INVALID_TABLE && result.count == 2 &&
         result.isa[12].gsi == 29) != 0,
        "a malformed entry leaves the snapshot unchanged");
  route[1] = MADT_ISO;
  route[8] = 2;
  fix_checksum(madt, MADT_BYTES, 9);
  check(acpi_find_interrupts(&reader, rsdp, &result) == ACPI_INVALID_TABLE,
        "reserved ISA polarity is rejected");

  build_madt(&fixture);
  unsigned char* second = madt + MADT_FIXED + MADT_IO_APIC;
  store_le(second + 4, 4, 0xfec00000U);
  fix_checksum(madt, MADT_BYTES, 9);
  check(acpi_find_interrupts(&reader, rsdp, &result) == ACPI_INVALID_TABLE,
        "duplicate physical APIC is rejected");
  build_madt(&fixture);
  ++madt[9];
  check(acpi_find_interrupts(&reader, rsdp, &result) == ACPI_INVALID_TABLE,
        "MADT checksum is validated");
}

static void test_math(void) {
  uint64_t ns = 0;
  check((clock_ticks_to_ns(3, 10000000, &ns) && ns == 30) != 0, "exact nanoseconds");
  check((clock_ticks_to_ns(35, 30000, &ns) && ns == 1) != 0, "fraction rounded down");
  check((clock_ticks_to_ns(UINT64_MAX, 1000000, &ns) && ns == UINT64_MAX) != 0,
        "divide-first preserves a representable boundary");
  check((!clock_ticks_to_ns(UINT64_MAX, 1000001, &ns) && ns == UINT64_MAX) != 0,
        "nanoseconds overflow leaves output unchanged");
  check((!clock_ticks_to_ns(1, 0, &ns)) != 0, "zero HPET period rejected");

  uint32_t value = 99;
  check((clock_frequency_hz(625000, 10000000, &value) && value == 62500000) != 0,
        "divided APIC calibration frequency");
  check((!clock_frequency_hz(UINT32_MAX, 1, &value) && value == 62500000) != 0,
        "out-of-range calibration result");
  check((!clock_frequency_hz(7, 0, &value)) != 0, "zero calibration duration");
  check((clock_interval_count(3, 500000000, &value) && value == 2) != 0, "round interval up");
  check((clock_interval_count(UINT32_MAX, 1000000000, &value) && value == UINT32_MAX) != 0,
        "maximum representable count");
  check((!clock_interval_count(UINT32_MAX, 1000000001, &value) && value == UINT32_MAX) != 0,
        "interval cannot fit in APIC count");
  check((!clock_interval_count(2, UINT64_MAX, &value)) != 0, "reject multiplication overflow");
}

static void test_monotonic(void) {
  uint64_t ns = 17;
  check((clock_now_ns(&ns) == CLOCK_NOT_READY && ns == 17) != 0, "before clock initialization");
  check(clock_initialize(0x4000, 0) == CLOCK_UNSUPPORTED, "HPET block ID mismatch");
  s_ticks = 1000;
  check(clock_initialize(0x4000, k_block_id) == CLOCK_OK, "clock epoch");
  check((clock_now_ns(&ns) == CLOCK_OK && ns == 0) != 0, "zero at epoch");
  s_ticks = 1100;
  check((clock_now_ns(&ns) == CLOCK_OK && ns == 1000) != 0, "advance independent counter");
  check((clock_now_ns(&ns) == CLOCK_OK && ns == 1000) != 0, "equal successive observations");
  s_ticks = 1099;
  uint64_t sample;
  check((clock_sample_ns(&sample) == CLOCK_OK && sample == 990) != 0,
        "stateless sample does not use the BSP history");
  check((clock_now_ns(&ns) == CLOCK_SOURCE_FAILURE && ns == 1000) != 0,
        "reject a backwards reading above the epoch");
  s_cpu_id = k_fixture_cpu + 1;
  check((clock_now_ns(&sample) == CLOCK_OK && sample == 990) != 0,
        "AP reads against its own history");
  s_ticks = 1098;
  check((clock_now_ns(&sample) == CLOCK_SOURCE_FAILURE && sample == 990) != 0,
        "reject an AP reading that is backwards on that AP");
  s_cpu_id = k_fixture_cpu;
  check((clock_now_ns(&ns) == CLOCK_SOURCE_FAILURE && ns == 1000) != 0,
        "AP reads do not reset the BSP history");
  s_ticks = 1200;
  s_readable = false;
  check((clock_now_ns(&ns) == CLOCK_SOURCE_FAILURE && ns == 1000) != 0, "failed device read");
  s_readable = true;
  check((clock_now_ns(&ns) == CLOCK_OK && ns == 2000) != 0, "read recovery");
}

static void test_deadline(void) {
  const uint32_t divided_hz = 62500000;
  uint64_t now;
  if (clock_now_ns(&now) != CLOCK_OK) {
    check(false, "clock available for deadline test");
    return;
  }
  check((!timer_idle_until(now + 1)) != 0, "reject before calibration");
  check((!timer_initialize(0)) != 0, "reject zero calibration rate");
  s_irq_enabled = true;
  check((!timer_initialize(divided_hz)) != 0, "require IF clear at initialization");
  s_irq_enabled = false;
  check(timer_initialize(divided_hz), "accept calibration");
  check((!timer_initialize(divided_hz)) != 0, "reject repeated initialization");
  check((timer_idle_until(now) && s_idle_calls == 0) != 0, "due deadline does not halt");
  s_irq_enabled = true;
  check((!timer_idle_until(now + 1) && s_idle_calls == 0) != 0, "require IF clear before idle");
  s_irq_enabled = false;
  s_timer_armed = true;
  check((!timer_idle_until(now + 1) && s_timer_armed && s_timer_stops == 0) != 0,
        "leave an independently armed timer alone");
  s_timer_armed = false;
  s_readable = false;
  check((!timer_idle_until(now + 1) && s_idle_calls == 0) != 0, "clock failure before arming");
  s_readable = true;
  check((timer_idle_until(now + 1) && s_initial_count == 1 && s_idle_calls == 1 &&
         s_timer_stops == 1 && !s_timer_armed) != 0,
        "round up and release ownership even on an early wake");
  check((timer_idle_until(UINT64_MAX - 1) && s_initial_count == UINT32_MAX && s_idle_calls == 2 &&
         s_timer_stops == 2 && !s_timer_armed) != 0,
        "split a long deadline at the maximum representable count");
}

static void test_periodic(void) {
  unsigned int stops = s_timer_stops;
  unsigned int notifications = 0;
  const uint64_t period_ns = 10000000;
  check((!timer_stop_periodic()) != 0, "reject stop when no periodic source is active");
  check((!timer_start_periodic(0, record_tick, &notifications)) != 0, "reject zero period");
  check((timer_start_periodic(period_ns, record_tick, &notifications) &&
         s_initial_count == 625000) != 0,
        "program a calibrated periodic count");
  check((!timer_start_periodic(period_ns, NULL, NULL)) != 0, "periodic ownership is exclusive");
  check((timer_idle_until(UINT64_MAX - 1) && s_timer_armed && s_timer_stops == stops &&
         notifications == 1) != 0,
        "idle borrows periodic delivery without disarming it");
  check((timer_stop_periodic() && !s_timer_armed && s_timer_stops == stops + 1) != 0,
        "release and disarm the periodic source");
  check((timer_idle_until(UINT64_MAX - 1) && notifications == 1 && s_timer_stops == stops + 2) != 0,
        "idle reverts to a one-shot without a stale callback");
  s_cpu_id = k_fixture_cpu + 1;
  check((!timer_start_periodic(period_ns, NULL, NULL)) != 0,
        "an uncalibrated CPU cannot borrow the BSP rate");
  check((timer_initialize(50000000) && timer_start_periodic(period_ns, NULL, NULL) &&
         s_initial_count == 500000 && timer_stop_periodic()) != 0,
        "program the secondary CPU rate");
  s_cpu_id = k_fixture_cpu;
  check((timer_start_periodic(period_ns, NULL, NULL) && s_initial_count == 625000 &&
         timer_stop_periodic()) != 0,
        "preserve the BSP rate");
}

static void record_tick(void* argument, bool from_user) {
  check((!from_user) != 0, "simulated tick interrupted the kernel");
  unsigned int* notifications = argument;
  ++*notifications;
}

static void test_local_apic(void) {
  uintptr_t mapping = (uintptr_t)s_apic;
  check(hal_local_apic_send_ipi(4, HAL_IPI_PROBE) == HAL_IPI_UNAVAILABLE,
        "IPI requires mapped LAPIC");
  check((!hal_local_apic_prepare(mapping + 4, k_apic_physical, record_ipi, record_tlb)) != 0,
        "reject unaligned LAPIC mapping");
  if (!hal_local_apic_prepare(mapping, k_apic_physical, record_ipi, record_tlb)) {
    check(false, "prepare simulated LAPIC");
    return;
  }
  s_apic[APIC_FIXTURE_ID] = k_fixture_cpu << 24U;
  s_apic[APIC_FIXTURE_VERSION] = 0x00060014U;
  check((!hal_local_apic_initialize(k_fixture_cpu + 1)) != 0, "reject incorrect hardware ID");
  check((hal_local_apic_initialize(k_fixture_cpu) && s_apic[APIC_FIXTURE_SVR] == 0x1ff &&
         s_apic[APIC_FIXTURE_LVT_TIMER] == 0x100e0) != 0,
        "initialize LAPIC with masked LVT timer");
  check(hal_local_apic_send_ipi(k_fixture_cpu, HAL_IPI_PROBE) == HAL_IPI_INVALID_TARGET,
        "reject self IPI");
  check(hal_local_apic_send_ipi(UINT8_MAX, HAL_IPI_PROBE) == HAL_IPI_INVALID_TARGET,
        "reject physical broadcast");
  s_apic[APIC_FIXTURE_ICR_LOW] = 0x1000;
  s_apic[APIC_FIXTURE_ICR_HIGH] = 0x09000000;
  check((hal_local_apic_send_ipi(4, HAL_IPI_PROBE) == HAL_IPI_BUSY &&
         s_apic[APIC_FIXTURE_ICR_HIGH] == 0x09000000 && s_apic[APIC_FIXTURE_ICR_LOW] == 0x1000) !=
            0,
        "busy ICR retains both command words");
  s_apic[APIC_FIXTURE_ICR_LOW] = 0;
  check((hal_local_apic_send_ipi(4, HAL_IPI_PROBE) == HAL_IPI_OK &&
         s_apic[APIC_FIXTURE_ICR_HIGH] == 0x04000000 && s_apic[APIC_FIXTURE_ICR_LOW] == 0x40e1) !=
            0,
        "fixed physical IPI command");
  s_apic[APIC_FIXTURE_EOI] = 0xdead;
  if (s_bound_ipi != NULL) {
    s_bound_ipi();
  }
  check((s_deliveries == 1 && s_tlb_deliveries == 0) != 0, "probe dispatch stays separate");
  check((hal_local_apic_send_ipi(4, HAL_IPI_TLB) == HAL_IPI_OK &&
         s_apic[APIC_FIXTURE_ICR_HIGH] == 0x04000000 && s_apic[APIC_FIXTURE_ICR_LOW] == 0x40e2) !=
            0,
        "shootdown uses its own physical IPI vector");
  s_apic[APIC_FIXTURE_EOI] = 0xdead;
  if (s_bound_tlb != NULL) {
    s_bound_tlb();
  }
  check((s_deliveries == 1 && s_tlb_deliveries == 1) != 0, "dispatch shootdown callback once");
  check((hal_local_apic_send_ipi(4, HAL_IPI_WAKE) == HAL_IPI_OK &&
         s_apic[APIC_FIXTURE_ICR_HIGH] == 0x04000000 && s_apic[APIC_FIXTURE_ICR_LOW] == 0x40e3) !=
            0,
        "AP wake uses its own physical IPI vector");
  s_apic[APIC_FIXTURE_EOI] = 0xdead;
  if (s_bound_wake != NULL) {
    s_bound_wake();
  }
  uint64_t wakes = 0;
  check((s_apic[APIC_FIXTURE_EOI] == 0 && s_deliveries == 1 && s_tlb_deliveries == 1 &&
         hal_local_apic_wake_count(&wakes) && wakes == 1) != 0,
        "wake acknowledges and counts the IRQ on the receiving CPU");
  s_apic[APIC_FIXTURE_ID] = 4U << 24U;
  check((hal_local_apic_wake_count(&wakes) && wakes == 0) != 0, "wake counts belong to each CPU");
}

static void record_ipi(uint32_t receiver) {
  check((receiver == k_fixture_cpu && s_apic[APIC_FIXTURE_EOI] == 0) != 0,
        "write local EOI before the callback");
  ++s_deliveries;
}

static void record_tlb(uint32_t receiver) {
  check((receiver == k_fixture_cpu && s_apic[APIC_FIXTURE_EOI] == 0) != 0,
        "write local EOI before the shootdown callback");
  ++s_tlb_deliveries;
}
