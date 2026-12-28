# Run the release checks on real machines: install each machine's family
# package, prove it installed, run the four probes, and write one evidence
# folder per machine plus the release-checks record for docs\decisions, which
# says what changed since the last release's checks.
#
# Until 0.38.0 this was a script rewritten for every release in a session's
# scratch folder (relcheck.ps1, relcheck037.ps1); the 0.34.0 one is already
# gone. The traps it learned are kept here:
#   - The probes are rebuilt first, with the packages' build id. run-checks.ps1
#     does not build them, and a stale V9XR3DP reads FAIL-NEGOTIATE.
#   - The package is installed by WININIT.INI renames and a `reset`, never
#     NUL= lines or deletes (they stop Windows rebooting itself), and never
#     over a WININIT.INI that is already pending.
#   - A transport error right after `reset` can read as a hash mismatch, so a
#     mismatch is hashed once more before it is believed.
#   - V9XD32's switches start with '/', which Git Bash rewrites; they are only
#     ever passed inside PowerShell.
#
# Machines are independent, so each runs in its own PowerShell process and the
# whole run takes as long as the slowest machine. The machine list names hosts
# and remote-help relay ids, so it lives outside this repository: pass
# -MachineList or set V9X_RELEASE_MACHINES. Its format is described at the top
# of the file itself; in short, a .psd1 with ControllerPath and Machines, each
# machine a Name, Family, Host or Relay (and a Port beside Host for an
# emulator guest on a forwarded port), D32Runs, and PciId: the display
# card's VVVV:DDDD id (an array for more than one), checked before anything is
# installed. A machine whose present card differs is skipped and its row in
# the record says so. RestartVerb = 'reboot' restarts after the install
# through Windows instead of v9xctl's reset (CF9h), for a board that ignores
# the reset (vico's PII on Windows 95: the job stayed pending, 2026-12-01).
# ThreeDMarkDir names 3DMark 2000's folder where it is not MadOnion's
# default (the Voodoo5's is under Program Files\FutureMark).
[CmdletBinding()]
param(
    [string]$MachineList = $env:V9X_RELEASE_MACHINES,
    # Run only these machines (by Name). Default: every enabled machine.
    [string[]]$Machine,
    # Default: docs\probe\<version>-release-checks-<date>.
    [string]$OutDir,
    # An earlier release's evidence folder to compare against. Default: the
    # newest other docs\probe\*-release-checks-* folder.
    [string]$Previous,
    # Run the probes on the driver each machine has now: no install, no hash
    # check. Writes <name>-before folders, as the 0.37.0 checks did by hand.
    [switch]$Baseline,
    # Keep the probes already in build\ (they must carry the packages' build
    # id; the summary flags any that do not).
    [switch]$SkipProbeBuild,
    # Also run 3DMark 2000 on machines whose entry has a ThreeDMark sequence,
    # with V9XTRACE grabbing frames.
    [switch]$ThreeDMark,
    # Stop 3DMark this many minutes after it starts drawing; 0 runs it to
    # its score. Three minutes covers the first game test, where the grabs
    # are taken and every counter that has caught a fault (draws into the
    # page on screen, point-sampled magnification, engine stalls) moves; a
    # whole run took 6 to 16 minutes in the 0.47.0 checks.
    [ValidateRange(0, 30)]
    [int]$ThreeDMarkMinutes = 3,
    # Write the record for an existing -OutDir without running anything:
    # after rerunning one machine, or to compare two earlier folders.
    [switch]$SummaryOnly,
    # A machine that has not answered its first call by then is skipped and
    # the run goes on with the ones that did. A remote-help machine takes up
    # to 60 s to pick up a session (it checks in once a minute when idle).
    [ValidateRange(30, 900)]
    [int]$ReachSeconds = 65,
    # Only find out which machines answer: every machine in the list,
    # switched off or not, asked once in parallel, then a table. Nothing is
    # built, installed or run. Pick from it with -Machine.
    [switch]$List,
    # Leave every agent as it is (by default one older than the agent
    # repository's build\install package is hot-updated first). Agents
    # below 0.17.0 are refused either way.
    [switch]$NoAgentUpdate,
    # Internal: run one machine. The parent starts one process per machine.
    [string]$Worker
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
# powershell -File passes -Machine a,b as the single string "a,b".
$Machine = @($Machine | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\agent.ps1")

# The installed set: what WININIT.INI renames into C:\WINDOWS\SYSTEM. The
# staged names are 8.3 and distinct, so a half-finished install is visible
# as a staged file that is still there.
# They are staged in one folder so one push-tree call sends them all: over
# the relay every call opens a session, and eight puts with a hash each
# were 2.4 of an RS690 run's 8 minutes.
$stageDir = 'C:\V9XSTAGE'
$installFiles = [ordered]@{
    'V9XDISP.DRV'  = 'C:\V9XSTAGE\V9XNDRV.BIN'
    'V9XMINI.VXD'  = 'C:\V9XSTAGE\V9XNVXD.BIN'
    'V9XHAL.DLL'   = 'C:\V9XSTAGE\V9XNHAL.BIN'
    'V9XSETP.DLL'  = 'C:\V9XSTAGE\V9XNSTP.BIN'
    'V9XGL.DLL'    = 'C:\V9XSTAGE\V9XNGL.BIN'
    'GLIDE2X.DLL'  = 'C:\V9XSTAGE\V9XNG2.BIN'
    'GLIDE3X.DLL'  = 'C:\V9XSTAGE\V9XNG3.BIN'
    'ATI3DCIF.DLL' = 'C:\V9XSTAGE\V9XNCIF.BIN'
    # The trace tool too, which the INF also puts in SYSTEM: without it a
    # machine kept the V9XTRACE of its last Have Disk install, and a user's
    # report from it read abi-mismatch against the new driver (M-7V636C,
    # 0.59.0's tool under 1.7.0's driver, docs\issues\2026-11-21-riva128-
    # owner-game-notes-0.59.0.md, 2026-12-13).
    'V9XTRACE.EXE' = 'C:\V9XSTAGE\V9XNTRC.BIN'
}
$guestDir = 'C:\V9XREL'
# Probe executable -> the report it leaves in C:\V9XDIAG and the local name
# prefix the evidence folders have used since 0.34.0.
$probeReports = @(
    @{ Exe = 'V9XGLP.EXE'; Report = 'V9XGLP.INI'; Prefix = 'glp' }
    @{ Exe = 'V9XGLIDP.EXE'; Report = 'V9XGLIDP.INI'; Prefix = 'glidp' }
    @{ Exe = 'V9XR3DP.EXE'; Report = 'V9XR3DP.INI'; Prefix = 'r3dp' }
    # From 0.48.0. DirectDraw and OpenGL presents into a window, timed and
    # read back through GDI: what windowed Quake 3 found in 0.47.0's screen
    # shadow (docs\decisions\2026-11-12-ati-screen-shadow.md).
    @{ Exe = 'V9XWPRS.EXE'; Report = 'V9XWPRS.INI'; Prefix = 'wprs' }
    # From 1.13.0. DirectX 9 on the HAL, its vertex and pixel shaders
    # against the runtime's own. None of the others draws with a DirectX 9
    # shader: they all passed a driver that dropped every such draw on the
    # GCN Radeons (docs\issues\2026-12-28-gcn-vertex-shader-draws-
    # dropped.md).
    @{ Exe = 'V9XD9.EXE'; Report = 'V9XD9.TXT'; Prefix = 'd3d9' }
    # Last: the frame buffer against what GDI reads, after every probe has
    # drawn and closed its window.
    @{ Exe = 'V9XFBCMP.EXE'; Report = 'V9XFBCMP.INI'; Prefix = 'fbcmp' }
)

function Import-V9xMachineList {
    if (-not $MachineList) {
        throw ("Pass -MachineList or set V9X_RELEASE_MACHINES to the release " +
               "machine list (.psd1). It is kept outside the repository.")
    }
    if (-not (Test-Path -LiteralPath $MachineList)) {
        throw "Machine list not found: $MachineList"
    }
    $machineSet = Import-PowerShellDataFile -LiteralPath $MachineList
    foreach ($entry in $machineSet.Machines) {
        if (-not $entry.Name -or -not $entry.Family) {
            throw "Every machine in $MachineList needs Name and Family."
        }
        if ([bool]$entry.Host -eq [bool]$entry.Relay) {
            throw "Machine $($entry.Name) needs exactly one of Host and Relay."
        }
    }
    return $machineSet
}

# Every line of a probe report that is a verdict: the Result and Failures
# lines, any key ending in Result, and any value whose first word is a
# verdict (V9XD32's T4Flat=EXACT, V9XGLIDP's Triangle=FAIL read=...).
function Get-V9xProbeVerdicts {
    param([Parameter(Mandatory = $true)][string]$Path)

    $verdicts = [ordered]@{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -notmatch '^([A-Za-z][A-Za-z0-9]*)=(.*)$') {
            continue
        }
        $key = $Matches[1]
        $value = $Matches[2].Trim()
        $word = ($value -split '\s+')[0]
        $isVerdict = ($key -eq 'Result' -or $key -eq 'Failures' -or
            $key -match 'Result$' -or
            $word -match '^(PASS|FAIL|EXACT|COMPLETE|SKIP|NO-|FAIL-|SKIP-)')
        if ($isVerdict -and -not $verdicts.Contains($key)) {
            $verdicts[$key] = $value
        }
    }
    return $verdicts
}

# The display cards Configuration Manager has a devnode for this boot, as
# VVVV:DDDD, from a V9XTRACE snapshot's [Card] section (CardNId is the
# Enum\PCI key, VEN_1002&DEV_9901&SUBSYS_...; CardNPresent is 1 or 0).
function Get-V9xPresentCards {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        return @()
    }
    $section = ''
    $ids = @{}
    $flags = @{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^\[(.+)\]\s*$') {
            $section = $Matches[1]
            continue
        }
        if ($section -ne 'Card') {
            continue
        }
        if ($line -match '^Card(\d+)Id=VEN_([0-9A-Fa-f]{4})&DEV_([0-9A-Fa-f]{4})') {
            $ids[$Matches[1]] = "$($Matches[2]):$($Matches[3])".ToUpper()
        } elseif ($line -match '^Card(\d+)Present=(\d+)') {
            $flags[$Matches[1]] = $Matches[2]
        }
    }
    return @($ids.Keys | Sort-Object | Where-Object { $flags[$_] -eq '1' } |
        ForEach-Object { $ids[$_] } | Select-Object -Unique)
}

