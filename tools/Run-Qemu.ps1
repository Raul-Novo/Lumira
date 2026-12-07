# SPDX-License-Identifier: MIT
param(
    [ValidatePattern('^(msvc|clang|intel)/(Debug|Release)$')][string]$Variant = 'msvc/Debug',
    [string]$QemuDirectory = 'C:/Program Files/qemu',
    [ValidateRange(64, 4096)][int]$MemoryMiB = 256,
    [ValidateRange(1, 32)][int]$CpuCount = 1,
    [ValidateRange(5, 120)][int]$TimeoutSeconds = 30,
    [switch]$Smoke,
    [switch]$Capture,
    [switch]$ClockRollover,
    [switch]$WithoutWallpaper,
    [ValidateSet('Normal', 'Exiting', 'Stalled', 'Absent', 'Legacy')][string]$ClockServiceProfile = 'Normal',
    [switch]$ReducedMotion,
    [ValidateSet('0', '100', '125', '150', '175', '200')][int]$DesktopScale = 0,
    [ValidateSet('1024x768', '1600x900')][string]$Resolution = '1024x768',
    [ValidateSet('ud2', 'bp', 'pf', 'df', 'ro', 'nx', 'unmap', 'guard-low', 'guard-high')][string]$Fault
)
$ErrorActionPreference = 'Stop'
if (($Smoke -and $Fault) -or ($Capture -and ($Smoke -or $Fault))) {
    throw 'Select only one of Smoke, Fault or Capture.'
}
if ($WithoutWallpaper -and !$Capture) { throw 'WithoutWallpaper requires Capture.' }
if ($ClockRollover -and !$Capture) { throw 'ClockRollover requires Capture.' }
if ($ClockServiceProfile -ne 'Normal' -and !$Capture) {
    throw 'Changing ClockServiceProfile requires Capture.'
}
$rtcBase = if ($ClockRollover) { '2024-02-29T23:59:48' } else { '2024-02-29T16:22:00' }
$customResolution = $Resolution -ne '1024x768'
if ($customResolution -and !$Capture) { throw 'Resolution requires Capture.' }
$isTest = $Smoke -or $Fault
if (($ReducedMotion -or $PSBoundParameters.ContainsKey('DesktopScale')) -and $isTest) {
    throw 'DesktopScale and ReducedMotion apply to desktop boots.'
}
if ($Capture -and !$PSBoundParameters.ContainsKey('DesktopScale')) { $DesktopScale = 100 }
$root = Split-Path $PSScriptRoot -Parent
$qemu = Join-Path $QemuDirectory 'qemu-system-x86_64.exe'
$code = Join-Path $root 'build/firmware/edk2-x86_64-code.fd'
$template = Join-Path $root 'build/firmware/edk2-i386-vars.fd'
$runDirectory = Join-Path $root "build/temp/$Variant/run-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Force -Path $runDirectory | Out-Null
$vars = Join-Path $runDirectory 'vars.fd'
$disk = Join-Path $root "build/images/$Variant/lumira.img"
$logBase = "build/logs/$Variant/qemu-$MemoryMiB"
if ($CpuCount -ne 1) { $logBase += "-smp$CpuCount" }
if ($Fault) { $logBase += "-$Fault" }
if ($Capture) { $logBase += '-display' }
if ($ClockRollover) { $logBase += '-clock-rollover' }
if ($WithoutWallpaper) { $logBase += '-plain' }
if ($ClockServiceProfile -ne 'Normal') { $logBase += "-clock-$($ClockServiceProfile.ToLowerInvariant())" }
if ($ReducedMotion) { $logBase += '-reduced' }
if ($customResolution) { $logBase += "-$Resolution" }
if ($PSBoundParameters.ContainsKey('DesktopScale')) {
    $logBase += if ($DesktopScale) { "-scale$DesktopScale" } else { '-auto' }
}
$log = Join-Path $root "$logBase.log"
$wallpaperPack = Join-Path $root "build/images/$Variant/wallpaper.bgr"
if ($isTest -or $Capture -or $ReducedMotion -or $DesktopScale) {
    $disk = Join-Path $runDirectory 'test.img'
    [string[]]$testArgs = @('--resolution', $Resolution)
    if ($Fault) { $testArgs += @('--fault', $Fault) }
    if ($Smoke) { $testArgs += @('--smoke', '--user-probe', "$root/build/bin/$Variant/native-probe.exe") }
    if ($ReducedMotion) { $testArgs += '--reduced-motion' }
    if ($DesktopScale) { $testArgs += @('--desktop-scale', $DesktopScale.ToString()) }
    if (!$isTest -and !$WithoutWallpaper) { $testArgs += @('--wallpaper', $wallpaperPack) }
    if (!$isTest -and $ClockServiceProfile -ne 'Absent') {
        $service = switch ($ClockServiceProfile) {
            Exiting { 'clock-service-exit.exe' }
            Stalled { 'clock-service-stall.exe' }
            default { 'clock-service.exe' }
        }
        $testArgs += @('--clock-service', "$root/build/bin/$Variant/$service")
        if ($ClockServiceProfile -ne 'Legacy') {
            $testArgs += @('--clock-client', "$root/build/bin/$Variant/clock-client.exe")
        }
    }
    & conda run --no-capture-output -n osdev python -B "$PSScriptRoot/make_image.py" --kernel "$root/build/bin/$Variant/lumira.exe" --output $disk @testArgs
    if ($LASTEXITCODE -ne 0) { throw 'Temporary test image creation failed.' }
}
foreach ($file in $qemu, $code, $template, $disk) {
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing file: $file" }
}
$before = (Get-FileHash -LiteralPath $template -Algorithm SHA256).Hash
Copy-Item -LiteralPath $template -Destination $vars
# This QEMU Windows build uses narrow filename APIs. Use Windows' existing
# short path alias for non-ASCII names; do not rename or relocate the project.
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;
public static class LumiraPath {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern uint GetShortPathNameW(string path, StringBuilder buffer, uint size);
}
'@
function Get-QemuPath([string]$Path) {
    if ($Path -match '[^\x00-\x7f]') {
        $size = [LumiraPath]::GetShortPathNameW($Path, $null, 0)
        if (!$size) { throw "Cannot obtain a short path for $Path" }
        $buffer = [Text.StringBuilder]::new([int]$size)
        $written = [LumiraPath]::GetShortPathNameW($Path, $buffer, $size)
        if (!$written -or $written -ge $size -or $buffer.ToString() -match '[^\x00-\x7f]') {
            throw "This QEMU requires ASCII file aliases. Enable NTFS 8.3 aliases for $Path."
        }
        $Path = $buffer.ToString()
    }
    return $Path.Replace('\', '/')
}
function Invoke-Qmp($Reader, $Writer, [hashtable]$Request) {
    $Writer.WriteLine(($Request | ConvertTo-Json -Depth 8 -Compress))
    while ($null -ne ($line = $Reader.ReadLine())) {
        $message = ConvertFrom-Json -InputObject $line -AsHashtable
        if ($message.Contains('return')) { return }
        if ($message.Contains('error')) { throw "QMP $($Request.execute) failed: $line" }
    }
    throw "QMP disconnected during $($Request.execute)."
}

function Wait-GuestPresentation($Process, [string]$Log, [TimeSpan]$Timeout, [string]$Pattern,
                                [int]$After = 0) {
    $wait = [Diagnostics.Stopwatch]::StartNew()
    do {
        if ($Process.HasExited) { throw "QEMU exited before presenting. Inspect $Log.stderr" }
        $serial = [string](Get-Content -LiteralPath $Log -Raw)
        if ($serial -match 'FRAMEBUFFER:FAIL|WALLPAPER:FAIL|INPUT:(PS2:(FAIL|UNAVAILABLE|POLL)|IRQ:FAIL)|DESKTOP:FAIL|DESKTOP:SURFACE:') {
            throw "Desktop setup or presentation failed. Inspect $Log"
        }
        if ($serial -and $serial.Length -ge $After -and $serial.Substring($After) -match $Pattern) { return }
        Start-Sleep -Milliseconds 50
    } while ($wait.Elapsed -lt $Timeout)
    throw "Timed out waiting for $Pattern. Inspect $Log"
}

function Send-QmpInput($Reader, $Writer, [object[]]$Events) {
    Invoke-Qmp $Reader $Writer @{execute = 'input-send-event'; arguments = @{events = $Events}}
}

function New-QmpKey([string]$Key, [bool]$Down) {
    return @{type = 'key'; data = @{down = $Down; key = @{type = 'qcode'; data = $Key}}}
}

function Send-QmpTap($Reader, $Writer, [string]$Key) {
    Send-QmpInput $Reader $Writer @((New-QmpKey $Key $true), (New-QmpKey $Key $false))
}

function Send-QmpStart($Reader, $Writer) {
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey ctrl $true), (New-QmpKey spc $true),
        (New-QmpKey spc $false), (New-QmpKey ctrl $false)
    )
}

function Send-QmpWorkspace($Reader, $Writer, [string]$Digit) {
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey ctrl $true), (New-QmpKey alt $true),
        (New-QmpKey $Digit $true), (New-QmpKey $Digit $false),
        (New-QmpKey alt $false), (New-QmpKey ctrl $false)
    )
}

function Send-QmpRelative($Reader, $Writer, [int]$X, [int]$Y) {
    # Keep each relative event inside the legacy mouse packet range.
    while ($X -ne 0 -or $Y -ne 0) {
        $stepX = [Math]::Clamp($X, -100, 100)
        $stepY = [Math]::Clamp($Y, -100, 100)
        Send-QmpInput $Reader $Writer @(
            @{type = 'rel'; data = @{axis = 'x'; value = $stepX}}
            @{type = 'rel'; data = @{axis = 'y'; value = $stepY}}
        )
        $X -= $stepX
        $Y -= $stepY
        # Pace this test gesture so the guest can drain the short PS/2 FIFO.
        Start-Sleep -Milliseconds 25
    }
}

function Send-QmpLeft($Reader, $Writer, [bool]$Down) {
    Send-QmpInput $Reader $Writer @(@{type = 'btn'; data = @{down = $Down; button = 'left'}})
}

