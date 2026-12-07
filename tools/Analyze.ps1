# SPDX-License-Identifier: MIT
param([ValidatePattern('^(msvc|clang|intel)/(Debug|Release)$')][string]$Variant = 'msvc/Debug')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
& "$PSScriptRoot/Test-Style.ps1" -Variant $Variant
$sources = @(Get-ChildItem -LiteralPath "$root/kernel", "$root/tests", "$root/apps" -Filter '*.c' -Recurse)
$headers = @(Get-ChildItem -LiteralPath "$root/include", "$root/kernel", "$root/apps" -Filter '*.h' -Recurse)
foreach ($file in $sources + $headers) {
    & clang-format --dry-run --Werror $file.FullName
    if ($LASTEXITCODE -ne 0) { throw "Format check failed: $($file.FullName)" }
}
$database = Join-Path $root "build/reports/$Variant/analysis"
New-Item -ItemType Directory -Force -Path $database | Out-Null
$compiler = (Get-Command clang).Source
$optimization = if ($Variant.EndsWith('/Release')) { '-O2' } else { '-O0' }
$commands = foreach ($source in $sources) {
    [string[]]$freestanding = if ($source.FullName.StartsWith((Join-Path $root 'tests'))) { @() } else { @('-ffreestanding') }
    @{
        directory = $root
        file = $source.FullName
        arguments = @($compiler, '-std=c23', '--target=x86_64-pc-windows-msvc', '-fms-extensions',
            '-fsyntax-only', '-Wall', '-Wextra', '-Werror', '-fno-stack-protector',
            $optimization, "-I$root/include", "-I$root/build/temp/$Variant/font", '-isystem', "$root/third_party/limine", $source.FullName) + $freestanding
    }
}
$commands | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath "$database/compile_commands.json" -Encoding utf8
foreach ($source in $sources) {
    & clang-tidy -p $database --warnings-as-errors='*' $source.FullName
    if ($LASTEXITCODE -ne 0) { throw "Static analysis failed: $($source.FullName)" }
}
