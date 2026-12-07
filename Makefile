# SPDX-License-Identifier: MIT
# Microsoft NMAKE, executed from the repository root in an x64 developer shell.
!IFNDEF CONFIG
CONFIG=Debug
!ENDIF
!IFNDEF TOOLCHAIN
TOOLCHAIN=msvc
!ENDIF
!IF "$(CONFIG)" != "Debug" && "$(CONFIG)" != "Release"
!ERROR CONFIG must be Debug or Release
!ENDIF

!IF "$(TOOLCHAIN)" == "msvc"
CC=cl
STANDARD=/std:clatest
FREESTANDING=
!ELSEIF "$(TOOLCHAIN)" == "clang"
CC=clang-cl
STANDARD=/clang:-std=c23
FREESTANDING=/clang:-ffreestanding
!ELSEIF "$(TOOLCHAIN)" == "intel"
CC=icx-cl
STANDARD=/clang:-std=c23 /clang:-masm=intel
FREESTANDING=/Qfreestanding
!ELSE
!ERROR TOOLCHAIN must be msvc, clang or intel
!ENDIF

VARIANT=$(TOOLCHAIN)/$(CONFIG)
OBJ=build/obj/$(VARIANT)
BIN=build/bin/$(VARIANT)
ASM=build/asm/$(VARIANT)
SYM=build/symbols/$(VARIANT)
IMAGE=build/images/$(VARIANT)
FONT_INC=build/temp/$(VARIANT)/font/ui_font_data.inc
PYTHON=conda run --no-capture-output -n osdev python -B
COMMON=/nologo /TC $(STANDARD) /utf-8 /W4 /WX /Iinclude /Ithird_party/limine
CFLAGS=$(COMMON) /c /GS- /Zl /Oi /Z7 /FA $(FREESTANDING)
!IF "$(CONFIG)" == "Debug"
OPT=/Od
!ELSE
OPT=/O2
!ENDIF
CFLAGS=$(CFLAGS) $(OPT)
OBJECTS=$(OBJ)/main.obj $(OBJ)/diagnostic.obj $(OBJ)/physical_startup.obj $(OBJ)/pmm.obj $(OBJ)/cpu.obj $(OBJ)/breakpoint_probe.obj $(OBJ)/tables.obj $(OBJ)/exceptions.obj $(OBJ)/limine.obj $(OBJ)/validate.obj $(OBJ)/serial.obj $(OBJ)/entry.obj $(OBJ)/io.obj $(OBJ)/memory.obj
HEADERS=include/lumira/display.h include/lumira/boot.h include/lumira/hal.h include/lumira/kernel.h include/lumira/serial.h include/lumira/cpu.h include/lumira/diagnostic.h include/lumira/memory_map.h include/lumira/pmm.h kernel/core/startup.h kernel/core/breakpoint_probe.h kernel/core/address_windows.h kernel/arch/x86_64/cpu_internal.h kernel/boot/boot_internal.h third_party/limine/limine.h
OBJECTS=$(OBJECTS) $(OBJ)/vmm.obj $(OBJ)/paging.obj $(OBJ)/image.obj $(OBJ)/virtual_startup.obj $(OBJ)/user_startup.obj $(OBJ)/user_probe.obj
HEADERS=$(HEADERS) include/lumira/vmm.h include/lumira/kernel_image.h kernel/arch/x86_64/paging.h kernel/arch/x86_64/user_probe.h kernel/core/user_startup.h
OBJECTS=$(OBJECTS) $(OBJ)/pe64.obj $(OBJ)/user_pe.obj $(OBJ)/user_image.obj $(OBJ)/module_startup.obj $(OBJ)/native_probe.obj
HEADERS=$(HEADERS) include/lumira/user_image.h kernel/loader/pe64.h kernel/loader/user_pe.h kernel/core/module_startup.h kernel/core/native_probe.h
OBJECTS=$(OBJECTS) $(OBJ)/vm_arena.obj $(OBJ)/arena_startup.obj $(OBJ)/heap.obj $(OBJ)/heap_startup.obj
HEADERS=$(HEADERS) include/lumira/vm_arena.h include/lumira/heap.h
OBJECTS=$(OBJECTS) $(OBJ)/irq.obj $(OBJ)/apic_base.obj $(OBJ)/local_timer.obj $(OBJ)/timer_startup.obj
HEADERS=$(HEADERS) include/lumira/local_timer.h
OBJECTS=$(OBJECTS) $(OBJ)/acpi.obj $(OBJ)/hpet.obj $(OBJ)/clock.obj $(OBJ)/civil_time.obj $(OBJ)/clock_math.obj $(OBJ)/device_startup.obj $(OBJ)/clock_startup.obj $(OBJ)/clock_service_startup.obj
HEADERS=$(HEADERS) include/lumira/acpi.h include/lumira/bytes.h include/lumira/hpet.h include/lumira/clock.h include/lumira/civil_time.h include/lumira/clock_service.h kernel/time/clock_math.h kernel/core/clock_service_startup.h
OBJECTS=$(OBJECTS) $(OBJ)/session_clock.obj
HEADERS=$(HEADERS) include/lumira/session_clock.h
OBJECTS=$(OBJECTS) $(OBJ)/context.obj $(OBJ)/context_switch.obj $(OBJ)/context_probe.obj $(OBJ)/irq_state.obj $(OBJ)/scheduler.obj $(OBJ)/execution_startup.obj $(OBJ)/user_thread.obj $(OBJ)/process.obj $(OBJ)/native_call.obj $(OBJ)/object_table.obj $(OBJ)/native_event.obj $(OBJ)/ipc.obj $(OBJ)/native_ipc.obj
HEADERS=$(HEADERS) include/lumira/context.h include/lumira/irq_state.h include/lumira/scheduler.h include/lumira/user_thread.h include/lumira/process.h kernel/arch/x86_64/context_probe.h kernel/arch/x86_64/spinlock.h
OBJECTS=$(OBJECTS) $(OBJ)/timer.obj $(OBJ)/scheduler_wait.obj $(OBJ)/wait_probe.obj $(OBJ)/ap_wait_probe.obj $(OBJ)/event_probe.obj $(OBJ)/preemption_probe.obj $(OBJ)/ap_preemption_probe.obj $(OBJ)/preemption_state_probe.obj
HEADERS=$(HEADERS) include/lumira/timer.h kernel/executive/scheduler_internal.h kernel/core/wait_probe.h kernel/core/ap_wait_probe.h kernel/core/event_probe.h kernel/core/preemption_probe.h kernel/core/ap_preemption_probe.h kernel/arch/x86_64/preemption_state_probe.h
OBJECTS=$(OBJECTS) $(OBJ)/mp_validate.obj $(OBJ)/limine_ap.obj $(OBJ)/smp_startup.obj $(OBJ)/smp_tlb.obj $(OBJ)/smp_work.obj $(OBJ)/smp_execution_probe.obj $(OBJ)/smp_state.obj
HEADERS=$(HEADERS) kernel/core/smp_startup.h kernel/core/smp_tlb.h kernel/core/smp_work.h kernel/core/smp_execution_probe.h kernel/arch/x86_64/smp_state.h
OBJECTS=$(OBJECTS) $(OBJ)/local_apic.obj
HEADERS=$(HEADERS) include/lumira/local_apic.h kernel/hal/x86_64/apic_registers.h
OBJECTS=$(OBJECTS) $(OBJ)/framebuffer.obj $(OBJ)/framebuffer_startup.obj $(OBJ)/framebuffer_flush.obj $(OBJ)/desktop.obj $(OBJ)/desktop_calendar.obj $(OBJ)/desktop_overview.obj $(OBJ)/cpu_identity.obj
HEADERS=$(HEADERS) include/lumira/framebuffer.h kernel/graphics/desktop.h kernel/graphics/desktop_calendar.h kernel/graphics/desktop_overview.h
HEADERS=$(HEADERS) include/lumira/native_calls.h include/lumira/user_service.h kernel/executive/native_call.h kernel/executive/object_table.h include/lumira/ipc.h
OBJECTS=$(OBJECTS) $(OBJ)/endpoint_inbox.obj $(OBJ)/service_bindings.obj
HEADERS=$(HEADERS) kernel/executive/endpoint_inbox.h kernel/executive/service_bindings.h
OBJECTS=$(OBJECTS) $(OBJ)/text.obj $(OBJ)/utf8.obj $(OBJ)/desktop_motion.obj $(OBJ)/desktop_launcher.obj $(OBJ)/keyboard_es.obj
HEADERS=$(HEADERS) kernel/graphics/text.h include/lumira/utf8.h kernel/graphics/desktop_motion.h kernel/graphics/desktop_launcher.h kernel/graphics/keyboard_es.h
OBJECTS=$(OBJECTS) $(OBJ)/wallpaper.obj $(OBJ)/wallpaper_startup.obj
HEADERS=$(HEADERS) kernel/graphics/wallpaper.h
OBJECTS=$(OBJECTS) $(OBJ)/platform_startup.obj $(OBJ)/input_startup.obj $(OBJ)/io_apic.obj $(OBJ)/desktop_startup.obj $(OBJ)/desktop_session.obj $(OBJ)/ps2.obj $(OBJ)/ps2_decode.obj
HEADERS=$(HEADERS) include/lumira/input.h include/lumira/ps2.h include/lumira/io_apic.h kernel/core/input_startup.h kernel/arch/x86_64/framebuffer.h kernel/graphics/desktop_session.h kernel/graphics/rect.h kernel/hal/x86_64/ps2_decode.h