function Save-QmpDisplay($Reader, $Writer, [string]$Filename, [string]$Format = 'ppm') {
    Invoke-Qmp $Reader $Writer @{execute = 'screendump'; arguments = @{
        filename = $Filename; format = $Format
    }}
}

function Get-DesktopPixel([int]$Units, [int]$Scale) {
    return [int][Math]::Floor(($Units * $Scale + 50) / 100)
}

function Test-QmpCalendar($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                            [string]$Directory, [string]$Mode) {
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:READY.*LUMIRA:BOOT:OK.*DESKTOP:WAIT'
    $stamp = [DateTimeOffset]::Parse($rtcBase + 'Z', [Globalization.CultureInfo]::InvariantCulture)
    $minute = [int64][Math]::Floor($stamp.ToUnixTimeSeconds() / 60)
    $initialClock = '(?m)^DESKTOP:CLOCK:FALLBACK=0x{0:x16}\r?$' -f $minute
    Wait-GuestPresentation $Process $Log $Timeout $initialClock
    if ($ClockServiceProfile -in 'Normal', 'Exiting', 'Stalled') {
        # A native report must wake the desktop before this test injects input.
        $nativeClock = '(?s)DESKTOP:WAIT.*DESKTOP:CLOCK:NATIVE=0x{0:x16}' -f $minute
        Wait-GuestPresentation $Process $Log $Timeout $nativeClock
        Write-Host 'PASS: a native clock report woke the desktop without keyboard or pointer input.'
    }
    $february = '(?m)^DESKTOP:CALENDAR:MONTH=0x{0:x16}\r?$' -f 202402
    $march = '(?m)^DESKTOP:CALENDAR:MONTH=0x{0:x16}\r?$' -f 202403
    # On a narrow mode with large text the centered cursor overlaps weekdays.
    $width = [int]($Mode -split 'x')[0]
    $center = [int][Math]::Floor($width / 2)
    Send-QmpRelative $Reader $Writer (-$center) 0

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey ctrl $true), (New-QmpKey shift $true),
        (New-QmpKey c $true), (New-QmpKey c $false),
        (New-QmpKey shift $false), (New-QmpKey ctrl $false)
    )
    Wait-GuestPresentation $Process $Log $Timeout $february $after
    $serial = (Get-Content -LiteralPath $Log -Raw).Substring($after)
    if (($serial -match 'DESKTOP:CALENDAR:FRAME') -eq $ReducedMotion.IsPresent) {
        throw "Calendar animation differs from the motion preference. Inspect $Log"
    }
    Save-QmpDisplay $Reader $Writer "$Directory/calendar.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/calendar.png" 'png'

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    if ($ClockRollover) {
        # Normal boot crosses midnight on a native report. The fallback
        # follows its own deadline if the selected fixture has no live client.
        $source = if ($ClockServiceProfile -eq 'Normal') { 'NATIVE' } else { 'FALLBACK' }
        $rollover = '(?s)DESKTOP:CLOCK:{0}=0x{1:x16}.*DESKTOP:CALENDAR:MONTH=0x{2:x16}' -f $source, ($minute + 1), 202403
        Wait-GuestPresentation $Process $Log $Timeout $rollover $after
        Save-QmpDisplay $Reader $Writer "$Directory/calendar-rollover.ppm"
        Save-QmpDisplay $Reader $Writer "$Directory/calendar-rollover.png" 'png'
        Write-Host 'PASS: QEMU advanced to March at midnight without input.'
        $after = (Get-Content -LiteralPath $Log -Raw).Length
        Send-QmpTap $Reader $Writer left
        Wait-GuestPresentation $Process $Log $Timeout $february $after
    } else {
        Send-QmpTap $Reader $Writer right
        Wait-GuestPresentation $Process $Log $Timeout $march $after
    }
    Save-QmpDisplay $Reader $Writer "$Directory/calendar-navigate.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer esc
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:CALENDAR:CLOSE' $after
    Save-QmpDisplay $Reader $Writer "$Directory/calendar-closed.ppm"
    Send-QmpRelative $Reader $Writer $center 0
    Write-Host 'PASS: QEMU calendar opened, browsed and closed through PS/2.'
}

function Test-QmpDesktop($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                         [string]$Directory, [string]$Mode) {
    Wait-GuestPresentation $Process $Log $Timeout '(?s)VMM:READY.*FRAMEBUFFER:READY.*INPUT:IRQ:READY.*DESKTOP:READY.*LUMIRA:BOOT:OK.*DESKTOP:WAIT'
    [int[]]$dimensions = $Mode -split 'x'
    $width, $height = $dimensions
    $serial = Get-Content -LiteralPath $Log -Raw
    if ($serial -notmatch ('FRAMEBUFFER:WIDTH=0x{0:x16}' -f $width) -or
        $serial -notmatch ('FRAMEBUFFER:HEIGHT=0x{0:x16}' -f $height)) {
        throw "Guest did not select the requested $Mode mode. Inspect $Log"
    }
    $selected = [regex]::Match($serial, '(?m)^DESKTOP:SCALE=0x([0-9a-fA-F]{16})\r?$')
    if (!$selected.Success) { throw "Missing native desktop scale. Inspect $Log" }
    $scale = [Convert]::ToInt32($selected.Groups[1].Value, 16)
    $maximum = @(100, 125, 150, 175, 200 | Where-Object {
        $width -ge (Get-DesktopPixel 640 $_) -and $height -ge (Get-DesktopPixel 360 $_)
    })[-1]
    $requested = $DesktopScale
    if (!$requested) {
        $mm = [regex]::Matches($serial, '(?m)^DESKTOP:MONITOR:(WIDTH|HEIGHT)_MM=0x([0-9a-fA-F]{16})\r?$')
        if ($mm.Count -ne 2) { throw "Missing monitor dimensions. Inspect $Log" }
        $physical = @{}
        foreach ($axis in $mm) { $physical[$axis.Groups[1].Value] = [Convert]::ToInt32($axis.Groups[2].Value, 16) }
        $requested = 100
        if ($physical.WIDTH -and $physical.HEIGHT) {
            $dpi = [Math]::Floor([Math]::Min(25.4 * $width / $physical.WIDTH, 25.4 * $height / $physical.HEIGHT))
            $requested = [int][Math]::Max(100, 25 * [Math]::Floor(($dpi + 12) / 24))
        }
    }
    if ($scale -notin @(100, 125, 150, 175, 200) -or $scale -ne [Math]::Min($requested, $maximum)) {
        throw "Unexpected native desktop scale $scale. Inspect $Log"
    }
    $panelWidth = [int][Math]::Floor(3 * $width / 5)
    $panelX = [int][Math]::Floor(($width - $panelWidth) / 2)
    $top = Get-DesktopPixel 43 $scale
    $taskbar = Get-DesktopPixel 55 $scale
    $panelHeight = Get-DesktopPixel 216 $scale
    $panelY = $top + [int][Math]::Floor(($height - $top - $taskbar - $panelHeight) / 2)
    $dragX = Get-DesktopPixel 96 $scale
    $dragY = Get-DesktopPixel 64 $scale
    $grabX = $panelX + (Get-DesktopPixel 165 $scale)
    $grabY = $panelY + (Get-DesktopPixel 15 $scale)
    $closeX = $panelX + $dragX + $panelWidth - (Get-DesktopPixel 15 $scale)
    $closeY = $panelY - $dragY + (Get-DesktopPixel 20 $scale)
    Save-QmpDisplay $Reader $Writer "$Directory/idle.ppm"
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WAIT.*INPUT:IRQ:KEYBOARD:OK.*DESKTOP:LAUNCHER:SETTLED'
    Save-QmpDisplay $Reader $Writer "$Directory/launcher.ppm"

    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:LAUNCHER:CLOSE.*DESKTOP:WINDOW:SETTLED'
    Save-QmpDisplay $Reader $Writer "$Directory/opened.ppm"

    Send-QmpRelative $Reader $Writer ($grabX - $width / 2) ($grabY - $height / 2)
    Send-QmpLeft $Reader $Writer $true
    Send-QmpRelative $Reader $Writer $dragX (-$dragY)
    Send-QmpLeft $Reader $Writer $false
    $dragPosition = ([uint64]($panelX + $dragX) -shl 32) -bor [uint64]($panelY - $dragY)
    $moved = '(?s)INPUT:IRQ:MOUSE:OK.*DESKTOP:WINDOW:POSITION=0x{0:x16}' -f $dragPosition
    Wait-GuestPresentation $Process $Log $Timeout $moved
    Save-QmpDisplay $Reader $Writer "$Directory/moved.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/framebuffer.png" 'png'

    Send-QmpRelative $Reader $Writer ($closeX - $grabX - $dragX) ($closeY - $grabY + $dragY)
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:CLOSE'
    Save-QmpDisplay $Reader $Writer "$Directory/closed.ppm"

    Send-QmpRelative $Reader $Writer ((Get-DesktopPixel 60 $scale) - $closeX) ($height - (Get-DesktopPixel 29 $scale) - $closeY)
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WINDOW:CLOSE.*DESKTOP:LAUNCHER:SETTLED'
    Save-QmpDisplay $Reader $Writer "$Directory/pointer-launcher.ppm"

    $launcherY = [Math]::Max($top, $height - $taskbar - (Get-DesktopPixel 262 $scale))
    $pointerY = $launcherY + (Get-DesktopPixel 136 $scale)
    $startY = $height - (Get-DesktopPixel 29 $scale)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 40 $scale) ($pointerY - $startY)
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WINDOW:CLOSE.*DESKTOP:LAUNCHER:SETTLED.*DESKTOP:WINDOW:SETTLED'
    Save-QmpDisplay $Reader $Writer "$Directory/pointer-opened.ppm"
    $serial = Get-Content -LiteralPath $Log -Raw
    Write-Host 'PASS: QEMU I/O APIC delivered keyboard and mouse input to a waiting desktop.'
    $expected = if ($ReducedMotion) { 0 } else { 2 }
    foreach ($layer in 'LAUNCHER', 'WINDOW') {
        $frames = [regex]::Matches($serial, "(?m)^DESKTOP:${layer}:FRAME\r?$").Count
        $settled = [regex]::Matches($serial, "(?m)^DESKTOP:${layer}:SETTLED\r?$").Count
        if ($frames -ne $expected -or $settled -ne 2) {
            throw "Unexpected motion trace for $layer. Inspect $Log"
        }
    }
    if ($ReducedMotion.IsPresent -ne ($serial -match '(?m)^DESKTOP:MOTION:REDUCED\r?$')) {
        throw "Guest motion mode differs from the requested profile. Inspect $Log"
    }
    if ($ReducedMotion) {
        Write-Host 'PASS: QEMU reduced motion, four immediate openings.'
    } else {
        Write-Host 'PASS: QEMU animated motion, an intermediate presentation for each opening.'
    }

    $pointerX = (Get-DesktopPixel 60 $scale) + (Get-DesktopPixel 40 $scale)
    $switchX = $panelX + $panelWidth - (Get-DesktopPixel 58 $scale)
    $switchY = $panelY + (Get-DesktopPixel 154 $scale)
    Test-QmpMotionPreference $Reader $Writer $Process $Log $Timeout $Directory ($switchX - $pointerX) ($switchY - $pointerY)
    $resultX = (Get-DesktopPixel 16 $scale) + (Get-DesktopPixel 17 $scale) + (Get-DesktopPixel 40 $scale)
    Test-QmpLauncherSearch $Reader $Writer $Process $Log $Timeout $Directory ($resultX - $switchX) ($pointerY - $switchY)
    Test-QmpSystemInfo $Reader $Writer $Process $Log $Timeout $Directory ((Get-DesktopPixel 8 $scale) - $resultX)
    Test-QmpWorkspaces $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale $grabX $grabY $dragX $dragY
    Test-QmpWindows $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale
    Test-QmpMinimize $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale
    Test-QmpOverview $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale
    Test-QmpResize $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale $panelX $panelY $panelWidth
    Test-QmpMaximize $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale $panelX $panelY $panelWidth
    Test-QmpSnap $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale $panelX $panelY
    Test-QmpTiling $Reader $Writer $Process $Log $Timeout $Directory $width $height $scale
}

