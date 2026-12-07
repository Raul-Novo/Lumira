// SPDX-License-Identifier: MIT
#include "clock_service_startup.h"

#include <stddef.h>
#include <stdint.h>

#include "address_windows.h"
#include "lumira/boot.h"
#include "lumira/clock.h"
#include "lumira/clock_service.h"
#include "lumira/diagnostic.h"
#include "lumira/hal.h"
#include "lumira/ipc.h"
#include "lumira/irq_state.h"
#include "lumira/memory_map.h"
#include "lumira/process.h"
#include "lumira/scheduler.h"
#include "lumira/session_clock.h"
#include "lumira/user_image.h"
#include "lumira/vm_arena.h"
#include "lumira/vmm.h"
#include "module_startup.h"

enum {
  CLOCK_SUPERVISOR_STACK = 32768,
  CLOCK_MAX_STARTS = 3,
};

typedef struct ClockImage {
  const unsigned char* image;
  size_t bytes;
} ClockImage;

typedef struct ClockServiceStartup {
  ClockImage service;
  ClockImage client;
  uint64_t boot_seconds;
  UserImageMemory memory;
  Scheduler* scheduler;
  VmArena* arena;
} ClockServiceStartup;

typedef struct ClockClient {
  ProcessId id;
  IpcEndpoint* report;
} ClockClient;

typedef struct ClockClientReport {
  LumiraClockReport sample;
  bool timestamped;
} ClockClientReport;

static ClockServiceStartup s_clock_service;
static KernelThread* s_supervisor;
static KernelEvent* s_clock_wake;
static SessionClockSample s_clock_sample;
static const uint64_t k_restart_ns = UINT64_C(250000000);
static const uint64_t k_sample_ns = UINT64_C(2000000000);
static const uint64_t k_watchdog_ns = UINT64_C(2500000000);
static const uint64_t k_client_stop_ns = UINT64_C(4000000000);

static bool prepare_client(const BootInfo* info,
                           Vmm* kernel,
                           const MemoryRange* ranges,
                           size_t count,
                           uint64_t image_size);
static bool
map_clock_image(Vmm* kernel, uint64_t window, const KernelModule* module, ClockImage* out);
static void supervise(void* context);
static ClockClient start_client(const ClockServiceStartup* startup, ProcessManager* manager);
static ProcessStatus
launch_client(const ClockServiceStartup* startup, ProcessManager* manager, ClockClient* out);
static void finish_client(ProcessManager* manager, ClockClient* client);
static void observe_reports(ProcessManager* manager, ProcessId service, ClockClient* client);
static bool active_instance(ProcessManager* manager, ProcessId service);
static void cancel_unresponsive(ProcessManager* manager, ProcessId service);
static bool read_report(void* context, const void* data, size_t bytes);
static bool accept_report(const ClockClientReport* report);
static void publish_sample(SessionClockSample sample, uint64_t now_ns);
static void wake_observer(void);
static ProcessStatus create_instance(const ClockServiceStartup* startup,
                                     ProcessManager* manager,
                                     bool direct_sample,
                                     ProcessId* out,
                                     IpcEndpoint** out_sample);
static void
observe_instance(ProcessManager* manager, ProcessId id, IpcEndpoint* sample, ClockClient* client);
static IpcStatus sample_instance(IpcEndpoint* sample);
static void close_end(IpcEndpoint* endpoint);
static uint64_t deadline_after(uint64_t delay);
static uint64_t monotonic_now(void);

bool kernel_clock_service_prepare(const BootInfo* info,
                                  Vmm* kernel,
                                  const MemoryRange* ranges,
                                  size_t count,
                                  uint64_t image_size) {
  KernelModule module;
  KernelModuleStatus status = kernel_module_lookup(info,
                                                   ranges,
                                                   count,
                                                   image_size,
                                                   "lumira-clock-service-v1",
                                                   USER_IMAGE_MAX_BYTES,
                                                   &module);
  if (status == KERNEL_MODULE_ABSENT) {
    static const char k_missing[] = "SERVICE:CLOCK:ABSENT\r\n";
    diag_write(k_missing, sizeof k_missing - 1);
    return true;
  }
  if (status != KERNEL_MODULE_OK) {
    static const char k_rejected[] = "SERVICE:CLOCK:REJECTED=";
    diag_value(k_rejected, sizeof k_rejected - 1, (uint64_t)status);
    return true;
  }
  s_clock_service.boot_seconds =
      info->utc_available ? info->utc_seconds : LUMIRA_CLOCK_SERVICE_NO_UTC;
  return (map_clock_image(kernel, KERNEL_WINDOW_CLOCK_SERVICE, &module, &s_clock_service.service) &&
          prepare_client(info, kernel, ranges, count, image_size)) != 0;
}