all: image

prepare:
	pwsh -NoProfile -File tools/Prepare-Build.ps1 -Variant $(VARIANT)

$(OBJ)/main.obj: kernel/core/main.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/main.asm kernel/core/main.c
$(OBJ)/diagnostic.obj: kernel/core/diagnostic.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/diagnostic.asm kernel/core/diagnostic.c
$(OBJ)/physical_startup.obj: kernel/core/physical_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/physical_startup.asm kernel/core/physical_startup.c
$(OBJ)/pmm.obj: kernel/mm/pmm.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/pmm.asm kernel/mm/pmm.c
$(OBJ)/framebuffer.obj: kernel/graphics/framebuffer.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/framebuffer.asm kernel/graphics/framebuffer.c
$(FONT_INC): tools/pack_font.py tools/requirements-font.txt assets/fonts/inter/Inter-Regular.ttf
	$(PYTHON) tools/pack_font.py $(FONT_INC)
$(OBJ)/text.obj: kernel/graphics/text.c $(HEADERS) $(FONT_INC) Makefile
	$(CC) $(CFLAGS) /Ibuild/temp/$(VARIANT)/font /Fo$@ /Fa$(ASM)/text.asm kernel/graphics/text.c
$(OBJ)/utf8.obj: kernel/runtime/utf8.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/utf8.asm kernel/runtime/utf8.c
$(OBJ)/desktop_launcher.obj: kernel/graphics/desktop_launcher.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_launcher.asm kernel/graphics/desktop_launcher.c
$(OBJ)/keyboard_es.obj: kernel/graphics/keyboard_es.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/keyboard_es.asm kernel/graphics/keyboard_es.c
$(OBJ)/desktop_motion.obj: kernel/graphics/desktop_motion.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_motion.asm kernel/graphics/desktop_motion.c
$(OBJ)/desktop_calendar.obj: kernel/graphics/desktop_calendar.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_calendar.asm kernel/graphics/desktop_calendar.c
$(OBJ)/desktop_overview.obj: kernel/graphics/desktop_overview.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_overview.asm kernel/graphics/desktop_overview.c
$(OBJ)/desktop.obj: kernel/graphics/desktop.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop.asm kernel/graphics/desktop.c
$(OBJ)/wallpaper.obj: kernel/graphics/wallpaper.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/wallpaper.asm kernel/graphics/wallpaper.c
$(OBJ)/wallpaper_startup.obj: kernel/core/wallpaper_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/wallpaper_startup.asm kernel/core/wallpaper_startup.c
$(OBJ)/io_apic.obj: kernel/hal/x86_64/io_apic.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/io_apic.asm kernel/hal/x86_64/io_apic.c
$(OBJ)/input_startup.obj: kernel/core/input_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/input_startup.asm kernel/core/input_startup.c
$(OBJ)/platform_startup.obj: kernel/core/platform_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/platform_startup.asm kernel/core/platform_startup.c
$(OBJ)/desktop_startup.obj: kernel/core/desktop_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_startup.asm kernel/core/desktop_startup.c
$(OBJ)/desktop_session.obj: kernel/graphics/desktop_session.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/desktop_session.asm kernel/graphics/desktop_session.c
$(OBJ)/ps2.obj: kernel/hal/x86_64/ps2.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/ps2.asm kernel/hal/x86_64/ps2.c
$(OBJ)/ps2_decode.obj: kernel/hal/x86_64/ps2_decode.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/ps2_decode.asm kernel/hal/x86_64/ps2_decode.c
$(OBJ)/framebuffer_startup.obj: kernel/core/framebuffer_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/framebuffer_startup.asm kernel/core/framebuffer_startup.c
$(OBJ)/framebuffer_flush.obj: kernel/arch/x86_64/framebuffer.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/framebuffer_flush.lst kernel/arch/x86_64/framebuffer.asm
$(OBJ)/vmm.obj: kernel/mm/vmm.c kernel/runtime/bytes.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/vmm.asm kernel/mm/vmm.c
$(OBJ)/image.obj: kernel/boot/image.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/image.asm kernel/boot/image.c
$(OBJ)/pe64.obj: kernel/loader/pe64.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/pe64.asm kernel/loader/pe64.c
$(OBJ)/user_pe.obj: kernel/loader/user_pe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/user_pe.asm kernel/loader/user_pe.c
$(OBJ)/user_image.obj: kernel/loader/user_image.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/user_image.asm kernel/loader/user_image.c
$(OBJ)/module_startup.obj: kernel/core/module_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/module_startup.asm kernel/core/module_startup.c
$(OBJ)/native_probe.obj: kernel/core/native_probe.c apps/native_probe/protocol.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/native_probe.asm kernel/core/native_probe.c
$(OBJ)/virtual_startup.obj: kernel/core/virtual_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/virtual_startup.asm kernel/core/virtual_startup.c
$(OBJ)/paging.obj: kernel/arch/x86_64/paging.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/paging.lst kernel/arch/x86_64/paging.asm
$(OBJ)/vm_arena.obj: kernel/mm/vm_arena.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/vm_arena.asm kernel/mm/vm_arena.c
$(OBJ)/arena_startup.obj: kernel/core/arena_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/arena_startup.asm kernel/core/arena_startup.c
$(OBJ)/heap.obj: kernel/mm/heap.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/heap.asm kernel/mm/heap.c
$(OBJ)/heap_startup.obj: kernel/core/heap_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/heap_startup.asm kernel/core/heap_startup.c
$(OBJ)/cpu.obj: kernel/arch/x86_64/cpu.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/cpu.asm kernel/arch/x86_64/cpu.c
$(OBJ)/cpu_identity.obj: kernel/arch/x86_64/identity.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/cpu_identity.lst kernel/arch/x86_64/identity.asm
$(OBJ)/tables.obj: kernel/arch/x86_64/tables.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/tables.lst kernel/arch/x86_64/tables.asm
$(OBJ)/breakpoint_probe.obj: kernel/core/breakpoint_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/breakpoint_probe.asm kernel/core/breakpoint_probe.c
$(OBJ)/exceptions.obj: kernel/arch/x86_64/exceptions.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/exceptions.lst kernel/arch/x86_64/exceptions.asm
$(OBJ)/user_startup.obj: kernel/core/user_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/user_startup.asm kernel/core/user_startup.c
$(OBJ)/user_probe.obj: kernel/arch/x86_64/user_probe.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/user_probe.lst kernel/arch/x86_64/user_probe.asm
$(OBJ)/irq.obj: kernel/arch/x86_64/irq.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/irq.lst kernel/arch/x86_64/irq.asm
$(OBJ)/apic_base.obj: kernel/hal/x86_64/apic_base.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/apic_base.lst kernel/hal/x86_64/apic_base.asm
$(OBJ)/local_timer.obj: kernel/hal/x86_64/local_timer.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/local_timer.asm kernel/hal/x86_64/local_timer.c
$(OBJ)/local_apic.obj: kernel/hal/x86_64/local_apic.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/local_apic.asm kernel/hal/x86_64/local_apic.c
$(OBJ)/timer_startup.obj: kernel/core/timer_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/timer_startup.asm kernel/core/timer_startup.c
$(OBJ)/acpi.obj: kernel/boot/acpi.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/acpi.asm kernel/boot/acpi.c
$(OBJ)/hpet.obj: kernel/hal/x86_64/hpet.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/hpet.asm kernel/hal/x86_64/hpet.c
$(OBJ)/civil_time.obj: kernel/time/civil_time.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/civil_time.asm kernel/time/civil_time.c
$(OBJ)/session_clock.obj: kernel/time/session_clock.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/session_clock.asm kernel/time/session_clock.c
$(OBJ)/clock.obj: kernel/time/clock.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock.asm kernel/time/clock.c
$(OBJ)/clock_math.obj: kernel/time/clock_math.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock_math.asm kernel/time/clock_math.c
$(OBJ)/timer.obj: kernel/time/timer.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/timer.asm kernel/time/timer.c
$(OBJ)/device_startup.obj: kernel/core/device_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/device_startup.asm kernel/core/device_startup.c
$(OBJ)/clock_startup.obj: kernel/core/clock_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock_startup.asm kernel/core/clock_startup.c
$(OBJ)/clock_service_startup.obj: kernel/core/clock_service_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock_service_startup.asm kernel/core/clock_service_startup.c
$(OBJ)/context.obj: kernel/arch/x86_64/context.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/context.asm kernel/arch/x86_64/context.c
$(OBJ)/context_switch.obj: kernel/arch/x86_64/context_switch.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/context_switch.lst kernel/arch/x86_64/context_switch.asm
$(OBJ)/context_probe.obj: kernel/arch/x86_64/context_probe.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/context_probe.lst kernel/arch/x86_64/context_probe.asm
$(OBJ)/preemption_state_probe.obj: kernel/arch/x86_64/preemption_state_probe.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/preemption_state_probe.lst kernel/arch/x86_64/preemption_state_probe.asm
$(OBJ)/irq_state.obj: kernel/arch/x86_64/irq_state.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/irq_state.lst kernel/arch/x86_64/irq_state.asm
$(OBJ)/object_table.obj: kernel/executive/object_table.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/object_table.asm kernel/executive/object_table.c
$(OBJ)/ipc.obj: kernel/executive/ipc.c kernel/runtime/bytes.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/ipc.asm kernel/executive/ipc.c
$(OBJ)/native_ipc.obj: kernel/executive/native_ipc.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/native_ipc.asm kernel/executive/native_ipc.c
$(OBJ)/endpoint_inbox.obj: kernel/executive/endpoint_inbox.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/endpoint_inbox.asm kernel/executive/endpoint_inbox.c
$(OBJ)/service_bindings.obj: kernel/executive/service_bindings.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/service_bindings.asm kernel/executive/service_bindings.c
$(OBJ)/native_event.obj: kernel/executive/native_event.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/native_event.asm kernel/executive/native_event.c
$(OBJ)/native_call.obj: kernel/executive/native_call.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/native_call.asm kernel/executive/native_call.c
$(OBJ)/process.obj: kernel/executive/process.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/process.asm kernel/executive/process.c
$(OBJ)/user_thread.obj: kernel/executive/user_thread.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/user_thread.asm kernel/executive/user_thread.c
$(OBJ)/scheduler.obj: kernel/executive/scheduler.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/scheduler.asm kernel/executive/scheduler.c
$(OBJ)/scheduler_wait.obj: kernel/executive/scheduler_wait.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/scheduler_wait.asm kernel/executive/scheduler_wait.c
$(OBJ)/execution_startup.obj: kernel/core/execution_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/execution_startup.asm kernel/core/execution_startup.c
$(OBJ)/wait_probe.obj: kernel/core/wait_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/wait_probe.asm kernel/core/wait_probe.c

