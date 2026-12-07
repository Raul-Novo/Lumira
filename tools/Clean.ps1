# SPDX-License-Identifier: MIT
param([Parameter(Mandatory)][ValidatePattern('^(msvc|clang|intel)/(Debug|Release)$')][string]$Variant)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path (Split-Path $PSScriptRoot -Parent) 'build'))
foreach ($kind in 'obj', 'bin', 'asm', 'lib', 'symbols', 'images', 'logs', 'reports', 'temp') {
    $target = [IO.Path]::GetFullPath((Join-Path $root "$kind/$Variant"))
    if (!$target.StartsWith($root + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Refusing to clean outside build: $target"
    }
    if (Test-Path -LiteralPath $target) { Remove-Item -LiteralPath $target -Recurse -Force }
}