function Get-V9xVerdictWord {
    param([string]$Value)
    return ($Value -split '\s+')[0]
}

# ---------------------------------------------------------------- worker ---

if ($Worker) {
    # A v9xctl call that fails reports it in its result; the steps below check
    # what they need and throw themselves, as relcheck037.ps1 did.
    $ErrorActionPreference = "Continue"
    # Every log line carries the time since the worker started, so a run
    # says where its minutes went (an RS690 run took 8 with no way to split
    # the reset from the relay transfers).
    $workerStart = Get-Date
    function Note {
        param([string]$Text)
        Write-Output ("[+{0:m\:ss}] {1}" -f ((Get-Date) - $workerStart), $Text)
    }
    $machineSet = Import-V9xMachineList
    $entry = @($machineSet.Machines | Where-Object { $_.Name -eq $Worker })[0]
    if (-not $entry) {
        throw "No machine $Worker in $MachineList."
    }
    $controller = $machineSet.ControllerPath
    # The agent install package (lib\agent.ps1): the agent repository's
    # build\install, unless the list names another AgentInstall folder.
    $agentPackage = Get-V9xAgentPackage -ControllerPath $controller -Install $machineSet.AgentInstall
    $package = Join-Path $repoRoot "build\win98se-$($entry.Family)"
    # A released package unpacked somewhere else, to run today's probes
    # against an earlier driver (an A/B, never a release check).
    if ($entry.PackageDir) { $package = [string]$entry.PackageDir }

    # A family whose card has its own Glide (3dfx) ships neither Glide DLL;
    # staging what the package does not hold would copy nothing and then
    # fail the hash check against the card's own driver.
    foreach ($name in @($installFiles.Keys)) {
        if (-not (Test-Path -LiteralPath (Join-Path $package $name))) {
            $installFiles.Remove($name)
        }
    }
    $machineDir = Join-Path $OutDir $(if ($Baseline) { "$Worker-before" } else { $Worker })
    New-Item -ItemType Directory -Force -Path $machineDir | Out-Null
    $connection = if ($entry.Relay) { @{ Relay = $entry.Relay } } else { @{ Host = $entry.Host } }
    # An emulator guest is one of several on the same host, told apart by
    # its forwarded port.
    if ($entry.Port) { $connection.Port = [int]$entry.Port }
    $status = [ordered]@{
        Name = $Worker; Family = $entry.Family; Baseline = [bool]$Baseline
        BootBefore = $null; BootAfter = $null; Installed = $null; Error = $null
        Offline = $false; Agent = $null; Boot = $null; Desktop = $null; AnswerSeconds = $null
        ThreeDMark = $null; Counters = $null; CounterFlags = $null
        Adapter = $null; AdapterMismatch = $false
    }

    function Invoke-Ctl {
        param([string]$Verb, [hashtable]$Arguments = @{}, [int]$Timeout = 60)
        # v9xctl allows at most 120. A long exec or reset does not need more:
        # the verb's own TimeoutSeconds or wait governs it.
        $output = & $controller $Verb @Arguments @connection `
            -ConnectTimeoutSeconds ([Math]::Min($Timeout, 120)) -Json
        if (-not $output) {
            return $null
        }
        return ($output | Select-Object -Last 1) | ConvertFrom-Json
    }
    function Get-GuestFile {
        param([string]$From, [string]$To)
        & $controller get -Source $From -Destination $To @connection `
            -ConnectTimeoutSeconds 60 | Out-Null
    }
    # One file: put commits only after the machine has checked its size and
    # CRC32 (host-cli.md), so a failed put is the exit code, and no hash
    # call - another relay session - follows it.
    function Send-GuestFile {
        param([string]$From, [string]$To)
        for ($try = 1; $try -le 2; ++$try) {
            & $controller put -Source $From -Destination $To @connection `
                -ConnectTimeoutSeconds 60 | Out-Null
            if ($LASTEXITCODE -eq 0) {
                return
            }
            Note "put $To attempt $try failed, exit $LASTEXITCODE"
        }
        throw "Could not put $To."
    }
    # A folder in one call: push-tree sends every file over one session,
    # each checked as a put is.
    function Push-GuestTree {
        param([string]$From, [string]$To)
        for ($try = 1; $try -le 2; ++$try) {
            & $controller push-tree -Source $From -Destination $To @connection `
                -ConnectTimeoutSeconds 120 | Out-Null
            if ($LASTEXITCODE -eq 0) {
                return
            }
            Note "push-tree $To attempt $try failed, exit $LASTEXITCODE"
        }
        throw "Could not push $From to $To."
    }
    # Local folders for the trees, this worker's own.
    $localTemp = Join-Path ([IO.Path]::GetTempPath()) `
        ("v9xrc-{0}-{1}" -f $Worker, [guid]::NewGuid().ToString('N').Substring(0, 8))
    New-Item -ItemType Directory -Force -Path $localTemp | Out-Null
    # The desktop, in 30-second agent-side rounds. Each round cancels a
    # Windows 9x startup logon (the GM965's "Enter Network Password" after
    # every reset). Between rounds any other dialog is looked for: one that
    # is up will not go away by waiting, so the worker stops with its text
    # instead of sitting out the whole budget (0.51.0's HD 2600 XT spent
    # 7 min at a display-settings dialog).
    function Wait-GuestDesktop {
        param([int]$Seconds)
        $began = Get-Date
        $lastDialog = $null
        while ($true) {
            $desktop = Invoke-Ctl wait-desktop @{ WaitSeconds = 30; DismissLogon = $true } 60
            if ($desktop -and $desktop.Success -and $desktop.DesktopReady) {
                if ($desktop.LogonDismissed) {
                    Note "logon dialog cancelled"
                }
                return
            }
            $listed = Invoke-Ctl windows
            $dialog = @($listed.Windows | Where-Object { $_.Class -eq '#32770' -and $_.Title }) | Select-Object -First 1
            # The same dialog over two rounds: one passing during startup
            # is not a verdict.
            $seenTwice = ($dialog -and $lastDialog -eq $dialog.Title)
            $lastDialog = $(if ($dialog) { $dialog.Title })
            if ($seenTwice) {
                $detail = Invoke-Ctl windows @{ Title = $dialog.Title; Controls = $true }
                $text = @($detail.Windows | Select-Object -First 1 | ForEach-Object { $_.Controls } |
                    Where-Object { $_.Text } | ForEach-Object { $_.Text -replace '\s+', ' ' }) -join ' | '
                throw "Desktop not ready: dialog '$($dialog.Title)' is up ($text); look at the machine."
            }
            if (((Get-Date) - $began).TotalSeconds -ge $Seconds) {
                throw "Desktop not ready after $Seconds s and no dialog to say why; look at the machine."
            }
        }
    }
    function Test-Installed {
        param([string]$Name)
        $hash = Invoke-Ctl hash @{ Path = "C:\WINDOWS\SYSTEM\$Name"; Source = (Join-Path $package $Name) }
        return ($hash -and $hash.Matches)
    }

    try {
        # One call first, so an offline machine costs one timeout. A relay
        # call to a machine that has stopped checking in waits at least 150 s
        # (v9xctl's relay open wait), and every later call would wait again:
        # with the puts' retries, over an hour for that worker, and the
        # parent waits for every worker.
        $asked = Get-Date
        $info = Invoke-Ctl info @{} 10
        if (-not $info -or -not $info.Success) {
            $status.Offline = $true
            throw "Not reachable."
        }
        $status.Agent = $info.AgentVersion
        $status.Boot = $info.BootCounter
        $status.Desktop = $info.DesktopReady
        $status.AnswerSeconds = [int]((Get-Date) - $asked).TotalSeconds
        Note "agent $($info.AgentVersion), boot $($info.BootCounter), desktop $($info.DesktopReady)"

        # The agent first, before anything waits on it: the steps below use
        # reset -DismissLogon and wait-desktop -DismissLogon (0.17.0) and
        # wait-fault (0.16.0), and every older agent cost minutes in waits
        # the newer verbs end at once (0.51.0's GM965 sat 7 min at its
        # network-password box). An agent older than the built install
        # package is hot-updated (0.6.0+, no Windows restart); a machine
        # whose entry says AgentUpdate = $false is only refused when it is
        # below the minimum. -List updates too, so a listing leaves the
        # fleet ready.
        $info = Update-V9xAgent -Package $agentPackage -KnownInfo $info `
            -NoUpdate:($NoAgentUpdate -or $entry.AgentUpdate -eq $false) `
            -Call { param($Verb, $Arguments) Invoke-Ctl $Verb $Arguments 120 } `
            -Log { param($Text) Note $Text }
        $status.Agent = $info.AgentVersion

        # The display card before anything is installed. Remote-help owners
        # swap cards between our runs: on 2026-11-19 M-D7TFW4 had an HD 7470
        # fitted where the list said HD 7660D, and the ati package and every
        # probe ran on it and were reported as Trinity's
        # (docs\issues\2026-11-19-release-probes-missed.md, entry 8). The
        # package's V9XTRACE reads which display devnodes Configuration
        # Manager has this boot ([Card], CardNPresent); Enum\PCI alone keeps
        # every card the machine ever held. The list's PciId names the
        # expected VVVV:DDDD id or ids: each must be present, and no other
        # display card may be.
        $null = Invoke-Ctl mkdir @{ Path = $guestDir }
        Send-GuestFile (Join-Path $package 'V9XTRACE.EXE') "$guestDir\V9XTRACE.EXE"
        $null = Invoke-Ctl exec @{ Application = "$guestDir\V9XTRACE.EXE"; WorkingDirectory = $guestDir; TimeoutSeconds = 120 } 150
        $latest = Invoke-Ctl cat @{ RemotePath = 'C:\V9XDIAG\V9XSNAL.TXT' }
        $snapshotPath = $(if ($latest -and $latest.Text) {
            @($latest.Text -split "`r?`n" | Where-Object { $_.Trim() })[0] })
        $cardLocal = Join-Path $machineDir 'cards-V9XSNA.INI'
        if ($snapshotPath) {
            Get-GuestFile $snapshotPath.Trim() $cardLocal
        }
        $present = @(Get-V9xPresentCards -Path $cardLocal)
        if ($present.Count -eq 0) {
            throw "Could not read the display card (V9XTRACE [Card] has no present card)."
        }
        $status.Adapter = ($present -join ', ')
        Note "display card present: $($status.Adapter)"
        if (-not $entry.PciId) {
            Note "the list gives no PciId for $Worker; card not compared"
        } else {
            $expected = @($entry.PciId | ForEach-Object { $_.ToUpper() })
            $missing = @($expected | Where-Object { $_ -notin $present })
            $extra = @($present | Where-Object { $_ -notin $expected })
            if ($missing.Count -gt 0 -or $extra.Count -gt 0) {
                $status.AdapterMismatch = $true
                throw ("Display card $($status.Adapter) present; the list expects " +
                       "$($expected -join ', '). Not installing.")
            }
        }

        if ($List) {
            exit 0
        }

        if (-not $Baseline) {
            $pending = Invoke-Ctl stat @{ Path = 'C:\WINDOWS\WININIT.INI' }
            if ($pending.Exists) {
                throw "A WININIT.INI is already pending; not installing over it."
            }
            $lines = @('[Rename]')
            $stageLocal = Join-Path $localTemp 'stage'
            New-Item -ItemType Directory -Force -Path $stageLocal | Out-Null
            foreach ($name in $installFiles.Keys) {
                Copy-Item -LiteralPath (Join-Path $package $name) `
                    -Destination (Join-Path $stageLocal (Split-Path -Leaf $installFiles[$name]))
                $lines += "C:\WINDOWS\SYSTEM\$name=$($installFiles[$name])"
            }
            Push-GuestTree $stageLocal $stageDir
            $wininit = Join-Path $machineDir 'WININIT.INI'
            [IO.File]::WriteAllText($wininit, (($lines -join "`r`n") + "`r`n"),
                [Text.Encoding]::ASCII)
            & $controller put -Source $wininit -Destination 'C:\WINDOWS\WININIT.INI' `
                @connection -ConnectTimeoutSeconds 60 | Out-Null
            $restart = if ($entry.RestartVerb -eq 'reboot') { 'reboot' } else { 'reset' }
            Note "staged $($installFiles.Count) files; resetting ($restart)"
            # The i5-4570 takes over five minutes to come back, so the reset
            # waits that long for the agent. The desktop is waited for
            # separately, in short rounds, below.
            $reset = Invoke-Ctl $restart @{ WaitSeconds = 420 } 60
            $status.BootBefore = $reset.PreviousBootCounter
            $status.BootAfter = $reset.BootCounter
            Note "reset: boot $($reset.PreviousBootCounter) -> $($reset.BootCounter)"
            Wait-GuestDesktop 240

            # WININIT renamed every staged file away, or it did not: one list
            # of the staging folder says which, where eight stats did.
            $left = @()
            $listed = Invoke-Ctl list @{ Path = $stageDir }
            if ($listed -and $listed.Entries) {
                $left = @($listed.Entries | ForEach-Object { $_.Name.ToUpper() })
            }
            $installed = 0
            foreach ($name in $installFiles.Keys) {
                if ((Split-Path -Leaf $installFiles[$name]).ToUpper() -in $left) {
                    Note "staged file still present: $($installFiles[$name])"
                    continue
                }
                if ((Test-Installed $name) -or (Test-Installed $name)) {
                    $installed++
                } else {
                    Note "hash mismatch: $name"
                }
            }
            $status.Installed = $installed
            Note "installed: $installed of $($installFiles.Count)"
            if ($installed -ne $installFiles.Count) {
                throw "The package is not installed as built."
            }
        } elseif (-not $info.DesktopReady) {
            # The probes need the desktop. A machine idle at its desktop
            # reports ready at once; one that is not (RIVA 128ZX on
            # 2026-11-06: a dialog, a locked screen) did not become ready in
            # 120 s either, so fail fast and say so.
            Wait-GuestDesktop 30
        }

        $null = Invoke-Ctl mkdir @{ Path = $guestDir }
        $probes = [ordered]@{
            'V9XD32.EXE'   = Join-Path $repoRoot 'build\d3d32-probe\V9XD32.EXE'
            'V9XGLP.EXE'   = Join-Path $repoRoot 'build\gl-probe\V9XGLP.EXE'
            'V9XGLIDP.EXE' = Join-Path $repoRoot 'build\glide-probe\V9XGLIDP.EXE'
            'V9XR3DP.EXE'  = Join-Path $repoRoot 'build\r3d-probe\V9XR3DP.EXE'
            'V9XWPRS.EXE'  = Join-Path $repoRoot 'build\wpresent-probe\V9XWPRS.EXE'
            'V9XD9.EXE'    = Join-Path $repoRoot 'build\d3d9-probe\V9XD9.EXE'
            'V9XFBCMP.EXE' = Join-Path $repoRoot 'build\fbcmp-probe\V9XFBCMP.EXE'
            'V9XTRACE.EXE' = Join-Path $package 'V9XTRACE.EXE'
        }
        # Only the probes that changed are sent. V9XREL.SUM on the machine
        # lists the SHA-256 of what the last run put there; one get of it
        # replaces a hash call per file, and a rerun of the same build sends
        # nothing. The probes' Build= lines still say which build ran.
        $sumName = 'V9XREL.SUM'
        $sumLocal = Join-Path $localTemp $sumName
        Get-GuestFile "$guestDir\$sumName" $sumLocal
        $had = @{}
        if (Test-Path -LiteralPath $sumLocal) {
            foreach ($line in [IO.File]::ReadAllLines($sumLocal)) {
                if ($line -match '^([0-9A-F]{64}) (\S+)$') {
                    $had[$Matches[2]] = $Matches[1]
                }
            }
        }
        $probeLocal = Join-Path $localTemp 'probes'
        New-Item -ItemType Directory -Force -Path $probeLocal | Out-Null
        $sumLines = @()
        $changed = 0
        foreach ($name in $probes.Keys) {
            $sha = (Get-FileHash -Algorithm SHA256 -LiteralPath $probes[$name]).Hash
            $sumLines += "$sha $name"
            if ($had[$name] -ne $sha) {
                Copy-Item -LiteralPath $probes[$name] -Destination (Join-Path $probeLocal $name)
                ++$changed
            }
        }
        if ($changed -gt 0) {
            [IO.File]::WriteAllText((Join-Path $probeLocal $sumName),
                (($sumLines -join "`r`n") + "`r`n"), [Text.Encoding]::ASCII)
            Push-GuestTree $probeLocal $guestDir
        }
        Note "probes in place: sent $changed of $($probes.Count)"

        # 3DMark before the probes: FilterMagSeen is a mask since boot and
        # cannot be subtracted, so a probe that asked for LINEAR first would
        # hide a point-sampling 3DMark. After an install's reset the mask
        # then holds 3DMark's requests alone.
        if ($ThreeDMark -and $entry.ThreeDMark) {
            $grabDir = Join-Path $machineDir '3dmark2000-grab'
            New-Item -ItemType Directory -Force -Path $grabDir | Out-Null
            $traceArgs = @{ Application = "$guestDir\V9XTRACE.EXE"; WorkingDirectory = $guestDir; TimeoutSeconds = 120 }

            # A full V9XTRACE snapshot, fetched by the name the run itself
            # wrote to V9XSNAL.TXT: it rolls over eight names, so a fixed
            # V9XSNA7.INI is right only once all eight are taken.
            function Save-Snapshot {
                param([string]$Destination)
                $null = Invoke-Ctl exec $traceArgs 150
                $latest = Invoke-Ctl cat @{ RemotePath = 'C:\V9XDIAG\V9XSNAL.TXT' }
                if (-not $latest -or -not $latest.Text) {
                    return
                }
                $guestPath = @($latest.Text -split "`r?`n" | Where-Object { $_.Trim() })[0]
                if ($guestPath) {
                    Get-GuestFile $guestPath.Trim() $Destination
                }
            }
            function Read-SnapshotCounters {
                param([string]$Path)
                $values = @{}
                if (-not (Test-Path -LiteralPath $Path)) {
                    return $values
                }
                foreach ($line in [IO.File]::ReadAllLines($Path)) {
                    if ($line -match '^([A-Za-z0-9]+)=(0x[0-9A-Fa-f]+|\d+)$') {
                        $values[$Matches[1]] = [uint32]$(if ($Matches[2] -like '0x*') {
                            [Convert]::ToUInt32($Matches[2].Substring(2), 16) } else { $Matches[2] })
                    }
                }
                return $values
            }

            Save-Snapshot (Join-Path $grabDir 'snapshot-before.ini')
            $null = Invoke-Ctl exec ($traceArgs + @{ Arguments = '-grab:40x10' }) 150
            # Where 3DMark 2000 is installed: MadOnion's own folder unless the
            # entry names another (a later installer used FutureMark's).
            $markDir = if ($entry.ThreeDMarkDir) { [string]$entry.ThreeDMarkDir }
                       else { 'C:\Program Files\MadOnion.com\3DMark2000' }
            $null = Invoke-Ctl exec @{
                Application = "$markDir\3DMark2000.exe"
                WorkingDirectory = $markDir; Detach = $true
            }
            # Every step is checked: on 2026-11-06 the start click was lost
            # (a 12 s delay inside the input sequence dropped the agent's
            # connection), 3DMark sat on its menu, and the old loop waited up
            # to 24 minutes for a score that could never come.
            $menu = Invoke-Ctl wait-window @{ Title = '3DMark2000'; WaitSeconds = 120 } 130
            if (-not $menu -or -not $menu.Success) {
                throw "3DMark 2000 did not open its window."
            }
            function Get-GuestWindows {
                $listed = Invoke-Ctl windows
                if (-not $listed) {
                    return $null
                }
                return @($listed.Windows | Where-Object { $_.Title })
            }
            function Save-Stuck {
                param([string]$Why)
                & $controller screenshot -OutFile (Join-Path $machineDir '3dmark-stuck.png') `
                    @connection -ConnectTimeoutSeconds 60 | Out-Null
                $status.ThreeDMark = "stopped: $Why"
                throw "3DMark: $Why (screen in 3dmark-stuck.png)"
            }

            # The menu ignores input for several seconds after it appears
            # (a fixed 12 s wait was used until 0.52.0). Instead the start
            # input is sent again until 3DMark leaves its welcome dialog: an
            # early press is dropped, a taken one closes the dialog, so
            # nothing is pressed twice. (Not input -Window: the welcome
            # dialog and the main window both have 3DMark2000 in their
            # titles, and an ambiguous target is refused.)
            $started3d = $false
            for ($try = 0; $try -lt 6 -and -not $started3d; ++$try) {
                $null = Invoke-Ctl input @{ Sequence = $entry.ThreeDMark }
                for ($look = 0; $look -lt 3 -and -not $started3d; ++$look) {
                    # A 5-second agent-side wait for the benchmark's own
                    # window, which also paces the welcome-dialog check
                    # (5 is v9xctl's least WaitSeconds; 2 is refused).
                    $null = Invoke-Ctl wait-window @{ Title = '3DMark - Display Window'; WaitSeconds = 5 } 30
                    $windows = Get-GuestWindows
                    $started3d = ($windows -ne $null -and
                        -not @($windows | Where-Object { $_.Class -eq '#32770' -and $_.Title -clike '3DMark2000*' }))
                }
            }
            if (-not $started3d) {
                Save-Stuck 'the start input did not leave the welcome dialog'
            }
            Note "3DMark started after $try start input(s)"

            # Then watch it: a score, the main window gone (crashed), a
            # dialog that is not 3DMark's own (a fault, MPREXE in 0.37.0), or
            # no new frames. Screenshots are blind during fullscreen flips, so
            # the frames are counted by the driver: V9XTRACE -beat writes the
            # HAL's FlipHandled to V9XBEAT.INI. A beat that cannot be read is
            # logged and never taken for a frozen screen.
            $beatFile = Join-Path $machineDir '3dmark-beat.ini'
            $lastFlips = $null
            $lastDraws = $null
            $lastTick = $null
            $flipsMoved = Get-Date
            $began = Get-Date
            $finished = $false
            $limited = $false
            while (-not $finished) {
                if (((Get-Date) - $began).TotalMinutes -gt 20) {
                    Save-Stuck 'no score after 20 minutes'
                }
                # The pause between looks is an agent-side wait for the
                # score window, so a finished run is seen at once rather than
                # up to 20 s later.
                $score = Invoke-Ctl wait-window @{ Title = 'Overall Score'; WaitSeconds = 20 } 40
                if ($score -and $score.Success) {
                    $finished = $true
                    continue
                }

                $null = Invoke-Ctl exec @{
                    Application = "$guestDir\V9XTRACE.EXE"; Arguments = '-beat'
                    WorkingDirectory = $guestDir; TimeoutSeconds = 30
                } 40
                # Read inline (cat flushes Windows' INI cache first), not
                # downloaded and parsed from a local copy.
                $beatText = Invoke-Ctl cat @{ RemotePath = 'C:\V9XDIAG\V9XBEAT.INI' }
                $beat = @{}
                if ($beatText -and $beatText.Text) {
                    [IO.File]::WriteAllText($beatFile, $beatText.Text, [Text.Encoding]::ASCII)
                    foreach ($line in ($beatText.Text -split "`r?`n")) {
                        if ($line -match '^([A-Za-z0-9]+)=(\d+)$') {
                            $beat[$Matches[1]] = [uint32]$Matches[2]
                        }
                    }
                }
                $minute = ((Get-Date) - $began).TotalMinutes
                if ($beat['Ok'] -eq 1 -and $beat['Tick'] -ne $lastTick) {
                    $lastTick = $beat['Tick']
                    # Drawing counts as progress too: a family that claims no
                    # flip (the VSA-100) has every flip declined to
                    # DirectDraw's copy, and FlipHandled stays 0 on a run that
                    # is drawing (A8U4I5, 2026-11-27: 116,416 primitive calls).
                    $draws = [uint64]$beat['D3dRenderPrimitiveCalls'] + [uint64]$beat['D3dExecuteCalls']
                    if ($beat['FlipHandled'] -ne $lastFlips -or $draws -ne $lastDraws) {
                        $lastFlips = $beat['FlipHandled']
                        $lastDraws = $draws
                        $flipsMoved = Get-Date
                    }
                    Note ("3DMark +{0:N1} min: FlipHandled {1}, draw calls {2}" -f $minute, $lastFlips, $lastDraws)
                    if (((Get-Date) - $flipsMoved).TotalSeconds -gt 120) {
                        Save-Stuck "frozen: FlipHandled stayed at $lastFlips and draw calls at $lastDraws for 2 minutes"
                    }
                } else {
                    Note ("3DMark +{0:N1} min: no beat" -f $minute)
                }

                $windows = Get-GuestWindows
                if ($windows -eq $null) {
                    # Screenshots and calls can fail during fullscreen flips;
                    # one missed poll is not a verdict.
                    continue
                }
                if (@($windows | Where-Object { $_.Title -match 'Overall Score' })) {
                    $finished = $true
                    continue
                }
                # The process, not a window: running fullscreen, 3DMark's
                # main window drops out of the agent's window list (A8U4I5,
                # 2026-11-06: a finished run was taken for a crash).
                $listed = Invoke-Ctl ps
                if ($listed -and -not @($listed.Processes | Where-Object { $_.Name -eq '3DMARK2000.EXE' })) {
                    Save-Stuck 'the 3DMark process is gone (crashed or exited)'
                }
                # 3DMark's own dialogs are titled "3DMark2000 ..."; the
                # Windows 98 fault box takes the exe name in capitals
                # ("3DMARK2000"), so the match is case-sensitive.
                $foreign = @($windows | Where-Object {
                    $_.Class -eq '#32770' -and $_.Title -cnotlike '3DMark2000*' })
                if ($foreign) {
                    Save-Stuck "dialog '$($foreign[0].Title)' appeared"
                }
                # The time limit, checked after the crash and dialog checks
                # so a run that faulted in its last poll still says so.
                if ($ThreeDMarkMinutes -gt 0 -and
                    ((Get-Date) - $began).TotalMinutes -ge $ThreeDMarkMinutes) {
                    $limited = $true
                    $finished = $true
                }
            }
            if ($limited) {
                $status.ThreeDMark = ("stopped at the {0}-minute limit, last FlipHandled {1}" -f
                    $ThreeDMarkMinutes, $lastFlips)
            } else {
                $status.ThreeDMark = ("finished in {0:N1} min, last FlipHandled {1}" -f
                    ((Get-Date) - $began).TotalMinutes, $lastFlips)
            }
            Note "3DMark $($status.ThreeDMark)"
            if (-not $limited) {
                & $controller screenshot -OutFile (Join-Path $machineDir '3dmark-score.png') `
                    @connection -ConnectTimeoutSeconds 120 | Out-Null
            }
            $null = Invoke-Ctl kill @{ Name = '3DMARK2000.EXE' }
            Save-Snapshot (Join-Path $grabDir 'snapshot-after.ini')
            # All ten grabs over one connection: as separate gets they took
            # about 4 minutes over the relay, a session open each.
            & $controller pull-tree -Source 'C:\V9XDIAG' -Destination $grabDir `
                -Filter 'V9XGRAB?.BMP' @connection -ConnectTimeoutSeconds 120 | Out-Null
            if ($LASTEXITCODE -ne 0) {
                Note "pull-tree of the grabs failed, exit $LASTEXITCODE; fetching them one by one"
                for ($i = 0; $i -lt 10; ++$i) {
                    Get-GuestFile "C:\V9XDIAG\V9XGRAB$i.BMP" (Join-Path $grabDir "V9XGRAB$i.BMP")
                }
            }

            # The counters that caught what eyes caught in 0.34.0, over this
            # run only (they are cumulative since boot, so after minus
            # before). DrawsIntoPresented: the engine drew into the page on
            # screen - the HD 4600 flicker, 21,358 in one Game 1 run.
            # FilterMagSeen without bit 2 (D3DFILTER_LINEAR): the program
            # never asked for bilinear magnification - the point-sampled sky,
            # when DX6/7 programs saw no linear filter cap. Engine timeouts
            # and resets: the engine stopped and was recovered.
            $before = Read-SnapshotCounters (Join-Path $grabDir 'snapshot-before.ini')
            $after = Read-SnapshotCounters (Join-Path $grabDir 'snapshot-after.ini')
            if ($before.Count -gt 0 -and $after.Count -gt 0) {
                function Get-Delta {
                    param([string]$Key)
                    if (-not $after.ContainsKey($Key) -or -not $before.ContainsKey($Key)) {
                        return $null
                    }
                    return [int64]$after[$Key] - [int64]$before[$Key]
                }
                $intoPresented = Get-Delta 'DrawsIntoPresented'
                $draws = Get-Delta 'D3dRenderPrimitiveCalls'
                $hangs = [int64](Get-Delta 'EngineFifoTimeouts') + [int64](Get-Delta 'EngineIdleTimeouts') +
                    [int64](Get-Delta 'EngineResets')
                $refused = Get-Delta 'BatchesEngineRefused'
                $mag = $after['FilterMagSeen']
                $flags = @()
                if ($intoPresented -gt 0) {
                    $flags += "drew into the page on screen $intoPresented times (flicker)"
                }
                if ($mag -ne $null -and $draws -gt 0 -and -not ($mag -band 0x4)) {
                    $flags += ("no linear magnification asked for, FilterMagSeen 0x{0:X} (point-sampled)" -f $mag)
                }
                if ($hangs -gt 0) {
                    $flags += "engine timed out or was reset $hangs times"
                }
                $status.Counters = ("draws +{0}, into presented +{1}, refused batches +{2}, engine stalls +{3}, FilterMagSeen 0x{4:X}" -f
                    $draws, $intoPresented, $refused, $hangs, $mag)
                $status.CounterFlags = ($flags -join '; ')
                Note "3DMark counters: $($status.Counters)$(if ($flags) { "; LOOK: $($status.CounterFlags)" })"
            } else {
                $status.Counters = 'no snapshot pair'
                Note '3DMark counters: no snapshot pair'
            }
        }

        # Guest deletes are avoided (they have stopped Windows rebooting
        # itself) and stat has no time, so each report is
        # overwritten with this before its probe runs: a probe that never
        # started leaves no Result instead of an earlier run's verdicts. It
        # holds no key, because V9XGLIDP updates its own INI section through
        # WritePrivateProfileString and a key outside it would survive.
        $notRun = [IO.Path]::GetTempFileName()
        [IO.File]::WriteAllText($notRun, "; placeholder from run-release-checks.ps1`r`n",
            [Text.Encoding]::ASCII)
        # Every report's placeholder in one push, before any probe runs; a
        # second V9XD32 run gets its own put.
        $placeLocal = Join-Path $localTemp 'placeholders'
        New-Item -ItemType Directory -Force -Path $placeLocal | Out-Null
        foreach ($report in @('V9XD32.TXT') + @($probeReports | ForEach-Object { $_.Report })) {
            Copy-Item -LiteralPath $notRun -Destination (Join-Path $placeLocal $report)
        }
        Push-GuestTree $placeLocal 'C:\V9XDIAG'

        $firstD32 = $true
        foreach ($run in @($entry.D32Runs)) {
            $tag = if ($run) { $run.TrimStart('/') } else { 'default' }
            if (-not $firstD32) {
                Send-GuestFile $notRun 'C:\V9XDIAG\V9XD32.TXT'
            }
            $firstD32 = $false
            $result = Invoke-Ctl exec @{
                Application = "$guestDir\V9XD32.EXE"; Arguments = $run
                WorkingDirectory = $guestDir; TimeoutSeconds = 120
            } 120
            Get-GuestFile 'C:\V9XDIAG\V9XD32.TXT' (Join-Path $machineDir "v9xd32-$tag-V9XD32.TXT")
            Note "V9XD32 $tag exit=$($result.ExitCode)"
        }
        foreach ($probe in $probeReports) {
            $result = Invoke-Ctl exec @{
                Application = "$guestDir\$($probe.Exe)"
                WorkingDirectory = $guestDir; TimeoutSeconds = 120
            } 120
            Get-GuestFile "C:\V9XDIAG\$($probe.Report)" `
                (Join-Path $machineDir "$($probe.Prefix)-$($probe.Report)")
            Note "$($probe.Exe) exit=$($result.ExitCode)"
        }
        # V9XD32 once more, after the probes: a DirectX 8 or 9 program
        # latches the DirectDraw object's DDI level for the ones after it,
        # and a defect of that state passed every run above, each before
        # V9XD9 (the HD 4600's colour key, 1.13.0: T20 failed on a second
        # run only, docs\issues\2026-12-28-hd4600-colour-key-after-ddi8.md).
        Send-GuestFile $notRun 'C:\V9XDIAG\V9XD32.TXT'
        $result = Invoke-Ctl exec @{
            Application = "$guestDir\V9XD32.EXE"
            WorkingDirectory = $guestDir; TimeoutSeconds = 120
        } 120
        Get-GuestFile 'C:\V9XDIAG\V9XD32.TXT' (Join-Path $machineDir 'v9xd32-after-probes-V9XD32.TXT')
        Note "V9XD32 after-probes exit=$($result.ExitCode)"
    }
    catch {
        $status.Error = $_.Exception.Message
        Note "ERROR: $($status.Error)"
    }
    finally {
        $status | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $machineDir 'status.json') -Encoding Ascii
        # This worker's own temporary folder, and nothing else.
        if ($localTemp -and (Split-Path -Leaf $localTemp) -like 'v9xrc-*' -and
            (Test-Path -LiteralPath $localTemp)) {
            Remove-Item -LiteralPath $localTemp -Recurse -Force -ErrorAction SilentlyContinue
        }
    }
    if ($status.Error) {
        exit 1
    }
    exit 0
}

