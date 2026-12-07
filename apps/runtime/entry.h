// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

// The MASM startup passes RCX unchanged and exits with the returned code.
uint64_t lumira_app_main(uintptr_t argument);
