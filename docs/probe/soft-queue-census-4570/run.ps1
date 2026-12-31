# Software batch counts on the i5-4570 (docs\plans\software-d3d-batch-queue.md,
# step 2). Steps, in order:
#   save     copy the PC's driver files and SYSTEM.INI here, changing nothing
#   install  the measurement build, Direct3D=2 and DebugOutput=1, one reset,
#            hashes checked
#   mark     3DMark 2000 for -Seconds, then its counts
#   collect  the counts of any other program, after it has run
#   restore  the saved files and SYSTEM.INI, one reset, hashes checked
# No deletes and no DOS programs on the PC.
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('save', 'install', 'mark', 'collect', 'restore')]
    [string]$Step,
    [Parameter(Mandatory = $true)][string]$Address,
    [string]$Tag = 'run',
    [string]$Package,
    [int]$Seconds = 240,
    # The size Windows starts in, as 'width,height', for install.
    [ValidatePattern('^(\d+,\d+)?$')][string]$StartSize,
    # More [Velocity9x] lines for install, as 'VelocityCore=1'.
    [string[]]$Setting = @(),
    [string]$Agent = $env:V9X_AGENT_CTL
)
$ErrorActionPreference = 'Stop'
if (-not $Agent) { throw 'Set V9X_AGENT_CTL to v9xctl.ps1, or pass -Agent.' }
$repo = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
$saved = Join-Path $repo 'build\census-before'
$work = Join-Path $repo 'build\census-work'
$link = @{ Host = $Address; ConnectTimeoutSeconds = 60 }
$report = 'C:\V9XDIAG\V9XSOFTQ.INI'
# Installed name, and an 8.3 name to stage it under (WININIT.INI needs one).
$names = [ordered]@{
    'V9XDISP.DRV' = 'V9XNDRV.BIN'; 'V9XMINI.VXD' = 'V9XNVXD.BIN'
    'V9XHAL.DLL' = 'V9XNHAL.BIN'; 'V9XSETP.DLL' = 'V9XNSTP.BIN'
    'V9XGL.DLL' = 'V9XNGL.BIN'; 'GLIDE2X.DLL' = 'V9XNG2.BIN'
    'GLIDE3X.DLL' = 'V9XNG3.BIN'; 'ATI3DCIF.DLL' = 'V9XNCIF.BIN'
    'V9XTRACE.EXE' = 'V9XNTRC.BIN'
}

