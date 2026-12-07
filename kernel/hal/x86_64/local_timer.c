// SPDX-License-Identifier: MIT
#include "lumira/local_timer.h"

#include <stddef.h>
#include <stdint.h>

#include "apic_registers.h"
#include "lumira/cpu.h"
#include "lumira/hal.h"
#include "lumira/irq_state.h"

enum {
  APIC_DIVIDE_16 = 3,
  PIC_PRIMARY_MASK = 0x21,
  PIC_SECONDARY_MASK = 0xa1,
};

typedef enum LocalTimerState {
  TIMER_UNINITIALIZED,
  TIMER_IDLE,
  TIMER_MEASURING,
  TIMER_PERIODIC,
  TIMER_ONE_SHOT,
} LocalTimerState;

typedef struct LocalTimer {
  HalTimerCallback callback;
  void* argument;
  volatile uint64_t ticks;
  volatile LocalTimerState state;
} LocalTimer;

static const uint32_t k_timer_periodic = 0x20000;
// Each slot and its MMIO registers are accessed only by the owning CPU.
static LocalTimer s_timers[UINT8_MAX];
static bool s_bound;

static LocalTimer* local_timer(void);
static void timer_interrupt(bool from_user);
static bool start_timer(LocalTimer* timer, uint32_t count, LocalTimerState state, uint32_t mode);

bool hal_local_timer_bind(void) {
  if (s_bound || cpu_irq_enabled() || !cpu_bind_local_timer(timer_interrupt)) {
    return false;
  }
  hal_port_write8(PIC_PRIMARY_MASK, 0xff);
  hal_port_write8(PIC_SECONDARY_MASK, 0xff);
  s_bound = true;
  return true;
}

bool hal_local_timer_initialize(void) {
  LocalTimer* timer = local_timer();
  if (!s_bound || timer == NULL || timer->state != TIMER_UNINITIALIZED || cpu_irq_enabled()) {
    return false;
  }
  timer->state = TIMER_IDLE;
  return true;
}

bool hal_local_timer_begin_measurement(void) {
  LocalTimer* timer = local_timer();
  return start_timer(timer, UINT32_MAX, TIMER_MEASURING, k_apic_lvt_mask);
}

bool hal_local_timer_remaining(uint32_t* out_remaining) {
  const LocalTimer* timer = local_timer();
  if (timer == NULL || timer->state != TIMER_MEASURING || out_remaining == NULL) {
    return false;
  }
  *out_remaining = x64_apic_read(APIC_CURRENT_COUNT);
  return true;
}

bool hal_local_timer_start_periodic(uint32_t initial_count,
                                    HalTimerCallback callback,
                                    void* argument) {
  LocalTimer* timer = local_timer();
  if (timer == NULL || !start_timer(timer, initial_count, TIMER_PERIODIC, k_timer_periodic)) {
    return false;
  }
  // IF is still clear. Publish the callback before unmasking CPU delivery.
  timer->callback = callback;
  timer->argument = argument;
  return true;
}

bool hal_local_timer_start_once(uint32_t initial_count) {
  return start_timer(local_timer(), initial_count, TIMER_ONE_SHOT, 0);
}

void hal_local_timer_stop(void) {
  LocalTimer* timer = local_timer();
  if (timer != NULL && timer->state > TIMER_IDLE) {
    x64_apic_write(APIC_LVT_TIMER, k_apic_lvt_mask | (uint32_t)CPU_VECTOR_LOCAL_TIMER);
    x64_apic_write(APIC_INITIAL_COUNT, 0);
    timer->state = TIMER_IDLE;
    timer->callback = NULL;
    timer->argument = NULL;
  }
}

uint64_t hal_local_timer_ticks(void) {
  const LocalTimer* timer = local_timer();
  return timer == NULL ? 0 : timer->ticks;
}

static LocalTimer* local_timer(void) {
  uint32_t id = cpu_xapic_id();
  return id < UINT8_MAX ? &s_timers[id] : NULL;
}

static void timer_interrupt(bool from_user) {
  LocalTimer* timer = local_timer();
  if (timer == NULL) {
    hal_halt();
  }
  const LocalTimerState state = timer->state;
  if (state == TIMER_PERIODIC || state == TIMER_ONE_SHOT) {
    timer->ticks = timer->ticks + 1;
  }
  x64_apic_write(APIC_EOI, 0);
  // A callback can switch stacks and suspend this IRQ. Device service and
  // all accesses to the timer slot must be complete before invoking it.
  if (state == TIMER_PERIODIC && timer->callback != NULL) {
    timer->callback(timer->argument, from_user);
  }
}

static bool start_timer(LocalTimer* timer, uint32_t count, LocalTimerState state, uint32_t mode) {
  if (timer == NULL || count == 0 || timer->state != TIMER_IDLE || cpu_irq_enabled()) {
    return false;
  }
  x64_apic_write(APIC_DIVIDE, APIC_DIVIDE_16);
  x64_apic_write(APIC_LVT_TIMER, mode | (uint32_t)CPU_VECTOR_LOCAL_TIMER);
  timer->state = state;
  x64_apic_write(APIC_INITIAL_COUNT, count);
  return true;
}
