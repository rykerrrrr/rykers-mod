# refuse-rules.ps1: what must never be in a PUBLIC pack. Dot-sourced by check-public-pack.ps1, which goes on to its allow list.
# Maps of games the player owns ARE in: our mounter's scripts, by path and SHA-256 (own-files.txt), and the words they need.
# A converted map, or any file of another game, is never in. Neither is a runner. A word that only some files may have names them at the end of its rule.
# Three ways to see each thing, so a new name doesn't hide it: its name, its SHA-256 (refuse-hashes.txt, made by make-refuse-hashes.ps1), and what is in it.
# The menu's pictures of things from the game are in: only the ones own-files.txt lists, by path and SHA-256. Any other picture made from the game stays out.
# New private kinds go here: one line in $RefuseNames, $RefuseBytes or $RefuseText. EDITIONS.md says which branch adds what.
$RefuseNames = @(  # id, pattern over the path in the pack, what it is
    @('runner', '(?i)(^|\\)(vodka|larp)[^\\]*\.(exe|dll|pdb|zip)$|(?<!^(files\\Rykers Mod|START HERE - Install Rykers Mod))\.exe$', 'the runner, or a program'),
    @('runner', '(?i)\.(patch|diff|rs|toml|lock|cs|xaml)$|(^|\\)(vodka[^\\]*|crates|sources|target)\\', 'runner source or a patch'),
    @('runner', '(?i)(^|\\)meshdraw\.ini$|(^|\\)\.launcher-source$', "a settings file of the runner"),
    @('mounter', '(?i)\.(py|pyc|pyw|blend\d*)$|(^|\\)(automount|autopipe|mounter)[^\\]*$|(^|\\)(mount|colmount|hl2\w+)\\', 'a mounter script'),
    @('maps', '(?i)\.(bsp|vmf|vpk|gma|rfloor|mdl|vtx|vvd|vmt|vtf|nav|phy)$|(^|\\)maps?\.txt$|\.lights\.txt$|(^|\\)(maps|meshes)\\', 'a map, or a part of one'),
    @('glb', '(?i)\.(gltf)$', 'a glTF model'),
    @('suits', '(?i)\.(suit|look)$|(^|\\)Suits\\|^.*FursuitTextures\.', 'a suit'),
    @('pictures', '(?i)\.(jpe?g|bmp|gif|webp|dds|tga|tiff?|ktx2?|psd|ico|mp4|mkv|webm)$|(^|\\)icons\\', 'a picture or a film'),
    @('relay', '(?i)(^|\\)(server|multiplayer|relay[^\\]*)\.(txt|py|key|conf|ini)$', 'a relay or join file'))
$RefuseBytes = @(  # the first bytes, as Latin-1, whatever the file is called
    @('glb', '^glTF', 'a glTF model'), @('maps', '^VBSP|^(\x1D|\x1E)\x00\x00\x00.{4}|^\x34\x12\xAA\x55|^GMAD|^IDST|^VTF\x00', "another game's map, model or archive"),
    @('maps', '^RYKERS (MOUNTFLOOR|MAPS|LIGHTS)', 'a converted map'), @('mounter', '^RYKERS AUTOMOUNT', "the mounter's status file"),
    @('pictures', '^\x89PNG|^\xFF\xD8\xFF|^DDS |^GIF8|^BM.{4}\x00\x00\x00\x00|^RIFF.{4}WEBP', 'a picture'))