function Ctl([string]$Verb, [hashtable]$Arguments = @{}) {
    $line = & $Agent $Verb @Arguments @link -Json | Select-Object -Last 1
    if ($line) { try { return ($line | ConvertFrom-Json) } catch { } }
    return $null
}
function Put([string]$From, [string]$To) {
    & $Agent put -Source $From -Destination $To @link | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "put $To failed ($LASTEXITCODE)" }
}
function Get-Guest([string]$From, [string]$To) {
    & $Agent get -Source $From -Destination $To @link | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "get $From failed ($LASTEXITCODE)" }
}
function Get-LocalHash([string]$Path) {
    return (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
}
function Assert-Installed([string]$From) {
    $bad = @()
    foreach ($name in $names.Keys) {
        $file = Join-Path $From $name
        if (-not (Test-Path -LiteralPath $file)) { continue }
        # Again when unread: the PC's network can drop just after a start.
        for ($try = 0; $try -lt 4; ++$try) {
            $there = (Ctl hash @{ Path = "C:\WINDOWS\SYSTEM\$name" }).Sha256
            if ($there) { break }
            Start-Sleep -Seconds 3
        }
        if ($there -ne (Get-LocalHash $file)) { $bad += $name }
    }
    if ($bad.Count) { throw "not installed as expected: $($bad -join ', ')" }
    'installed files match'
}
# Stage the files, name them in WININIT.INI, put SYSTEM.INI, reset once.
function Install-Set([string]$From, [string]$SystemIni) {
    if ((Ctl stat @{ Path = 'C:\WINDOWS\WININIT.INI' }).Exists) {
        throw 'WININIT.INI is already there: another change is pending'
    }
    $stage = Join-Path $work ('stage-' + (Get-Date -Format yyyyMMddHHmmss))
    New-Item -ItemType Directory -Force -Path $stage | Out-Null
    $lines = @('[Rename]')
    foreach ($name in $names.Keys) {
        $file = Join-Path $From $name
        if (-not (Test-Path -LiteralPath $file)) { continue }
        Copy-Item -LiteralPath $file -Destination (Join-Path $stage $names[$name])
        $lines += "C:\WINDOWS\SYSTEM\$name=C:\V9XSTAGE\$($names[$name])"
    }
    & $Agent push-tree -Source $stage -Destination 'C:\V9XSTAGE' @link | Out-Null
    if ($LASTEXITCODE -ne 0) { throw 'push-tree failed' }
    $rename = Join-Path $work 'WININIT.INI'
    [IO.File]::WriteAllText($rename, (($lines -join "`r`n") + "`r`n"),
        [Text.Encoding]::ASCII)
    Put $SystemIni 'C:\WINDOWS\SYSTEM.INI'
    Put $rename 'C:\WINDOWS\WININIT.INI'
    $boot = Ctl reset @{ WaitSeconds = 420 }
    $desk = Ctl wait-desktop @{ WaitSeconds = 120; DismissLogon = $true }
    "boot $($boot.PreviousBootCounter) -> $($boot.BootCounter), desktop=$($desk.DesktopReady)"
    Assert-Installed $From
}
$modeKey = 'HKLM\Config\0001\Display\Settings'
function Get-StartSize {
    $mode = (Ctl display).SavedMode
    return "$($mode.Width),$($mode.Height)"
}
function Set-StartSize([string]$Size) {
    if ((Get-StartSize) -eq $Size) { return }
    $null = Ctl reg @{ Key = $modeKey; Set = $true; Name = 'Resolution'
        String = $Size }
    if ((Get-StartSize) -ne $Size) { throw "starting size $Size was not set" }
}
function Get-Mode {
    $mode = (Ctl display).CurrentMode
    $text = (Ctl cat @{ RemotePath = 'C:\V9XDIAG\V9XHW.INI' }).Text
    $shadow = [regex]::Match($text, '(?m)^ScreenShadow=(\S+)').Groups[1].Value
    return "mode=$($mode.Width)x$($mode.Height)x$($mode.BitsPerPixel) ScreenShadow=$shadow"
}
function Get-Beat {
    $run = Ctl exec @{ Application = 'C:\WINDOWS\SYSTEM\V9XTRACE.EXE'
        Arguments = '-beat'; WorkingDirectory = 'C:\V9XDIAG'; TimeoutSeconds = 30 }
    $values = @{}
    # Not run: the file is from an earlier boot, its clock too.
    if (-not $run -or -not $run.Success) { return $values }
    $text = (Ctl cat @{ RemotePath = 'C:\V9XDIAG\V9XBEAT.INI' }).Text
    foreach ($line in ($text -split "`r?`n")) {
        if ($line -match '^([A-Za-z0-9]+)=(\d+)$') {
            $values[$Matches[1]] = [uint64]$Matches[2]
        }
    }
    return $values
}
function Save-Counts {
    $to = Join-Path $PSScriptRoot "$Tag-V9XSOFTQ.INI"
    Get-Guest $report $to
    if (-not (Select-String -LiteralPath $to -Pattern '^Complete=1' -Quiet)) {
        throw "$to is not a whole report"
    }
    "counts: $to"
}

New-Item -ItemType Directory -Force -Path $work | Out-Null
"== $Step $Tag $(Get-Date -Format HH:mm:ss)"
switch ($Step) {
    'save' {
        # Never over an earlier copy: after install that would save our build.
        if (Test-Path -LiteralPath $saved) { throw "$saved is already there" }
        $partial = "$saved-partial"
        New-Item -ItemType Directory -Force -Path $partial | Out-Null
        foreach ($name in $names.Keys) {
            if ((Ctl stat @{ Path = "C:\WINDOWS\SYSTEM\$name" }).Exists) {
                Get-Guest "C:\WINDOWS\SYSTEM\$name" (Join-Path $partial $name)
            } else { "  not on the PC: $name" }
        }
        Get-Guest 'C:\WINDOWS\SYSTEM.INI' (Join-Path $partial 'SYSTEM.INI')
        Set-Content -LiteralPath (Join-Path $partial 'start-size.txt') -Value (Get-StartSize)
        Assert-Installed $partial
        Rename-Item -LiteralPath $partial -NewName (Split-Path -Leaf $saved)
        "saved in $saved"
    }
    'install' {
        $before = Join-Path $saved 'SYSTEM.INI'
        if (-not (Test-Path -LiteralPath $before)) { throw 'run -Step save first' }
        if (-not $Package) { throw 'name the measurement -Package' }
        $latin = [Text.Encoding]::GetEncoding(28591)
        $text = $latin.GetString([IO.File]::ReadAllBytes($before))
        $at = $text.IndexOf("[Velocity9x]`r`n")
        if ($at -lt 0) { throw 'SYSTEM.INI has no [Velocity9x] section' }
        # First in the section, so each wins over a later key of that name.
        # The HAL writes no report with debug output off.
        $ini = Join-Path $work 'SYSTEM.INI'
        [IO.File]::WriteAllBytes($ini,
            $latin.GetBytes($text.Insert($at + 14,
                ((@('Direct3D=2', 'DebugOutput=1') + $Setting) -join "`r`n") + "`r`n")))
        if ($StartSize) { Set-StartSize $StartSize }
        Install-Set $Package $ini
        Get-Mode
    }
    'mark' {
        # 3DMark 2000 aborts when it starts soon after a restart.
        while ((Get-Beat)['Tick'] -lt 180000) { Start-Sleep -Seconds 10 }
        $folder = 'C:\Program Files\MadOnion.com\3DMark2000'
        $null = Ctl exec @{ Application = "$folder\3DMark2000.exe"
            WorkingDirectory = $folder; Detach = $true }
        $null = Ctl wait-window @{ Title = '3DMark2000'; WaitSeconds = 30 }
        # The Start button of a window centred on the desktop.
        $desk = (Ctl display).CurrentMode
        $x = 481 - (1024 - $desk.Width) / 2
        $y = 408 - (768 - $desk.Height) / 2
        $started = $false
        for ($try = 0; $try -lt 8 -and -not $started; ++$try) {
            $null = Ctl input @{ Sequence = "move $x,$y; click left" }
            $window = Ctl wait-window @{ Title = '3DMark - Display Window'
                WaitSeconds = 5 }
            $started = [bool]$window.Success
        }
        if (-not $started) { throw '3DMark did not start its test' }
        $log = Join-Path $PSScriptRoot "$Tag-3dmark2000.txt"
        Get-Mode | Tee-Object -FilePath $log
        $end = (Get-Date).AddSeconds($Seconds)
        while ((Get-Date) -lt $end) {
            $beat = Get-Beat
            "tick=$($beat['Tick']) flips=$($beat['FlipHandled']) draws=$($beat['D3dRenderPrimitiveCalls'])" |
                Tee-Object -FilePath $log -Append
            # Rarely: each look takes time from the one core being measured.
            Start-Sleep -Seconds 20
        }
        "killed=$((Ctl kill @{ Name = '3DMARK2000.EXE' }).Success)"
        Save-Counts
    }
    'collect' { Save-Counts }
    'restore' {
        Set-StartSize (Get-Content -LiteralPath (Join-Path $saved 'start-size.txt') -TotalCount 1)
        Install-Set $saved (Join-Path $saved 'SYSTEM.INI')
        Get-Mode
        $ini = (Ctl hash @{ Path = 'C:\WINDOWS\SYSTEM.INI' }).Sha256
        "SYSTEM.INI as before: $($ini -eq (Get-LocalHash (Join-Path $saved 'SYSTEM.INI')))"
    }
}
"== done $Step $Tag $(Get-Date -Format HH:mm:ss)"
