// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// Diagnostic only. With IF=1, publish arrival and spin without calls until
// another context sets release to one. Seed is a positive, signed 64-bit value.
[[nodiscard]] unsigned int
x64_preemption_probe(volatile uint32_t* arrived, const volatile uint32_t* release, uint64_t seed);
