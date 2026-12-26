# From a signed pack: the three files for the place where releases live. Nothing is sent anywhere; putting them there is a step of its own, after a yes.
#   make-update.ps1 -Pack <signed folder> -KeyFile <private key .xml> -Out <folder> [-Minimum 0.0.0] [-Safe 0.10.1]
# -Safe: only when older versions have a serious problem. The first version without it: players with an older one are told in the game to update. The game never updates by itself.
# rykers-update.json, rykers-tested.json and rykers-files-<version>.zip have to end up in one place, whose address goes into update-address.txt before the app is built.
param([Parameter(Mandatory)][string]$Pack, [Parameter(Mandatory)][string]$KeyFile, [Parameter(Mandatory)][string]$Out, [string]$Minimum = '0.0.0', [string]$Safe)
$ErrorActionPreference = 'Stop'
if ($Minimum -notmatch '\A\d{1,4}\.\d{1,4}\.\d{1,4}\z') { throw '-Minimum: a version, such as 0.0.0' }
if ($Safe -and $Safe -notmatch '\A\d{1,4}\.\d{1,4}\.\d{1,4}\z') { throw '-Safe: a version, such as 0.10.1' }
. (Join-Path $PSScriptRoot 'signing.ps1')
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$Pack = (Get-Item -LiteralPath $Pack).FullName.TrimEnd('\'); $null = New-Item -ItemType Directory -Force $Out; $Out = (Get-Item -LiteralPath $Out).FullName
$list = Read-SignedText "$Pack\files\pack.signed"; if ($list -notmatch '\Arykers-mod-pack 1\nversion=([\d.]+)\nedition=(\w+)\n') { throw 'Sign the pack first: sign-pack.ps1' }
$version = $Matches[1]; $edition = $Matches[2]; $names = @([regex]::Matches($list, '(?m)^file=[0-9A-F]{64} (.+)$') | ForEach-Object { $_.Groups[1].Value }) + 'files\pack.signed' + 'files\tested.signed'
if ($version -notmatch '\A\d{1,4}\.\d{1,4}\.\d{1,4}\z') { throw "pack.signed has no three-part version: $version" }
$ver = [Version]$version; if ([Version]$Minimum -gt $ver) { throw "-Minimum ($Minimum) can't be newer than the version being released ($version)" }
if ($Safe -and [Version]$Safe -gt $ver) { throw "-Safe ($Safe) can't be newer than the version being released ($version)" }
$zip = Join-Path $Out "rykers-files-$version.zip"; if (Test-Path -LiteralPath $zip) { throw "$zip is there already" }
$sum = 0L; $z = [IO.Compression.ZipFile]::Open($zip, 'Create')
try { foreach ($n in $names) { $null = [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, "$Pack\$n", 'Rykers Mod/' + $n.Replace('\', '/'), 'Optimal'); $sum += (Get-Item -LiteralPath "$Pack\$n").Length } } finally { $z.Dispose() }
# the lines of this version in WHATS NEW.txt, each "- " one of its own. The heading may say more than the number (0.10.0-beta), and the points may stand at the edge
$notes = @(); $in = $false
foreach ($l in [IO.File]::ReadAllLines("$Pack\files\WHATS NEW.txt")) {
    if ($l -match '\A\d+\.\d+') { $in = $l -match "\A$([regex]::Escape($version))(?![\d.])" } elseif ($in -and $l -match '\A\s*- (.+)') { $notes += $Matches[1].Trim() } elseif ($in -and $l.Trim() -and $notes) { $notes[-1] += ' ' + $l.Trim() }
}
if (-not $notes) { throw "WHATS NEW.txt says nothing about $version" }
$rsa = Open-Key $KeyFile
try { Write-Signed 'update list' ("rykers-mod-update 2`nversion=$version`nedition=$edition`nsize=$((Get-Item -LiteralPath $zip).Length)`nunpacked=$sum`nsha256=$((Get-FileHash -LiteralPath $zip).Hash)`nminimum=$Minimum`n$(if ($Safe) { "safe=$Safe`n" })" + (-join ($notes | Select-Object -First 14 | ForEach-Object { "note=$_`n" }))) $rsa (Join-Path $Out 'rykers-update.json') } finally { $rsa.Dispose() }
Copy-Item -LiteralPath "$Pack\files\tested.signed" (Join-Path $Out 'rykers-tested.json')
"Made for version ${version}: $($names.Count) files, $('{0:n1}' -f ((Get-Item -LiteralPath $zip).Length / 1MB)) MB. Nothing has left this PC."
