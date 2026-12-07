# SPDX-License-Identifier: MIT
param(
    [Parameter(Mandatory)][string]$StagedRoot,
    [Parameter(Mandatory)][string]$Output
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'build'
$staged = [IO.Path]::GetFullPath($StagedRoot)
$destination = [IO.Path]::GetFullPath($Output)
foreach ($path in $staged, $destination) {
    $relative = [IO.Path]::GetRelativePath($build, $path)
    if ($relative -eq '.' -or $relative -eq '..' -or $relative.StartsWith('..\') -or
        [IO.Path]::IsPathRooted($relative)) {
        throw "Build resource path must stay under build/: $path"
    }
}
$manifest = Get-Content -LiteralPath "$root/assets/resources.json" -Raw | ConvertFrom-Json
$entry = @($manifest.resources | Where-Object source -eq 'assets/wallpapers/Default.png')
if ($manifest.version -ne 1 -or $entry.Count -ne 1) { throw 'Missing wallpaper declaration.' }
$source = Join-Path $staged $entry[0].destination
if ((Get-FileHash -LiteralPath $source -Algorithm SHA256).Hash -ne $entry[0].sha256) {
    throw 'Staged wallpaper differs from the declared asset.'
}

Add-Type -AssemblyName System.Drawing.Common
$png = [Drawing.Bitmap]::new($source)
try {
    # Preserve the original 16:9 framing at half resolution in the boot module.
    if ($png.Width -ne 3840 -or $png.Height -ne 2160) { throw 'Unexpected wallpaper size.' }
    $format = [Drawing.Imaging.PixelFormat]::Format24bppRgb
    $image = [Drawing.Bitmap]::new(1920, 1080, $format)
    try {
        $graphics = [Drawing.Graphics]::FromImage($image)
        try {
            $graphics.InterpolationMode = [Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.PixelOffsetMode = [Drawing.Drawing2D.PixelOffsetMode]::Half
            $graphics.DrawImage($png, 0, 0, $image.Width, $image.Height)
        } finally { $graphics.Dispose() }
        $rect = [Drawing.Rectangle]::new(0, 0, $image.Width, $image.Height)
        $data = $image.LockBits($rect, [Drawing.Imaging.ImageLockMode]::ReadOnly, $format)
        try {
            $row = [byte[]]::new($image.Width * 3)
            if ([Math]::Abs($data.Stride) -lt $row.Length) { throw 'Invalid wallpaper row stride.' }
            $writer = [IO.BinaryWriter]::new([IO.File]::Create($destination))
            try {
                $writer.Write([Text.Encoding]::ASCII.GetBytes('LWR1'))
                $writer.Write([uint32]$image.Width)
                $writer.Write([uint32]$image.Height)
                for ($y = 0; $y -lt $image.Height; ++$y) {
                    $address = [IntPtr]::Add($data.Scan0, $y * $data.Stride)
                    [Runtime.InteropServices.Marshal]::Copy($address, $row, 0, $row.Length)
                    $writer.Write($row)
                }
            } finally { $writer.Dispose() }
        } finally { $image.UnlockBits($data) }
    } finally { $image.Dispose() }
} finally { $png.Dispose() }
Write-Host "Wallpaper packaged: $destination"
