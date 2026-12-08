# Build every family package declared under packaging\families and record what
# was produced in build\packages.json.
#
# The index is what tells a later step - a release, a VM run, a support request
# - exactly which family, version, build and file hashes it is looking at.
[CmdletBinding()]
param(
    [string]$BuildId,
    [string]$DdkRoot = "C:\98DDK",
    # Restrict the run to named families. Default is every declared family.
    [string[]]$Family,
    # The floppy disks are built only when asked for (Michael, 2026-10-29:
    # "disable floppy feature for now, this is not required"): the shared
    # HAL had outgrown the S3 family's first disk again.
    [switch]$Floppy
)

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot "common.ps1")
. (Join-Path $PSScriptRoot "lib\family.ps1")

$ProductVersion = Get-V9xProductVersion -RepoRoot $repoRoot
if (-not $BuildId) {
    $BuildId = Get-V9xBuildId -RepoRoot $repoRoot -Fallback "packages-local"
}

$families = @(Get-V9xFamilies -RepoRoot $repoRoot)
if ($Family) {
    $unknown = @($Family | Where-Object { $_ -notin @($families | ForEach-Object { $_.Id }) })
    if ($unknown.Count -ne 0) {
        throw "Unknown family/families: $($unknown -join ', ')."
    }
    $families = @($families | Where-Object { $_.Id -in $Family })
}

# Once, not per family: none of these reads a manifest (see
# build-shared-components.ps1).
& (Join-Path $PSScriptRoot "build-shared-components.ps1") `
    -BuildId $BuildId -DdkRoot $DdkRoot | Write-Verbose

$entries = @()
# Not $family: the [string[]]$Family parameter is the same name to PowerShell,
# and assigning a manifest hashtable to it silently coerces it to strings.
foreach ($manifest in $families) {
    $directoryName = Split-Path -Leaf $manifest.Build.PackageOutput
    $outputDir = Join-Path $repoRoot "build\$directoryName"

    # Every family is an INF package. The one that installed by guarded file
    # replacement, matrox-m2, was retired into matrox on 2026-10-09.
    if ($manifest.Inf.Generate -eq $false) {
        throw "Family $($manifest.Id) has no INF; no family installs any other way."
    }
    & (Join-Path $PSScriptRoot "build-active-package.ps1") `
        -BuildId $BuildId -DdkRoot $DdkRoot -Family $manifest.Id `
        -SkipShared | Write-Verbose

    $files = @(Get-ChildItem -LiteralPath $outputDir -File | Sort-Object Name |
        ForEach-Object {
            [pscustomobject]@{
                Name = $_.Name
                Bytes = $_.Length
                Sha256 = (Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash
            }
        })

    # Every installed V9XUPD.EXE unpacks each package file into a buffer of
    # V9X_PACKAGE_FILE_MAX (4 MiB, tools\diag\update_install_win32.c). 1.4.0's
    # 4,283,392-byte V9XHAL.DLL made every copy of 0.60.0 to 1.3.0 refuse the
    # update with "Could not unpack v9xhal.dll". Raising the constant cannot
    # help the copies already installed, so the package must fit them.
    $installedUpdaterFileMax = 4 * 1024 * 1024
    $oversized = @($files | Where-Object { $_.Bytes -gt $installedUpdaterFileMax })
    if ($oversized.Count -ne 0) {
        throw ("Family $($manifest.Id): installed updaters cannot unpack files over " +
            "$installedUpdaterFileMax bytes: " +
            (($oversized | ForEach-Object { "$($_.Name) $($_.Bytes)" }) -join ', '))
    }
    $entries += [pscustomobject]@{
        Family = $manifest.Id
        DisplayName = $manifest.DisplayName
        HardwareIds = @(Get-V9xFamilyHardwareIds -Family $manifest)
        Directory = $directoryName
        Files = $files
    }
    Write-Output "Built family $($manifest.Id): $outputDir ($($files.Count) files)"
}

if ($Floppy -and @($families | Where-Object { $_.Floppy.Include }).Count -ne 0) {
    & (Join-Path $PSScriptRoot "build-floppy-package.ps1") `
        -BuildId $BuildId -DdkRoot $DdkRoot -SkipBuild | Write-Verbose
    Write-Output "Assembled floppy disks, two per family (three where Floppy.ThirdDisk is set): build\floppy\<family>, <family>-2, <family>-3"
}

$index = [pscustomobject]@{
    Version = $ProductVersion
    BuildId = $BuildId
    Packages = $entries
}
$indexPath = Join-Path $repoRoot "build\packages.json"
$index | ConvertTo-Json -Depth 6 |
    Set-Content -LiteralPath $indexPath -Encoding Ascii
Write-Output "Wrote package index: $indexPath"
