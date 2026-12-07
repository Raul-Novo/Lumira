# SPDX-License-Identifier: MIT
# Dot-source from PowerShell 7 to retain the environment in the caller.
$ErrorActionPreference = 'Stop'
if ($env:VSCMD_ARG_TGT_ARCH -eq 'x64' -and (Get-Command nmake -ErrorAction SilentlyContinue)) {
    $env:PYTHONDONTWRITEBYTECODE = '1'
    return
}
$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio/Installer/vswhere.exe'
if (!(Test-Path -LiteralPath $vswhere)) { throw 'Visual Studio Installer/vswhere.exe is required.' }
$installation = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$installation) { throw 'Install Visual Studio C++ x64 Build Tools.' }
Import-Module (Join-Path $installation 'Common7/Tools/Microsoft.VisualStudio.DevShell.dll')
Enter-VsDevShell -VsInstallPath $installation -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64'
foreach ($tool in 'cl', 'link', 'ml64', 'nmake', 'conda') {
    if (!(Get-Command $tool -ErrorAction SilentlyContinue)) { throw "Required tool missing: $tool" }
}
$env:PYTHONDONTWRITEBYTECODE = '1'
