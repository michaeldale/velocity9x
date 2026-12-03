#Requires -Version 5.1
<#
.SYNOPSIS
    Zip a test build's files under one top folder, with the folder's own
    entry, for posting on a GitHub issue.

.DESCRIPTION
    The test zips posted until 2026-12-03 named every file
    "<folder>/<file>" but carried no entry for the folder itself, and
    every entry's attributes were zero. Windows Explorer and 7-Zip on
    Windows extract them, but GitHub issue 15's reporter saw Engrampa on
    Linux list each file under its full path rather than in a folder,
    and `7z x` there failed with "invalid argument". This writes the
    folder entry first, gives the folder the directory attribute and each
    file the archive attribute (the MS-DOS attribute byte that Windows'
    own zips carry), and then checks the result with 7-Zip when it is
    installed. Whether the attributes are what Linux 7z objected to is
    not known: no Linux extraction has been tried.

    Release zips are flat (build-release.ps1) and are not made here.

.EXAMPLE
    ./scripts/build-test-zip.ps1 -SourceDir build\stage -Folder velocity9x-1.2.0-abcd1234-ati-x-test -ZipPath build\velocity9x-1.2.0-abcd1234-ati-x-test.zip
#>
param(
    [Parameter(Mandatory = $true)][string]$SourceDir,
    [Parameter(Mandatory = $true)][string]$Folder,
    [Parameter(Mandatory = $true)][string]$ZipPath
)

$ErrorActionPreference = 'Stop'

# MS-DOS attribute bits, in the low byte of a zip entry's external
# attributes when the entry is made on FAT/NTFS (APPNOTE 4.4.15).
$V9X_ZIP_ATTR_DIRECTORY = 0x10
$V9X_ZIP_ATTR_ARCHIVE = 0x20

if ($Folder -match '[\\/]') {
    throw "Folder must be one name, not a path: $Folder"
}
$items = @(Get-ChildItem -LiteralPath $SourceDir -File | Sort-Object Name)
if ($items.Count -eq 0) {
    throw "Nothing to zip in $SourceDir."
}
if (Test-Path -LiteralPath $ZipPath) {
    throw "$ZipPath exists; a test zip is never overwritten."
}

Add-Type -AssemblyName System.IO.Compression
$zipStream = [System.IO.File]::Open($ZipPath, [System.IO.FileMode]::CreateNew)
try {
    $archive = New-Object System.IO.Compression.ZipArchive($zipStream,
        [System.IO.Compression.ZipArchiveMode]::Create)
    try {
        $directory = $archive.CreateEntry("$Folder/")
        $directory.ExternalAttributes = $V9X_ZIP_ATTR_DIRECTORY
        $directory.LastWriteTime = (Get-Date)
        foreach ($item in $items) {
            $entry = $archive.CreateEntry("$Folder/$($item.Name)",
                [System.IO.Compression.CompressionLevel]::Optimal)
            $entry.ExternalAttributes = $V9X_ZIP_ATTR_ARCHIVE
            $entry.LastWriteTime = $item.LastWriteTime
            # Shared read, as build-release.ps1 does: a guest with build\
            # mounted may hold the file open.
            $source = [System.IO.File]::Open($item.FullName,
                [System.IO.FileMode]::Open, [System.IO.FileAccess]::Read,
                [System.IO.FileShare]::ReadWrite)
            try {
                $target = $entry.Open()
                try {
                    $source.CopyTo($target)
                } finally {
                    $target.Dispose()
                }
            } finally {
                $source.Dispose()
            }
        }
    } finally {
        $archive.Dispose()
    }
} finally {
    $zipStream.Dispose()
}

$sevenZip = 'C:\Program Files\7-Zip\7z.exe'
if (Test-Path -LiteralPath $sevenZip) {
    $test = & $sevenZip t $ZipPath
    if ($LASTEXITCODE -ne 0) {
        throw "7-Zip rejected ${ZipPath}:`n$($test -join "`n")"
    }
}
$hash = (Get-FileHash -LiteralPath $ZipPath -Algorithm SHA256).Hash
Write-Output "$ZipPath  $($items.Count) files under $Folder/  SHA-256 $hash"
