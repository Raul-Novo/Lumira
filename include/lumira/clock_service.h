// SPDX-License-Identifier: MIT
#pragma once

#include <stdint.h>

#define LUMIRA_CLOCK_SERVICE_ID UINT64_C(0x4c554d434c4b0001)
#define LUMIRA_CLOCK_SERVICE_NO_UTC UINT64_MAX

// Client-to-supervisor IPC payload. Both members are little-endian uint64_t.
// requested_ns was sampled from the kernel before opening the service.
typedef struct LumiraClockReport {
  uint64_t unix_minute;
  uint64_t requested_ns;
} LumiraClockReport;

typedef enum LumiraClockClientExit {
  LUMIRA_CLOCK_CLIENT_OK,
  LUMIRA_CLOCK_CLIENT_FAILED,
  LUMIRA_CLOCK_CLIENT_UNAVAILABLE,
} LumiraClockClientExit;

// An authorized client opens this service and transfers the send end of a
// reply channel. The service sends one UTC Unix minute, or NO_UTC if no
// usable boot time is available, then closes that end.
// The launcher passes the boot Unix second (or NO_UTC) in RCX.
// The clock client independently receives a send-only report handle in RCX.
// It relays timestamped samples to the session supervisor. Older clients
// send only the scalar minute, which remains usable for diagnostics.
