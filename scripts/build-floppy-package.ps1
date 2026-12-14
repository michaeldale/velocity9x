# Assemble two 1.44 MB floppies per family that opts in (Floppy.Include):
# disk 1, everything the install reads; disk 2, the test tools. A family
# whose installed files outgrow disk 1 names some in Floppy.ThirdDisk, and
# gets a third disk the floppy INF asks for.
#
# The families used to share one disk, so an offline machine could pick the
# matching folder without a second trip. With the OpenGL ICD in every package
# they no longer fit together (docs\issues\2026-09-26-floppy-over-capacity-
# with-opengl-icd.md), and each family now gets its own disk under
# build\floppy\<Folder>.
#
# The output is a plain directory tree. Nothing is archived, because Windows 98
# has no built-in extractor and an offline machine may have no unzip tool at
# all - the files must be usable straight off the disk. Use -Zip only for
# transfer over a network to a machine that can unpack it.
[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$DdkRoot = "C:\98DDK",
    [switch]$SkipBuild,
    [switch]$Zip
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\family.ps1")
$ProductVersion = Get-V9xProductVersion -RepoRoot $repoRoot
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "floppy-local"
}

# Usable space on a formatted 1.44 MB floppy, after the FAT12 overhead.
$floppyCapacity = 1457664

# Which families ride the disk, in which folder, and in what order on the
# printed chip table is all manifest data.
$floppyFamilies = @(Get-V9xFamilies -RepoRoot $repoRoot |
    Where-Object { $_.Floppy.Include } |
    Sort-Object { [int]$_.Floppy.Order })
if ($floppyFamilies.Count -eq 0) {
    throw "No family manifest opts into the floppy package."
}

if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot "build-shared-components.ps1") `
        -BuildId $BuildId -DdkRoot $DdkRoot
    foreach ($family in $floppyFamilies) {
        & (Join-Path $PSScriptRoot "build-active-package.ps1") `
            -BuildId $BuildId -DdkRoot $DdkRoot -Family $family.Id -SkipShared
    }
}

$sources = @{}
foreach ($family in $floppyFamilies) {
    $source = Join-Path $repoRoot ("build\{0}" -f
        (Split-Path -Leaf $family.Build.PackageOutput))
    if (-not (Test-Path -LiteralPath $source)) {
        throw "Missing package $source. Run without -SkipBuild."
    }
    $sources[$family.Id] = $source
}

$outputDir = Join-Path $repoRoot "build\floppy"
if (Test-Path -LiteralPath $outputDir) {
    Remove-Item -LiteralPath $outputDir -Recurse -Force
}
New-Item -ItemType Directory -Force -Path $outputDir | Out-Null

function Format-V9xParagraph {
    param([string]$Text, [int]$Width = 73)
    $lines = @()
    $current = ""
    foreach ($word in ($Text -split '\s+')) {
        if (-not $current) {
            $current = $word
        } elseif (($current.Length + 1 + $word.Length) -le $Width) {
            $current = "$current $word"
        } else {
            $lines += $current
            $current = $word
        }
    }
    if ($current) { $lines += $current }
    $lines -join "`n"
}