# ---------------------------------------------------------------- parent ---

$machineSet = Import-V9xMachineList
if (-not (Test-Path -LiteralPath $machineSet.ControllerPath)) {
    throw "ControllerPath in $MachineList does not exist: $($machineSet.ControllerPath)"
}
$machines = @($machineSet.Machines | Where-Object { $_.Enabled -ne $false })
if ($Machine) {
    $unknown = @($Machine | Where-Object { $_ -notin @($machineSet.Machines | ForEach-Object { $_.Name }) })
    if ($unknown.Count -ne 0) {
        throw "Unknown machine(s): $($unknown -join ', ')."
    }
    $machines = @($machineSet.Machines | Where-Object { $_.Name -in $Machine })
}
if ($List -and -not $Machine) {
    $machines = @($machineSet.Machines)
}
if ($machines.Count -eq 0) {
    throw "No machines to run."
}

if ($List) {
    # Nothing is kept from a listing; the workers' status files go to a
    # temporary folder.
    $OutDir = Join-Path ([IO.Path]::GetTempPath()) ("v9x-release-list-" + [guid]::NewGuid().ToString('N').Substring(0, 8))
    $SummaryOnly = $false
} else {
$indexPath = Join-Path $repoRoot "build\packages.json"
if (-not (Test-Path -LiteralPath $indexPath)) {
    throw "No build\packages.json. Run scripts\build-all-packages.ps1 first."
}
$index = Get-Content -LiteralPath $indexPath -Raw | ConvertFrom-Json
$buildId = $index.BuildId
foreach ($entry in $machines) {
    if ($entry.PackageDir -and -not (Test-Path -LiteralPath $entry.PackageDir)) {
        throw "PackageDir $($entry.PackageDir) does not exist (machine $($entry.Name))."
    }
    if (-not (Test-Path -LiteralPath (Join-Path $repoRoot "build\win98se-$($entry.Family)"))) {
        throw "No package for family $($entry.Family) (machine $($entry.Name))."
    }
}

if (-not $OutDir) {
    $OutDir = Join-Path $repoRoot ("docs\probe\{0}-release-checks-{1}" -f
        $index.Version, (Get-Date -Format 'yyyy-MM-dd'))
}
}
$OutDir = [IO.Path]::GetFullPath($OutDir)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

