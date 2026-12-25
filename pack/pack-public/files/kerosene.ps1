# Rykers Mod needs Kerosene (which brings ViceHook). The public pack has neither: INSTALL only looks that they are there and new enough.
# Nothing here, or anywhere in this pack, installs, updates, changes or removes Kerosene or ViceHook. Only read.
$KeroseneMin = '0.11.0-alpha'     # older ones: INSTALL stops. make-public-pack.ps1 writes the release's values into these two lines
$KeroseneTested = '0.14.5-alpha'  # newer ones: INSTALL says so and goes on
$KeepOut = '^(Kerosene\.asi|ViceHook\.dll|Kerosene\\.*)$'  # common.ps1 never puts in, changes or takes out a file with such a name in the mods folder
$KeroseneWhere = "Get Kerosene first. Americas Launcher: open Mods in it, find Kerosene, press Install and pick Vodka.`nVodka's own launcher: get Kerosene's zip with larp in its name, unzip it and start install.bat in it.`nIt brings ViceHook with it. Rykers Mod does not install it for you.`nThen start INSTALL again."
function Get-KeroseneVersion([string]$asi) {  # read the way Kerosene's own update.bat reads it; '' when it can't tell
    try { $t = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($asi)) } catch { return '' }
    $m = [regex]::Match($t, 'KEROSENE-VERSION:([0-9A-Za-z.+-]{1,40}):'); if ($m.Success) { return $m.Groups[1].Value }
    $m = [regex]::Match($t, '\x00v(\d+\.\d+\.\d+(?:-[A-Za-z]+\d*)?)\x00'); if ($m.Success) { return $m.Groups[1].Value }
    ''
}
function Compare-Version([string]$a, [string]$b) {  # -1, 0, 1. 0.10.0 is newer than 0.9.9, and 0.11.0-alpha is older than 0.11.0
    $x = @($a, $b | ForEach-Object { if ($_ -match '^(\d+)\.(\d+)\.(\d+)(?:-([A-Za-z]+)(\d*))?') { , @([int]$Matches[1], [int]$Matches[2], [int]$Matches[3], "$($Matches[4])", $(if ($Matches[5]) { [int]$Matches[5] } else { 0 })) } else { throw "Not a version: $_" } })
    for ($i = 0; $i -lt 3; $i++) { if ($x[0][$i] -ne $x[1][$i]) { return $(if ($x[0][$i] -lt $x[1][$i]) { -1 } else { 1 }) } }
    if ($x[0][3] -ne $x[1][3]) { if (-not $x[0][3]) { return 1 }; if (-not $x[1][3]) { return -1 }; return [Math]::Sign([string]::CompareOrdinal($x[0][3].ToLowerInvariant(), $x[1][3].ToLowerInvariant())) }
    [Math]::Sign($x[0][4] - $x[1][4])
}
# Stops with a plain message when Kerosene or ViceHook isn't in this mods folder, or Kerosene is too old. Returns Kerosene's version ('' = unknown, and the player said go on).
function Assert-Kerosene([string]$mods, [switch]$Yes) {
    $asi = Join-Path $mods 'Kerosene.asi'; $vh = Join-Path $mods 'ViceHook.dll'
    if (-not (Test-Path -LiteralPath $asi -PathType Leaf)) { throw "Rykers Mod needs Kerosene, and it isn't in your mods folder:`n  $mods`nNothing was changed.`n$KeroseneWhere" }
    if (-not (Test-Path -LiteralPath $vh -PathType Leaf)) { throw "Kerosene is there, but ViceHook.dll isn't (Kerosene brings it). Nothing was changed.`nInstall Kerosene again, then start INSTALL again." }
    $v = Get-KeroseneVersion $asi
    if (-not $v) {
        Write-Host "I can't tell which version your Kerosene is. Rykers Mod was tested with Kerosene $KeroseneTested." -ForegroundColor Yellow
        if (-not $Yes -and (Read-Host 'Type YES to go on anyway') -ne 'YES') { throw 'Stopped. Nothing was changed.' }
        return ''
    }
    if ((Compare-Version $v $KeroseneMin) -lt 0) { throw "Your Kerosene is $v. Rykers Mod needs $KeroseneMin or newer. Nothing was changed.`nUpdate Kerosene, then start INSTALL again." }
    if ((Compare-Version $v $KeroseneTested) -gt 0) { Write-Host "Your Kerosene is $v, newer than the $KeroseneTested this release was tested with. That should be fine; if something is wrong, say so in a bug report." -ForegroundColor Yellow }
    else { Write-Host "Kerosene $v is there." }
    $v
}