$(OBJ)/event_probe.obj: kernel/core/event_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/event_probe.asm kernel/core/event_probe.c
$(OBJ)/ap_wait_probe.obj: kernel/core/ap_wait_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/ap_wait_probe.asm kernel/core/ap_wait_probe.c
$(OBJ)/preemption_probe.obj: kernel/core/preemption_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/preemption_probe.asm kernel/core/preemption_probe.c

$(OBJ)/ap_preemption_probe.obj: kernel/core/ap_preemption_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/ap_preemption_probe.asm kernel/core/ap_preemption_probe.c
$(OBJ)/limine.obj: kernel/boot/limine.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/limine.asm kernel/boot/limine.c
$(OBJ)/mp_validate.obj: kernel/boot/mp_validate.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/mp_validate.asm kernel/boot/mp_validate.c
$(OBJ)/limine_ap.obj: kernel/boot/limine_ap.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/limine_ap.lst kernel/boot/limine_ap.asm
$(OBJ)/smp_startup.obj: kernel/core/smp_startup.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/smp_startup.asm kernel/core/smp_startup.c

$(OBJ)/smp_tlb.obj: kernel/core/smp_tlb.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/smp_tlb.asm kernel/core/smp_tlb.c

$(OBJ)/smp_work.obj: kernel/core/smp_work.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/smp_work.asm kernel/core/smp_work.c