$RefuseText = @(  # anywhere in a file, ASCII or UTF-16
    @('runner', 'larp-gpu|larp-hle|larp_gpu|larp_hle|crates[\\/]larp', 'code of the runner'),
    @('runner', 'VodkaDrawBridge', 'the way in for drawing maps, that only the sandbox and the map drawer have', 'sandbox drawer'),
    @('runner', '(?m)^diff --git |^--- a/.*\r?\n\+\+\+ b/|^@@ -\d+(,\d+)? \+\d+(,\d+)? @@', 'a patch'),
    @('mounter', '(?i)automount|mounter:|import bpy|\bbpy\.(ops|data|context)', 'the mounter', 'sandbox mounter'),
    @('glb', 'glTF\x02\x00\x00\x00', 'a glTF model inside it, or behind it'),
    @('maps', 'VBSP[\x11-\x1B]\x00\x00\x00|GMAD[\x01-\x05][\x00-\xFF]{8}|DDS \x7C\x00\x00\x00|RYKERS MOUNTFLOOR 1\n[^\x00]{1,63}\x00', 'a map, or a piece of another game, inside it or behind it'),
    @('maps', 'meshdraw|\.rfloor|maplights|keeplit|RYKERS MAPS|RYKERS MOUNT|Keep Map Lit|Keep Maps Visible', 'the maps part of the mod', 'sandbox mounter drawer'),
    @('maps', 'rm_construct_map|rm_flatgrass_map', 'a map of our own that is not in this version'),
    @('maps', "(?i)half[- ]?life|\bhl2\b|source engine|black mesa|garry'?s mod|lost coast|opposing force|\bblue shift\b|sven co-op", "another game's name", 'sandbox mounter texts'),
    @('relay', '(?im)^\s*(relay|address)\s*=\s*[A-Za-z0-9.-]+(:\d+)?\s*$', 'a relay address'),
    @('portlinks', '(?i)(https?://|www\.|github\.com/)[^\s"''<>)\x00-\x1f]*(vodka|larp|AmericasLauncher|americas-?launcher|gta-?(6|vi)-?(pc-?)?port)', 'a link to a port or a runner'))