if ($SummaryOnly) {
    $processes = @()
} elseif (-not $SkipProbeBuild -and -not $List) {
    Write-Output "Building the probes with build id $buildId"
    & (Join-Path $PSScriptRoot "build-d3d32-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-gl-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-glide-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-r3d-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-wpresent-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-d3d9-probe.ps1") -BuildId $buildId | Out-Null
    & (Join-Path $PSScriptRoot "build-fbcmp-probe.ps1") -BuildId $buildId | Out-Null
}

$powershell = (Get-Command 'powershell.exe').Source
$started = Get-Date
if (-not $SummaryOnly) {
$processes = @()
foreach ($entry in $machines) {
    $log = Join-Path $OutDir "$($entry.Name)$(if ($Baseline) { '-before' }).log"
    $arguments = @(
        '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"",
        '-Worker', $entry.Name, '-MachineList', "`"$MachineList`"",
        '-OutDir', "`"$OutDir`""
    )
    if ($Baseline) { $arguments += '-Baseline' }
    if ($ThreeDMark) { $arguments += '-ThreeDMark'; $arguments += '-ThreeDMarkMinutes'; $arguments += "$ThreeDMarkMinutes" }
    if ($List) { $arguments += '-List' }
    if ($NoAgentUpdate) { $arguments += '-NoAgentUpdate' }
    $process = Start-Process -FilePath $powershell -ArgumentList $arguments `
        -RedirectStandardOutput $log -RedirectStandardError "$log.err" `
        -WindowStyle Hidden -PassThru
    # Windows PowerShell 5.1 reports no ExitCode for a Start-Process child
    # unless its handle was opened while it ran.
    $null = $process.Handle
    $processes += [pscustomobject]@{
        Name = $entry.Name; Family = $entry.Family; Process = $process; Log = $log
        Folder = $(if ($Baseline) { "$($entry.Name)-before" } else { $entry.Name })
        Answered = $false; Skipped = $false
    }
    if (-not $List) {
        Write-Output "Started $($entry.Name) ($($entry.Family)): $log"
    }
}
# Report each machine as it finishes, not in start order, and skip any that
# has not answered within ReachSeconds: its worker prints "agent ..." after
# its first call succeeds.
function Read-V9xNewLines {
    param([string]$Path, [int]$Skip)
    if (-not (Test-Path -LiteralPath $Path)) {
        return @()
    }
    # The worker still holds the file open for writing.
    $stream = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite')
    try {
        $text = (New-Object IO.StreamReader($stream)).ReadToEnd()
    }
    finally {
        $stream.Dispose()
    }
    $lines = @($text -split "`r?`n" | Where-Object { $_.Trim() })
    return @($lines | Select-Object -Skip $Skip)
}

# One line per machine when it finishes: how long, how many probe runs
# exited 0, and the error that stopped it, if any. The step-by-step detail
# stays in <name>.log.
function Write-V9xFinished {
    param($Worker)
    $lines = @(Read-V9xNewLines -Path $Worker.Log -Skip 0)
    $runs = @($lines | Where-Object { $_ -match ' exit=-?\d+$' })
    $clean = @($runs | Where-Object { $_ -match ' exit=0$' })
    $errorLine = @($lines | Where-Object { $_ -like '*ERROR: *' }) | Select-Object -First 1
    $text = "{0} finished in {1:N1} min: {2} of {3} probe runs exit 0" -f $Worker.Name,
        ((Get-Date) - $started).TotalMinutes, $clean.Count, $runs.Count
    if ($errorLine) {
        $text += "; $errorLine"
    }
    Write-Output $text
}

# A worker is stopped, and its machine recorded, when it cannot finish:
# no first answer within ReachSeconds (skipped); no return from its reset
# within RebootMinutes; or no new log line for StallMinutes. On 2026-11-06
# M-JJN1ZZ stopped checking in after its reset and v9xctl kept reopening
# relay sessions to it, 150 s each, well past the reset's own wait.
$RebootMinutes = 8
$StallMinutes = 10
function Stop-V9xWorker {
    param($Worker, [string]$Reason, [bool]$Offline)
    Stop-Process -Id $Worker.Process.Id -Force -ErrorAction SilentlyContinue
    $Worker.Process.WaitForExit()
    $Worker.Skipped = $true
    $statusDir = Join-Path $OutDir $Worker.Folder
    New-Item -ItemType Directory -Force -Path $statusDir | Out-Null
    $statusPath = Join-Path $statusDir 'status.json'
    $kept = if (Test-Path -LiteralPath $statusPath) { Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json }
    [ordered]@{
        Name = $Worker.Name; Family = $Worker.Family; Baseline = [bool]$Baseline
        BootBefore = $null; BootAfter = $null; Installed = $null
        Error = $Reason; Offline = $Offline; Agent = $(if ($kept) { $kept.Agent })
    } | ConvertTo-Json | Set-Content -LiteralPath $statusPath -Encoding Ascii
    if (-not $List) {
        Write-Output "$($Worker.Name) stopped: $Reason"
    }
}

$running = @($processes)
while ($running.Count -gt 0) {
    Start-Sleep -Seconds 1
    $late = ((Get-Date) - $started).TotalSeconds -gt $ReachSeconds
    foreach ($p in $running) {
        if ($p.Process.HasExited) {
            continue
        }
        if (-not $p.Answered) {
            if (Select-String -LiteralPath $p.Log -Pattern '\] agent ' -Quiet) {
                $p.Answered = $true
            } elseif ($late) {
                Stop-V9xWorker $p "skipped: no answer within $ReachSeconds s" $true
            }
            continue
        }
        $quietMinutes = ((Get-Date) - (Get-Item -LiteralPath $p.Log).LastWriteTime).TotalMinutes
        $lastLine = @(Read-V9xNewLines -Path $p.Log -Skip 0) | Select-Object -Last 1
        if ($lastLine -like '*resetting*' -and $quietMinutes -gt $RebootMinutes) {
            Stop-V9xWorker $p "did not come back within $RebootMinutes min of its reset; look at the machine" $true
        } elseif ($quietMinutes -gt $StallMinutes) {
            Stop-V9xWorker $p "no progress for $StallMinutes min after '$lastLine'" $false
        }
    }
    $done = @($running | Where-Object { $_.Process.HasExited })
    foreach ($p in @($done | Where-Object { -not $_.Skipped -and -not $List })) {
        Write-V9xFinished $p
    }
    $running = @($running | Where-Object { $_ -notin $done })
}
}

