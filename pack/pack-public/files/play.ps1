# Copies the saves, checks the copy, then starts the game with Vodka as Americas Launcher does. The game's own files are only read.
# With the game it starts the Workshop helper (workshop-sync.ps1), which gets the addons picked in the tab Workshop and ends with the game. Without that file: no Workshop.
param([string]$Larp, [string]$Docs, [string]$Launcher, [string[]]$Game, [switch]$Check, [string]$WorkshopSite, [string]$Mods)  # -WorkshopSite: only in tests
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'kerosene.ps1')
function Start-Workshop([string[]]$with) {  # in this same window, nothing hidden. Whatever goes wrong here, the game starts all the same
    $helper = Join-Path $PSScriptRoot 'workshop-sync.ps1'
    if (-not (Test-Path -LiteralPath $helper)) { return }
    if ($WorkshopSite) { $with += '-Site', $WorkshopSite }
    try {
        $logs = Join-Path $Larp 'rykers-logs'; New-Item -ItemType Directory -Force $logs | Out-Null
        $null = Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $logs 'workshop.log') -RedirectStandardError (Join-Path $logs 'workshop.log.err') `
            -ArgumentList (@('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$helper`"", '-Mods', "`"$mods`"", '-Watch') + $with)
    } catch { Write-Host "The Workshop is off this time: its helper couldn't start ($($_.Exception.Message))" -ForegroundColor Yellow }
}
function Get-Newer {  # what the helper wrote down last time: also for somebody whose game doesn't get as far as the menu
    try {
        $l = [IO.File]::ReadAllLines((Join-Path $env:LOCALAPPDATA 'RykersMod\update.txt')); $have = [version][IO.File]::ReadAllText((Join-Path $mods 'Rykers\version.txt')).Trim()
        if ($l[0] -ceq 'RYKERS UPDATE 1' -and $l[1] -match '\Aversion (\d{1,4}\.\d{1,4}\.\d{1,4})\z' -and [version]$Matches[1] -gt $have) { Write-Host "Rykers Mod $($Matches[1]) is out (you have $have). To get it, open the Rykers Mod app and press Update." -ForegroundColor Yellow }
    } catch { }
}
try {
    Enter-UpdateLock
    if (Test-GameRuns) { throw 'The game is already running.' }
    Repair-Saves  # before anything can stop here: whoever took the mod out starts the game from the launcher next
    $beside = [bool]$Mods; $Mods = if ($beside) { Get-ModsFolder $Mods } else { Get-UsualMods }  # beside: vodka.exe was dragged onto PLAY
    if (-not $Mods) { $Mods = Join-Path $Larp 'mods' }
    if (-not $beside -and [IO.Path]::GetFullPath($Mods) -notin [IO.Path]::GetFullPath((Join-Path $Larp 'mods')), [IO.Path]::GetFullPath((Join-Path $AtLauncher 'sources\vodka\target\release\mods'))) { $beside = $true }  # a Vodka that the launcher downloaded: the launcher starts it
    # only looked at here: the INSTALL that is at it may still be running in another window. Notes that can't be read just now are no reason not to play
    $cut = $false; try { $cut = [bool]@(Get-Before (Join-Path $Docs 'GTA6 mod backups') $mods | Where-Object { $_.state -eq 'going' }) } catch { }
    if ($cut) { throw 'An INSTALL or update is still at work in another window, or was cut off halfway. If there is such a window, wait until it is done. If not, start 1 INSTALL Rykers Mod again: that puts it right. Then start PLAY again.' }
    if (-not (Test-Path -LiteralPath (Join-Path $mods 'Sandbox.asi'))) { throw "Rykers Mod is not in ${mods}: start INSTALL first. Did you put it beside your vodka.exe? Then drag that vodka.exe onto 2 PLAY." }
    if (-not (Test-Path -LiteralPath (Join-Path $mods 'Kerosene.asi'))) { throw "Kerosene isn't in ${mods}, and Rykers Mod can't start without it.`n$KeroseneWhere" }  # public: not in this pack
    if (-not $Launcher) { $Launcher = Join-Path $env:LOCALAPPDATA 'AmericasLauncher' }
    # Where the friend has the saves and the cache is theirs to say: in Windows, or in the launcher's options for Vodka, which count more there too (an empty one takes Windows' away)
    $o = (Read-Setting (Join-Path $Launcher 'launch-options.json')).runners.vodka.env
    $keep = 'LARP_DATA_DIR', 'LARP_CACHE_DIR'
    foreach ($k in $keep) { $v = if ($o) { $o.PSObject.Properties[$k] }; if ($v) { [Environment]::SetEnvironmentVariable($k, [string]$v.Value) } }
    # the launcher's own Vodka folder (VodkaRoot) holds the saves and the cache when it is set
    $root = "$((Read-Setting (Join-Path $Launcher 'config.json')).VodkaRoot)"
    if (-not $beside -and $root -match '\A[A-Za-z]:[\\/]') { foreach ($k in $keep) { if (-not [Environment]::GetEnvironmentVariable($k)) { [Environment]::SetEnvironmentVariable($k, (Join-Path $root $(if ($k -like '*DATA*') { 'data' } else { 'cache' }))) } } }
    $null = Copy-Saves 'before playing'
    if ($beside) {
        if ($Check) { "would leave the start to the launcher, with $Mods"; return }
        Start-Workshop '-Game', ($Game -join ','); Get-Newer
        Write-Host 'Your saves are copied. Now start the game the way you always do. Leave this window open while you play, for the Workshop.'; return
    }
    $use = if ($env:LARP_DATA_DIR) { $env:LARP_DATA_DIR } else { Join-Path $Larp 'data' }
    if (-not @(Get-SaveFolders $use | Where-Object { Get-ChildItem -LiteralPath $_ -Recurse -File -Force | Select-Object -First 1 })) {
        Write-Host "There are no saves in $use, where the game will look. If you have played with Vodka before, don't start a new story now: close the game and start it the way you did then." -ForegroundColor Yellow
    }
    $bin = Join-Path $Launcher 'sources\vodka\target\release'; $exe = Join-Path $bin 'vodka.exe'
    $c = Read-Setting (Join-Path $Launcher 'config.json'); if ($c -isnot [System.Management.Automation.PSCustomObject]) { $c = $null }
    $title = if ($c -and $c.GameExe -is [string]) { $c.GameExe } else { $null }  # a JSON array or object is no game path
    if (-not $title -and $c -and $c.GameFolder -is [string] -and $c.GameFolder) { $title = Join-Path $c.GameFolder 'game_scarlett_master.exe' }
    $goodTitle = $title -is [string] -and $title -and $title -notmatch '[\x00-\x1F"]' -and [IO.Path]::IsPathRooted($title) -and (Test-Path -LiteralPath $title -PathType Leaf)
    if (-not (Test-Path -LiteralPath $exe -PathType Leaf) -or -not $goodTitle) {
        if (-not $Check) { Start-Workshop '-Game', ($Game -join ',') }
        throw "Your saves are safe, but I can't find Vodka and the game. Start the game the way you always do: the mod is in. Leave this window open while you play, for the Workshop."
    }
    Get-ChildItem env:LARP_* | Where-Object { $_.Name -notin $keep } | ForEach-Object { Remove-Item "env:$($_.Name)" }
    # What the player set for the picture in the launcher's options for Vodka goes along, so a wide screen has no black bars. Only these, and only values that make sense; the rest stays out
    $picture = @(foreach ($x in @('LARP_ULTRAWIDE', '[01]'), @('LARP_RESOLUTION', '\d{3,5}x\d{3,5}'), @('LARP_DISPLAY_MODE', 'borderless|windowed'), @('LARP_HDR', 'on|off|[01]'), @('LARP_HDR_PAPER_WHITE', '\d{2,4}'), @('LARP_FRAME_RATE', '\d{2,3}')) {
        $v = if ($o) { $o.PSObject.Properties[$x[0]] }; if ($v -and "$($v.Value)" -cmatch "\A($($x[1]))\z") { Set-Item "env:$($x[0])" "$($v.Value)"; "$($x[0])=$($v.Value)" }
    })
    $env:LARP_NO_MODS = '0'
    $env:LARP_MODS_DIR = $mods
    foreach ($p in @(('LARP_MFG_UNLOCKER', 'mfg\MFGUnlocker.dll'), ('LARP_DLSS_PATH', 'dlss'), ('LARP_STREAMLINE_DIR', 'streamline'), ('LARP_FSR_PATH', 'fsr'), ('LARP_XESS_PATH', 'xess'))) {
        $at = Join-Path $bin $p[1]
        if (Test-Path -LiteralPath $at) { Set-Item "env:$($p[0])" $at }
    }
    $console = if ($c.ConsoleMode.vodka -eq 's') { 'series-s' } else { 'series-x' }
    if ($Check) { "would start: $exe run $title --execute --console $console$(if ($picture) { " with $picture" })"; return }  # $title already checked: a plain rooted path without quotes or control letters
    $logs = Join-Path $Larp 'rykers-logs'; New-Item -ItemType Directory -Force $logs | Out-Null; $log = Join-Path $logs 'vodka.log'
    Get-Newer
    if ($picture) { Write-Host "With the picture you set in your launcher: $picture" }
    Write-Host 'Starting. Keep this window open while you play.'
    $p = Start-Process -FilePath $exe -ArgumentList @('run', "`"$title`"", '--execute', '--console', $console) -WorkingDirectory $bin -NoNewWindow -PassThru -RedirectStandardOutput $log -RedirectStandardError "$log.err"
    $null = $p.Handle
    Exit-UpdateLock  # the game is started; keep the window for the Workshop without holding the lock while it runs
    Start-Workshop '-Until', $p.Id
    $p.WaitForExit()
    'The game has ended.'
} catch { Write-Host "`n$($_.Exception.Message)" -ForegroundColor Red; exit 1 } finally { Exit-UpdateLock }