# How the download looks when it is unzipped. One thing in it says START HERE: the app, or, as long as the pack isn't signed, the folder with the scripts: the app installs nothing from such a pack, so there it lies in files\.
# The same names are in the app (src\Signed.cs, class Pack) and in app\tools\sign-pack.ps1. On the player's PC the app calls itself Rykers Mod.exe once the mod is in; a pack never has it under that name in its top folder
$Put = 'files\PUT THESE IN YOUR MODS FOLDER'
$Looks = @{ signed = @{ app = 'START HERE - Install Rykers Mod.exe'; hand = 'If the app does not work' }; unsigned = @{ app = 'files\Rykers Mod.exe'; hand = 'START HERE to install' } }
function Get-Look([string]$pack) { $(if (Test-Path -LiteralPath "$pack\$($Looks.signed.app)") { $Looks.signed } else { $Looks.unsigned }) }
$AppMedia = 'files\background.mp4', 'files\still.jpg'  # the app's own: the only film and the only photo there may be
function Re([string]$p) {  # made once and kept: the planted cases ask the same over and over
    if (-not $global:RykersRe) { $global:RykersRe = New-Object 'Collections.Generic.Dictionary[string,object]' }; if (-not $global:RykersRe.ContainsKey($p)) { $global:RykersRe[$p] = New-Object Text.RegularExpressions.Regex $p, 'Compiled' }; $global:RykersRe[$p]
}
$IconName = '(?:[0-9A-F]{16}|w[0-9A-F]{8})\.png'  # the menu's pictures: called after the game's number of the thing. 52594B45* are the friends' edition's own, never public
# '' if it is a plain picture: a PNG with only the chunks a picture needs, nothing written in it (no text, no time, no names)
function Test-IconPng([byte[]]$b) {
    $sig = 137, 80, 78, 71, 13, 10, 26, 10
    if ($b.Length -lt 57) { return 'too short for a PNG' }
    for ($k = 0; $k -lt 8; $k++) { if ($b[$k] -ne $sig[$k]) { return 'not a PNG' } }
    $i = 8; $first = $true
    while ($i + 12 -le $b.Length) {
        $len = ([long]$b[$i] -shl 24) -bor ([long]$b[$i + 1] -shl 16) -bor ([long]$b[$i + 2] -shl 8) -bor [long]$b[$i + 3]
        $t = [Text.Encoding]::ASCII.GetString($b, $i + 4, 4)
        if ($i + 12 + $len -gt $b.Length) { return "a $t piece runs past the end" }
        if ($first -and $t -cne 'IHDR') { return 'does not begin with IHDR' }
        if ($t -cnotin 'IHDR', 'PLTE', 'IDAT', 'IEND', 'tRNS', 'sRGB', 'gAMA', 'cHRM', 'pHYs', 'sBIT', 'bKGD', 'oFFs', 'eXIf') { return "a $t piece (only picture pieces may be in it)" }
        if ($t -ceq 'eXIf' -and $len -gt 14) { return 'an eXIf piece with something in it' }  # 14 bytes: header, count and next, room for nothing else (ours have such an empty one)
        $i += 12 + $len; $first = $false
        if ($t -ceq 'IEND') { if ($i -ne $b.Length) { return 'more behind IEND' }; return '' }
    }
    'no IEND'
}
function Read-OwnFiles([string]$file) {  # own-files.txt: path in the pack -> its SHA-256; 'slot' = that file may come later and isn't there yet
    $h = @{}; if ($file -and (Test-Path -LiteralPath $file)) { foreach ($l in [IO.File]::ReadAllLines($file)) { if ($l -match '^([0-9A-Fa-f]{64}|slot) (\S.*)$') { $h[$Matches[2]] = $Matches[1] } } }; $h
}
function Get-Class([string]$k, [string]$hash, $pins) {  # what a file is, for the rules that name who may have a word. A listed file counts only while it is exactly the listed one
    if ($k -eq "$Put\Sandbox.asi") { return 'sandbox' }
    if ($pins[$k] -and $pins[$k] -eq $hash) { if ($k -in $AppMedia) { return 'film' }; if ($k -like "$Put\Rykers\mounter\python\*") { return 'python' }; if ($k -like "$Put\Rykers\mounter\*") { return 'mounter' }; if ($k -eq "$Put\RykersMapDraw.dll") { return 'drawer' }; if ($k -clike "$Put\Rykers\icons\*") { return 'icon' } }
    if ($k -match '^([^\\]+\.(txt|md)|files\\(WHATS NEW|KNOWN-BUGS)\.txt|files\\(CREDITS|SAVES|KNOWN-ISSUES)\.md)$') { return 'texts' }
    ''
}
function Test-Refused($rel, [string]$hashFile, [string]$ownGlb, $pins = @{}) {  # $rel: path in the pack -> file. Returns lines "id|path (why, how)"
    $latin = [Text.Encoding]::GetEncoding(28591); $out = New-Object Collections.ArrayList
    $bad = @{}; $own = @{}
    foreach ($x in @($hashFile, $bad), @($ownGlb, $own)) {
        if ($x[0] -and (Test-Path -LiteralPath $x[0])) { foreach ($l in [IO.File]::ReadAllLines($x[0])) { if ($l -match '^([0-9A-Fa-f]{64})\s+(\S+)(\s+(.*))?$') { $x[1][$Matches[1].ToUpperInvariant()] = @($Matches[2], "$($Matches[4])") } } }
    }
    foreach ($k in ($rel.Keys | Sort-Object)) {
        $f = $rel[$k].FullName; $hash = (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash
        $class = Get-Class $k $hash $pins
        if ($bad[$hash] -and -not ($class -eq 'icon' -and $bad[$hash][0] -eq 'pictures')) { [void]$out.Add("$($bad[$hash][0])|$k ($($bad[$hash][1]), by its hash)") }
        if ($class -in 'python', 'icon') { continue }  # the listed pictures of the menu (check-public-pack.ps1 looks at them once more), python.org's and numpy's own files, exactly the listed ones: told by their hashes
        foreach ($r in $RefuseNames) { if ($k -match $r[1] -and -not ($r[0] -eq 'mounter' -and $class -eq 'mounter') -and -not ($r[0] -eq 'pictures' -and $class -eq 'film')) { [void]$out.Add("$($r[0])|$k ($($r[2]), by its name)") } }
        $s = [IO.File]::OpenRead($f); $h = New-Object byte[] 64; try { $n = $s.Read($h, 0, 64) } finally { $s.Dispose() }
        $head = $latin.GetString($h, 0, $n); $isGlb = $head -cmatch '^glTF' -or $k -match '(?i)\.glb$'
        if ($isGlb) { if (-not $own[$hash]) { [void]$out.Add("glb|$k (a glTF model that is not one of our own samples in own-glb.txt)") } }
        foreach ($r in $RefuseBytes) { if ($r[0] -ne 'glb' -and -not ($r[0] -eq 'pictures' -and $class -eq 'film') -and $head -cmatch "(?s)$($r[1])" -and $k -notmatch '\\Rykers\\glow\.png$') { [void]$out.Add("$($r[0])|$k ($($r[2]), by its first bytes)") } }
        if ($class -eq 'film') { continue }  # told by its hash
        $memo = "$k|$hash|$class|rules"; if ($global:RykersMemo -and $global:RykersMemo.ContainsKey($memo)) { foreach ($x in $global:RykersMemo[$memo]) { [void]$out.Add($x) }; continue }; $from = $out.Count
        if ($rel[$k].Length -gt 200MB) { [void]$out.Add("runner|$k (far too big for this mod)"); continue }
        $b = [IO.File]::ReadAllBytes($f); $views = @($latin.GetString($b)); if ($b.Length -gt 1) { $views += [Text.Encoding]::Unicode.GetString($b), [Text.Encoding]::Unicode.GetString($b, 1, $b.Length - 1) }
        if ($k -match '\.(txt|md|ps1|cmd)$' -and $k -notmatch '(^|\\)(props|COPYING)\.txt$' -and $class -ne 'mounter') { foreach ($r in $RefuseInTexts) { if ($r[3] -and $k -match $r[3]) { continue }; $m = (Re $r[1]).Match($views[0]); if ($m.Success) { [void]$out.Add("$($r[0])|$k ($($r[2]), line $(($views[0].Substring(0, $m.Index) -split "`n").Count))") } } }
        foreach ($r in $RefuseText) { if ($r[3] -and $class -in ($r[3] -split ' ')) { continue }; foreach ($v in $views) { if ((Re $r[1]).IsMatch($v)) { [void]$out.Add("$($r[0])|$k ($($r[2]), by what is in it)"); break } } }
        if ($global:RykersMemo) { $global:RykersMemo[$memo] = @(for ($i = $from; $i -lt $out.Count; $i++) { $out[$i] }) }  # for the planted cases, see check-public-pack.ps1
    }
    @($out | Select-Object -Unique)
}
# Only in the texts and scripts (.txt .md .ps1 .cmd): words that are plain English or prop names elsewhere. props.txt is left out: "Shop Counter", "Valve"
$RefuseInTexts = @(  # id, pattern, what it is, files it doesn't count for
    @('portlinks', '(?im)^(?!.*Kerosene).*americas[ -]?launcher', "the name of a port launcher, and not as the place to get Kerosene", '^files\\(common|install|play|kerosene)\.ps1$'),
    @('portlinks', '(?i)magnet:\?|\btorrents?\b|\bmega\.nz\b|(?<![\w-])[a-z0-9-]+\.(nz|ph|su|ws|pw|top)/', 'a download link or a torrent'),
    @('portlinks', '(?i)github\.com/(?!([A-Za-z0-9-]+/rykers-(mod|addon-template))(?![\w.-])|ACDevkit/Kerosene, https://kerosene\.gg\))[A-Za-z0-9-]+', "a GitHub link that isn't our own page, nor the copyright line of Kerosene's own licence", '^files\\workshop-sync\.ps1$'),
    @('maps', "(?i)private test build|\bmaps?\b[^.\n]{0,40}\b(aren't|isn't|are not|is not) (in|part)\b|\bmaps?\b[^.\n]{0,20}\b(are|is) coming\b|\bmaps?\b[^.\n]{0,20}\bcome soon\b", 'a text from before maps were in'),
    @('maps', '(?i)\bportal 2\b|counter-?strike|team fortress|left 4 dead|steamapps|\bvalve\b|\bhl2\b|\bgmod\b|\b(de|cs|gm|dm|ctf|cp|koth|ttt|zs)_[a-z0-9]{3,}|\bd[123]_[a-z]+_\d\d|\bep[12]_[a-z]+_\d\d', "a game that isn't on our list, or the name of another game's map"),
    @('notyet', '(?i)\b(races?|racing|racers?)\b|\bballs?\b|fur ?suits?\b', 'a race, a ball or a fursuit: none of them is in this version', '^files\\[^\\]+\.ps1$'),
    @('notyet', '(?i)\bpublic beta\b|\bit is a beta\b|\bthis is a beta\b|\d-beta\b', 'the old name: it is Early Access Alpha now'),
    @('slogan', "(?i)story mode only|never (for )?(gta|rockstar'?s?) online|never online", 'the slogan the user took out'))
$GlowPng = '3A7B8A95C3892D4DE2BE68D25DCE98123FB49196D2CD39433BAB4F02CD9F3E86'  # our own soft light, as make-public-pack.ps1 writes it. A new glow.png: look at it, then put its SHA-256 here
$RefuseSay = [ordered]@{ runner = 'no runner, runner source, patches or their settings'; mounter = 'no mounter script but the listed ones (own-files.txt)'; maps = 'no maps, map parts or files of other games; their names only as names'; glb = 'no glb but our own samples'
    suits = 'no suits'; pictures = "no pictures but glow.png and the listed ones of the menu, no film but the app's own"; relay = 'no relay or join files, no relay address'; portlinks = 'no link to a port or a runner'
    notyet = 'the texts speak of nothing that is not in this version, and use its name'; slogan = 'the texts have no slogan about online' }
