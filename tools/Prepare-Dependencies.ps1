# SPDX-License-Identifier: MIT
param([string]$QemuDirectory = 'C:/Program Files/qemu')
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$manifest = Get-Content -LiteralPath "$PSScriptRoot/dependencies.json" -Raw | ConvertFrom-Json
$cache = Join-Path $root 'build/temp'
$firmware = Join-Path $root 'build/firmware'
New-Item -ItemType Directory -Force -Path $cache, $firmware | Out-Null
$archive = Join-Path $cache 'limine-binary.zip'
if (!(Test-Path -LiteralPath $archive)) {
    Invoke-WebRequest -Uri $manifest.limine.url -OutFile $archive
}
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne $manifest.limine.sha256) {
    throw 'Limine archive SHA-256 mismatch. Remove the invalid cached archive and retry.'
}
# Always extract from the verified archive; do not trust stale extracted binaries.
$expanded = Join-Path $cache 'limine'
Expand-Archive -LiteralPath $archive -DestinationPath $expanded -Force
Copy-Item -LiteralPath "$expanded/limine-binary/BOOTX64.EFI" -Destination "$firmware/BOOTX64.EFI"
Copy-Item -LiteralPath "$expanded/limine-binary/LICENSE" -Destination "$firmware/Limine.LICENSE"
Copy-Item -LiteralPath "$expanded/limine-binary/3RDPARTY.md" -Destination "$firmware/Limine.3RDPARTY.md"
$records = @()
foreach ($name in 'edk2-x86_64-code.fd', 'edk2-i386-vars.fd') {
    $source = Join-Path $QemuDirectory "share/$name"
    if (!(Test-Path -LiteralPath $source)) { throw "QEMU firmware missing: $source" }
    $destination = Join-Path $firmware $name
    Copy-Item -LiteralPath $source -Destination $destination -Force
    $hash = (Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash
    if ((Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash -ne $hash) { throw 'Firmware copy mismatch.' }
    $records += @{ source = $source; sha256 = $hash; bytes = (Get-Item -LiteralPath $source).Length }
}
$records | ConvertTo-Json | Set-Content -LiteralPath "$firmware/provenance.json" -Encoding utf8
Copy-Item -LiteralPath "$QemuDirectory/share/edk2-licenses.txt" -Destination "$firmware/edk2-licenses.txt" -Force
Write-Host 'Limine 12.9.6 verified. QEMU EDK II firmware copied; VARS template is never passed writable to QEMU.'