$(OBJ)/smp_execution_probe.obj: kernel/core/smp_execution_probe.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/smp_execution_probe.asm kernel/core/smp_execution_probe.c
$(OBJ)/smp_state.obj: kernel/arch/x86_64/smp_state.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/smp_state.lst kernel/arch/x86_64/smp_state.asm
$(OBJ)/validate.obj: kernel/boot/validate.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/validate.asm kernel/boot/validate.c
$(OBJ)/serial.obj: kernel/hal/x86_64/serial.c $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/serial.asm kernel/hal/x86_64/serial.c
$(OBJ)/entry.obj: kernel/arch/x86_64/entry.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/entry.lst kernel/arch/x86_64/entry.asm
$(OBJ)/io.obj: kernel/hal/x86_64/io.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/io.lst kernel/hal/x86_64/io.asm
$(OBJ)/memory.obj: kernel/runtime/memory.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/memory.lst kernel/runtime/memory.asm

$(BIN)/lumira.exe: $(OBJECTS)
	link /nologo /WX /MACHINE:X64 /SUBSYSTEM:NATIVE /ENTRY:lumira_entry /NODEFAULTLIB /BASE:0xffffffff80000000 /FIXED /DYNAMICBASE:NO /NXCOMPAT /INCREMENTAL:NO /DEBUG:FULL /OPT:REF /OPT:ICF /PDB:$(SYM)/lumira.pdb /MAP:$(SYM)/lumira.map /OUT:$@ $(OBJECTS)

