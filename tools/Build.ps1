# SPDX-License-Identifier: MIT
param(
    [ValidateSet('all', 'kernel', 'image', 'test', 'run', 'analyze', 'sanitizers', 'clean')][string]$Target = 'all',
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [ValidateSet('msvc', 'clang', 'intel')][string]$Toolchain = 'msvc'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Push-Location $root
try {
    . "$PSScriptRoot/Enter-Environment.ps1"
    if ($Toolchain -eq 'intel' -and !(Get-Command icx-cl -ErrorAction SilentlyContinue)) {
        if (Get-Command Enable-Intel -ErrorAction SilentlyContinue) { Enable-Intel | Out-Host }
        if (!(Get-Command icx-cl -ErrorAction SilentlyContinue)) { throw 'Activate Intel with Enable-Intel first.' }
    }
    & "$PSScriptRoot/Prepare-Build.ps1" -Variant "$Toolchain/$Configuration"
    if ($Target -eq 'clean') {
        & nmake /nologo /F Makefile "CONFIG=$Configuration" "TOOLCHAIN=$Toolchain" $Target
    } else {
        $log = "build/logs/$Toolchain/$Configuration/build-$Target.log"
        & nmake /nologo /F Makefile "CONFIG=$Configuration" "TOOLCHAIN=$Toolchain" $Target 2>&1 | Tee-Object -FilePath $log
    }
    if ($LASTEXITCODE -ne 0) { throw "NMAKE failed with exit code $LASTEXITCODE." }
} finally { Pop-Location }