function Open-QmpAccessibility($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                               [bool]$Animated) {
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer esc
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:LAUNCHER:SETTLED' $after
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey tab $true), (New-QmpKey tab $false),
        (New-QmpKey ret $true), (New-QmpKey ret $false)
    )
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    $trace = (Get-Content -LiteralPath $Log -Raw).Substring($after)
    foreach ($layer in 'LAUNCHER', 'WINDOW') {
        $frames = [regex]::Matches($trace, "(?m)^DESKTOP:${layer}:FRAME\r?$").Count
        if ($frames -ne [int]$Animated) {
            throw "Unexpected motion after changing accessibility settings. Inspect $Log"
        }
    }
}

function Test-QmpMotionPreference($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                                  [string]$Directory, [int]$DeltaX, [int]$DeltaY) {
    $startupReduced = $ReducedMotion.IsPresent
    Open-QmpAccessibility $Reader $Writer $Process $Log $Timeout (!$startupReduced)
    Save-QmpDisplay $Reader $Writer "$Directory/access-initial.ppm"
    if ($startupReduced) { Save-QmpDisplay $Reader $Writer "$Directory/accessibility.png" 'png' }

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    $next = if ($startupReduced) { 'ANIMATED' } else { 'REDUCED' }
    Send-QmpTap $Reader $Writer spc
    Wait-GuestPresentation $Process $Log $Timeout "DESKTOP:MOTION:$next" $after
    Save-QmpDisplay $Reader $Writer "$Directory/access-keyboard.ppm"
    if (!$startupReduced) { Save-QmpDisplay $Reader $Writer "$Directory/accessibility.png" 'png' }
    Open-QmpAccessibility $Reader $Writer $Process $Log $Timeout $startupReduced

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    $next = if ($startupReduced) { 'REDUCED' } else { 'ANIMATED' }
    Send-QmpRelative $Reader $Writer $DeltaX $DeltaY
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout "DESKTOP:MOTION:$next" $after
    Save-QmpDisplay $Reader $Writer "$Directory/access-pointer.ppm"
    Open-QmpAccessibility $Reader $Writer $Process $Log $Timeout (!$startupReduced)
    Write-Host 'PASS: QEMU changed motion with Space and a mouse click, and verified subsequent openings.'
}

function Wait-QmpSearch($Process, [string]$Log, [TimeSpan]$Timeout, [int]$After,
                        [int]$Bytes, [int]$ResultCount) {
    $pattern = '(?m)^DESKTOP:LAUNCHER:QUERY_BYTES=0x{0:x16}\r?\nDESKTOP:LAUNCHER:MATCHES=0x{1:x16}\r?$' -f $Bytes, $ResultCount
    Wait-GuestPresentation $Process $Log $Timeout $pattern $After
}

function Open-QmpSearch($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout) {
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer esc
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:LAUNCHER:SETTLED' $after
    Wait-QmpSearch $Process $Log $Timeout $after 0 3
}

function Send-QmpSearchKeys($Reader, $Writer, [string[]]$Keys) {
    foreach ($key in $Keys) {
        Send-QmpTap $Reader $Writer $key
        # Keep bursts below the 8042 queue capacity on TCG.
        Start-Sleep -Milliseconds 20
    }
}

function Test-QmpLauncherSearch($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                                 [string]$Directory, [int]$DeltaX, [int]$DeltaY) {
    Open-QmpSearch $Reader $Writer $Process $Log $Timeout
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey shift $true), (New-QmpKey r $true),
        (New-QmpKey r $false), (New-QmpKey shift $false)
    )
    Send-QmpSearchKeys $Reader $Writer @('e', 's', 'o', 'l', 'u', 'c', 'i', 'apostrophe', 'o', 'n')
    Wait-QmpSearch $Process $Log $Timeout $after 11 1
    Save-QmpDisplay $Reader $Writer "$Directory/search-accent.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/search.png" 'png'

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer x
    Wait-QmpSearch $Process $Log $Timeout $after 12 0
    Save-QmpDisplay $Reader $Writer "$Directory/search-empty.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Send-QmpTap $Reader $Writer backspace
    Wait-QmpSearch $Process $Log $Timeout $after 11 1
    if ((Get-Content -LiteralPath $Log -Raw).Substring($after) -match 'DESKTOP:WINDOW:OPEN') {
        throw "Enter opened a window for an empty search. Inspect $Log"
    }
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/search-keyboard.ppm"

    Open-QmpSearch $Reader $Writer $Process $Log $Timeout
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpSearchKeys $Reader $Writer @('c', 'o', 'n', 'f', 'i')
    Wait-QmpSearch $Process $Log $Timeout $after 5 1
    Save-QmpDisplay $Reader $Writer "$Directory/search-config.ppm"
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer $DeltaX $DeltaY
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/search-pointer.ppm"
    Write-Host 'PASS: QEMU launcher typed an accent, edited an empty search and opened filtered applications.'
}

function Test-QmpSystemInfo($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                            [string]$Directory, [int]$DeltaX) {
    Send-QmpRelative $Reader $Writer $DeltaX 0
    Open-QmpSearch $Reader $Writer $Process $Log $Timeout
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpSearchKeys $Reader $Writer @('s', 'i', 's', 't', 'e', 'm', 'a')
    Wait-QmpSearch $Process $Log $Timeout $after 7 1
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WINDOW:OPEN.*DESKTOP:WINDOW:SETTLED' $after
    $serial = (Get-Content -LiteralPath $Log -Raw).Substring($after)
    if (($serial -match 'DESKTOP:WINDOW:FRAME') -eq $ReducedMotion.IsPresent) {
        throw "System Information animation differs from the motion preference. Inspect $Log"
    }
    Save-QmpDisplay $Reader $Writer "$Directory/system-info.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/system-info.png" 'png'
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:CLOSE' $after
    Save-QmpDisplay $Reader $Writer "$Directory/system-closed.ppm"
    Write-Host 'PASS: QEMU opened System Information from search and closed it by keyboard.'
}

function Test-QmpWorkspaces($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                             [string]$Directory, [int]$Width, [int]$Height, [int]$Scale,
                             [int]$GrabX, [int]$GrabY, [int]$DragX, [int]$DragY) {
    $active = '(?m)^DESKTOP:WORKSPACE:ACTIVE=0x{0:x16}\r?$'
    Open-QmpSearch $Reader $Writer $Process $Log $Timeout
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer $GrabX $GrabY
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpRelative $Reader $Writer $DragX (-$DragY)
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MOVE' $after

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '2'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 2) $after
    Save-QmpDisplay $Reader $Writer "$Directory/workspace-hidden.ppm"

    Open-QmpSearch $Reader $Writer $Process $Log $Timeout
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer tab
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Send-QmpTap $Reader $Writer tab
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 245 $Scale) (Get-DesktopPixel 17 $Scale)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 3) $after
    Save-QmpDisplay $Reader $Writer "$Directory/workspace-third.ppm"

    Send-QmpRelative $Reader $Writer (-(Get-DesktopPixel 238 $Scale)) (Get-DesktopPixel 21 $Scale)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '1'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 1) $after
    Save-QmpDisplay $Reader $Writer "$Directory/workspace-restored.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/workspace.png" 'png'

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 204 $Scale) (Get-DesktopPixel 17 $Scale)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 2) $after
    Save-QmpDisplay $Reader $Writer "$Directory/workspace-second.ppm"
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:CLOSE' $after
    Write-Host 'PASS: QEMU switched three workspaces and restored window position and focus.'
}

