# Makes the PUBLIC pack (only our own files: the sandbox with maps, the map mounter's scripts, the app) and the Portwatch zip, then check-public-pack.ps1 tries both. Nothing is
# uploaded, ever: publishing is the owner's step (release\make-release.ps1 signs; the owner uploads by hand). Build first: sandbox\build.bat public, addon\build.bat public, app\build.ps1, mapdraw\release.sh.
# The film/photo (-Film) and the menu pictures (-Icons) are not in this source: pass those folders; the defaults for the rest come from this repository.
#   <Out>\<Name>\                       the folder, as the zip holds it (there it is called just Rykers Mod: short, because Extract All puts a folder with the zip's name round it)
#   <Out>\<Name>.zip                    for people. Four things in it: the app, READ ME FIRST, the scripts for when the app doesn't work, and files\ with everything else. One says START HERE:
#                                       the app in a signed pack; in one that isn't signed the folder with the scripts, as the app installs nothing from it (it is in files\ then). The names: refuse-rules.ps1, $Looks
#   <Out>\<Name> (mods folder).zip      for Portwatch / Americas Launcher: only what goes into the mods folder, at the top of the zip
# Left out on purpose, whatever is beside the builds: Kerosene and ViceHook (players get them from Americas Launcher), CHECK FOR UPDATES, server.txt and every key,
# every picture but the listed ones of the menu (-Icons), the suits, Fursuit.asi and FursuitTextures.dll, songs, logs, settings, and everything the mounter ever made.
# What comes from own-files.txt goes in by path and SHA-256, so a changed script or another film stops here already. New ones: make-own-files.ps1.
param([string]$Root,                          # the code: sandbox\ and addon\ with their builds; empty: the source folder above this script
    [string]$Pictures,                        # glow.png and props.txt; empty: pack\pictures
    [string]$Icons,                           # the menu's pictures, the ones own-files.txt lists; empty: <Root>\icons-public (not in this source). Never in git
    [string]$Docs,                            # COPYING, CREDITS.md, SAVES.md, KNOWN-ISSUES.md; empty: pack\packdocs
    [string]$Out,                             # empty: pack-public\out beside this file
    [string]$Label = 'alpha',                 # the release is <kModVersion>-<Label>, e.g. 0.10.0-alpha; '' for none. In words it is Early Access Alpha
    [string]$Name,                            # empty: Rykers Mod <version> alpha
    [string]$Owner,                           # the public repo's account, for READ ME FIRST; empty: <OWNER> stays in it and the check fails
    [string]$KeroseneMin = '0.11.0-alpha', [string]$KeroseneTested = '0.14.5-alpha',
    [string]$WordsFile, [string[]]$Names = @(), [string]$UpdateKeyFile, [string]$Keys, [string[]]$AllowEmail = @(),  # for check-public-pack.ps1
    [ValidateSet('soon', 'on', 'off')][string]$Coop = 'soon',  # playing together: soon (the first public version), on, off. Picks the build and the texts
    [string]$App,                             # Rykers Mod.exe as app\build.ps1 made it; empty: <Root>\app\out\public\Rykers Mod.exe
    [string]$Film,                            # the folder with background.mp4 and still.jpg; empty: <Root>\appvideo (not in this source)
    [string]$Mounter,                         # the map mounter's scripts, joined; empty: <Root>\mounter
    [string]$Drawer,                          # RykersMapDraw.dll, once it is tested and its SHA-256 is in own-files.txt; empty: <Root>\mapdraw\out\RykersMapDraw.dll
    [string]$SignWith, [string]$AppKeyFile,   # only the owner: the private key for files\pack.signed (app\tools\sign-pack.ps1 reads it, never this script), and the public half the app was built with
    [string]$SignTool,                        # empty: <Root>\app\tools\sign-pack.ps1
    [string]$OwnFiles,                        # empty: own-files.txt beside this file
    [ValidateSet('auto', 'self', 'hand')][string]$Start = 'auto',  # how sandbox starts: by itself after a load (decision 19), or with * twice. auto: as Sandbox.asi does it
    [string]$RefuseHashes,                    # for check-public-pack.ps1
    [string]$NewsAddress, [string]$NewsKeyFile,  # where the app's update list is (its update-address.txt), and the public key it is signed with: the Workshop helper then tells players of a newer version. Empty: it doesn't look
    [switch]$NewSaveLock,                     # sandbox\build\SandboxSaves.dll instead of the proven one
    [switch]$DryRun)                          # a try only: "DRY RUN" in the names, an old or private build is a warning, and failed checks keep the zips to look at