$(OBJ)/native_app_main.obj: apps/native_probe/main.c apps/native_probe/protocol.h include/lumira/native_calls.h Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/native_app_main.asm apps/native_probe/main.c
$(OBJ)/native_app_entry.obj: apps/native_probe/entry.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/native_app_entry.lst apps/native_probe/entry.asm
$(OBJ)/native_app_calls.obj: apps/runtime/x86_64/native_calls.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/native_app_calls.lst apps/runtime/x86_64/native_calls.asm
NATIVE_APP_OBJECTS=$(OBJ)/native_app_entry.obj $(OBJ)/native_app_main.obj $(OBJ)/native_app_calls.obj
$(BIN)/native-probe.exe: $(NATIVE_APP_OBJECTS)
	link /nologo /WX /MACHINE:X64 /SUBSYSTEM:NATIVE /ENTRY:lumira_user_start /NODEFAULTLIB /BASE:0x140000000 /FIXED /DYNAMICBASE:NO /HIGHENTROPYVA:NO /NXCOMPAT /STACK:65536,65536 /INCREMENTAL:NO /DEBUG:FULL /PDB:$(SYM)/native-probe.pdb /MAP:$(SYM)/native-probe.map /OUT:$@ $(NATIVE_APP_OBJECTS)

SESSION_APP_RUNTIME=$(OBJ)/session_app_entry.obj $(OBJ)/native_app_calls.obj
SESSION_APP_LINK=/nologo /WX /MACHINE:X64 /SUBSYSTEM:NATIVE /ENTRY:lumira_user_start /NODEFAULTLIB /BASE:0x140000000 /FIXED /DYNAMICBASE:NO /HIGHENTROPYVA:NO /NXCOMPAT /STACK:65536,65536 /INCREMENTAL:NO /DEBUG:FULL /OPT:REF
CLOCK_APP_SHARED=$(SESSION_APP_RUNTIME) $(OBJ)/civil_time.obj $(OBJ)/memory.obj
$(OBJ)/session_app_entry.obj: apps/runtime/x86_64/entry.asm Makefile
	ml64 /nologo /c /Zi /Fo$@ /Fl$(ASM)/session_app_entry.lst apps/runtime/x86_64/entry.asm