# One disk per family (docs\issues\2026-09-26-floppy-over-capacity-with-
# opengl-icd.md): with the OpenGL ICD in every package, the families no
# longer fit one disk together. Each disk is build\floppy\<Folder>, holding
# README.TXT and RECOVER.TXT at its root and the family's package in the
# folder of the same name, so the Have Disk steps read as they always did.
$disks = @()
foreach ($family in $floppyFamilies) {
    $diskDir = Join-Path $outputDir $family.Floppy.Folder
    New-Item -ItemType Directory -Force -Path $diskDir | Out-Null
    Copy-Item -LiteralPath $sources[$family.Id] `
        -Destination (Join-Path $diskDir $family.Floppy.Folder) -Recurse -Force

    # Two disks a family since ATI3DCIF.DLL joined the packages (the S3 disk
    # came to 1,483 KB against 1,424 usable; Michael, 2026-10-14). Disk 1
    # holds everything the install reads: the INF, every file it copies,
    # V9XCOPY.BAT and the documents. Disk 2 holds the test tools nothing
    # installs, in a folder of the same name, so both copy into one folder
    # on the hard disk. The DirectDraw probe V9XDDP.EXE, which no single
    # disk had room for since GLIDE3X.DLL, rides disk 2. Each disk's
    # SHA256.TXT lists its own files.
    $diskPackage = Join-Path $diskDir $family.Floppy.Folder
    $disk2Dir = Join-Path $outputDir ("{0}-2" -f $family.Floppy.Folder)
    $disk2Package = Join-Path $disk2Dir $family.Floppy.Folder
    New-Item -ItemType Directory -Force -Path $disk2Package | Out-Null
    $toolFiles = @('V9XDDP.EXE', 'V9XGDI.EXE', 'V9XMSW.EXE', 'V9XPAL.EXE',
                   'V9XPWR.EXE', 'V9XSET.EXE', 'V9XWND.EXE', 'V9XPROBE.VXD',
                   'V9X16LD.EXE', 'V9XSTAGE.EXE')
    foreach ($tool in $toolFiles) {
        Move-Item -LiteralPath (Join-Path $diskPackage $tool) `
            -Destination (Join-Path $disk2Package $tool) -Force
    }
    $diskHashes = Join-Path $diskPackage "SHA256.TXT"
    $hashLines = @(Get-Content -LiteralPath $diskHashes)
    $toolPattern = '\s(' + (($toolFiles | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')$'
    Set-Content -LiteralPath $diskHashes -Encoding Ascii -Value @(
        $hashLines | Where-Object { $_ -notmatch $toolPattern })
    Set-Content -LiteralPath (Join-Path $disk2Package "SHA256.TXT") -Encoding Ascii -Value @(
        $hashLines | Where-Object { $_ -match $toolPattern })

    # A third disk, for a family whose installed files outgrew disk 1
    # (Floppy.ThirdDisk; the ATI family since 2026-10-24, Michael: "third
    # disk is fine"). Those files move to <Folder>-3, in a folder of the same
    # name, and the INF on disk 1 names a second source disk and maps them
    # to it, so Windows asks for disk 3 when it reaches them. The package's
    # own INF, used for Have Disk from a hard disk or the network, is not
    # touched: there every file is in one folder.
    $disk3Dir = $null
    $thirdFiles = @()
    if ($family.Floppy.ContainsKey('ThirdDisk')) {
        $thirdFiles = @($family.Floppy.ThirdDisk)
    }
    if ($thirdFiles.Count -ne 0) {
        $disk3Dir = Join-Path $outputDir ("{0}-3" -f $family.Floppy.Folder)
        $disk3Package = Join-Path $disk3Dir $family.Floppy.Folder
        New-Item -ItemType Directory -Force -Path $disk3Package | Out-Null
        foreach ($file in $thirdFiles) {
            Move-Item -LiteralPath (Join-Path $diskPackage $file) `
                -Destination (Join-Path $disk3Package $file) -Force
        }

        $infFiles = @(Get-ChildItem -LiteralPath $diskPackage -Filter '*.INF')
        if ($infFiles.Count -ne 1) {
            throw "Expected one INF in $diskPackage for the third disk, found $($infFiles.Count)."
        }
        $infPath = $infFiles[0].FullName
        $inf = [IO.File]::ReadAllText($infPath)
        $diskName = "Velocity9x $($family.Floppy.Folder) disk 3"
        # The generated INF's own line ending, whichever it is.
        $newline = if ($inf.Contains("`r`n")) { "`r`n" } else { "`n" }
        $withDisk = [regex]::Replace($inf,
            '(\[SourceDisksNames\]\r?\n1=[^\r\n]*\r?\n)',
            ('${1}' + "2=""$diskName"",,0$newline"))
        if ($withDisk -eq $inf) {
            throw "The floppy INF in $diskPackage has no [SourceDisksNames] disk 1 to follow."
        }
        $inf = $withDisk
        foreach ($file in $thirdFiles) {
            $pattern = '(?im)^(' + [regex]::Escape($file.ToLowerInvariant()) + ')=1(\r?)$'
            $mapped = [regex]::Replace($inf, $pattern, '$1=2$2')
            if ($mapped -eq $inf) {
                throw "The floppy INF does not list $file on disk 1, so it cannot move to disk 3."
            }
            $inf = $mapped
        }
        [IO.File]::WriteAllText($infPath, $inf, [Text.Encoding]::ASCII)

        # Each disk's SHA256.TXT lists its own files, and disk 1's INF has
        # just changed.
        $thirdPattern = '\s(' + (($thirdFiles | ForEach-Object { [regex]::Escape($_) }) -join '|') + ')$'
        $infName = $infFiles[0].Name
        $infHash = (Get-FileHash -LiteralPath $infPath -Algorithm SHA256).Hash
        $diskOneLines = @(Get-Content -LiteralPath $diskHashes)
        Set-Content -LiteralPath (Join-Path $disk3Package "SHA256.TXT") -Encoding Ascii -Value @(
            $diskOneLines | Where-Object { $_ -match $thirdPattern })
        Set-Content -LiteralPath $diskHashes -Encoding Ascii -Value @(
            $diskOneLines | Where-Object { $_ -notmatch $thirdPattern } |
                ForEach-Object {
                    if ($_ -match ('\s' + [regex]::Escape($infName) + '$')) {
                        "$infHash  $infName"
                    } else {
                        $_
                    }
                })
    }
    $diskCount = if ($disk3Dir) { 3 } else { 2 }

    # Recovery instructions belong at the root as well as inside the package:
    # if the machine will not display after the install, the reader needs them
    # without opening a folder.
    Copy-Item -LiteralPath (Join-Path $sources[$family.Id] "RECOVER.TXT") `
        -Destination (Join-Path $diskDir "RECOVER.TXT") -Force

    # The chip table and the hardware-ID sentence come from the manifest, so
    # a chip added to the family updates the disk's own instructions.
    $chipTable = @()
    $hardwareIdWords = @()
    foreach ($chip in @(Get-V9xFamilyPciChips -Family $family)) {
        $chipTable += "   {0}{1}{2}" -f $family.Floppy.Folder.PadRight(9),
            $chip.Name.PadRight(23), $family.Floppy.HardwareIdHint
        $hardwareIdWords += "VEN_{0}&DEV_{1}" -f $chip.VendorId, $chip.DeviceId
    }
    $chipTableText = $chipTable -join "`n"

    # A family with a manual-select model can be installed on a card that
    # shows no PCI hardware ID at all, so "none of these means no" is only
    # true on a disk without one.
    $manualSelect = $family.Inf -is [hashtable] -and
        $family.Inf.ContainsKey('ManualSelect')
    $noMatchSentence = if (-not $manualSelect) {
        "If it shows none of those, this disk does not support your card and " +
        "the install will refuse to match it. Another Velocity9x disk may."
    } else {
        "If it shows none of those - a VESA Local Bus card in a machine with " +
        "no PCI bus has no PCI hardware ID to show - then only the " +
        "manual-select entry in " + $family.Floppy.Folder + " can install, " +
        "and only if that really is the chip you have."
    }
    if ($hardwareIdWords.Count -eq 0) {
        # Only a ClassOnly chip (the vbe tier): no id to look for. The table
        # names the class instead.
        foreach ($chip in @($family.Chips)) {
            $chipTable += "   {0}{1}{2}" -f $family.Floppy.Folder.PadRight(9),
                $chip.Name.PadRight(23), $family.Floppy.HardwareIdHint
        }
        $chipTableText = $chipTable -join "`n"
        $hardwareIdSentence = Format-V9xParagraph -Text (
            "and read the hardware ID. Any ID will do: this disk's model " +
            "matches the adapter's class (PCI\CC_0300, a VGA-compatible " +
            "display controller), and Windows prefers any driver that names " +
            "the card itself. " + $noMatchSentence)
    } else {
        $hardwareIdSentence = Format-V9xParagraph -Text (
            "and read the hardware ID. It will contain " +
            ($hardwareIdWords -join " or ") + ". " + $noMatchSentence)
    }
    $familyName = $family.DisplayName
    $folderName = $family.Floppy.Folder
    # A family whose card has its own Glide ships no Glide DLLs, and the disk
    # says so rather than promising them.
    $glideSentence = if (Test-V9xFamilyShipsGlide -Family $family) {
        @(
            "The first boot comes up at 640x480 in 256 colours. The install also"
            "registers V9XGL.DLL, the OpenGL driver, which OpenGL programs use on a"
            "High Color desktop the card can draw into, and GLIDE2X.DLL and"
            "GLIDE3X.DLL, Glide 2 and Glide 3 drivers for games written for 3dfx"
            "cards, unless a Voodoo card's own newer copy is already installed."
        ) -join "`n"
    } else {
        Format-V9xParagraph -Text (
            "The first boot comes up at 640x480 in 256 colours. The install " +
            "also registers V9XGL.DLL, the OpenGL driver, which OpenGL " +
            "programs use on a High Color desktop the card can draw into. It " +
            "installs no Glide driver: the card keeps the GLIDE2X.DLL and " +
            "GLIDE3X.DLL installed for it.")
    }
    $glideSentence += "`n" + (Format-V9xParagraph -Text (
        "It also installs ATI3DCIF.DLL, ATI's 3D Rage interface for games " +
        "written for ATI Rage cards, over any copy already there."))

    $installDisks = if ($disk3Dir) {
        Format-V9xParagraph -Text (
            "This disk and disk 3 hold everything the install needs: " +
            ($thirdFiles -join ", ") + " is on disk 3, so copy its " +
            "$folderName folder into the same folder on the hard disk as " +
            "well, or Windows asks for disk 3 while it copies. Disk 2 holds " +
            "the test tools in section 4: copy its $folderName folder there " +
            "too.")
    } else {
        @(
            "This disk holds"
            "everything the install needs. Disk 2 holds the test tools in section 4:"
            "copy its $folderName folder into the same folder on the hard disk."
        ) -join "`n"
    }
    $installLead = if ($disk3Dir) {
        Format-V9xParagraph -Text (
            "Copy the $folderName folder to the hard disk first - installing " +
            "from a floppy works, but Windows may ask for the disk again " +
            "later. " + ($installDisks -replace "`n", " "))
    } else {
        @(
            "Copy the $folderName folder to the hard disk first - installing from a"
            "floppy works, but Windows may ask for the disk again later. $installDisks"
        ) -join "`n"
    }

    $readme = @"
VELOCITY9X $ProductVersion - WINDOWS 98 DISPLAY DRIVER
Build: $BuildId
Disk: $familyName (folder $folderName), disk 1 of $diskCount

READ THIS BEFORE INSTALLING.

This is an engineering bring-up driver, not a release driver. A failed
install leaves Windows 98 unable to display. Do not install it on a machine
you cannot recover by hand.


1. IS THIS THE RIGHT DISK?

Each Velocity9x disk carries one family. This one is $($familyName):

$chipTableText

To check which card is fitted, in Windows 98 open:

   Control Panel, System, Device Manager,
   Display adapters, <your adapter>, Properties, Details

$hardwareIdSentence


2. BEFORE YOU START

- Confirm the machine boots and displays using the Standard PCI Graphics
  Adapter (VGA) driver. That is your fallback.
- Know how to reach Safe Mode: hold or tap F8 before Windows starts.
- Back up the machine if you can. Restoring a backup is the only recovery
  that restores all registry and device state.
- Serial logging is optional and mostly useful under emulation. On real
  hardware it needs a null-modem cable to a second PC listening on COM1.


3. INSTALL

$installLead

   1. Control Panel, System, Device Manager.
   2. Expand Display adapters and open your display adapter.
   3. Driver, Update Driver, choose a specific driver or location.
   4. Have Disk, and browse to the copied folder.
   5. Select the Velocity9x entry for your chip.
   6. Let Windows copy the files. Do not accept a different device ID.
   7. Shut down fully when prompted. Do not warm-restart the first boot.

$glideSentence

Full detail is in INSTALL.TXT inside the folder. FIRSTBOOT.TXT there is
the step-by-step checklist for the first boot.


4. CHECKING IT WORKED

These are on disk 2. Run them from the copied folder after the desktop
appears:

   V9XGDI.EXE /auto      framebuffer drawing and pixel readback test
   V9XMSW.EXE /set:800x600x16    switch mode and verify
   V9XMSW.EXE /depth:10  alternate 8 and 16 bpp ten times
   V9XPAL.EXE            palette test, run this in a 256-colour mode
   V9XSET.EXE            read-only status panel

A "Velocity9x" tab also appears in Display Properties showing the detected
adapter, video memory, active mode and which acceleration paths are live.

The modes offered are listed in INSTALL.TXT in the folder. A mode that is
not listed there is not a fault.


5. IF IT DOES NOT BOOT TO A DESKTOP

Stop after ONE attempt. Do not reboot repeatedly. Read RECOVER.TXT on this
disk. In short: power off, press F8 before Windows starts, choose Safe Mode,
then Device Manager and remove the Velocity9x display adapter, reboot and
let Windows redetect Standard PCI Graphics Adapter (VGA).


6. REPORTING A PROBLEM

Right after the program that went wrong, open Display Properties, Settings,
Advanced, the Velocity9x Advanced tab, and click Send report. It runs
V9XTRACE.EXE, lists the files it will send, and after you click Send gives
you a code such as V9X-4F7K2Q. Quote the code in an issue at
https://github.com/michaeldale/velocity9x/issues. Nothing is sent unless
you click Send. If that machine has no network, open
http://michaeldale.com.au/v9update/report on any computer and attach the
files from C:\V9XDIAG there.

To do the same by hand: run V9XTRACE.EXE. Each run writes
the next of C:\V9XDIAG\V9XSNAP.INI, V9XSNA1.INI ... V9XSNA7.INI (the last
is reused once all eight exist). A snapshot names the driver build, the
card, the installed driver files, the Velocity9x settings, and every
program that used Direct3D or OpenGL since Windows started. Its counters
add up from startup: for one program's numbers, restart Windows, run only
that program, then V9XTRACE.EXE.

Then copy the whole C:\V9XDIAG folder off the machine. The files in it:

   C:\V9XDIAG\V9XSNA*.INI    V9XTRACE.EXE snapshots
   C:\V9XDIAG\V9XBOOT.INI    how far the driver got during startup
   C:\V9XDIAG\V9XHW.INI      what the driver detected about the card
   C:\V9XDIAG\V9XGDI.INI     last framebuffer test result
   C:\V9XDIAG\V9XMSW.INI     last mode-switch test result
   C:\V9XDIAG\V9XDD.INI      DirectDraw and Direct3D probe results
   C:\V9XDIAG\V9XTRACE.INI   DirectDraw callback trace after a fault
   C:\V9XDIAG\V9XGL.LOG      OpenGL driver log
   C:\V9XDIAG\V9XGLIDE.LOG   Glide driver log

Also note the chip, the mode in use when it went wrong, and the build ID at
the top of this file. V9XSET.EXE has a Copy report button that puts most of
this on the clipboard in one go.
"@

    Set-Content -LiteralPath (Join-Path $diskDir "README.TXT") -Encoding Ascii `
        -Value ($readme -replace "`r`n", "`n" -replace "`n", "`r`n")

    $readme2 = @"
VELOCITY9X $ProductVersion - WINDOWS 98 DISPLAY DRIVER
Build: $BuildId
Disk: $familyName (folder $folderName), disk 2 of $diskCount

This disk holds the test tools; nothing on it is installed. Install from
disk 1 first and read its README.TXT. Then copy this disk's $folderName
folder into the same folder on the hard disk as disk 1's, and run the
tools from there as disk 1's README.TXT, section 4, describes.

V9XDDP.EXE is the DirectDraw and Direct3D probe. It writes
C:\V9XDIAG\V9XDD.INI, which a problem report can include.
"@
    Set-Content -LiteralPath (Join-Path $disk2Dir "README.TXT") -Encoding Ascii `
        -Value ($readme2 -replace "`r`n", "`n" -replace "`n", "`r`n")

    $diskPairs = @(@($diskDir, 1), @($disk2Dir, 2))
    if ($disk3Dir) {
        $thirdList = Format-V9xParagraph -Text (
            "This disk holds part of the install: " + ($thirdFiles -join ", ") +
            ". Copy its $folderName folder into the same folder on the hard " +
            "disk as disk 1's before installing, or keep it to hand: the " +
            "install from disk 1 asks for disk 3 when it reaches " +
            ($(if ($thirdFiles.Count -eq 1) { "that file" } else { "those files" })) +
            ". Read disk 1's README.TXT first.")
        $readme3 = @"
VELOCITY9X $ProductVersion - WINDOWS 98 DISPLAY DRIVER
Build: $BuildId
Disk: $familyName (folder $folderName), disk 3 of 3

$thirdList
"@
        Set-Content -LiteralPath (Join-Path $disk3Dir "README.TXT") -Encoding Ascii `
            -Value ($readme3 -replace "`r`n", "`n" -replace "`n", "`r`n")
        $diskPairs += ,@($disk3Dir, 3)
    }

    foreach ($pair in $diskPairs) {
        $files = @(Get-ChildItem -LiteralPath $pair[0] -Recurse -File)
        $total = ($files | Measure-Object -Property Length -Sum).Sum
        if ($total -gt $floppyCapacity) {
            throw (("The {0} floppy, disk {1}, is {2:N0} bytes, over the {3:N0} " +
                    "usable on a 1.44 MB floppy.") -f $family.Floppy.Folder,
                   $pair[1], $total, $floppyCapacity)
        }
        $disks += [pscustomobject]@{
            Family = $family
            Disk = $pair[1]
            Directory = $pair[0]
            Files = $files.Count
            Bytes = $total
        }
    }
}

Write-Output "Velocity9x $ProductVersion floppy disks: $outputDir"
foreach ($disk in $disks) {
    Write-Output ("  {0} disk {1}: {2} files, {3:N0} bytes ({4:N0} bytes free on a 1.44 MB floppy)" -f
        $disk.Family.Floppy.Folder, $disk.Disk, $disk.Files, $disk.Bytes,
        ($floppyCapacity - $disk.Bytes))
}

if ($Zip) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    foreach ($disk in $disks) {
        $zipPath = Join-Path $repoRoot ("build\velocity9x-{0}-{1}-{2}-floppy{3}.zip" -f
            $ProductVersion, $BuildId, $disk.Family.Id, $disk.Disk)
        if (Test-Path -LiteralPath $zipPath) {
            Remove-Item -LiteralPath $zipPath -Force
        }
        [IO.Compression.ZipFile]::CreateFromDirectory($disk.Directory, $zipPath)
        Write-Output ("Archive: {0} ({1:N0} bytes)" -f $zipPath,
            (Get-Item -LiteralPath $zipPath).Length)
    }
}