if ($List) {
    $rows = foreach ($entry in $machines) {
        $statusPath = Join-Path $OutDir "$($entry.Name)\status.json"
        $s = if (Test-Path -LiteralPath $statusPath) {
            Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json
        }
        $answered = ($s -and -not $s.Offline)
        [pscustomobject]@{
            Machine = $entry.Name
            Family  = $entry.Family
            Address = $(if ($entry.Relay) { $entry.Relay } else { $entry.Host })
            Online  = $(if ($answered) { "yes, $($s.AnswerSeconds) s" } else { 'no' })
            Agent   = $(if ($answered) { $s.Agent } else { '' })
            Boot    = $(if ($answered) { $s.Boot } else { '' })
            Desktop = $(if ($answered) { $(if ($s.Desktop) { 'ready' } else { 'NOT READY' }) } else { '' })
            # The present display card, and whether it is the list's PciId.
            Card    = $(if (-not $answered) { '' }
                elseif ($s.AdapterMismatch) { "$($s.Adapter) WRONG (list: $(@($entry.PciId) -join ', '))" }
                elseif (-not $s.Adapter) { 'not read' }
                elseif (-not $entry.PciId) { "$($s.Adapter) (no PciId)" }
                else { "$($s.Adapter) ok" })
            InList  = $(if ($entry.Enabled -eq $false) { 'off' } else { 'on' })
        }
    }
    $rows | Sort-Object { $_.Online -eq 'no' }, Machine | Format-Table -AutoSize | Out-String -Width 200
    $ready = @($rows | Where-Object { $_.Desktop -eq 'ready' -and $_.Card -notlike '*WRONG*' -and $_.Card -ne 'not read' } |
        ForEach-Object { $_.Machine })
    Write-Output "Ready: -Machine $($ready -join ',')"
    Remove-Item -LiteralPath $OutDir -Recurse -Force -ErrorAction SilentlyContinue
    exit 0
}