static bool prepare_client(const BootInfo* info,
                           Vmm* kernel,
                           const MemoryRange* ranges,
                           size_t count,
                           uint64_t image_size) {
  KernelModule module;
  KernelModuleStatus status = kernel_module_lookup(info,
                                                   ranges,
                                                   count,
                                                   image_size,
                                                   "lumira-clock-client-v1",
                                                   USER_IMAGE_MAX_BYTES,
                                                   &module);
  if (status == KERNEL_MODULE_ABSENT) {
    static const char k_missing[] = "SERVICE:CLOCK:CLIENT_ABSENT\r\n";
    diag_write(k_missing, sizeof k_missing - 1);
    return true;
  }
  if (status != KERNEL_MODULE_OK) {
    static const char k_rejected[] = "SERVICE:CLOCK:CLIENT_REJECTED=";
    diag_value(k_rejected, sizeof k_rejected - 1, (uint64_t)status);
    return true;
  }
  return map_clock_image(kernel, KERNEL_WINDOW_CLOCK_CLIENT, &module, &s_clock_service.client);
}

static bool
map_clock_image(Vmm* kernel, uint64_t window, const KernelModule* module, ClockImage* out) {
  if (!kernel_module_map(kernel, window, module)) {
    return false;
  }
  *out = (ClockImage){(const unsigned char*)(uintptr_t)window, module->bytes};
  return true;
}

void kernel_clock_service_schedule(Scheduler* scheduler,
                                   VmArena* arena,
                                   const UserImageMemory* memory) {
  if (s_clock_service.service.image == NULL) {
    return;
  }
  s_clock_service.scheduler = scheduler;
  s_clock_service.arena = arena;
  s_clock_service.memory = *memory;
  SchedulerStatus status = scheduler_spawn(scheduler,
                                           CLOCK_SUPERVISOR_STACK,
                                           supervise,
                                           &s_clock_service,
                                           &s_supervisor);
  if (status != SCHEDULER_OK) {
    if (status == SCHEDULER_CORRUPT) {
      hal_halt();
    }
    static const char k_error[] = "SERVICE:CLOCK:SUPERVISOR_ERROR=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)status);
  }
}

void kernel_clock_service_collect(void) {
  if (s_supervisor == NULL) {
    return;
  }
  Scheduler* scheduler = s_clock_service.scheduler;
  KernelThreadInfo info;
  if (scheduler_thread_info(scheduler, s_supervisor, &info) != SCHEDULER_OK) {
    hal_halt();
  }
  if (info.state == THREAD_FINISHED) {
    if (scheduler_reap(scheduler, s_supervisor) != SCHEDULER_OK) {
      hal_halt();
    }
    s_supervisor = NULL;
    static const char k_reaped[] = "SERVICE:CLOCK:SUPERVISOR_REAPED\r\n";
    diag_write(k_reaped, sizeof k_reaped - 1);
  }
}

void kernel_clock_service_watch(KernelEvent* wake) {
  s_clock_wake = wake;
}

SessionClockSample kernel_clock_service_sample(void) {
  return s_clock_sample;
}

