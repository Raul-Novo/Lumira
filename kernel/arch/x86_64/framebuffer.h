// SPDX-License-Identifier: MIT
#pragma once

// Order this CPU's write-combining stores before announcing presentation.
void x64_framebuffer_flush(void);