$(OBJ)/clock_app_main.obj: apps/clock_service/main.c apps/runtime/entry.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock_app_main.asm apps/clock_service/main.c
$(OBJ)/clock_app_exit.obj: apps/clock_service/main.c apps/runtime/entry.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /DLUMIRA_CLOCK_SERVICE_EXIT_TEST /Fo$@ /Fa$(ASM)/clock_app_exit.asm apps/clock_service/main.c
$(OBJ)/clock_app_stall.obj: apps/clock_service/main.c apps/runtime/entry.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /DLUMIRA_CLOCK_SERVICE_STALL_TEST /Fo$@ /Fa$(ASM)/clock_app_stall.asm apps/clock_service/main.c
$(BIN)/clock-service.exe: $(OBJ)/clock_app_main.obj $(CLOCK_APP_SHARED)
	link $(SESSION_APP_LINK) /PDB:$(SYM)/clock-service.pdb /MAP:$(SYM)/clock-service.map /OUT:$@ $(OBJ)/clock_app_main.obj $(CLOCK_APP_SHARED)
$(BIN)/clock-service-exit.exe: $(OBJ)/clock_app_exit.obj $(CLOCK_APP_SHARED)
	link $(SESSION_APP_LINK) /PDB:$(SYM)/clock-service-exit.pdb /MAP:$(SYM)/clock-service-exit.map /OUT:$@ $(OBJ)/clock_app_exit.obj $(CLOCK_APP_SHARED)