static void supervise(void* context) {
  // The BSP worker owns its process manager and runs its operations with IF=0.
  (void)cpu_irq_save();
  const ClockServiceStartup* startup = context;
  ProcessManager* manager;
  ProcessStatus created =
      process_manager_create(startup->scheduler, startup->arena, &startup->memory, &manager);
  if (created != PROCESS_OK) {
    if (created == PROCESS_CORRUPT) {
      hal_halt();
    }
    static const char k_error[] = "SERVICE:CLOCK:MANAGER_ERROR=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)created);
    wake_observer();
    return;
  }
  ClockClient client = start_client(startup, manager);
  for (unsigned int attempt = 0; attempt < CLOCK_MAX_STARTS; ++attempt) {
    ProcessId id;
    IpcEndpoint* sample;
    ProcessStatus status = create_instance(startup, manager, client.report == NULL, &id, &sample);
    if (status == PROCESS_OK) {
      observe_instance(manager, id, sample, &client);
    } else {
      if (status == PROCESS_CORRUPT) {
        hal_halt();
      }
      static const char k_error[] = "SERVICE:CLOCK:LAUNCH_ERROR=";
      diag_value(k_error, sizeof k_error - 1, (uint64_t)status);
      if (status == PROCESS_INVALID_FORMAT) {
        break;
      }
    }
    if (attempt + 1U < CLOCK_MAX_STARTS &&
        scheduler_wait_until(startup->scheduler, NULL, deadline_after(k_restart_ns)) !=
            SCHEDULER_OK) {
      hal_halt();
    }
  }
  if (client.id != 0) {
    finish_client(manager, &client);
  }
  if (process_manager_destroy(manager) != PROCESS_OK) {
    hal_halt();
  }
  static const char k_stopped[] = "SERVICE:CLOCK:STOPPED\r\n";
  diag_write(k_stopped, sizeof k_stopped - 1);
  wake_observer();
}

static ClockClient start_client(const ClockServiceStartup* startup, ProcessManager* manager) {
  ClockClient client = {0};
  if (startup->client.image == NULL) {
    return client;
  }
  ProcessStatus status = launch_client(startup, manager, &client);
  if (status == PROCESS_CORRUPT) {
    hal_halt();
  }
  if (status != PROCESS_OK) {
    static const char k_error[] = "SERVICE:CLOCK:CLIENT_LAUNCH_ERROR=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)status);
    return client;
  }
  static const char k_start[] = "SERVICE:CLOCK:CLIENT_PID=";
  diag_value(k_start, sizeof k_start - 1, client.id);
  return client;
}

static ProcessStatus
launch_client(const ClockServiceStartup* startup, ProcessManager* manager, ClockClient* out) {
  ProcessId id;
  ProcessStatus status = process_create(manager, startup->client.image, startup->client.bytes, &id);
  if (status != PROCESS_OK) {
    return status;
  }
  IpcEndpoint* send = NULL;
  IpcEndpoint* receive = NULL;
  status = process_allow_service_reconnect(manager, id, LUMIRA_CLOCK_SERVICE_ID);
  if (status == PROCESS_OK) {
    IpcStatus opened =
        ipc_channel_create(startup->memory.heap, startup->scheduler, &send, &receive);
    if (opened != IPC_OK && opened != IPC_NO_MEMORY) {
      hal_halt();
    }
    status = opened == IPC_OK ? PROCESS_OK : PROCESS_NO_MEMORY;
  }
  if (status == PROCESS_OK) {
    uint64_t report;
    status = process_install_endpoint(manager, id, send, &report);
    if (status == PROCESS_OK) {
      send = NULL;  // The process table now owns the send end.
      status = process_start(manager, id, (uintptr_t)report);
    }
  }
  if (status != PROCESS_OK) {
    close_end(send);
    close_end(receive);
    if (process_close(manager, id) != PROCESS_OK) {
      hal_halt();
    }
    return status;
  }
  *out = (ClockClient){id, receive};
  return PROCESS_OK;
}

static void finish_client(ProcessManager* manager, ClockClient* client) {
  publish_sample((SessionClockSample){0}, monotonic_now());
  close_end(client->report);
  ProcessInfo ended;
  ProcessStatus waited =
      process_wait(manager, client->id, deadline_after(k_client_stop_ns), &ended);
  if (waited == PROCESS_TIMED_OUT) {
    if (process_query(manager, client->id, &ended) != PROCESS_OK ||
        (ended.state == PROCESS_ACTIVE && process_cancel(manager, client->id) != PROCESS_OK)) {
      hal_halt();
    }
    waited = process_wait(manager, client->id, SCHEDULER_NO_DEADLINE, &ended);
  }
  if (waited != PROCESS_OK || process_close(manager, client->id) != PROCESS_OK) {
    hal_halt();
  }
  if (ended.state == PROCESS_EXITED) {
    static const char k_exit[] = "SERVICE:CLOCK:CLIENT_EXIT=";
    diag_value(k_exit, sizeof k_exit - 1, ended.execution.code);
  } else {
    static const char k_error[] = "SERVICE:CLOCK:CLIENT_ERROR=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)ended.state);
  }
  static const char k_reaped[] = "SERVICE:CLOCK:CLIENT_REAPED=";
  diag_value(k_reaped, sizeof k_reaped - 1, client->id);
  *client = (ClockClient){0};
}

