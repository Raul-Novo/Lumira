// SPDX-License-Identifier: MIT
#pragma once

// Called once by MASM with Microsoft x64 ABI, SSE2 enabled and IF=DF=0.
[[noreturn]] void kernel_main(void);
