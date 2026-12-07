// SPDX-License-Identifier: MIT
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../runtime/entry.h"
#include "lumira/civil_time.h"
#include "lumira/clock_service.h"
#include "lumira/native_calls.h"

enum {
  CLOCK_CLIENT_MAX_FAILURES = 32,  // Outlasts the watchdog and restart delay.
};

static const uint64_t k_retry_ns = UINT64_C(100000000);
static const uint64_t k_sample_ns = UINT64_C(1000000000);
static const uint64_t k_reply_ns = UINT64_C(250000000);

static uint64_t query_clock(uint64_t* out_minute);
static uint64_t exchange_reply(uint64_t permit, uint64_t* out_minute);
static bool close_handle(uint64_t handle);
static bool can_retry(uint64_t status);

uint64_t lumira_app_main(uintptr_t argument) {
  const uint64_t report_handle = argument;
  uint64_t timer;
  if (report_handle == 0 ||
      lumira_native_call(LUMIRA_NATIVE_CREATE_EVENT, 0, &timer) != LUMIRA_NATIVE_OK) {
    return LUMIRA_CLOCK_CLIENT_FAILED;
  }
  unsigned int failures = 0;
  uint64_t code = LUMIRA_CLOCK_CLIENT_FAILED;
  while (failures < CLOCK_CLIENT_MAX_FAILURES) {
    uint64_t delay = k_retry_ns;
    LumiraClockReport report;
    if (lumira_native_call(LUMIRA_NATIVE_QUERY_MONOTONIC_NS, 0, &report.requested_ns) !=
        LUMIRA_NATIVE_OK) {
      break;
    }
    uint64_t status = query_clock(&report.unix_minute);
    if (status == LUMIRA_NATIVE_OK) {
      if (report.unix_minute != LUMIRA_CLOCK_SERVICE_NO_UTC &&
          report.unix_minute > CIVIL_LAST_SECOND / CIVIL_SECONDS_PER_MINUTE) {
        break;
      }
      const LumiraNativeBuffer buffer = {(uint64_t)(uintptr_t)&report, sizeof report, 0};
      uint64_t sent = lumira_native_send_buffer(report_handle, &buffer);
      if (sent == LUMIRA_NATIVE_PEER_CLOSED) {
        code = LUMIRA_CLOCK_CLIENT_OK;
        break;
      }
      if (sent != LUMIRA_NATIVE_OK && sent != LUMIRA_NATIVE_QUEUE_FULL) {
        break;
      }
      failures = 0;
      delay = k_sample_ns;
    } else if (can_retry(status)) {
      ++failures;
    } else {
      break;
    }
    // The event has no signaler. A finite wait yields the BSP without spinning.
    if (failures < CLOCK_CLIENT_MAX_FAILURES &&
        lumira_native_wait_event(timer, delay) != LUMIRA_NATIVE_TIMED_OUT) {
      break;
    }
  }
  if (!close_handle(timer)) {
    return LUMIRA_CLOCK_CLIENT_FAILED;
  }
  // The executive closes the inherited report endpoint on process exit.
  return failures == CLOCK_CLIENT_MAX_FAILURES ? LUMIRA_CLOCK_CLIENT_UNAVAILABLE : code;
}

static uint64_t query_clock(uint64_t* out_minute) {
  uint64_t permit;
  uint64_t status =
      lumira_native_call(LUMIRA_NATIVE_OPEN_SERVICE, LUMIRA_CLOCK_SERVICE_ID, &permit);
  return status == LUMIRA_NATIVE_OK ? exchange_reply(permit, out_minute) : status;
}

static uint64_t exchange_reply(uint64_t permit, uint64_t* out_minute) {
  LumiraNativeChannel channel;
  uint64_t status = lumira_native_create_channel(&channel);
  if (status != LUMIRA_NATIVE_OK) {
    return close_handle(permit) ? status : LUMIRA_NATIVE_INVALID_HANDLE;
  }
  status = lumira_native_transfer_endpoint(permit, channel.sender);
  if (status != LUMIRA_NATIVE_OK && !close_handle(channel.sender)) {
    status = LUMIRA_NATIVE_INVALID_HANDLE;
  }
  if (!close_handle(permit)) {
    status = LUMIRA_NATIVE_INVALID_HANDLE;
  }
  if (status == LUMIRA_NATIVE_OK) {
    status = lumira_native_receive_message(channel.receiver, k_reply_ns, out_minute);
  }
  return close_handle(channel.receiver) ? status : LUMIRA_NATIVE_INVALID_HANDLE;
}

static bool close_handle(uint64_t handle) {
  return lumira_native_call(LUMIRA_NATIVE_CLOSE_HANDLE, handle, NULL) == LUMIRA_NATIVE_OK;
}

static bool can_retry(uint64_t status) {
  return (status == LUMIRA_NATIVE_TARGET_BUSY || status == LUMIRA_NATIVE_TARGET_CLOSED ||
          status == LUMIRA_NATIVE_PEER_CLOSED || status == LUMIRA_NATIVE_TIMED_OUT) != 0;
}
