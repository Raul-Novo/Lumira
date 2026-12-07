# SPDX-License-Identifier: MIT
# Instrument hosted C tests only. Sanitizer runtimes never enter the kernel image.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$savedRuntimePath = $env:PATH
$savedAsanOptions = $env:ASAN_OPTIONS
Push-Location $root
try {
    . "$PSScriptRoot/Enter-Environment.ps1"
    $obj = 'build/obj/clang/Debug/sanitizers'
    $asm = 'build/asm/clang/Debug/sanitizers'
    $bin = 'build/bin/clang/Debug/sanitizers'
    $sym = 'build/symbols/clang/Debug/sanitizers'
    $logs = 'build/logs/clang/Debug/sanitizers'
    $font = 'build/temp/clang/Debug/sanitizers/font'
    New-Item -ItemType Directory -Force -Path $obj, $asm, $bin, $sym, $logs | Out-Null
    $resource = (& clang -print-resource-dir).Trim()
    if ($LASTEXITCODE -ne 0) { throw 'Cannot locate Clang runtime directory.' }
    $env:PATH = "$resource/lib/windows;$env:PATH"
    $env:ASAN_OPTIONS = 'detect_stack_use_after_return=1'
    & conda run --no-capture-output -n osdev python -B tools/pack_font.py "$font/ui_font_data.inc"
    if ($LASTEXITCODE -ne 0) { throw 'Cannot generate the sanitizer font tables.' }
    $flags = @('/nologo', '/TC', '/clang:-std=c23', '/W4', '/WX', '/utf-8', '/Od', '/Z7',
        '/fsanitize=address', '/clang:-fsanitize=undefined', '/clang:-fno-sanitize-recover=all',
        '/Iinclude', '/Ithird_party/limine', "/I$font")
    $sources = 'kernel/mm/pmm.c', 'kernel/mm/vmm.c', 'kernel/mm/vm_arena.c', 'kernel/mm/heap.c',
        'kernel/boot/image.c', 'kernel/loader/pe64.c', 'kernel/loader/user_pe.c', 'tests/user_pe_test.c',
        'tests/pmm_test.c', 'tests/vmm_test.c', 'tests/vm_arena_test.c', 'tests/heap_test.c',
        'kernel/time/civil_time.c', 'kernel/time/session_clock.c', 'tests/civil_time_test.c', 'kernel/graphics/desktop_calendar.c',
        'kernel/executive/native_call.c', 'kernel/executive/object_table.c', 'tests/native_call_test.c',
        'kernel/executive/ipc.c', 'kernel/executive/endpoint_inbox.c',
        'kernel/executive/service_bindings.c', 'tests/ipc_test.c',
        'kernel/boot/acpi.c', 'kernel/time/clock.c', 'kernel/time/clock_math.c', 'kernel/time/timer.c',
        'kernel/hal/x86_64/local_apic.c', 'tests/platform_clock_test.c', 'kernel/boot/validate.c',
        'kernel/boot/mp_validate.c', 'tests/boot_test.c', 'kernel/graphics/framebuffer.c',
        'tests/framebuffer_test.c', 'tests/desktop_test.c', 'kernel/graphics/desktop_session.c',
        'kernel/graphics/desktop.c', 'kernel/graphics/desktop_motion.c', 'kernel/graphics/desktop_launcher.c',
        'kernel/graphics/desktop_overview.c',
        'kernel/graphics/keyboard_es.c', 'kernel/graphics/wallpaper.c', 'kernel/hal/x86_64/ps2_decode.c',
        'kernel/graphics/text.c', 'kernel/runtime/utf8.c', 'tests/text_test.c'
    foreach ($source in $sources) {
        $name = [IO.Path]::GetFileNameWithoutExtension($source)
        & clang-cl @flags /c /FA "/Fo$obj/$name.obj" "/Fa$asm/$name.asm" $source 2>&1 |
            Tee-Object -FilePath "$logs/$name-build.log"
        if ($LASTEXITCODE -ne 0) { throw "Sanitized compilation failed: $source" }
    }
    $suites = [ordered]@{
        boot_test = @('validate', 'mp_validate', 'framebuffer')
        civil_time_test = @('civil_time', 'session_clock')
        native_call_test = @('native_call', 'object_table')
        ipc_test = @('ipc', 'endpoint_inbox', 'object_table', 'service_bindings')
        framebuffer_test = @('framebuffer', 'wallpaper')
        desktop_test = @('framebuffer', 'desktop', 'desktop_motion', 'desktop_session', 'desktop_launcher', 'desktop_calendar', 'desktop_overview', 'civil_time', 'keyboard_es', 'ps2_decode', 'text', 'utf8')
        text_test = @('framebuffer', 'text', 'utf8')
        pmm_test = @('pmm')
        vmm_test = @('pmm', 'vmm', 'image', 'pe64', 'vm_arena', 'vm_arena_test')
        user_pe_test = @('user_pe', 'pe64')
        heap_test = @('heap')
        platform_clock_test = @('acpi', 'clock', 'clock_math', 'timer', 'local_apic')
    }
    foreach ($test in $suites.Keys) {
        $objects = @($test) + $suites[$test] | ForEach-Object { "$obj/$_.obj" }
        & clang-cl /nologo /fsanitize=address /clang:-fsanitize=undefined @objects "/Fe$bin/$test.exe" /link /DEBUG /INCREMENTAL:NO "/PDB:$sym/$test.pdb" 2>&1 |
            Tee-Object -FilePath "$logs/$test-link.log"
        if ($LASTEXITCODE -ne 0) { throw "Sanitized link failed: $test" }
        & "$bin/$test.exe" 2>&1 | Tee-Object -FilePath "$logs/$test.log"
        if ($LASTEXITCODE -ne 0) { throw "ASan/UBSan test failed: $test" }
    }
    Write-Host 'PASS: hosted boot/MP/PMM/VMM/arena/heap/PE/native API/IPC/ACPI/clock/framebuffer/desktop/text tests with AddressSanitizer and UndefinedBehaviorSanitizer.'
} finally {
    $env:PATH = $savedRuntimePath
    $env:ASAN_OPTIONS = $savedAsanOptions
    Pop-Location
}
