# The first-logon switch to the display's own size, on the 86Box clone
# (EDID preferred 800x600, listed).
#   1. install the s3 package over the existing install: expect
#      V9xNativeSize=existing and the mode untouched;
#   2. simulate a fresh install: drop V9xNativeSize and V9xSyncGeneration
#      from the class instance, set 640x480x16, reset: expect the logon to
#      switch live to 800x600x16 and record it;
#   3. the user's own choice afterwards: set 640x480x16, reboot: expect it
#      kept.
param([int]$Port = 9879,
      [string]$Package = 'C:\everything\velocity9x\build\win98se-s3',
      [string]$Out = 'C:\everything\velocity9x\docs\probe\native-size-switch-2026-12-10')
$c = 'C:\everything\v9x-remote-agent\scripts\v9xctl.ps1'
$settings = 'HKLM\Config\0001\Display\Settings'
$class = 'HKLM\System\CurrentControlSet\Services\Class\Display\0001'
New-Item -ItemType Directory -Force $Out | Out-Null

function Info { & $c -Port $Port info -Json | Out-String | ConvertFrom-Json }
function Value([string]$key, [string]$name) {
    $r = & $c -Port $Port reg -Key $key -Json | Out-String | ConvertFrom-Json
    return ($r.Values | Where-Object { $_.Name -eq $name }).Data
}
function State([string]$label) {
    $i = Info
    Write-Output ("$label : boot $($i.BootCounter), screen $($i.ScreenWidth)x$($i.ScreenHeight), " +
        "Settings $(Value $settings 'BitsPerPixel')/$(Value $settings 'Resolution'), " +
        "V9xNativeSize='$(Value $class 'V9xNativeSize')', V9xSyncGeneration='$(Value $class 'V9xSyncGeneration')'")
    $text = & $c -Port $Port cat -Path 'C:\V9XDIAG\V9XSYNC.INI' 2>$null | Out-String
    $lines = $text -split "`r?`n" | Where-Object { $_ -match '^(Status|Trap=|NativeSize|Op\d+=native)' }
    Write-Output "$label V9XSYNC : $($lines -join ' | ')"
}
function Restart-Guest([string]$verb) {
    $before = (Info).BootCounter
    & $c -Port $Port $verb -Json | Out-Null
    $deadline = (Get-Date).AddMinutes(6)
    do {
        Start-Sleep -Seconds 10
        $i = $null
        try { $i = Info } catch {}
    } while ((-not $i -or $i.BootCounter -eq $before -or -not $i.DesktopReady) -and (Get-Date) -lt $deadline)
    Start-Sleep -Seconds 40  # the logon Run entry, and a live switch
}

& 'C:\everything\velocity9x\scripts\update-associated-driver.ps1' -PackagePath $Package -ControllerPath $c -Port $Port -ResultsDirectory (Join-Path $Out 'install') | Out-Null
Start-Sleep -Seconds 40
State '1 existing install'

& $c -Port $Port reg -DeleteValue -Key $class -Name 'V9xNativeSize' -Json | Out-Null
& $c -Port $Port reg -DeleteValue -Key $class -Name 'V9xSyncGeneration' -Json | Out-Null
& $c -Port $Port reg -Set -Key $settings -Name 'BitsPerPixel' -String '16' -Json | Out-Null
& $c -Port $Port reg -Set -Key $settings -Name 'Resolution' -String '640,480' -Json | Out-Null
Restart-Guest 'reset'
State '2 fresh install at 640x480'
& $c -Port $Port screenshot -Destination (Join-Path $Out 'after-switch.bmp') -Json 2>$null | Out-Null

# The user's own choice, made live as Display Properties would; Windows
# saves the live mode at shutdown.
& $c -Port $Port put -Source (Join-Path $Package 'V9XMSW.EXE') -Destination 'C:\V9XMSW.EXE' -Json | Out-Null
& $c -Port $Port exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:640x480x16' -WaitForExit -WaitSeconds 90 -Json | Out-Null
State '3a user switched to 640x480'
Restart-Guest 'reboot'
State '3b after restart (expect 640x480 kept)'

& $c -Port $Port exec -Application 'C:\V9XMSW.EXE' -Arguments '/set:800x600x16' -WaitForExit -WaitSeconds 90 -Json | Out-Null
Restart-Guest 'reboot'
State '4 put back at 800x600'
& $c -Port $Port get -Source 'C:\V9XDIAG\V9XSYNC.INI' -Destination (Join-Path $Out 'V9XSYNC-end.INI') -Json | Out-Null