# ---------------------------------------------------------------- summary ---

# The check a report file is, from the names the worker gives them.
function Get-V9xCheckName {
    param([string]$FileName)
    if ($FileName -match '^v9xd32-(.+)-V9XD32\.TXT$') {
        return "V9XD32 $($Matches[1])"
    }
    if ($FileName -match '^[a-z0-9]+-(V9X[A-Z0-9]+)\.(INI|TXT)$') {
        return $Matches[1]
    }
    return $null
}

function Get-V9xMachineReports {
    param([string]$Dir)
    $reports = [ordered]@{}
    if (-not (Test-Path -LiteralPath $Dir)) {
        return $reports
    }
    foreach ($file in @(Get-ChildItem -LiteralPath $Dir -File | Sort-Object Name)) {
        $check = Get-V9xCheckName $file.Name
        if ($check) {
            $reports[$check] = $file.FullName
        }
    }
    return $reports
}

# One cell: the Result, and for a failing run the failing tests by name.
function Get-V9xCell {
    param([string]$Path)
    $verdicts = Get-V9xProbeVerdicts -Path $Path
    $result = if ($verdicts.Contains('Result')) { $verdicts['Result'] } else { 'NOT-RUN (no report)' }
    $failed = @($verdicts.Keys | Where-Object {
        $_ -ne 'Result' -and (Get-V9xVerdictWord $verdicts[$_]) -match '^FAIL' })
    $failed = @($failed | ForEach-Object { $_ -replace 'Result$', '' })
    if ($failed.Count -gt 0) {
        $shown = @($failed | Select-Object -First 6)
        $more = if ($failed.Count -gt 6) { ", +$($failed.Count - 6)" } else { '' }
        # "failing:", not a bare colon: V9XGLP's Result ignores its own
        # sub-results, so "PASS: Cva" read as Cva passing on the RS690.
        $result += "; failing: $($shown -join ', ')$more"
    } elseif ($verdicts.Contains('Failures') -and $verdicts['Failures'] -notmatch '^0x0+$') {
        # Some V9XD32 tests (T21) fail only through the Failures mask.
        $result += " (Failures=$($verdicts['Failures']))"
    }
    $build = Select-String -LiteralPath $Path -Pattern '^(?:\[\w+\])?Build=(.*)$' | Select-Object -First 1
    if ($build -and $build.Matches[0].Groups[1].Value -ne $buildId) {
        $result += " (Build=$($build.Matches[0].Groups[1].Value))"
    }
    return ($result -replace '\|', '/')
}