$(BIN)/clock-service-stall.exe: $(OBJ)/clock_app_stall.obj $(CLOCK_APP_SHARED)
	link $(SESSION_APP_LINK) /PDB:$(SYM)/clock-service-stall.pdb /MAP:$(SYM)/clock-service-stall.map /OUT:$@ $(OBJ)/clock_app_stall.obj $(CLOCK_APP_SHARED)
$(OBJ)/clock_client_main.obj: apps/clock_client/main.c apps/runtime/entry.h $(HEADERS) Makefile
	$(CC) $(CFLAGS) /Fo$@ /Fa$(ASM)/clock_client_main.asm apps/clock_client/main.c
$(BIN)/clock-client.exe: $(OBJ)/clock_client_main.obj $(SESSION_APP_RUNTIME)
	link $(SESSION_APP_LINK) /PDB:$(SYM)/clock-client.pdb /MAP:$(SYM)/clock-client.map /OUT:$@ $(OBJ)/clock_client_main.obj $(SESSION_APP_RUNTIME)

kernel: prepare $(BIN)/lumira.exe
	$(PYTHON) tools/verify_pe.py $(BIN)/lumira.exe --report build/reports/$(VARIANT)/pe.json

dependencies:
	pwsh -NoProfile -File tools/Prepare-Dependencies.ps1

!IFNDEF WALLPAPER
WALLPAPER=1
!ENDIF

CLOCK_MODULES=--clock-service $(BIN)/clock-service.exe --clock-client $(BIN)/clock-client.exe
image: kernel dependencies $(BIN)/native-probe.exe $(BIN)/clock-service.exe $(BIN)/clock-service-exit.exe $(BIN)/clock-service-stall.exe $(BIN)/clock-client.exe
!IF "$(WALLPAPER)" == "1"
	$(PYTHON) tools/stage_resources.py $(IMAGE)/root
	pwsh -NoProfile -File tools/Pack-Wallpaper.ps1 -StagedRoot $(IMAGE)/root -Output $(IMAGE)/wallpaper.bgr
	$(PYTHON) tools/make_image.py --kernel $(BIN)/lumira.exe --output $(IMAGE)/lumira.img $(CLOCK_MODULES) --wallpaper $(IMAGE)/wallpaper.bgr
!ELSEIF "$(WALLPAPER)" == "0"
	$(PYTHON) tools/make_image.py --kernel $(BIN)/lumira.exe --output $(IMAGE)/lumira.img $(CLOCK_MODULES)
!ELSE
!ERROR WALLPAPER must be 0 or 1.
!ENDIF

