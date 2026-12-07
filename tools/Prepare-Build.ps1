# SPDX-License-Identifier: MIT
param([Parameter(Mandatory)][ValidatePattern('^(msvc|clang|intel)/(Debug|Release)$')][string]$Variant)
$ErrorActionPreference = 'Stop'
foreach ($kind in 'obj', 'bin', 'asm', 'lib', 'symbols', 'images', 'logs', 'reports', 'temp') {
    New-Item -ItemType Directory -Force -Path "build/$kind/$Variant" | Out-Null
}