if (-not $Previous) {
    # Only a release's own folder, <version>-release-checks-<date>: a side
    # run beside it (0.47.0's -vbe-hd4600) sorts after it and is not one.
    $Previous = @(Get-ChildItem -LiteralPath (Join-Path $repoRoot 'docs\probe') -Directory |
        Where-Object { $_.Name -match '^\d+\.\d+\.\d+-release-checks-\d{4}-\d{2}-\d{2}$' -and
                       $_.FullName -ne $OutDir } |
        # By version number: as text, 1.9.0 sorts after 1.10.0.
        Sort-Object { [version]($_.Name -replace '-release-checks-.*$', '') }, Name |
        Select-Object -Last 1 | ForEach-Object { $_.FullName })[0]
}

$folderNames = @($machines | ForEach-Object { if ($Baseline) { "$($_.Name)-before" } else { $_.Name } })
$columns = @()
$allChecks = New-Object System.Collections.Generic.List[string]
foreach ($folder in $folderNames) {
    $reports = Get-V9xMachineReports (Join-Path $OutDir $folder)
    $columns += [pscustomobject]@{ Folder = $folder; Reports = $reports }
    foreach ($check in $reports.Keys) {
        if (-not $allChecks.Contains($check)) { $allChecks.Add($check) }
    }
}

# The release-checks record, in the form docs\decisions has used since
# 0.34.0, so it no longer has to be written up by hand from the evidence.
# Everything measurable is filled in; only the causes of what changed are
# left as TODO, because a person (or Claude) has to establish them.

$labels = @{}
foreach ($entry in $machines) {
    $label = if ($entry.Label) { $entry.Label } else { $entry.Name }
    $labels[$(if ($Baseline) { "$($entry.Name)-before" } else { $entry.Name })] = $label
}
$statuses = @{}
foreach ($folder in $folderNames) {
    $statusPath = Join-Path $OutDir "$folder\status.json"
    if (Test-Path -LiteralPath $statusPath) {
        $statuses[$folder] = Get-Content -LiteralPath $statusPath -Raw | ConvertFrom-Json
    }
}
$families = @{}
foreach ($entry in $machines) {
    $families[$(if ($Baseline) { "$($entry.Name)-before" } else { $entry.Name })] = $entry.Family
}
# Checked: no error, and reports to show (a folder from before status.json
# existed still counts).
$checked = @($columns | Where-Object {
    $_.Reports.Count -gt 0 -and -not ($statuses.Contains($_.Folder) -and $statuses[$_.Folder].Error)
} | ForEach-Object { $_.Folder })
$failedRun = @($folderNames | Where-Object { $_ -notin $checked })
$familiesChecked = @($checked | ForEach-Object { $families[$_] } | Select-Object -Unique)
$previousName = if ($Previous) { Split-Path -Leaf $Previous } else { $null }
$previousVersion = if ($previousName -match '^([0-9.]+)-') { $Matches[1] } else { $previousName }

# Links are written relative to docs\decisions, where the record goes.
$decisionsDir = Join-Path $repoRoot 'docs\decisions'
$probeRoot = [IO.Path]::GetFullPath((Join-Path $repoRoot 'docs\probe')) + '\'
$inTree = $OutDir.StartsWith($probeRoot, [StringComparison]::OrdinalIgnoreCase)
$evidence = if ($inTree) {
    $rel = '../probe/' + (Split-Path -Leaf $OutDir) + '/'
    "[``$rel``]($rel)"
} else {
    "``$OutDir`` (outside the tree)"
}

$kind = if ($Baseline) { 'baseline, the drivers as found' } else { "$($familiesChecked.Count) packages" }
$md = @()
$md += "# $($index.Version) release checks: $($checked.Count) machines, $kind"
$md += ''
$md += "Date: $(Get-Date -Format 'yyyy-MM-dd')"
$md += ''
$statusLine = "Status: measured on $($checked.Count) machines on ``$buildId``"
if ($buildId -match '-dirty$') {
    $statusLine += ', built from a dirty tree: a measurement, not a release check.'
} else {
    $statusLine += ' from a clean tree.'
}
if (-not $SkipProbeBuild -and -not $SummaryOnly) {
    $statusLine += " The probes (V9XD32, V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS, V9XD9, V9XFBCMP) were rebuilt with that build id first."
}
$statusLine += " Every probe report's ``Build=`` line is checked against it below."
$md += $statusLine
$md += ''
$md += "Evidence: $evidence, one folder per machine. Generated by ``scripts/run-release-checks.ps1``."
$md += ''
$md += '## Builds'
$md += ''
if ($Baseline) {
    $md += 'Nothing installed: the probes ran on the driver each machine had.'
} else {
    $md += 'Every SYSTEM file the package holds (driver, mini-VDD, HAL, settings page, OpenGL, Glide, 3DCIF and V9XTRACE) by WININIT rename (no `NUL=` lines), each machine restarted'
    $md += "by ``reset`` (``reboot`` where the machine list's RestartVerb says so), then every installed file's SHA-256 compared with the package:"
}
$md += ''
$md += '| Machine | Package | Card | Boot | Installed |'
$md += '|---|---|---|---|---|'
foreach ($folder in $folderNames) {
    $s = $statuses[$folder]
    if (-not $s) {
        $md += "| $($labels[$folder]) | $($families[$folder]) | | | not recorded |"
        continue
    }
    $boot = if ($s.BootBefore -ne $null) { "$($s.BootBefore) to $($s.BootAfter)" } elseif ($s.Boot -ne $null) { "$($s.Boot)" } else { '' }
    $installed = if ($s.Error -and $s.Installed -eq $null) { "not checked: $($s.Error)" }
        elseif ($s.Baseline) { 'as found' }
        else { "$($s.Installed) of $($installFiles.Count)" }
    $md += "| $($labels[$folder]) | $($s.Family) | $($s.Adapter) | $boot | $installed |"
}
$md += ''
$md += '## Results'
$md += ''
$resultColumns = @($columns | Where-Object { $_.Reports.Count -gt 0 })
$md += "| Check | $(@($resultColumns | ForEach-Object { $labels[$_.Folder] }) -join ' | ') |"
$md += "|---|$(@($resultColumns | ForEach-Object { '---' }) -join '|')|"
foreach ($check in $allChecks) {
    $cells = @($resultColumns | ForEach-Object {
        if ($_.Reports.Contains($check)) { Get-V9xCell $_.Reports[$check] } else { '' }
    })
    $md += "| $check | $($cells -join ' | ') |"
}

