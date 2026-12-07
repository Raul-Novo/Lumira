// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../runtime/entry.h"
#include "lumira/civil_time.h"
#include "lumira/clock_service.h"
#include "lumira/native_calls.h"

static bool reply_time(uint64_t endpoint, uint64_t boot_seconds);

uint64_t lumira_app_main(uintptr_t argument) {
  const uint64_t boot_seconds = argument;
  static const uint64_t k_idle_ns = UINT64_C(60000000000);
  for (;;) {
    uint64_t reply;
    uint64_t status = lumira_native_accept_endpoint(k_idle_ns, &reply);
    if (status == LUMIRA_NATIVE_TIMED_OUT) {
      continue;
    }
    if (status != LUMIRA_NATIVE_OK || !reply_time(reply, boot_seconds)) {
      return 1;
    }
#ifdef LUMIRA_CLOCK_SERVICE_EXIT_TEST
    // The disposable recovery image exits after its first real reply.
    return 0;
#elifdef LUMIRA_CLOCK_SERVICE_STALL_TEST
    // The disposable image answers once, then blocks with two owned handles.
    LumiraNativeChannel idle;
    uint64_t unused;
    if (lumira_native_create_channel(&idle) != LUMIRA_NATIVE_OK) {
      return 2;
    }
    return lumira_native_receive_message(idle.receiver, k_idle_ns, &unused);
#endif
  }
}

static bool reply_time(uint64_t endpoint, uint64_t boot_seconds) {
  uint64_t elapsed_ns;
  WallTime wall;
  if (lumira_native_call(LUMIRA_NATIVE_QUERY_MONOTONIC_NS, 0, &elapsed_ns) != LUMIRA_NATIVE_OK) {
    return false;
  }
  uint64_t minute = wall_time_at(boot_seconds, elapsed_ns, &wall) ? wall.unix_minute
                                                                  : LUMIRA_CLOCK_SERVICE_NO_UTC;
  uint64_t sent = lumira_native_send_message(endpoint, minute);
  uint64_t closed = lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, endpoint, NULL);
  // A client may close the receiver or accidentally hand over a receive end.
  return (closed == LUMIRA_NATIVE_OK &&
          (sent == LUMIRA_NATIVE_OK || sent == LUMIRA_NATIVE_PEER_CLOSED ||
           sent == LUMIRA_NATIVE_ACCESS_DENIED || sent == LUMIRA_NATIVE_QUEUE_FULL)) != 0;
}
