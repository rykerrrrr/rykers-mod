# Signs an unzipped download before it is zipped: files\pack.signed (every file and its SHA-256) and files\tested.signed (versions this mod was tried with).
# Only the owner can do this: it asks for the private key's file and has no idea where that is. The key is read, never shown or copied.
#   sign-pack.ps1 -Pack <folder> -KeyFile <private key .xml> [-Edition public] [-Tested tested.txt] [-Older older.txt]
param([Parameter(Mandatory)][string]$Pack, [Parameter(Mandatory)][string]$KeyFile, [ValidateSet('public', 'friends')][string]$Edition = 'public',
    [string]$Tested, [string]$Older)  # empty: the ones beside this script
$ErrorActionPreference = 'Stop'
if (-not $Tested) { $Tested = Join-Path $PSScriptRoot 'tested.txt' }; if (-not $Older) { $Older = Join-Path $PSScriptRoot 'older.txt' }
. (Join-Path $PSScriptRoot 'signing.ps1')
$Pack = (Get-Item -LiteralPath $Pack).FullName.TrimEnd('\'); $put = 'files\PUT THESE IN YOUR MODS FOLDER'; $app = 'START HERE - Install Rykers Mod.exe'  # as in src\Signed.cs
$version = [IO.File]::ReadAllText("$Pack\$put\Rykers\version.txt").Trim()
if ($version -notmatch '\A\d{1,4}\.\d{1,4}\.\d{1,4}\z') { throw 'Rykers\version.txt holds no version' }
foreach ($f in "$put\Sandbox.asi", $app) { if (-not (Test-Path -LiteralPath "$Pack\$f")) { throw "$f isn't in the pack" } }
if (Test-Path -LiteralPath "$Pack\Rykers Mod.exe") { throw 'The app in this folder was used already and has its later name, Rykers Mod.exe. Sign a fresh pack' }  # a download has the app once, as START HERE
if (Get-ChildItem -LiteralPath $Pack -Recurse -File -Force | Where-Object { $_.Name -in 'multiplayer.txt', 'server.txt' -and $Edition -eq 'public' }) { throw 'There is a file with addresses or keys in it. Not in a public pack' }
# game footage: the app's own silent background and its still picture, in files\, and nothing else
$film = @(Get-ChildItem -LiteralPath $Pack -Recurse -File -Force | Where-Object { $_.Extension -in '.mp4', '.webm', '.mkv', '.mov', '.avi', '.wmv' -and $_.FullName -ne "$Pack\files\background.mp4" }); if ($film) { throw "There is a video in the pack that has no place in it: $($film[0].Name)" }
$names = @(Get-ChildItem -LiteralPath $Pack -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($Pack.Length + 1) } | Where-Object { $_ -notin 'files\pack.signed', 'files\tested.signed' -and $_ -notlike '*\server.txt' }); [Array]::Sort($names, [StringComparer]::OrdinalIgnoreCase)
$text = "rykers-mod-pack 1`nversion=$version`nedition=$Edition`n" + (-join (Get-Lines $Older | ForEach-Object { "older=$(($_ -split ' ')[0])`n" })) + (-join ($names | ForEach-Object { "file=$((Get-FileHash -LiteralPath "$Pack\$_").Hash) $_`n" }))
$rsa = Open-Key $KeyFile
try {
    $null = New-Item -ItemType Directory -Force "$Pack\files"
    Write-Signed 'pack list' $text $rsa "$Pack\files\pack.signed"
    Write-Signed 'tested list' ("rykers-mod-tested 1`n" + (-join (Get-Lines $Tested | ForEach-Object { "$_`n" }))) $rsa "$Pack\files\tested.signed"
} finally { $rsa.Dispose() }
"Signed: version $version, $Edition edition, $($names.Count) files"
