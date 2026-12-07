// SPDX-License-Identifier: MIT
#include <stddef.h>
#include <stdint.h>

#include <limine.h>

#include "boot_internal.h"
#include "lumira/boot.h"

BootStatus boot_validate_topology(const struct limine_mp_response* response,
                                  BootCpuTopology* out_topology) {
  if (out_topology == NULL) {
    return BOOT_INVALID_ARGUMENT;
  }
  if (response == NULL) {
    return BOOT_MISSING_RESPONSE;
  }
  if (response->flags != 0 || response->cpu_count == 0 || response->cpu_count > BOOT_MAX_CPUS ||
      response->cpus == NULL) {
    return BOOT_INVALID_ENVIRONMENT;
  }
  BootCpuTopology topology = {.count = (size_t)response->cpu_count, .bsp_index = SIZE_MAX};
  for (size_t i = 0; i < topology.count; ++i) {
    const struct limine_mp_info* cpu = response->cpus[i];
    if (cpu == NULL || cpu->lapic_id >= UINT8_MAX || cpu->goto_address != NULL) {
      return BOOT_INVALID_ENVIRONMENT;
    }
    for (size_t earlier = 0; earlier < i; ++earlier) {
      if (topology.lapic_ids[earlier] == cpu->lapic_id) {
        return BOOT_INVALID_ENVIRONMENT;
      }
    }
    topology.lapic_ids[i] = cpu->lapic_id;
    if (cpu->lapic_id == response->bsp_lapic_id) {
      topology.bsp_index = i;
    }
  }
  if (topology.bsp_index == SIZE_MAX) {
    return BOOT_INVALID_ENVIRONMENT;
  }
  *out_topology = topology;
  return BOOT_OK;
}
