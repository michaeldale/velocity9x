# Build DDPROXY as ddraw.dll with Open Watcom, no C runtime (as build-cif.ps1).
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$w = 'C:\WATCOM'
$env:WATCOM = $w
$env:INCLUDE = "$w\h;$w\h\nt"
$obj = Join-Path $here 'ddproxy.obj'
$dll = Join-Path $here 'ddprx.dll'
& "$w\binnt64\wcc386.exe" '-bt=nt' '-zq' '-wx' '-zl' '-s' '-ox' "-fo=$obj" (Join-Path $here 'ddproxy.c')
if ($LASTEXITCODE -ne 0) { throw "compile failed" }
$lnk = Join-Path $here 'ddproxy.lnk'
$lines = @('format windows nt dll', 'runtime windows=4.0', 'option quiet',
    'option nodefaultlibs', "option start='_V9xDdProxyEntry@12'",
    "option modname='DDPRX'", "name '$dll'", "file '$obj'",
    "export DirectDrawCreate='_DirectDrawCreate@12'",
    "export DirectDrawCreateClipper='_DirectDrawCreateClipper@12'",
    "export DirectDrawEnumerateA='_DirectDrawEnumerateA@8'",
    "export DirectDrawEnumerateExA='_DirectDrawEnumerateExA@12'",
    "library '$w\lib386\nt\kernel32.lib'",
    "library '$w\lib386\nt\user32.lib'")
Set-Content -LiteralPath $lnk -Value $lines -Encoding Ascii
& "$w\binnt64\wlink.exe" "@$lnk"
if ($LASTEXITCODE -ne 0) { throw "link failed" }
Get-Item $dll | Select-Object Name, Length