$md += ''
$md += "## What changed since $(if ($previousVersion) { $previousVersion } else { 'the previous checks' })"
$md += ''
if (-not $Previous) {
    $md += 'No earlier release-checks folder to compare with.'
} else {
    $md += "Every probe verdict compared with ``$previousName``, by machine and check."
    $md += ''
    foreach ($column in $resultColumns) {
        $previousDir = Join-Path $Previous $column.Folder
        if (-not (Test-Path -LiteralPath $previousDir) -and $column.Folder -match '-before$') {
            # A baseline compares with the driver the last release checked.
            $previousDir = Join-Path $Previous ($column.Folder -replace '-before$', '')
        }
        $label = $labels[$column.Folder]
        if (-not (Test-Path -LiteralPath $previousDir)) {
            $md += "- **$label**: not in the $previousVersion checks; nothing to compare."
            continue
        }
        $old = Get-V9xMachineReports $previousDir
        $changes = @()
        $newTests = @()
        foreach ($check in $column.Reports.Keys) {
            if (-not $old.Contains($check)) {
                # A probe the previous checks did not run (V9XWPRS and
                # V9XFBCMP from 0.48.0) has nothing to compare and needs no
                # cause: listed, not a change.
                $newTests += "${check}: not in the $previousVersion checks"
                continue
            }
            # One line per check: the Result first, then the tests that
            # moved. Failures (a mask) only when nothing else explains it.
            $a = Get-V9xProbeVerdicts -Path $old[$check]
            $b = Get-V9xProbeVerdicts -Path $column.Reports[$check]
            $result = $null
            $moved = @()
            $added = @()
            $mask = $null
            foreach ($key in @(@($a.Keys) + @($b.Keys) | Select-Object -Unique)) {
                $was = if ($a.Contains($key)) { $a[$key] } else { '(absent)' }
                $now = if ($b.Contains($key)) { $b[$key] } else { '(absent)' }
                if ($key -ne 'Failures') {
                    $was = Get-V9xVerdictWord $was
                    $now = Get-V9xVerdictWord $now
                }
                if ($was -eq $now) {
                    continue
                }
                $name = $key -replace 'Result$', ''
                # A test the probe did not have last release is new, not a
                # change, and needs no explanation.
                if ($was -eq '(absent)') { $added += "$name $now"; continue }
                if ($key -eq 'Result') { $result = "$was to $now" }
                elseif ($key -eq 'Failures') { $mask = "Failures $was to $now" }
                else { $moved += "$name $was to $now" }
            }
            if (-not $moved -and $mask) {
                $moved += $mask
            }
            if ($result -or $moved) {
                $line = "${check}:"
                if ($result) { $line += " $result" }
                if ($moved) { $line += $(if ($result) { '; ' } else { ' ' }) + ($moved -join ', ') }
                $changes += $line
            }
            if ($added) {
                $newTests += "${check} new: $($added -join ', ')"
            }
        }
        foreach ($check in $old.Keys) {
            if (-not $column.Reports.Contains($check)) {
                $changes += "$check not run this time"
            }
        }
        $news = @($newTests | ForEach-Object { "  - $_" })
        if ($changes.Count -eq 0) {
            $md += "- **$label**: no verdict changed."
            $md += $news
        } else {
            $md += "- **$label**:"
            $md += @($changes | ForEach-Object { "  - $_" })
            $md += $news
            $md += "  - TODO: whether $($index.Version) caused this, and the evidence."
        }
    }
}

# Windowed presents (V9XWPRS): the average DirectDraw present and OpenGL
# swap into a 512x384 window, beside the previous checks' where they ran it.
# Times are not verdicts; a present many times slower than last release's
# is what the 0.47.0 shadow's eager read-back would have shown (340 ms on
# Carrizo, against under 1 ms).
function Get-V9xPresentTimes {
    param([string]$Path)
    if (-not $Path -or -not (Test-Path -LiteralPath $Path)) {
        return $null
    }
    $values = @{}
    foreach ($line in [IO.File]::ReadAllLines($Path)) {
        if ($line -match '^(DDrawPresentAvgUs|GlSwapAvgUs|GlResult)=(.*)$') {
            $values[$Matches[1]] = $Matches[2].Trim()
        }
    }
    $ms = {
        param($us)
        if ($us -match '^\d+$') { '{0:N2}' -f ([double]$us / 1000.0) } else { '-' }
    }
    $gl = if ($values['GlResult'] -like 'NO-GL*') { 'no GL' } else { & $ms $values['GlSwapAvgUs'] }
    return "$(& $ms $values['DDrawPresentAvgUs']) / $gl"
}
$presentRows = @()
foreach ($column in $resultColumns) {
    if (-not $column.Reports.Contains('V9XWPRS')) {
        continue
    }
    $now = Get-V9xPresentTimes $column.Reports['V9XWPRS']
    $before = '-'
    if ($Previous) {
        $old = Get-V9xMachineReports (Join-Path $Previous $column.Folder)
        if ($old.Contains('V9XWPRS')) {
            $before = Get-V9xPresentTimes $old['V9XWPRS']
        }
    }
    $presentRows += "| $($labels[$column.Folder]) | $now | $before |"
}
if ($presentRows.Count -gt 0) {
    $md += ''
    $md += '## Windowed presents'
    $md += ''
    $md += 'V9XWPRS: the average DirectDraw present and OpenGL swap into a 512x384'
    $md += 'window, in ms (DirectDraw / OpenGL). Recorded, not judged; a present many'
    $md += 'times slower than the previous release''s needs a cause.'
    $md += ''
    $md += "| Machine | This run | $(if ($previousVersion) { $previousVersion } else { 'Previous' }) |"
    $md += '|---|---|---|'
    $md += $presentRows
}

$ran3d = @($folderNames | Where-Object { $statuses.Contains($_) -and $statuses[$_].ThreeDMark })
if ($ran3d.Count -gt 0) {
    $md += ''
    $md += '## 3DMark 2000'
    $md += ''
    $md += 'Default benchmark, frames grabbed by V9XTRACE (`3dmark2000-grab/`), progress'
    $md += 'watched through the HAL''s FlipHandled (`3dmark-beat.ini`). Counters are this'
    $md += 'run''s, from V9XTRACE snapshots before and after it.'
    if ($ThreeDMarkMinutes -gt 0) {
        $md += "Stopped $ThreeDMarkMinutes minutes after it started (``-ThreeDMarkMinutes``), so there is no score."
    }
    $md += ''
    $md += '| Machine | Run | Score | Counters |'
    $md += '|---|---|---|---|'
    foreach ($folder in $ran3d) {
        $s = $statuses[$folder]
        $counters = if ($s.CounterFlags) { "**$($s.CounterFlags)**; $($s.Counters)" } else { $s.Counters }
        $score = if ($s.ThreeDMark -like 'stopped at the*') { 'none (time limit)' } else { "TODO: from ``$folder/3dmark-score.png``" }
        $md += "| $($labels[$folder]) | $($s.ThreeDMark) | $score | $counters |"
    }
    $flagged = @($ran3d | Where-Object { $statuses[$_].CounterFlags })
    foreach ($folder in $flagged) {
        $md += ''
        $md += "- TODO: **$($labels[$folder])** counters say: $($statuses[$folder].CounterFlags). Check the grabs and say whether this release caused it."
    }
}

$md += ''
$md += '## Not covered'
$md += ''
foreach ($folder in $failedRun) {
    $reason = if ($statuses[$folder]) { $statuses[$folder].Error } else { "no status, see ``$folder.log``" }
    $md += "- $($labels[$folder]): $reason"
}
$families = @($index.Packages | ForEach-Object { $_.Family })
$unchecked = @($families | Where-Object { $_ -notin $familiesChecked })
if ($unchecked.Count -gt 0 -and -not $Baseline) {
    $md += "- The $($unchecked -join ', ') packages: no machine booted their $($index.Version) files."
}
if (-not $ThreeDMark) {
    $md += '- 3DMark 2000: not run (no `-ThreeDMark`).'
}
if ($md[-1] -eq '') {
    $md += 'Nothing: every machine asked for was checked.'
}

$text = ($md -join "`r`n") + "`r`n"
$recordName = "$(Get-Date -Format 'yyyy-MM-dd')-$($index.Version)-release-checks$(if ($Baseline) { '-baseline' }).md"
$recordPath = Join-Path $OutDir $recordName
if ($inTree) {
    $candidate = Join-Path $decisionsDir $recordName
    if (Test-Path -LiteralPath $candidate) {
        Write-Output "$candidate already exists; not overwriting it."
    } else {
        $recordPath = $candidate
    }
}
[IO.File]::WriteAllText($recordPath, $text, (New-Object Text.UTF8Encoding $false))
Write-Output "Wrote $recordPath"
$skipped = @($processes | Where-Object { $_.Skipped })
if ($skipped.Count -ne 0) {
    Write-Output "Stopped (see the record's Not covered): $(@($skipped | ForEach-Object { $_.Name }) -join ', ')"
}
$failed = @($processes | Where-Object { -not $_.Skipped -and $_.Process.ExitCode -ne 0 })
if ($failed.Count -ne 0) {
    Write-Output "Machines that did not finish: $(@($failed | ForEach-Object { $_.Name }) -join ', ')"
    exit 1
}