test: image
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/ipc_test.obj /FA /Fa$(ASM)/ipc_test.asm tests/ipc_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/ipc_test.exe /PDB:$(SYM)/ipc_test.pdb /DEBUG $(OBJ)/ipc_test.obj $(OBJ)/ipc.obj $(OBJ)/endpoint_inbox.obj $(OBJ)/object_table.obj $(OBJ)/service_bindings.obj
	"$(BIN)/ipc_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/native_call_test.obj /FA /Fa$(ASM)/native_call_test.asm tests/native_call_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/native_call_test.exe /PDB:$(SYM)/native_call_test.pdb /DEBUG $(OBJ)/native_call_test.obj $(OBJ)/native_call.obj $(OBJ)/object_table.obj
	"$(BIN)/native_call_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/user_pe_test.obj /FA /Fa$(ASM)/user_pe_test.asm tests/user_pe_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/user_pe_test.exe /PDB:$(SYM)/user_pe_test.pdb /DEBUG $(OBJ)/user_pe_test.obj $(OBJ)/user_pe.obj $(OBJ)/pe64.obj
	"$(BIN)/user_pe_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/boot_test.obj /FA /Fa$(ASM)/boot_test.asm tests/boot_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/boot_test.exe /PDB:$(SYM)/boot_test.pdb /DEBUG $(OBJ)/boot_test.obj $(OBJ)/validate.obj $(OBJ)/mp_validate.obj $(OBJ)/framebuffer.obj
	"$(BIN)/boot_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/civil_time_test.obj /FA /Fa$(ASM)/civil_time_test.asm tests/civil_time_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/civil_time_test.exe /PDB:$(SYM)/civil_time_test.pdb /DEBUG $(OBJ)/civil_time_test.obj $(OBJ)/civil_time.obj $(OBJ)/session_clock.obj
	"$(BIN)/civil_time_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/framebuffer_test.obj /FA /Fa$(ASM)/framebuffer_test.asm tests/framebuffer_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/framebuffer_test.exe /PDB:$(SYM)/framebuffer_test.pdb /DEBUG $(OBJ)/framebuffer_test.obj $(OBJ)/framebuffer.obj $(OBJ)/wallpaper.obj
	"$(BIN)/framebuffer_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/desktop_test.obj /FA /Fa$(ASM)/desktop_test.asm tests/desktop_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/desktop_test.exe /PDB:$(SYM)/desktop_test.pdb /DEBUG $(OBJ)/desktop_test.obj $(OBJ)/desktop_session.obj $(OBJ)/desktop.obj $(OBJ)/desktop_motion.obj $(OBJ)/desktop_calendar.obj $(OBJ)/desktop_overview.obj $(OBJ)/civil_time.obj $(OBJ)/desktop_launcher.obj $(OBJ)/keyboard_es.obj $(OBJ)/framebuffer.obj $(OBJ)/ps2_decode.obj $(OBJ)/text.obj $(OBJ)/utf8.obj
	"$(BIN)/desktop_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/text_test.obj /FA /Fa$(ASM)/text_test.asm tests/text_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/text_test.exe /PDB:$(SYM)/text_test.pdb /DEBUG $(OBJ)/text_test.obj $(OBJ)/text.obj $(OBJ)/utf8.obj $(OBJ)/framebuffer.obj
	"$(BIN)/text_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/pmm_test.obj /FA /Fa$(ASM)/pmm_test.asm tests/pmm_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/pmm_test.exe /PDB:$(SYM)/pmm_test.pdb /DEBUG $(OBJ)/pmm_test.obj $(OBJ)/pmm.obj
	"$(BIN)/pmm_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/vmm_test.obj /FA /Fa$(ASM)/vmm_test.asm tests/vmm_test.c
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/vm_arena_test.obj /FA /Fa$(ASM)/vm_arena_test.asm tests/vm_arena_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/vmm_test.exe /PDB:$(SYM)/vmm_test.pdb /DEBUG $(OBJ)/vmm_test.obj $(OBJ)/vm_arena_test.obj $(OBJ)/vmm.obj $(OBJ)/pmm.obj $(OBJ)/image.obj $(OBJ)/pe64.obj $(OBJ)/vm_arena.obj
	"$(BIN)/vmm_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/heap_test.obj /FA /Fa$(ASM)/heap_test.asm tests/heap_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/heap_test.exe /PDB:$(SYM)/heap_test.pdb /DEBUG $(OBJ)/heap_test.obj $(OBJ)/heap.obj
	"$(BIN)/heap_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/platform_clock_test.obj /FA /Fa$(ASM)/platform_clock_test.asm tests/platform_clock_test.c
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/platform_clock_test.exe /PDB:$(SYM)/platform_clock_test.pdb /DEBUG $(OBJ)/platform_clock_test.obj $(OBJ)/acpi.obj $(OBJ)/clock.obj $(OBJ)/clock_math.obj $(OBJ)/timer.obj $(OBJ)/local_apic.obj
	"$(BIN)/platform_clock_test.exe"
	$(CC) $(COMMON) $(OPT) /c /Z7 /Fo$(OBJ)/runtime_test.obj /FA /Fa$(ASM)/runtime_test.asm tests/runtime_test.c
	ml64 /nologo /c /Zi /DLUMIRA_RUNTIME_TEST /Fo$(OBJ)/memory_test.obj /Fl$(ASM)/memory_test.lst kernel/runtime/memory.asm
	link /nologo /WX /INCREMENTAL:NO /SUBSYSTEM:CONSOLE /OUT:$(BIN)/runtime_test.exe /PDB:$(SYM)/runtime_test.pdb /DEBUG $(OBJ)/runtime_test.obj $(OBJ)/memory_test.obj
	"$(BIN)/runtime_test.exe"
	$(PYTHON) tests/test_image.py --kernel $(BIN)/lumira.exe
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Smoke
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault ud2
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault bp
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault pf
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault df
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault ro
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault nx
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault unmap
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault guard-low
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -Fault guard-high
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -CpuCount 2 -Smoke
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT) -CpuCount 4 -Smoke

run: image
	pwsh -NoProfile -File tools/Run-Qemu.ps1 -Variant $(VARIANT)

analyze: prepare $(FONT_INC)
	pwsh -NoProfile -File tools/Analyze.ps1 -Variant $(VARIANT)

sanitizers:
	pwsh -NoProfile -File tools/Test-MemorySanitizers.ps1

clean:
	pwsh -NoProfile -File tools/Clean.ps1 -Variant $(VARIANT)