static void observe_reports(ProcessManager* manager, ProcessId service, ClockClient* client) {
  bool sampled = false;
  bool timed_out = false;
  uint64_t watchdog = deadline_after(k_watchdog_ns);
  for (;;) {
    ClockClientReport report;
    uint64_t poll = deadline_after(k_sample_ns);
    IpcStatus status =
        ipc_deliver(client->report, poll < watchdog ? poll : watchdog, read_report, &report);
    if (status == IPC_OK && accept_report(&report)) {
      watchdog = deadline_after(k_watchdog_ns);
      if (!sampled) {
        static const char k_minute[] = "SERVICE:CLOCK:CLIENT_MINUTE=";
        diag_value(k_minute, sizeof k_minute - 1, report.sample.unix_minute);
        sampled = true;
      }
    } else if (status == IPC_TIMED_OUT && !sampled && !timed_out) {
      static const char k_timeout[] = "SERVICE:CLOCK:CLIENT_SAMPLE_TIMEOUT\r\n";
      diag_write(k_timeout, sizeof k_timeout - 1);
      timed_out = true;
    } else if (status != IPC_OK && status != IPC_TIMED_OUT) {
      if (status == IPC_INVALID_ARGUMENT || status == IPC_CORRUPT) {
        hal_halt();
      }
      if (status != IPC_PEER_CLOSED) {
        static const char k_error[] = "SERVICE:CLOCK:CLIENT_PROTOCOL_ERROR=";
        diag_value(k_error, sizeof k_error - 1, (uint64_t)status);
      }
      finish_client(manager, client);
      cancel_unresponsive(manager, service);
      return;
    }
    if (monotonic_now() >= watchdog) {
      cancel_unresponsive(manager, service);
      return;
    }
    if (!active_instance(manager, service)) {
      return;
    }
  }
}

static bool active_instance(ProcessManager* manager, ProcessId service) {
  ProcessInfo info;
  if (process_query(manager, service, &info) != PROCESS_OK) {
    hal_halt();
  }
  return info.state == PROCESS_ACTIVE;
}

static void cancel_unresponsive(ProcessManager* manager, ProcessId service) {
  if (active_instance(manager, service)) {
    if (process_cancel(manager, service) != PROCESS_OK) {
      hal_halt();
    }
    static const char k_cancel[] = "SERVICE:CLOCK:WATCHDOG=";
    diag_value(k_cancel, sizeof k_cancel - 1, service);
    publish_sample((SessionClockSample){0}, monotonic_now());
  }
}

static bool read_report(void* context, const void* data, size_t bytes) {
  ClockClientReport* report = context;
  SessionClockReportFormat format = session_clock_decode(data, bytes, &report->sample);
  report->timestamped = (format == SESSION_CLOCK_REPORT_TIMESTAMPED) != 0;
  return (format != SESSION_CLOCK_REPORT_INVALID) != 0;
}

static bool accept_report(const ClockClientReport* report) {
  if (!report->timestamped) {
    return true;  // A scalar reply proves liveness and leaves UTC on the kernel.
  }
  uint64_t now = monotonic_now();
  SessionClockSample sample;
  if (!session_clock_accept(report->sample, now, &sample)) {
    return false;
  }
  publish_sample(sample, now);
  return true;
}

static void publish_sample(SessionClockSample sample, uint64_t now_ns) {
  bool was_fresh = (s_clock_sample.expires_ns > now_ns) != 0;
  bool fresh = (sample.expires_ns > now_ns) != 0;
  bool changed =
      (was_fresh != fresh || (fresh && sample.unix_minute != s_clock_sample.unix_minute)) != 0;
  s_clock_sample = sample;
  if (changed) {
    wake_observer();
  }
}

