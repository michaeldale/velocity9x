# Builds DCNPAL.EXE from dcnpal.c and the driver's own dcn21_palette.c.
param([string]$OutDir = "$PSScriptRoot\..\..\..\build\dcnpal")
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
New-Item -ItemType Directory -Force $OutDir | Out-Null
$out = (Resolve-Path $OutDir).Path
$w = 'C:\WATCOM'
$env:WATCOM = $w
$env:INCLUDE = "$w\h;$w\h\nt"
foreach ($source in "$PSScriptRoot\dcnpal.c", "$root\src\chipsets\ati\soc15\dcn21_palette.c") {
    $name = [IO.Path]::GetFileNameWithoutExtension($source)
    & "$w\binnt64\wcc386.exe" '-bt=nt' '-zq' '-zl' '-s' '-ox' '-w3' "-i=$root\include" "-fo=$out\$name.obj" $source
    if ($LASTEXITCODE) { throw "compile $name" }
}
Set-Content -LiteralPath "$out\dcnpal.lnk" -Encoding Ascii -Value @(
    'format windows nt', 'runtime windows=4.0', 'option quiet', 'option nodefaultlibs',
    "option start='_DcnPalMain@0'", "name '$out\dcnpal.exe'",
    "file '$out\dcnpal.obj','$out\dcn21_palette.obj'",
    "library '$w\lib386\nt\kernel32.lib'", "library '$w\lib386\nt\user32.lib'",
    "library '$w\lib386\nt\gdi32.lib'")
& "$w\binnt64\wlink.exe" "@$out\dcnpal.lnk"
if ($LASTEXITCODE) { throw 'link' }
Get-Item "$out\dcnpal.exe" | Select-Object Length, FullName
