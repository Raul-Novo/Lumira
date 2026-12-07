# SPDX-License-Identifier: MIT
# Verify type/value naming stays enforced with LLVM's incomplete-record fallback.
param([ValidatePattern('^(msvc|clang|intel)/(Debug|Release)$')][string]$Variant = 'msvc/Debug')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$directory = Join-Path $root "build/temp/$Variant/style"
New-Item -ItemType Directory -Force -Path $directory | Out-Null
$cases = @(
    @{ Name = 'valid'; Pass = $true; Code = 'typedef struct OpaqueState OpaqueState; int valid_name(int value) { int result = value; goto done; done: return result; }' },
    @{ Name = 'opaque'; Pass = $false; Code = 'typedef struct bad_tag BadTag;' },
    @{ Name = 'record'; Pass = $false; Code = 'typedef struct bad_tag { int field; } BadTag;' },
    @{ Name = 'function'; Pass = $false; Code = 'int BadFunction(void) { return 0; }' },
    @{ Name = 'parameter'; Pass = $false; Code = 'int function(int BadParameter) { return BadParameter; }' },
    @{ Name = 'variable'; Pass = $false; Code = 'int function(void) { int BadVariable = 0; return BadVariable; }' },
    @{ Name = 'member'; Pass = $false; Code = 'typedef struct Value { int BadMember; } Value;' },
    @{ Name = 'global'; Pass = $false; Code = 'int BadGlobal;' }
)
foreach ($case in $cases) {
    $file = Join-Path $directory "$($case.Name).c"
    $case.Code | Set-Content -LiteralPath $file -Encoding utf8
    $diagnostics = & clang-tidy --checks='-*,readability-identifier-naming' --warnings-as-errors='*' $file -- -std=c23 2>&1
    $passed = $LASTEXITCODE -eq 0
    Set-Content -LiteralPath "$file.log" -Value ($diagnostics -join [Environment]::NewLine) -Encoding utf8
    if ($passed -ne $case.Pass -or (!$case.Pass -and "$diagnostics" -notmatch 'invalid case style')) {
        throw "Naming regression in $file. Inspect $file.log"
    }
}
Write-Host "PASS: naming policy ($($cases.Count) probes, including opaque structs)."