function Test-QmpWindows($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                         [string]$Directory, [int]$Width, [int]$Height, [int]$Scale) {
    $count = '(?m)^DESKTOP:WINDOW:COUNT=0x{0:x16}\r?$'
    $active = '(?m)^DESKTOP:WORKSPACE:ACTIVE=0x{0:x16}\r?$'
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:LAUNCHER:SETTLED' $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:LAUNCHER:SETTLED' $after
    Send-QmpTap $Reader $Writer tab
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 2) $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-stacked.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/windows.png" 'png'

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 136 $Scale) ($Height - (Get-DesktopPixel 36 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:FOCUS' $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-raised.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '3'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 3) $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 0) $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '2'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 2) $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 2) $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-restored.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer esc
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:CLOSE' $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 1) $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-revealed.ppm"
    Write-Host 'PASS: QEMU restored a window stack and closed only the foreground window.'
}

function Test-QmpMinimize($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                          [string]$Directory, [int]$Width, [int]$Height, [int]$Scale) {
    $count = '(?m)^DESKTOP:WINDOW:COUNT=0x{0:x16}\r?$'
    $active = '(?m)^DESKTOP:WORKSPACE:ACTIVE=0x{0:x16}\r?$'
    $panelWidth = [int][Math]::Floor(3 * $Width / 5)
    $panelX = [int][Math]::Floor(($Width - $panelWidth) / 2) + (Get-DesktopPixel 24 $Scale)
    $top = Get-DesktopPixel 43 $Scale
    $taskbar = $Height - (Get-DesktopPixel 55 $Scale)
    $panelHeight = Get-DesktopPixel 216 $Scale
    $originY = $top + [int][Math]::Floor(($taskbar - $top - $panelHeight) / 2)
    $panelY = [Math]::Min(
        $originY + (Get-DesktopPixel 24 $Scale),
        $taskbar - $panelHeight - (Get-DesktopPixel 10 $Scale)
    )
    $chrome = Get-DesktopPixel 34 $Scale
    $minimizeX = $panelX + $panelWidth - 3 * $chrome + [int][Math]::Floor($chrome / 2)
    $minimizeY = $panelY + (Get-DesktopPixel 18 $Scale)
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer $minimizeX $minimizeY
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MINIMIZE' $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 0) $after

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '3'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 3) $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '2'
    Wait-GuestPresentation $Process $Log $Timeout ($active -f 2) $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 0) $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-minimized.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/windows-minimized.png" 'png'

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 136 $Scale) ($Height - (Get-DesktopPixel 36 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:RESTORE' $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 1) $after
    Save-QmpDisplay $Reader $Writer "$Directory/windows-unminimized.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/windows-unminimized.png" 'png'

    $trace = (Get-Content -LiteralPath $Log -Raw).Substring($after)
    $animated = $trace -match '(?m)^DESKTOP:WINDOW:FRAME\r?$'
    if ($animated -eq $ReducedMotion.IsPresent) {
        throw "Unexpected restoration motion. Inspect $Log"
    }
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MINIMIZE' $after
    Wait-GuestPresentation $Process $Log $Timeout ($count -f 0) $after
    Write-Host 'PASS: QEMU minimized through the title and taskbar, and restored the window after a workspace switch.'
}

function Test-QmpOverview($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                          [string]$Directory, [int]$Width, [int]$Height, [int]$Scale) {
    $selection = '(?m)^DESKTOP:OVERVIEW:SELECTED=0x{0:x16}\r?$'
    $workspace = '(?m)^DESKTOP:WORKSPACE:ACTIVE=0x{0:x16}\r?$'
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey ctrl $true), (New-QmpKey alt $true),
        (New-QmpKey tab $true), (New-QmpKey tab $false),
        (New-QmpKey alt $false), (New-QmpKey ctrl $false)
    )
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:OVERVIEW:TASKS=0x0000000000000002' $after
    Wait-GuestPresentation $Process $Log $Timeout ($selection -f 3) $after
    Save-QmpDisplay $Reader $Writer "$Directory/overview-opened.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/overview.png" 'png'

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer tab
    Wait-GuestPresentation $Process $Log $Timeout ($selection -f 0) $after
    Save-QmpDisplay $Reader $Writer "$Directory/overview-selected.ppm"
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout ($workspace -f 1) $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:OVERVIEW:CLOSE' $after

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 506 $Scale) ($Height - (Get-DesktopPixel 28 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout ($selection -f 0) $after

    $inset = Get-DesktopPixel 24 $Scale
    $content = [Math]::Min($Width - 2 * $inset, (Get-DesktopPixel 1100 $Scale))
    $gap = Get-DesktopPixel 13 $Scale
    $left = [int][Math]::Floor(($Width - $content) / 2)
    $column = [int][Math]::Floor(($content - 2 * $gap) / 3)
    $cardX = $left + $column + $gap + (Get-DesktopPixel 24 $Scale)
    # Keep the pointer above the restored title's text, including at 200%.
    $cardY = (Get-DesktopPixel 43 $Scale) + (Get-DesktopPixel 80 $Scale) + (Get-DesktopPixel 7 $Scale)
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer $cardX $cardY
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout ($workspace -f 2) $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:OVERVIEW:CLOSE' $after
    if (!$ReducedMotion.IsPresent) {
        Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    }
    Save-QmpDisplay $Reader $Writer "$Directory/overview-activated.ppm"
    Write-Host 'PASS: QEMU selected a remote task by keyboard and restored a minimized task by pointer.'
}

function Test-QmpResize($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                        [string]$Directory, [int]$Width, [int]$Height, [int]$Scale,
                        [int]$PanelX, [int]$PanelY, [int]$PanelWidth) {
    # The task view has restored Configuración to its cascaded position in space 2.
    $taskbar = $Height - (Get-DesktopPixel 55 $Scale)
    $panelHeight = Get-DesktopPixel 216 $Scale
    $offset = Get-DesktopPixel 24 $Scale
    $grab = Get-DesktopPixel 8 $Scale
    $x = $PanelX + $offset
    $y = [Math]::Min($PanelY + $offset, $taskbar - $panelHeight - (Get-DesktopPixel 10 $Scale))
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer ($x + $PanelWidth - $grab) ($y + $panelHeight - $grab)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    $grow = Get-DesktopPixel 40 $Scale
    $shrink = Get-DesktopPixel 12 $Scale
    Send-QmpLeft $Reader $Writer $true
    Send-QmpRelative $Reader $Writer $grow (-$shrink)
    Send-QmpLeft $Reader $Writer $false
    $size = ([uint64]($PanelWidth + $grow) -shl 32) -bor [uint64]($panelHeight - $shrink)
    Wait-GuestPresentation $Process $Log $Timeout ('(?m)^DESKTOP:WINDOW:SIZE=0x{0:x16}\r?$' -f $size) $after
    Save-QmpDisplay $Reader $Writer "$Directory/window-resized.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/resize.png" 'png'

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 136 $Scale) ($Height - (Get-DesktopPixel 36 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MINIMIZE' $after

    $workspace = '(?m)^DESKTOP:WORKSPACE:ACTIVE=0x{0:x16}\r?$'
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '3'
    Wait-GuestPresentation $Process $Log $Timeout ($workspace -f 3) $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '2'
    Wait-GuestPresentation $Process $Log $Timeout ($workspace -f 2) $after

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:RESTORE' $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/window-resize-restored.ppm"
    Write-Host 'PASS: QEMU resized Configuración and restored it after a workspace switch.'
}

function Test-QmpMaximize($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                          [string]$Directory, [int]$Width, [int]$Height, [int]$Scale,
                          [int]$PanelX, [int]$PanelY, [int]$PanelWidth) {
    # Use the Configuración window previously resized and restored in space 2.
    $taskbar = $Height - (Get-DesktopPixel 55 $Scale)
    $panelHeight = Get-DesktopPixel 216 $Scale
    $offset = Get-DesktopPixel 24 $Scale
    $right = $PanelX + $offset + $PanelWidth + (Get-DesktopPixel 40 $Scale)
    $y = [Math]::Min($PanelY + $offset, $taskbar - $panelHeight - (Get-DesktopPixel 10 $Scale))
    $chrome = Get-DesktopPixel 34 $Scale
    $buttonX = $right - 2 * $chrome + [int][Math]::Floor($chrome / 2)
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer $buttonX ($y + (Get-DesktopPixel 21 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MAXIMIZED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/window-maximized.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/maximized.png" 'png'

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 136 $Scale) ($Height - (Get-DesktopPixel 36 $Scale))
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MINIMIZE' $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:RESTORE' $after
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:SETTLED' $after
    $trace = (Get-Content -LiteralPath $Log -Raw).Substring($after)
    if (($trace -match '(?m)^DESKTOP:WINDOW:FRAME\r?$') -eq $ReducedMotion.IsPresent) {
        throw "Unexpected motion when restoring the maximized window. Inspect $Log"
    }
    Save-QmpDisplay $Reader $Writer "$Directory/window-maximized-restored.ppm"

    $margin = Get-DesktopPixel 9 $Scale
    $titleY = (Get-DesktopPixel 43 $Scale) + $margin + (Get-DesktopPixel 16 $Scale)
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer ($margin + (Get-DesktopPixel 190 $Scale)) $titleY
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    for ($click = 0; $click -lt 2; ++$click) {
        Send-QmpLeft $Reader $Writer $true
        Start-Sleep -Milliseconds 25
        Send-QmpLeft $Reader $Writer $false
        Start-Sleep -Milliseconds 25
    }
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:FLOATING' $after
    Save-QmpDisplay $Reader $Writer "$Directory/window-floating.ppm"
    Write-Host 'PASS: QEMU retained maximization after minimizing and restored the resized bounds by double-clicking the title.'
}

function Test-QmpSnap($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                      [string]$Directory, [int]$Width, [int]$Height, [int]$Scale,
                      [int]$PanelX, [int]$PanelY) {
    $margin = Get-DesktopPixel 9 $Scale
    $gap = Get-DesktopPixel 8 $Scale
    $snapY = (Get-DesktopPixel 43 $Scale) + $margin + (Get-DesktopPixel 20 $Scale)
    $half = [int][Math]::Floor(($Width - 2 * $margin - $gap) / 2)
    $rightX = $margin + $half + $gap
    $taskbar = $Height - (Get-DesktopPixel 55 $Scale)
    $offset = Get-DesktopPixel 24 $Scale
    $grabOffset = Get-DesktopPixel 150 $Scale
    $grabX = $PanelX + $offset + $grabOffset
    $bottom = $taskbar - (Get-DesktopPixel 216 $Scale) - (Get-DesktopPixel 10 $Scale)
    $grabY = [Math]::Min($PanelY + $offset, $bottom) + (Get-DesktopPixel 20 $Scale)
    $dragY = [int][Math]::Floor($Height / 2)

    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer $grabX $grabY
    Send-QmpLeft $Reader $Writer $true
    if ($half -lt (Get-DesktopPixel 360 $Scale)) {
        # The layout is wide enough for a floating window, but not for halves.
        $after = (Get-Content -LiteralPath $Log -Raw).Length
        Send-QmpRelative $Reader $Writer (-$grabX) ($dragY - $grabY)
        $top = Get-DesktopPixel 43 $Scale
        $floatHeight = (Get-DesktopPixel 216 $Scale) - (Get-DesktopPixel 12 $Scale)
        $floatBottom = $taskbar - $floatHeight - (Get-DesktopPixel 10 $Scale)
        $position = [uint64][Math]::Clamp($dragY - (Get-DesktopPixel 20 $Scale), $top, $floatBottom)
        Wait-GuestPresentation $Process $Log $Timeout ('DESKTOP:WINDOW:POSITION=0x{0:x16}' -f $position) $after
        if ((Get-Content -LiteralPath $Log -Raw).Substring($after) -match 'DESKTOP:SNAP:PREVIEW') {
            throw "A lateral preview appeared below the window minimum. Inspect $Log"
        }
        Test-QmpTopSnap $Reader $Writer $Process $Log $Timeout $Directory $Width 0 $dragY -ExportPreview
        Write-Host 'PASS: QEMU omitted the side preview at this scale and maximized at the top corner.'
        return
    }

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer (-$grabX) ($dragY - $grabY)
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:PREVIEW' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-left-preview.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/snap-preview.png" 'png'

    $leave = Get-DesktopPixel 64 $Scale
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer $leave 0
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:HIDDEN' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-preview-cleared.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer (-$leave) 0
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:PREVIEW' $after
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:LEFT' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-left.ppm"

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret  # The maximize control retained focus.
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MAXIMIZED' $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:LEFT' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-left-restored.ppm"

    $leftGrab = $margin + $grabOffset
    Send-QmpRelative $Reader $Writer $leftGrab ($snapY - $dragY)
    Send-QmpLeft $Reader $Writer $true
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer ($Width - 1 - $leftGrab) ($dragY - $snapY)
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:PREVIEW' $after
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:RIGHT' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-right.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/snap-right.png" 'png'

    $rightGrab = $rightX + $grabOffset
    $center = [int][Math]::Floor($Width / 2)
    $rightWidth = $Width - $margin - $rightX
    $floatWidth = [int][Math]::Floor(3 * $Width / 5) + (Get-DesktopPixel 40 $Scale)
    $floatHeight = (Get-DesktopPixel 216 $Scale) - (Get-DesktopPixel 12 $Scale)
    $anchor = [int][Math]::Floor(($grabOffset * $floatWidth) / $rightWidth)
    $detachX = [Math]::Clamp($center - $anchor, 0, $Width - $floatWidth - (Get-DesktopPixel 8 $Scale))
    $detachY = [Math]::Clamp($dragY - (Get-DesktopPixel 20 $Scale), (Get-DesktopPixel 43 $Scale),
        $taskbar - $floatHeight - (Get-DesktopPixel 10 $Scale))
    Send-QmpRelative $Reader $Writer ($rightGrab - $Width + 1) ($snapY - $dragY)
    Send-QmpLeft $Reader $Writer $true
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer ($center - $rightGrab) ($dragY - $snapY)
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:FLOATING' $after
    $position = ([uint64]$detachX -shl 32) -bor [uint64]$detachY
    Wait-GuestPresentation $Process $Log $Timeout ('DESKTOP:WINDOW:POSITION=0x{0:x16}' -f $position) $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-detached.ppm"

    Test-QmpTopSnap $Reader $Writer $Process $Log $Timeout $Directory $Width $center $dragY
    Write-Host 'PASS: QEMU previewed, cleared, snapped both sides, restored floating size and maximized at the top corner.'
}

function Test-QmpTopSnap($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                         [string]$Directory, [int]$Width, [int]$X, [int]$Y, [switch]$ExportPreview) {
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpRelative $Reader $Writer 0 (-$Y)
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:SNAP:PREVIEW' $after
    Send-QmpRelative $Reader $Writer ($Width - 1 - $X) 0
    Save-QmpDisplay $Reader $Writer "$Directory/snap-top-preview.ppm"
    if ($ExportPreview) { Save-QmpDisplay $Reader $Writer "$Directory/snap-preview.png" 'png' }
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:MAXIMIZED' $after
    Save-QmpDisplay $Reader $Writer "$Directory/snap-top.ppm"
}

function Open-QmpTilingWindow($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                              [string]$Query, [string]$Transition) {
    # Keep the existing windows open while launching from the search field.
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpStart $Reader $Writer
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:LAUNCHER:SETTLED' $after
    Send-QmpSearchKeys $Reader $Writer ([string[]]$Query.ToCharArray())
    Wait-QmpSearch $Process $Log $Timeout $after $Query.Length 1
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpTap $Reader $Writer ret
    Wait-GuestPresentation $Process $Log $Timeout "(?s)DESKTOP:WINDOW:$Transition.*DESKTOP:WINDOW:SETTLED" $after
}

function Test-QmpTiling($Reader, $Writer, $Process, [string]$Log, [TimeSpan]$Timeout,
                        [string]$Directory, [int]$Width, [int]$Height, [int]$Scale) {
    # Use empty space 3 and park the pointer away from titles and the mode control.
    Send-QmpRelative $Reader $Writer (-$Width) (-$Height)
    Send-QmpRelative $Reader $Writer (Get-DesktopPixel 4 $Scale) (Get-DesktopPixel 12 $Scale)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '3'
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WINDOW:COUNT=0x0{16}.*DESKTOP:WORKSPACE:ACTIVE=0x0{15}3' $after
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey ctrl $true), (New-QmpKey alt $true),
        (New-QmpKey f $true), (New-QmpKey f $false),
        (New-QmpKey alt $false), (New-QmpKey ctrl $false)
    )
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:TILING:ON' $after
    Open-QmpTilingWindow $Reader $Writer $Process $Log $Timeout pan OPEN
    Open-QmpTilingWindow $Reader $Writer $Process $Log $Timeout con OPEN
    Open-QmpTilingWindow $Reader $Writer $Process $Log $Timeout sis OPEN
    Save-QmpDisplay $Reader $Writer "$Directory/tiling-three.ppm"
    Save-QmpDisplay $Reader $Writer "$Directory/tiling.png" 'png'

    # System Information starts with Close focused. Two tabs reach Minimize.
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpSearchKeys $Reader $Writer @('tab', 'tab', 'ret')
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WINDOW:COUNT=0x0{15}2.*DESKTOP:WINDOW:MINIMIZE' $after
    Save-QmpDisplay $Reader $Writer "$Directory/tiling-two.ppm"
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpInput $Reader $Writer @(
        (New-QmpKey alt $true), (New-QmpKey tab $true),
        (New-QmpKey tab $false), (New-QmpKey alt $false)
    )
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:WINDOW:FOCUS' $after
    Save-QmpDisplay $Reader $Writer "$Directory/tiling-focus.ppm"
    Open-QmpTilingWindow $Reader $Writer $Process $Log $Timeout sis RESTORE

    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '2'
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WORKSPACE:ACTIVE=0x0{15}2.*DESKTOP:TILING:OFF' $after
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpWorkspace $Reader $Writer '3'
    Wait-GuestPresentation $Process $Log $Timeout '(?s)DESKTOP:WORKSPACE:ACTIVE=0x0{15}3.*DESKTOP:TILING:ON' $after
    Save-QmpDisplay $Reader $Writer "$Directory/tiling-return.ppm"

    $button = $Width - (Get-DesktopPixel 16 $Scale) - (Get-DesktopPixel 154 $Scale) -
        (Get-DesktopPixel 12 $Scale) - (Get-DesktopPixel 102 $Scale)
    Send-QmpRelative $Reader $Writer ($button + (Get-DesktopPixel 3 $Scale)) (Get-DesktopPixel 5 $Scale)
    $after = (Get-Content -LiteralPath $Log -Raw).Length
    Send-QmpLeft $Reader $Writer $true
    Send-QmpLeft $Reader $Writer $false
    Wait-GuestPresentation $Process $Log $Timeout 'DESKTOP:TILING:OFF' $after
    Save-QmpDisplay $Reader $Writer "$Directory/tiling-off.ppm"
    Write-Host 'PASS: QEMU tiled three windows, reflowed the visible group and restored floating geometry in space 3.'
}

function Test-ClockService($Process, [string]$Log, [TimeSpan]$Timeout) {
    $recovery = $ClockServiceProfile -in 'Exiting', 'Stalled'
    if ($recovery) {
        Wait-GuestPresentation $Process $Log $Timeout 'SERVICE:CLOCK:STOPPED'
        Wait-GuestPresentation $Process $Log $Timeout 'SERVICE:CLOCK:SUPERVISOR_REAPED'
    }
    $serial = Get-Content -LiteralPath $Log -Raw
    $pids = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:PID=(0x[0-9a-f]{16})\r?$')
    $clients = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:CLIENT_PID=(0x[0-9a-f]{16})\r?$')
    $watchdogs = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:WATCHDOG=(0x[0-9a-f]{16})\r?$')
    if ($ClockServiceProfile -ne 'Stalled' -and $watchdogs.Count -ne 0) {
        throw "The clock watchdog fired unexpectedly. Inspect $Log"
    }
    if ($ClockServiceProfile -eq 'Absent') {
        if ($pids.Count -ne 0 -or $clients.Count -ne 0 -or $serial -notmatch '(?m)^SERVICE:CLOCK:ABSENT\r?$' -or
            $serial -match '(?m)^DESKTOP:CLOCK:NATIVE=') {
            throw "Missing or unexpected omitted-service diagnostic. Inspect $Log"
        }
        Write-Host 'PASS: QEMU desktop works with the kernel clock when the native service is absent.'
        return
    }

    $legacy = $ClockServiceProfile -eq 'Legacy'
    $direct = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:MINUTE=0x([0-9a-f]{16})\r?$')
    $reported = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:CLIENT_MINUTE=0x([0-9a-f]{16})\r?$')
    if ($legacy) {
        if ($clients.Count -ne 0 -or $reported.Count -ne 0 -or
            $serial -notmatch '(?m)^SERVICE:CLOCK:CLIENT_ABSENT\r?$' -or
            $serial -match '(?m)^DESKTOP:CLOCK:NATIVE=') {
            throw "Unexpected clock client in a legacy image. Inspect $Log"
        }
        $minutes = $direct
    } else {
        if ($clients.Count -ne 1 -or $direct.Count -ne 0 -or
            $clients[0].Groups[1].Value -in @($pids | ForEach-Object { $_.Groups[1].Value })) {
            throw "Expected an independent Ring 3 client and no kernel probe. Inspect $Log"
        }
        $minutes = $reported
    }
    $expectedStarts = if ($recovery) { 3 } else { 1 }
    if ($pids.Count -ne $expectedStarts -or $minutes.Count -ne $expectedStarts -or
        $serial -match 'SERVICE:CLOCK:[A-Z_]*ERROR|SERVICE:CLOCK:REJECTED') {
        throw "The clock service did not answer on every start. Inspect $Log"
    }
    $epoch = [DateTimeOffset]::Parse($rtcBase + 'Z', [Globalization.CultureInfo]::InvariantCulture)
    $expectedMinute = [Math]::Floor($epoch.ToUnixTimeSeconds() / 60)
    foreach ($match in $minutes) {
        $minute = [Convert]::ToUInt64($match.Groups[1].Value, 16)
        if ($minute -lt $expectedMinute -or $minute -gt ($expectedMinute + 1)) {
            throw "The native service replied with an unexpected UTC minute. Inspect $Log"
        }
    }
    if (!$recovery) {
        if ($serial -match 'SERVICE:CLOCK:(REAPED|STOPPED|SUPERVISOR_REAPED|CLIENT_REAPED|CLIENT_EXIT)') {
            throw "The native clock service terminated during interaction. Inspect $Log"
        }
        if ($legacy) {
            Write-Host 'PASS: the older clock-only image replied directly to the kernel.'
        } else {
            Write-Host 'PASS: an independent Ring 3 client obtained the guest UTC minute through authorized discovery.'
        }
        return
    }

    $reaped = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:REAPED=(0x[0-9a-f]{16})\r?$')
    $pidValues = @($pids | ForEach-Object { $_.Groups[1].Value })
    $reapedValues = @($reaped | ForEach-Object { $_.Groups[1].Value })
    $exitState = if ($ClockServiceProfile -eq 'Stalled') { 5 } else { 2 }
    $exits = [regex]::Matches($serial, ('(?m)^SERVICE:CLOCK:EXIT_STATE=0x{0:x16}\r?$' -f $exitState))
    if (@($pidValues | Sort-Object -Unique).Count -ne 3 -or
        ($pidValues -join ',') -cne ($reapedValues -join ',') -or $exits.Count -ne 3) {
        throw "Expected three distinct, reaped service processes. Inspect $Log"
    }
    if ($ClockServiceProfile -eq 'Stalled') {
        $cancelled = @($watchdogs | ForEach-Object { $_.Groups[1].Value })
        $handles = [regex]::Matches($serial, '(?m)^SERVICE:CLOCK:CANCEL_HANDLES=0x0000000000000002\r?$')
        if (($pidValues -join ',') -cne ($cancelled -join ',') -or $handles.Count -ne 3) {
            throw "Expected watchdog cancellation and two closed handles for each instance. Inspect $Log"
        }
    }
    $client = [regex]::Escape($clients[0].Groups[1].Value)
    if ($serial -notmatch "(?m)^SERVICE:CLOCK:CLIENT_REAPED=$client\r?$" -or
        $serial -notmatch '(?m)^SERVICE:CLOCK:CLIENT_EXIT=0x0000000000000002\r?$') {
        throw "The native client did not exit after losing the final service. Inspect $Log"
    }
    $sources = [regex]::Matches($serial, '(?m)^DESKTOP:CLOCK:(NATIVE|FALLBACK)=')
    if ($sources.Count -lt 3 -or $sources[-1].Groups[1].Value -ne 'FALLBACK') {
        throw "The desktop did not return to the kernel clock when the native client stopped. Inspect $Log"
    }
    # This fixture answers only one request per lifetime. Three samples from
    # the same client across three distinct PIDs demonstrate reconnection.
    Write-Host "PASS: one native client reconnected across three $ClockServiceProfile clock instances and all processes were reaped."
}

function Export-BootDisplay($Process, $Listener, [int]$TimeoutSeconds, [string]$Log,
                            [string]$TempDirectory, [string]$Report, [string]$Mode,
                            [string[]]$VerifyArgs) {
    $timeout = [TimeSpan]::FromSeconds($TimeoutSeconds)
    $client = $Listener.AcceptTcpClientAsync().WaitAsync($timeout).GetAwaiter().GetResult()
    try {
        $stream = $client.GetStream()
        $stream.ReadTimeout = 5000
        $stream.WriteTimeout = 5000
        $reader = [IO.StreamReader]::new($stream)
        $writer = [IO.StreamWriter]::new($stream)
        $writer.AutoFlush = $true
        try {
            $greeting = ConvertFrom-Json -InputObject $reader.ReadLine() -AsHashtable
            if (!$greeting.QMP) { throw 'Missing QMP greeting.' }
            Invoke-Qmp $reader $writer @{execute = 'qmp_capabilities'}
            $capturePath = Get-QemuPath $TempDirectory
            Test-QmpCalendar $reader $writer $Process $Log $timeout $capturePath $Mode
            Test-QmpDesktop $reader $writer $Process $Log $timeout $capturePath $Mode
            Test-ClockService $Process $Log $timeout
            if ($ClockRollover) { $VerifyArgs += '--clock-rollover' }
            & conda run --no-capture-output -n osdev python -B "$PSScriptRoot/verify_scanout.py" $TempDirectory $Log --resolution $Mode --cpus $CpuCount --memory-mib $MemoryMiB --rtc-base $rtcBase @VerifyArgs
            if ($LASTEXITCODE -ne 0) { throw "QEMU scanout verification failed. Inspect $TempDirectory" }
            Copy-Item -LiteralPath "$TempDirectory/framebuffer.png" -Destination $Report
            $accessibility = [IO.Path]::Join(
                [IO.Path]::GetDirectoryName($Report),
                [IO.Path]::GetFileNameWithoutExtension($Report) + '-accessibility.png'
            )
            Copy-Item -LiteralPath "$TempDirectory/accessibility.png" -Destination $accessibility
            $search = [IO.Path]::Join(
                [IO.Path]::GetDirectoryName($Report),
                [IO.Path]::GetFileNameWithoutExtension($Report) + '-search.png'
            )
            Copy-Item -LiteralPath "$TempDirectory/search.png" -Destination $search
            $system = [IO.Path]::Join(
                [IO.Path]::GetDirectoryName($Report),
                [IO.Path]::GetFileNameWithoutExtension($Report) + '-system-info.png'
            )
            Copy-Item -LiteralPath "$TempDirectory/system-info.png" -Destination $system
            $stem = [IO.Path]::GetFileNameWithoutExtension($Report)
            $destination = [IO.Path]::GetDirectoryName($Report)
            Copy-Item -LiteralPath "$TempDirectory/calendar.png" -Destination (Join-Path $destination "$stem-calendar.png")
            Copy-Item -LiteralPath "$TempDirectory/workspace.png" -Destination (Join-Path $destination "$stem-workspace.png")
            Copy-Item -LiteralPath "$TempDirectory/windows.png" -Destination (Join-Path $destination "$stem-windows.png")
            Copy-Item -LiteralPath "$TempDirectory/windows-minimized.png" -Destination (Join-Path $destination "$stem-windows-minimized.png")
            Copy-Item -LiteralPath "$TempDirectory/windows-unminimized.png" -Destination (Join-Path $destination "$stem-windows-unminimized.png")
            Copy-Item -LiteralPath "$TempDirectory/overview.png" -Destination (Join-Path $destination "$stem-overview.png")
            Copy-Item -LiteralPath "$TempDirectory/resize.png" -Destination (Join-Path $destination "$stem-resize.png")
            Copy-Item -LiteralPath "$TempDirectory/maximized.png" -Destination (Join-Path $destination "$stem-maximized.png")
            Copy-Item -LiteralPath "$TempDirectory/snap-preview.png" -Destination (Join-Path $destination "$stem-snap-preview.png")
            Copy-Item -LiteralPath "$TempDirectory/tiling.png" -Destination (Join-Path $destination "$stem-tiling.png")
            if (Test-Path -LiteralPath "$TempDirectory/snap-right.png") {
                Copy-Item -LiteralPath "$TempDirectory/snap-right.png" -Destination (Join-Path $destination "$stem-snap-right.png")
            }
            if ($ClockRollover) {
                Copy-Item -LiteralPath "$TempDirectory/calendar-rollover.png" -Destination (Join-Path $destination "$stem-calendar-next-day.png")
            }
            Write-Host "PASS: QEMU desktop interaction. Capture: $Report"
        } finally {
            $writer.Dispose()
            $reader.Dispose()
        }
    } finally {
        $client.Dispose()
    }
}

New-Item -ItemType File -Force -Path $log | Out-Null
# ProcessStartInfo.ArgumentList performs Windows argv escaping. Do not insert quotes
# inside -drive values. Escape commas for QEMU's key/value parser independently.
function Get-DrivePath([string]$Path) { return (Get-QemuPath $Path).Replace(',', ',,') }
$qemuArgs = @('-machine', 'q35', '-accel', 'tcg', '-cpu', 'qemu64', '-m', "$MemoryMiB", '-smp', "$CpuCount",
    '-drive', "if=pflash,format=raw,unit=0,readonly=on,file=$(Get-DrivePath $code)",
    '-drive', "if=pflash,format=raw,unit=1,file=$(Get-DrivePath $vars)",
    '-drive', "format=raw,if=ide,snapshot=on,file=$(Get-DrivePath $disk)",
    '-serial', "file:$(Get-QemuPath $log)", '-monitor', 'none', '-net', 'none', '-no-reboot')
if ($customResolution) {
    $preferredWidth, $preferredHeight = $Resolution -split 'x'
    $qemuArgs += @('-vga', 'none', '-device', "VGA,xres=$preferredWidth,yres=$preferredHeight")
}
if ($isTest) { $qemuArgs += @('-display', 'none', '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x04') }
if ($Capture) { $qemuArgs += @('-rtc', "base=$rtcBase,clock=vm") }
$startInfo = [Diagnostics.ProcessStartInfo]::new()
$startInfo.FileName = $qemu
$startInfo.UseShellExecute = $false
$startInfo.CreateNoWindow = $true
$startInfo.Environment['TEMP'] = Get-QemuPath $runDirectory
$startInfo.Environment['TMP'] = Get-QemuPath $runDirectory
$startInfo.RedirectStandardError = $true
$startInfo.RedirectStandardOutput = $true
foreach ($argument in $qemuArgs) { $startInfo.ArgumentList.Add($argument) }
$process = [Diagnostics.Process]::new()
$process.StartInfo = $startInfo
$listener = $null
$started = $false
try {
    if ($Capture) {
        # Let Windows assign a free port. QEMU connects to the pre-bound listener.
        $listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
        $listener.Start()
        $port = $listener.LocalEndpoint.Port
        foreach ($argument in '-display', 'none', '-qmp', "tcp:127.0.0.1:$port,server=off") {
            $startInfo.ArgumentList.Add($argument)
        }
    }
    $started = $process.Start()
    if (!$started) { throw 'QEMU failed to start.' }
    $stderr = $process.StandardError.ReadToEndAsync()
    $stdout = $process.StandardOutput.ReadToEndAsync()
    if ($isTest) {
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            $process.Kill()
            $process.WaitForExit()
            throw "QEMU timed out. Inspect $log"
        }
        $diagnostics = $stderr.GetAwaiter().GetResult() + $stdout.GetAwaiter().GetResult()
        $diagnostics | Set-Content -LiteralPath "$log.stderr" -Encoding utf8
        if (!(Test-Path -LiteralPath $log)) { throw "QEMU exit $($process.ExitCode): $diagnostics" }
        $serial = Get-Content -LiteralPath $log -Raw
        $expectedExit = if ($Fault) { 35 } else { 33 }
        if ($process.ExitCode -ne $expectedExit -or $serial -notmatch 'LUMIRA:ENTRY:PE32\+:MSX64' -or
            $serial -notmatch 'CPU:TABLES:OK' -or $serial -notmatch 'LUMIRA:BOOT:OK' -or
            $serial -notmatch 'PMM:READY' -or $serial -notmatch 'PMM:SELFTEST:OK' -or
            $serial -notmatch 'VMM:READY' -or $serial -notmatch 'VMM:SELFTEST:OK' -or
            $serial -notmatch 'VMM:PERMISSIONS:OK' -or $serial -notmatch 'VMM:TLB:OK' -or
            $serial -notmatch 'ARENA:READY' -or $serial -notmatch 'ARENA:SELFTEST:OK' -or
            $serial -notmatch 'HEAP:READY' -or $serial -notmatch 'HEAP:SELFTEST:OK' -or
            $serial -notmatch 'TIMER:XAPIC:READY' -or
            $serial -notmatch 'CLOCK:READY' -or $serial -notmatch 'SCHEDULER:READY' -or
            $serial -notmatch '(?s)VMM:READY.*FRAMEBUFFER:READY.*LUMIRA:BOOT:OK' -or
            $serial -notmatch 'SMP:READY' -or
            $serial -match 'LUMIRA:(BOOT|CPU|MEMORY):FAIL|LUMIRA:FAULT:FATAL|PMM:FAIL|FRAMEBUFFER:FAIL|VMM:(TLB:)?FAIL|ARENA:FAIL|HEAP:FAIL|TIMER:(XAPIC|IRQ|AP):FAIL|CLOCK:(ACPI:|HPET:)?FAIL|SCHEDULER:(INIT|SWITCH|WAIT|PREEMPT|PINNED|ASYNC|AP-TICK|AP-WAIT):FAIL|SMP:(TOPOLOGY|RELEASE|LAUNCH|WAIT|AP|IPI|WORK):FAIL') {
            throw "Boot failed (exit $($process.ExitCode)). Inspect $log"
        }
        $expectedReplies = '{0:x16}' -f (2 * ($CpuCount - 1))
        if ($serial -notmatch "SMP:IPI:REPLIES=0x$expectedReplies" -or $serial -notmatch 'SMP:IPI:OK' -or
            [regex]::Matches($serial, 'SMP:AP:IPI:RETURNS=0x0000000000000002').Count -ne ($CpuCount - 1)) {
            throw "IPI round trips and IRQ returns were not verified. Inspect $log"
        }
        $expectedCpus = '{0:x16}' -f $CpuCount
        $expectedAps = '{0:x16}' -f ($CpuCount - 1)
        $expectedAcks = '{0:x16}' -f (5 * ($CpuCount - 1))
        $reads = [regex]::Matches($serial, "(?m)^VMM:TLB:READ_APS=0x$expectedAps\r?$")
        if ($reads.Count -ne 2 -or $serial -notmatch "(?m)^VMM:TLB:ACKS=0x$expectedAcks\r?$" -or
            $serial -notmatch '(?s)SMP:READY.*VMM:TLB:OK.*LUMIRA:BOOT:OK') {
            throw "Remote TLB invalidation and frame reuse were not verified. Inspect $log"
        }
        $cpuIds = [regex]::Matches($serial, 'SMP:(?:BSP|AP):ID=0x([0-9a-f]{16})')
        $stacks = [regex]::Matches($serial, 'SMP:AP:STACK=0x([0-9a-f]{16})')
        $tables = [regex]::Matches($serial, 'SMP:AP:TABLES=0x([0-9a-f]{16})')
        if ($serial -notmatch "SMP:CPUS=0x$expectedCpus" -or $serial -notmatch "SMP:APS=0x$expectedAps" -or
            $cpuIds.Count -ne $CpuCount -or @($cpuIds.Value -replace 'SMP:(?:BSP|AP):ID=' | Sort-Object -Unique).Count -ne $CpuCount -or
            $stacks.Count -ne ($CpuCount - 1) -or @($stacks | ForEach-Object Value | Sort-Object -Unique).Count -ne ($CpuCount - 1) -or
            $tables.Count -ne ($CpuCount - 1) -or @($tables | ForEach-Object Value | Sort-Object -Unique).Count -ne ($CpuCount - 1)) {
            throw "Processor rendezvous did not match the requested topology. Inspect $log"
        }
        if ($serial -notmatch "(?m)^SCHEDULER:PINNED:CPUS=0x$expectedAps\r?$") {
            throw "Pinned scheduler topology did not match the APs. Inspect $log"
        }
        $online = [regex]::Matches($serial, '(?m)^SMP:AP:ID=(0x[0-9a-f]{16})\r?$')
        $onlineIds = ($online | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
        $apRates = [regex]::Matches($serial, '(?m)^TIMER:AP:ID=(0x[0-9a-f]{16})\r?\nTIMER:AP:DIVIDED_HZ=0x([0-9a-f]{16})\r?$')
        $rateIds = ($apRates | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
        if ($apRates.Count -ne ($CpuCount - 1) -or $rateIds -cne $onlineIds -or
            @($apRates | Where-Object { [Convert]::ToUInt64($_.Groups[2].Value, 16) -eq 0 }).Count -gt 0) {
            throw "Local timers were not calibrated on every AP. Inspect $log"
        }
        if ($Smoke) {
            $userCases = [regex]::Matches($serial, '(?m)^USER:CASE:OK=0x000000000000000([1-6])\r?$')
            $caseIds = ($userCases | ForEach-Object { $_.Groups[1].Value }) -join ','
            $processMarkers = @(
                'USER:RECLAIMED:OK', 'PROCESS:WAIT:TIMEOUT:OK',
                'PROCESS:FAULT:VECTOR=0x000000000000000e',
                'NATIVE:LEGACY_GATE:DENIED', 'PROCESS:EXIT:SECOND=0x5045363455534553',
                'PROCESS:ISOLATION:OK', 'NATIVE:ABI:OK', 'PROCESS:OBJECTS:OK',
                'PROCESS:EVENTS:OK', 'PROCESS:HANDLES:OK', 'PROCESS:RETRY:OK',
                'PROCESS:SHARED_EVENT:WAITING', 'PROCESS:SHARED_EVENT:OK',
                'PROCESS:CHANNEL:WAITING', 'PROCESS:CHANNEL:OK', 'PROCESS:CHANNEL:BUFFERS:OK',
                'PROCESS:CHANNEL:WAITING', 'PROCESS:CHANNEL:EOF', 'PROCESS:CHANNEL:CREATE:OK',
                'PROCESS:CHANNEL:TRANSFER:ACCEPTED', 'PROCESS:CHANNEL:TRANSFER:ABANDONED',
                'PROCESS:CHANNEL:TRANSFER:CLOSED',
                'PROCESS:SERVICE:DENIED', 'PROCESS:SERVICE:CONNECTED', 'PROCESS:SERVICE:CLOSED', 'PROCESS:CANCEL:OK',
                'USER:PE:EXIT=0x5045363455534552\r?\nUSER:PE:RECLAIMED:OK', 'VMM:READY'
            )
            if ($caseIds -cne '1,2,3,4,5,6' -or
                $serial -notmatch '(?s)USER:CPL3:OK.*USER:SCHEDULER:PREEMPTIONS=0x[0-9a-f]*[1-9a-f][0-9a-f]*.*USER:SCHEDULER:EXIT:OK.*USER:RECLAIMED:OK.*VMM:READY.*LUMIRA:BOOT:OK' -or
                $serial -notmatch ('(?s)' + ($processMarkers -join '.*')) -or
                $serial -match 'USER:PE:FAIL:|PROCESS:FAIL:') {
                throw "Ring 3 execution, the native ABI, process lifecycle or reclamation was not verified. Inspect $log"
            }
            $breakpoints = [regex]::Matches($serial, '(?m)^TRAP:BREAKPOINT:AP=(0x[0-9a-f]{16})\r?$')
            $breakpointIds = ($breakpoints | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
            if ($breakpoints.Count -ne ($CpuCount - 1) -or $breakpointIds -cne $onlineIds -or
                $serial -notmatch '(?s)TRAP:BREAKPOINT:BSP:OK.*SCHEDULER:SWITCH:OK.*LUMIRA:BOOT:OK') {
                throw "Restart after breakpoint was not verified on every processor. Inspect $log"
            }
            $apWaits = [regex]::Matches($serial, '(?m)^SCHEDULER:AP-WAIT:ID=(0x[0-9a-f]{16})\r?\nSCHEDULER:AP-WAIT:ONESHOT_TICKS=0x([0-9a-f]{16})\r?\nSCHEDULER:AP-WAIT:PERIODIC_TICKS=0x([0-9a-f]{16})\r?$')
            $waitIds = ($apWaits | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
            if ($apWaits.Count -ne ($CpuCount - 1) -or $waitIds -cne $onlineIds -or
                @($apWaits | Where-Object { [Convert]::ToUInt64($_.Groups[2].Value, 16) -lt 2 -or
                    [Convert]::ToUInt64($_.Groups[3].Value, 16) -lt 2 }).Count -gt 0 -or
                $serial -notmatch '(?s)SCHEDULER:AP-WAIT:OK.*SCHEDULER:WAIT:RECLAIMED:OK.*LUMIRA:BOOT:OK') {
                throw "AP deadlines and wakeup by both local timer modes were not verified. Inspect $log"
            }
            $eventCpus = [regex]::Matches($serial, '(?m)^SCHEDULER:EVENT:REMOTE:CPU=(0x[0-9a-f]{16})\r?$')
            $eventIds = ($eventCpus | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
            if ($eventCpus.Count -ne ($CpuCount - 1) -or $eventIds -cne $onlineIds -or
                (($CpuCount -gt 1) -ne ($serial -match 'SCHEDULER:EVENT:REMOTE:DEADLINE:OK')) -or
                (($CpuCount -gt 2) -ne ($serial -match 'SCHEDULER:EVENT:REMOTE:PEER:OK')) -or
                $serial -notmatch '(?s)SCHEDULER:EVENT:SHARED:OK.*SCHEDULER:WAIT:RECLAIMED:OK.*LUMIRA:BOOT:OK') {
                throw "Cross-CPU event delivery and deadline ordering were not verified. Inspect $log"
            }
            if (($CpuCount -gt 1) -ne ($serial -match '(?m)^SCHEDULER:EVENT:IRQ:REMOTE:OK\r?$') -or
                $serial -notmatch '(?s)SCHEDULER:EVENT:IRQ:LOCAL:OK.*SCHEDULER:WAIT:RECLAIMED:OK.*LUMIRA:BOOT:OK') {
                throw "Event delivery from timer IRQ was not verified. Inspect $log"
            }
            $apSwitches = [regex]::Matches($serial, '(?m)^SCHEDULER:AP-TICK:ID=(0x[0-9a-f]{16})\r?\nSCHEDULER:AP-TICK:SWITCHES=0x([0-9a-f]{16})\r?$')
            $switchIds = ($apSwitches | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
            if ($apSwitches.Count -ne ($CpuCount - 1) -or $switchIds -cne $onlineIds -or
                @($apSwitches | Where-Object { [Convert]::ToUInt64($_.Groups[2].Value, 16) -lt 2 }).Count -gt 0 -or
                $serial -notmatch '(?s)SCHEDULER:AP-TICK:OK.*SCHEDULER:PREEMPT:OK.*LUMIRA:BOOT:OK') {
                throw "Local AP timer preemption was not verified. Inspect $log"
            }
            $overlapCpus = [Math]::Min(2, $CpuCount - 1)
            $overlap = '{0:x16}' -f $overlapCpus
            if ($serial -notmatch "(?m)^SCHEDULER:ASYNC:ACTIVE=0x$overlap\r?$" -or
                $serial -notmatch "(?m)^SCHEDULER:ASYNC:ACKS=0x$expectedAps\r?$" -or
                $serial -notmatch '(?s)VMM:TLB:OK.*SCHEDULER:ASYNC:OK.*SCHEDULER:PINNED:OK') {
                throw "The BSP/AP overlap and TLB acknowledgement were not verified. Inspect $log"
            }
            $reaped = [regex]::Matches($serial, '(?m)^SCHEDULER:ASYNC:REAPED=(0x[0-9a-f]{16})\r?$')
            if ($reaped.Count -ne $overlapCpus) { throw "An async worker was not reclaimed. Inspect $log" }
            for ($i = 0; $i -lt $overlapCpus; ++$i) {
                $target = $overlapCpus - 1 - $i
                if ($reaped[$i].Groups[1].Value -cne $online[$target].Groups[1].Value) {
                    throw "Independent AP batches were not collected in reverse order. Inspect $log"
                }
            }
            $pinned = [regex]::Matches($serial, '(?m)^SCHEDULER:PINNED:CPU=(0x[0-9a-f]{16})\r?$')
            $pinnedIds = ($pinned | ForEach-Object { $_.Groups[1].Value } | Sort-Object) -join ','
            if ($pinned.Count -ne ($CpuCount - 1) -or $pinnedIds -cne $onlineIds -or
                (($CpuCount -gt 1) -ne ($serial -match 'SCHEDULER:PINNED:REUSED')) -or
                $serial -notmatch '(?s)VMM:TLB:OK.*SCHEDULER:PINNED:OK.*LUMIRA:BOOT:OK') {
                throw "Pinned context switching, mailbox reuse or reclamation was not verified. Inspect $log"
            }
            if ($serial -notmatch 'IRQ:MASK:OK' -or $serial -notmatch 'SCHEDULER:SWITCH:OK' -or
                $serial -notmatch 'SCHEDULER:SPAWN:ROLLBACK:OK' -or
                $serial -notmatch 'SCHEDULER:WORKER_YIELDS=0x000000000000000c') {
                throw "Scheduler switching and reclamation were not verified. Inspect $log"
            }
            $idleTicks = [regex]::Match($serial, 'SCHEDULER:WAIT:IDLE_IRQS=0x([0-9a-fA-F]{16})')
            if ($serial -notmatch 'SCHEDULER:WAIT:FIFO:OK' -or $serial -notmatch 'SCHEDULER:WAIT:DEADLINE:OK' -or
                $serial -notmatch 'SCHEDULER:WAIT:DEADLOCK:OK' -or $serial -notmatch 'SCHEDULER:WAIT:RECLAIMED:OK' -or
                !$idleTicks.Success -or [Convert]::ToUInt64($idleTicks.Groups[1].Value, 16) -eq 0) {
                throw "Scheduler wait, wake and idle were not verified. Inspect $log"
            }
            $switches = [regex]::Match($serial, 'SCHEDULER:PREEMPT:SWITCHES=0x([0-9a-fA-F]{16})')
            if ($serial -notmatch 'SCHEDULER:PREEMPT:OK' -or $serial -notmatch 'SCHEDULER:PREEMPT:DEADLINE:OK' -or
                $serial -notmatch 'SCHEDULER:PREEMPT:MASKED:OK' -or
                !$switches.Success -or [Convert]::ToUInt64($switches.Groups[1].Value, 16) -lt 4) {
                throw "Interrupt-driven preemption was not verified. Inspect $log"
            }
            $ticks = [regex]::Match($serial, 'TIMER:IRQ:COUNT=0x([0-9a-fA-F]{16})')
            $elapsed = [regex]::Match($serial, 'TIMER:IRQ:ELAPSED_NS=0x([0-9a-fA-F]{16})')
            $rate = [regex]::Match($serial, 'TIMER:DIVIDED_HZ=0x([0-9a-fA-F]{16})')
            if (!$ticks.Success -or !$elapsed.Success -or !$rate.Success -or
                [Convert]::ToUInt64($ticks.Groups[1].Value, 16) -lt 8 -or
                [Convert]::ToUInt64($rate.Groups[1].Value, 16) -eq 0 -or $serial -notmatch 'TIMER:IRQ:RETURN:OK') {
                throw "Calibrated timer delivery and return were not verified. Inspect $log"
            }
            $elapsedNs = [Convert]::ToUInt64($elapsed.Groups[1].Value, 16)
            if ($elapsedNs -lt 70000000 -or $elapsedNs -gt 240000000) {
                throw "Eight nominal 10 ms periods took $elapsedNs ns. Inspect $log"
            }
        }
        if ($Fault) {
            $vector = @{ ud2 = '0006'; bp = '0003'; pf = '000e'; df = '0008'; ro = '000e'; nx = '000e'; unmap = '000e'; 'guard-low' = '000e'; 'guard-high' = '000e' }[$Fault]
            $errorCode = @{ ud2 = '0000'; bp = '0000'; pf = '0000'; df = '0000'; ro = '0003'; nx = '0011'; unmap = '0000'; 'guard-low' = '0000'; 'guard-high' = '0000' }[$Fault]
            if ($serial -notmatch "EXCEPTION:VECTOR=0x000000000000$vector" -or
                $serial -notmatch "EXCEPTION:ERROR=0x000000000000$errorCode" -or
                $serial -notmatch 'LUMIRA:FAULT:EXPECTED') {
                throw "Expected exception was not observed. Inspect $log"
            }
        }
        Write-Host "PASS: PE32+ QEMU, $MemoryMiB MiB, fault='$Fault', exit $expectedExit. CPUs: $CpuCount. Log: $log"
    } elseif ($Capture) {
        $reportDir = Join-Path $root "build/reports/$Variant"
        New-Item -ItemType Directory -Force -Path $reportDir | Out-Null
        $report = Join-Path $reportDir "$([IO.Path]::GetFileName($logBase)).png"
        $verifyArgs = @()
        if (!$WithoutWallpaper) {
            $verifyArgs = @('--wallpaper', $wallpaperPack)
        }
        Export-BootDisplay $process $listener $TimeoutSeconds $log $runDirectory $report $Resolution $verifyArgs
    } else { $process.WaitForExit() }
} finally {
    if ($started -and !$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    if ($started -and $Capture) {
        ($stderr.GetAwaiter().GetResult() + $stdout.GetAwaiter().GetResult()) |
            Set-Content -LiteralPath "$log.stderr" -Encoding utf8
    }
    if ($null -ne $listener) { $listener.Stop() }
    $process.Dispose()
}
if ((Get-FileHash -LiteralPath $template -Algorithm SHA256).Hash -ne $before) {
    throw 'UEFI VARS template was modified.'
}
