$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$w = 'C:\WATCOM'
$env:WATCOM = $w
$env:INCLUDE = "$w\h;$w\h\nt"
$obj = Join-Path $here 'mtex.obj'
$exe = Join-Path $here 'mtex.exe'
& "$w\binnt64\wcc386.exe" '-bt=nt' '-zq' '-wx' '-zl' '-s' '-ox' "-fo=$obj" (Join-Path $here 'mtex.c')
if ($LASTEXITCODE -ne 0) { throw "compile failed" }
$lnk = Join-Path $here 'mtex.lnk'
Set-Content -LiteralPath $lnk -Encoding Ascii -Value @('format windows nt', 'runtime windows=4.0', 'option quiet',
    'option nodefaultlibs', "option start='_MtexMain@0'", "name '$exe'", "file '$obj'",
    "library '$w\lib386\nt\kernel32.lib'", "library '$w\lib386\nt\user32.lib'")
& "$w\binnt64\wlink.exe" "@$lnk"
if ($LASTEXITCODE -ne 0) { throw "link failed" }
Get-Item $exe | Select-Object Name, Length


