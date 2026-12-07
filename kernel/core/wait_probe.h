// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>

#include "lumira/scheduler.h"

[[nodiscard]] bool kernel_wait_probe(Scheduler* scheduler);