$ErrorActionPreference = 'Stop'
$Names = @($Names | ForEach-Object { $_ -split ',' } | Where-Object { $_ })  # powershell -File gives "a,b" as one word
$here = $PSScriptRoot; $src = Join-Path $here 'pack-public'
$Root = if ($Root) { (Get-Item -LiteralPath $Root).FullName } else { Split-Path -Parent $here }
if (-not $Pictures) { $Pictures = Join-Path $here 'pictures' }
if (-not $Icons) { $Icons = Join-Path $Root 'icons-public' }; if (-not $Docs) { $Docs = Join-Path $here 'packdocs' }
if (-not $App) { $App = Join-Path $Root 'app\out\public\Rykers Mod.exe' }; if (-not $Film) { $Film = Join-Path $Root 'appvideo' }; if (-not $Mounter) { $Mounter = Join-Path $Root 'mounter' }
if (-not $Drawer) { $Drawer = Join-Path $Root 'mapdraw\out\RykersMapDraw.dll' }
if (-not $SignTool) { $SignTool = Join-Path $Root 'app\tools\sign-pack.ps1' }; if (-not $OwnFiles) { $OwnFiles = Join-Path $here 'own-files.txt' }
if (-not (Test-Path -LiteralPath $Pictures -PathType Container)) { throw "There is no -Pictures folder with glow.png and props.txt: $Pictures (pass -Pictures <folder>)" }
$missingDocs = @(@('COPYING', 'CREDITS.md', 'SAVES.md', 'KNOWN-ISSUES.md') | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Docs $_) -PathType Leaf) })
if (-not (Test-Path -LiteralPath $Docs -PathType Container) -or $missingDocs.Count -gt 0) { throw "There is no -Docs folder with COPYING, CREDITS.md, SAVES.md and KNOWN-ISSUES.md: $Docs (missing: $($missingDocs -join ', '))" }
. (Join-Path $here 'refuse-rules.ps1')
if (-not $Out) { $Out = Join-Path $src 'out' }
function Warn([string]$s) { if ($DryRun) { Write-Host "WARN $s (allowed in a dry run only)" -ForegroundColor Yellow } else { throw "$s. No pack is made" } }
$vf = Join-Path $Root 'sandbox\version.h'
if ([IO.File]::ReadAllText($vf) -notmatch 'kModVersion\[\]\s*=\s*"(\d{1,4}\.\d{1,4}\.\d{1,4})"') { throw "There is no kModVersion[] = `"1.2.3`" in $vf" }
$version = $Matches[1]; $release = if ($Label) { "$version-$Label" } else { $version }
if ($release -notmatch '^\d+\.\d+\.\d+(-[A-Za-z0-9.]+)?$') { throw "$release is not a version for a release" }
if (-not $Name) { $Name = "Rykers Mod $version$(if ($Label) { " $Label" })" }; if ($DryRun) { $Name += ' DRY RUN' }
$look = $Looks[$(if ($SignWith) { 'signed' } else { 'unsigned' })]
# the public build (build.bat public) puts its files in build\public; the save lock stays the proven one unless -NewSaveLock
$b = 'sandbox\build\' + @{ soon = 'public'; on = 'public-coop'; off = 'public-nocoop' }[$Coop]
$saveLock = if ($NewSaveLock) { "$b\SandboxSaves.dll" } else { 'sandbox\proven\SandboxSaves.dll' }
$mod = [ordered]@{ 'Sandbox.asi' = "$b\Sandbox.asi"; 'SandboxInput.dll' = "$b\SandboxInput.dll"; 'SandboxSaves.dll' = $saveLock; 'RykersOutfits.asi' = 'addon\build\public\RykersOutfits.asi' }
foreach ($k in @($mod.Keys)) {
    if (Test-Path -LiteralPath (Join-Path $Root $mod[$k])) { continue }
    $friends = $mod[$k] -replace '\\build\\public(-nocoop|-coop)?\\', '\build\'; Warn "There is no $($mod[$k]): build it with build.bat public first"
    $mod[$k] = $friends  # dry run: the friends' build stands in, and check-public-pack says it isn't the public one
}
foreach ($w in @('sandbox', $mod['Sandbox.asi']), @('addon', $mod['RykersOutfits.asi'])) {  # a pack of an old build fits no text
    $built = (Get-Item -LiteralPath (Join-Path $Root $w[1])).LastWriteTime
    $late = Get-ChildItem -LiteralPath (Join-Path $Root $w[0]) -File | Where-Object { $_.Extension -in '.h', '.cpp', '.inc' -and $_.LastWriteTime -gt $built } | Select-Object -First 1
    if ($late) { Warn "$($w[0])\$($late.Name) is newer than $($w[1]). Build it first" }
}
$starts = if ($Start -eq 'auto') { if ([Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Join-Path $Root $mod['Sandbox.asi']))).Contains('Sandbox starts in %d')) { 'self' } else { 'hand' } } else { $Start }
$news = [IO.File]::ReadAllText((Join-Path $src 'WHATS-NEW.txt')).Replace('{VERSION}', $version)
if ($news -notmatch '\A(\d+\.\d+\.\d+(-[A-Za-z0-9.]+)?)\r?\n' -or $Matches[1] -ne $version) { throw "pack-public\WHATS-NEW.txt doesn't begin with $version (or {VERSION}): write a few lines for it first" }

$dir = Join-Path $Out $Name; $zip = "$dir.zip"; $pwZip = "$dir (mods folder).zip"
foreach ($x in $zip, $pwZip) { if (Test-Path -LiteralPath $x) { Remove-Item -LiteralPath $x -Force -Confirm:$false } }
if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force -Confirm:$false }
$in = Join-Path $dir $Put
New-Item -ItemType Directory -Force (Join-Path $in 'Rykers'), (Join-Path $dir 'files') | Out-Null
# an older lock knows only larp\data, a newer one finds the folder like Vodka does (stranger-rules.ps1 looks for the same word): the texts go by the lock itself
$knowsFolders = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes((Join-Path $Root $saveLock))).Contains('SandboxStory')
function Write-Crlf([string]$to, [string]$text) {  # {COOP}, {SOON} and {NOCOOP} blocks: only the one that fits -Coop stays. {SELF} and {HAND}: how sandbox starts. {NEWLOCK} and {OLDLOCK}: which save lock is in the pack. {DRAWER}: only with the map drawer in the pack
    $text = $text -replace "`r", ''
    foreach ($x in @('COOP', 'on'), @('SOON', 'soon'), @('NOCOOP', 'off')) { $text = [regex]::Replace($text, "(?s)\{$($x[0])\}\n?(.*?)\{/$($x[0])\}\n?", $(if ($Coop -eq $x[1]) { '$1' } else { '' })) }
    foreach ($x in 'SELF', 'HAND') { $text = [regex]::Replace($text, "(?s)\{$x\}\n?(.*?)\{/$x\}\n?", $(if ($starts -eq $x) { '$1' } else { '' })) }
    foreach ($x in @('SIGNED', $true), @('UNSIGNED', $false)) { $text = [regex]::Replace($text, "(?s)\{$($x[0])\}\n?(.*?)\{/$($x[0])\}\n?", $(if ([bool]$SignWith -eq $x[1]) { '$1' } else { '' })) }
    foreach ($x in 'NEWLOCK', 'OLDLOCK') { $text = [regex]::Replace($text, "(?s)\{$x\}\n?(.*?)\{/$x\}\n?", $(if (($x -eq 'NEWLOCK') -eq $knowsFolders) { '$1' } else { '' })) }  # which save lock is in the pack
    $text = [regex]::Replace($text, '(?s)\{DRAWER\}\n?(.*?)\{/DRAWER\}\n?', $(if ($Drawer) { '$1' } else { '' }))
    [IO.File]::WriteAllText($to, ($text -replace "`r?`n", "`r`n"), (New-Object Text.ASCIIEncoding)) }
