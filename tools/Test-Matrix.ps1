# SPDX-License-Identifier: MIT
# Explicit full verification, suitable for a provisioned Windows CI machine.
param([switch]$IncludeIntel)
$ErrorActionPreference = 'Stop'
foreach ($toolchain in 'msvc', 'clang') {
    foreach ($configuration in 'Debug', 'Release') {
        & "$PSScriptRoot/Build.ps1" -Target test -Toolchain $toolchain -Configuration $configuration
    }
}
& "$PSScriptRoot/Build.ps1" -Target analyze
& "$PSScriptRoot/Build.ps1" -Target sanitizers -Toolchain clang
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -MemoryMiB 128 -Smoke
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -MemoryMiB 512 -Smoke
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 8 -Smoke
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -MemoryMiB 512 -CpuCount 32 -Smoke -TimeoutSeconds 60
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Fault df
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -WithoutWallpaper
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -Resolution 1600x900
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -Resolution 1600x900 -ReducedMotion
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -Resolution 1600x900 -DesktopScale 150
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -Resolution 1600x900 -DesktopScale 200 -ReducedMotion
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 1 -Capture -Resolution 1600x900 -DesktopScale 0
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 2 -MemoryMiB 512 -Capture -DesktopScale 125
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 4 -Capture -DesktopScale 150
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -CpuCount 2 -Capture -Resolution 1600x900 -ClockRollover
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -Capture -ClockServiceProfile Exiting -ReducedMotion
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -Capture -ClockServiceProfile Stalled -ReducedMotion
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -Capture -ClockServiceProfile Legacy -ReducedMotion
& "$PSScriptRoot/Run-Qemu.ps1" -Variant 'msvc/Release' -Capture -ClockServiceProfile Absent -ClockRollover -ReducedMotion
if ($IncludeIntel) {
    $manufacturer = (Get-CimInstance Win32_Processor | Select-Object -First 1).Manufacturer
    if ($manufacturer -ne 'GenuineIntel') {
        Write-Host 'Intel variant skipped: this host is not an Intel CPU.'
    } else {
        if (!(Get-Command icx-cl -ErrorAction SilentlyContinue) -and (Get-Command Enable-Intel -ErrorAction SilentlyContinue)) {
            Enable-Intel | Out-Host
        }
        if (Get-Command icx-cl -ErrorAction SilentlyContinue) {
            & "$PSScriptRoot/Build.ps1" -Target test -Toolchain intel -Configuration Release
        } else { Write-Host 'Intel variant skipped: activate oneAPI with Enable-Intel.' }
    }
}