static void wake_observer(void) {
  if (s_clock_wake != NULL &&
      scheduler_event_signal(s_clock_service.scheduler, s_clock_wake) != SCHEDULER_OK) {
    hal_halt();
  }
}

static ProcessStatus create_instance(const ClockServiceStartup* startup,
                                     ProcessManager* manager,
                                     bool direct_sample,
                                     ProcessId* out,
                                     IpcEndpoint** out_sample) {
  ProcessId id;
  ProcessStatus status =
      process_create(manager, startup->service.image, startup->service.bytes, &id);
  if (status != PROCESS_OK) {
    return status;
  }
  IpcEndpoint* send = NULL;
  IpcEndpoint* receive = NULL;
  IpcStatus opened =
      direct_sample ? ipc_channel_create(startup->memory.heap, startup->scheduler, &send, &receive)
                    : IPC_OK;
  if (opened != IPC_OK && opened != IPC_NO_MEMORY) {
    hal_halt();
  }
  status = opened == IPC_OK ? process_start_service(manager,
                                                    id,
                                                    LUMIRA_CLOCK_SERVICE_ID,
                                                    (uintptr_t)startup->boot_seconds)
                            : PROCESS_NO_MEMORY;
  if (status != PROCESS_OK) {
    close_end(send);
    close_end(receive);
    if (process_close(manager, id) != PROCESS_OK) {
      hal_halt();
    }
    return status;
  }
  // The new service has an empty inbox. The BSP still has IRQs disabled.
  if (direct_sample &&
      process_offer_service(manager, LUMIRA_CLOCK_SERVICE_ID, send) != PROCESS_OK) {
    hal_halt();
  }
  *out = id;
  *out_sample = receive;
  return PROCESS_OK;
}

static void
observe_instance(ProcessManager* manager, ProcessId id, IpcEndpoint* sample, ClockClient* client) {
  static const char k_start[] = "SERVICE:CLOCK:PID=";
  diag_value(k_start, sizeof k_start - 1, id);
  if (sample != NULL) {
    if (sample_instance(sample) != IPC_OK) {
      cancel_unresponsive(manager, id);
    }
  } else if (client->report != NULL) {
    observe_reports(manager, id, client);
  }
  ProcessInfo ended;
  if (process_wait(manager, id, SCHEDULER_NO_DEADLINE, &ended) != PROCESS_OK ||
      process_close(manager, id) != PROCESS_OK) {
    hal_halt();
  }
  static const char k_reaped[] = "SERVICE:CLOCK:REAPED=";
  diag_value(k_reaped, sizeof k_reaped - 1, id);
  static const char k_state[] = "SERVICE:CLOCK:EXIT_STATE=";
  diag_value(k_state, sizeof k_state - 1, (uint64_t)ended.state);
  if (ended.state == PROCESS_CANCELLED) {
    static const char k_handles[] = "SERVICE:CLOCK:CANCEL_HANDLES=";
    diag_value(k_handles, sizeof k_handles - 1, ended.handles_closed_on_exit);
  }
}

static IpcStatus sample_instance(IpcEndpoint* sample) {
  uint64_t minute;
  IpcStatus received = ipc_receive(sample, deadline_after(k_sample_ns), &minute);
  if (received == IPC_CORRUPT || received == IPC_INVALID_ARGUMENT) {
    hal_halt();
  }
  close_end(sample);
  if (received == IPC_OK) {
    static const char k_utc[] = "SERVICE:CLOCK:MINUTE=";
    diag_value(k_utc, sizeof k_utc - 1, minute);
  } else {
    static const char k_error[] = "SERVICE:CLOCK:SAMPLE_ERROR=";
    diag_value(k_error, sizeof k_error - 1, (uint64_t)received);
  }
  return received;
}

static void close_end(IpcEndpoint* endpoint) {
  if (endpoint != NULL && ipc_endpoint_close(endpoint) != IPC_OK) {
    hal_halt();
  }
}

static uint64_t deadline_after(uint64_t delay) {
  uint64_t now = monotonic_now();
  if (now >= SCHEDULER_NO_DEADLINE - delay) {
    hal_halt();
  }
  return now + delay;
}

static uint64_t monotonic_now(void) {
  uint64_t now;
  if (clock_now_ns(&now) != CLOCK_OK) {
    hal_halt();
  }
  return now;
}