# the texts: READ ME FIRST and WHATS NEW with this release's values; the repo's own texts as they are
$read = [IO.File]::ReadAllText((Join-Path $src 'READ ME FIRST.txt')).Replace('{VERSION}', $version).Replace('{KEROSENE_MIN}', $KeroseneMin).Replace('{KEROSENE_TESTED}', $KeroseneTested)
if ($Owner) { if ($Owner -notmatch '^[A-Za-z0-9-]{1,39}$') { throw "$Owner is not a GitHub account name" }; $read = $read.Replace('{OWNER}', $Owner) } else { $read = $read.Replace('{OWNER}', '<OWNER>') }
Write-Crlf (Join-Path $dir 'READ ME FIRST.txt') $read
Write-Crlf (Join-Path $dir 'files\WHATS NEW.txt') $news
Write-Crlf (Join-Path $dir 'files\KNOWN-BUGS.txt') ([IO.File]::ReadAllText((Join-Path $src 'KNOWN-BUGS.txt')).Replace('{VERSION}', $version))
Copy-Item -LiteralPath (Join-Path $Docs 'COPYING') (Join-Path $dir 'files\COPYING')
foreach ($d in 'CREDITS.md', 'SAVES.md', 'KNOWN-ISSUES.md') { Write-Crlf (Join-Path $dir "files\$d") ([IO.File]::ReadAllText((Join-Path $Docs $d)).Replace('{VERSION}', $version)) }
Copy-Item -LiteralPath (Join-Path $Docs 'COPYING') (Join-Path $in 'Rykers\COPYING.txt')  # the licence goes along also when only the mods folder is copied (the Portwatch zip)
# the scripts: only these, by name (no update.ps1, no update key, no icon)
$null = New-Item -ItemType Directory -Force (Join-Path $dir $look.hand)
foreach ($c in '1 INSTALL Rykers Mod.cmd', '2 PLAY GTA 6 with Rykers Mod.cmd', 'GO BACK TO THE VERSION BEFORE.cmd', 'COPY MY SAVES NOW.cmd') { Copy-Item -LiteralPath (Join-Path $src "$($Looks.signed.hand)\$c") (Join-Path $dir "$($look.hand)\$c") }
$scripts = 'common', 'install', 'goback', 'play', 'saves', 'kerosene', 'backups'
$scripts += 'workshop-sync'  # the one script that goes online: the Workshop's downloads
foreach ($s in $scripts) { Copy-Item -LiteralPath (Join-Path $src "files\$s.ps1") (Join-Path $dir "files\$s.ps1") }
$kf = Join-Path $dir 'files\kerosene.ps1'; $code = [IO.File]::ReadAllText($kf)
foreach ($p in @('KeroseneMin', $KeroseneMin), @('KeroseneTested', $KeroseneTested)) {
    if ($p[1] -notmatch '^\d+\.\d+\.\d+(-[A-Za-z]+\d*)?$') { throw "$($p[1]) is not a Kerosene version" }
    $re = "(?m)^\`$$($p[0]) = '[^']*'"; if ([regex]::Matches($code, $re).Count -ne 1) { throw "pack-public\files\kerosene.ps1 has no one line `$$($p[0]) = '...'" }
    $code = [regex]::Replace($code, $re, "`$$($p[0]) = '$($p[1])'")
}
[IO.File]::WriteAllText($kf, $code, (New-Object Text.ASCIIEncoding))
# the app, its film and photo, the map mounter and the map drawer: by path and SHA-256
Copy-Item -LiteralPath $App (Join-Path $dir $look.app)
$pins = Read-OwnFiles $OwnFiles; if ($pins.Count -lt 50) { throw "$OwnFiles is missing or too short: make-own-files.ps1 writes it" }
if (@($pins.Keys | Where-Object { $_ -in $AppMedia -and $pins[$_] -ne 'slot' }) -and -not (Test-Path -LiteralPath $Film -PathType Container)) { throw "There is no -Film folder with background.mp4 and still.jpg: $Film (the film and photo are not in this source; pass -Film <folder>)" }
if (@($pins.Keys | Where-Object { $_ -like "$Put\Rykers\icons\*" -and $pins[$_] -ne 'slot' }) -and -not (Test-Path -LiteralPath $Icons -PathType Container)) { throw "There is no -Icons folder with the menu's pictures: $Icons (the menu pictures are not in this source; pass -Icons <folder>)" }
foreach ($k in $pins.Keys | Sort-Object) {
    $from = if ($k -in $AppMedia) { Join-Path $Film (Split-Path -Leaf $k) } elseif ($k -like "$Put\Rykers\mounter\*") { Join-Path $Mounter $k.Substring("$Put\Rykers\mounter\".Length) } elseif ($k -like "$Put\Rykers\icons\*") { Join-Path $Icons (Split-Path -Leaf $k) } elseif ($k -eq "$Put\RykersMapDraw.dll") { $Drawer } else { throw "own-files.txt names $k, and this script doesn't know where that is" }
    if ($pins[$k] -eq 'slot') { if ($from -and (Test-Path -LiteralPath $from -PathType Leaf)) { throw "own-files.txt has no SHA-256 for $k yet. Put in the one of the tested file first" }; Warn "There is no $k yet (own-files.txt has an empty slot for it)"; continue }
    if (-not $from -or -not (Test-Path -LiteralPath $from)) { throw "$k is in own-files.txt, but not there: $from$(if ($k -eq "$Put\RykersMapDraw.dll") { ' (build it with mapdraw\release.sh, or pass -Drawer <file>)' })" }
    if ((Get-FileHash -LiteralPath $from).Hash -ne $pins[$k]) { throw "$k is not the one in own-files.txt. Look at what changed, then run make-own-files.ps1" }
    $to = Join-Path $dir $k; $null = New-Item -ItemType Directory -Force (Split-Path -Parent $to); Copy-Item -LiteralPath $from $to
}
if ([bool]$NewsAddress -ne [bool]$NewsKeyFile) { throw '-NewsAddress and -NewsKeyFile belong together' }
if ($NewsAddress) {
    if ($NewsAddress -notmatch '^https://[\w.-]+(/[\w./-]*)?$') { throw "$NewsAddress is not an https address" }
    if ([IO.File]::ReadAllText($NewsKeyFile) -notmatch '(?:\A|\s)([A-Za-z0-9+/]{512})\s*\z') { throw 'There is no public key in -NewsKeyFile' }
    $kf = Join-Path $dir 'files\workshop-sync.ps1'; $code = [IO.File]::ReadAllText($kf); $newsKey = $Matches[1]
    foreach ($p in @('UpdateAddress', $NewsAddress), @('UpdateKey', $newsKey)) { $line = "`$$($p[0]) = ''"; if (($code -split [regex]::Escape($line)).Count -ne 2) { throw "workshop-sync.ps1 has no one line $line" }; $code = $code.Replace($line, "`$$($p[0]) = '$($p[1])'") }
    [IO.File]::WriteAllText($kf, $code, (New-Object Text.ASCIIEncoding))
}
# the mod: the four programs and the few small files that are ours
foreach ($k in $mod.Keys) { Copy-Item -LiteralPath (Join-Path $Root $mod[$k]) (Join-Path $in $k) }
Copy-Item -LiteralPath (Join-Path $Pictures 'props.txt') (Join-Path $in 'Rykers')
# glow.png without the parts a picture program adds (eXIf, oFFs, text): only what draws it. Each part has its own checksum, so leaving parts out changes no other part
$b = [IO.File]::ReadAllBytes((Join-Path $Pictures 'glow.png')); $latin = [Text.Encoding]::GetEncoding(28591); $png = New-Object IO.MemoryStream
if ($latin.GetString($b, 0, 8) -ne "$([char]0x89)PNG`r`n$([char]0x1A)`n") { throw 'glow.png is not a PNG' }
$png.Write($b, 0, 8)
for ($i = 8; $i + 12 -le $b.Length;) {
    $len = ([int]$b[$i] -shl 24) -bor ([int]$b[$i + 1] -shl 16) -bor ([int]$b[$i + 2] -shl 8) -bor $b[$i + 3]; $type = $latin.GetString($b, $i + 4, 4)
    if ($type -in 'IHDR', 'PLTE', 'tRNS', 'IDAT', 'IEND', 'sRGB', 'gAMA', 'cHRM') { $png.Write($b, $i, 12 + $len) }
    $i += 12 + $len; if ($type -eq 'IEND') { break }
}
[IO.File]::WriteAllBytes((Join-Path $in 'Rykers\glow.png'), $png.ToArray())
[IO.File]::WriteAllText((Join-Path $in 'Rykers\version.txt'), "$version`r`n")
# The list of files the app installs by. Only the owner can sign it, and it comes last: nothing may change after it
if ($SignWith) { & $SignTool -Pack $dir -KeyFile $SignWith -Edition public } else { Warn 'Not signed (-SignWith): the app installs nothing from such a folder' }
# The zips, made the same way every time: '/' in names, sorted, one fixed time on every file. Same files in, same zip out (SHA256SUMS can be checked against a build of the tag)
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
function New-Zip([string]$from, [string]$to, [string]$top) {
    $base = (Get-Item -LiteralPath $from).FullName.TrimEnd('\'); $when = [DateTimeOffset]::new(2026, 1, 1, 0, 0, 0, [TimeSpan]::Zero)
    $s = [IO.File]::Open($to, 'CreateNew'); $z = New-Object IO.Compression.ZipArchive($s, [IO.Compression.ZipArchiveMode]::Create)
    try {
        $all = [string[]]@(Get-ChildItem -LiteralPath $base -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($base.Length + 1).Replace('\', '/') })
        [Array]::Sort($all, [StringComparer]::Ordinal)
        foreach ($f in $all) {
            $e = $z.CreateEntry($top + $f, [IO.Compression.CompressionLevel]::Optimal); $e.LastWriteTime = $when
            $w = $e.Open(); try { $r = [IO.File]::OpenRead((Join-Path $base $f.Replace('/', '\'))); try { $r.CopyTo($w) } finally { $r.Dispose() } } finally { $w.Dispose() }
        }
    } finally { $z.Dispose(); $s.Dispose() }
}
New-Zip $dir $zip "Rykers Mod$(if ($DryRun) { ' DRY RUN' })/"
New-Zip $in $pwZip ''
$more = @{ Portwatch = $pwZip; Version = $version; KeroseneMin = $KeroseneMin; KeroseneTested = $KeroseneTested; SaveLock = (Join-Path $Root $saveLock); App = $App; OwnFiles = $OwnFiles; AllowEmail = $AllowEmail; Names = $Names }
foreach ($p in 'NewsAddress', 'NewsKeyFile', 'WordsFile', 'AppKeyFile', 'UpdateKeyFile', 'Keys', 'RefuseHashes') { if ((Get-Variable $p -ValueOnly)) { $more[$p] = Get-Variable $p -ValueOnly } }
if ($Coop -eq 'on') { $more.CoopOn = $true }; if ($NewSaveLock) { $more.NewSaveLock = (Get-FileHash -LiteralPath (Join-Path $Root $saveLock)).Hash }
if ($DryRun) { $more.NotPublicBuildOK = $true; $more.UnsignedOK = -not $SignWith; $more.NoDrawerOK = $true; $more.To = Join-Path $Out "check $(Get-Date -Format 'yyyy-MM-dd HHmmss')" }
& (Join-Path $here 'check-public-pack.ps1') $zip @more
$failed = $LASTEXITCODE
if ($failed -and -not $DryRun) { Remove-Item -LiteralPath $zip, $pwZip -Force -Confirm:$false; throw "Not for anybody yet: $failed checks failed, so the zips are gone again (the folder is still there to look at)" }
"{0} files, {1:n1} MB; zip {2:n1} MB: {3}" -f (Get-ChildItem -LiteralPath $dir -Recurse -File).Count, ((Get-ChildItem -LiteralPath $dir -Recurse -File | Measure-Object Length -Sum).Sum / 1MB), ((Get-Item -LiteralPath $zip).Length / 1MB), $zip
"Portwatch zip {0:n1} MB: {1}" -f ((Get-Item -LiteralPath $pwZip).Length / 1MB), $pwZip
if ($failed) { Write-Host "DRY RUN: $failed checks failed. Fix those before a real pack (see above)." -ForegroundColor Yellow }
exit $failed
