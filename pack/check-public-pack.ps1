# check-public-pack.ps1 <zip> [-Portwatch <zip>]: proves that a PUBLIC pack (make-public-pack.ps1) may be given to anybody. Strict: what isn't on the allow list fails.
# Unzips into a new folder, looks at every byte of every file, then runs INSTALL / GO BACK / PLAY / COPY MY SAVES on made-up folders there (nobody's real saves or mods).
# Prints PASS / FAIL [id] lines; the exit code is how many failed. It never prints a key, a private word, an address or a name it found: only the file and the line (or byte).
#   -WordsFile  the private word list (format: tools\secrets-words.example.txt). Default: tools\secrets-words.txt beside this file, if it is there
#   -Names      more private words, given on the command line only (friends' names and such: never write them into a file that could be shared)
#   -UpdateKeyFile  the friends' update key's PUBLIC half (pack\files\update-key.txt): it must not be in a public pack
#   -Keys       only on the owner's own PC, at release time: the friends' multiplayer.txt. Its relaykey, address and password, and the keys made from them, are
#               compared, never shown. Helpers never pass this (they don't open that file).
param([string]$Zip, [string]$Portwatch, [string]$To, [string]$WordsFile, [string[]]$Names = @(), [string]$UpdateKeyFile, [string]$Keys,
    [string[]]$AllowEmail = @(), [string[]]$AllowHost = @(), [string]$SaveLock, [string]$Version, [string]$KeroseneMin, [string]$KeroseneTested,
    [switch]$NotPublicBuildOK,  # dry runs only: binaries without the RYKERS_PUBLIC marker are a WARN instead of a FAIL
    [string]$RefuseHashes = (Join-Path $PSScriptRoot 'refuse-hashes.txt'), [string]$OwnGlb = (Join-Path $PSScriptRoot 'own-glb.txt'),  # refuse-rules.ps1
    [switch]$NoHashListOK,  # only for tries: go on without refuse-hashes.txt
    [string]$WorkshopHelper = (Join-Path $PSScriptRoot 'pack-public\files\workshop-sync.ps1'), [string]$WorkshopOffline = (Join-Path $PSScriptRoot 'workshop-offline'),  # the one script that may go online, and the real signed list with an addon to try it on
    [string]$NewsAddress, [string]$NewsKeyFile,  # as given to make-public-pack.ps1
    [switch]$CoopOn,  # a pack with playing together on, for the second public version
    [string]$OwnFiles = (Join-Path $PSScriptRoot 'own-files.txt'),  # the mounter's scripts, the app's film and photo: path and SHA-256 of each. And the slot of the map drawer
    [string]$App,         # the Rykers Mod.exe that was built: the one in the pack must be that one
    [string]$AppKeyFile,  # the owner's PUBLIC key the app was built with (update-key.txt): files\pack.signed must be signed with it
    [switch]$UnsignedOK, [switch]$NoDrawerOK,  # dry runs only: not signed yet, and the map drawer isn't there yet, are a WARN instead of a FAIL
    [string]$NewSaveLock,  # the SHA-256 of a newer save lock that this one pack may hold instead of the proven one: only for the owner's own save test, and it says so
    [switch]$LooksOnly)
$ErrorActionPreference = 'Stop'
$Names = @($Names | ForEach-Object { $_ -split ',' } | Where-Object { $_ })  # powershell -File gives "a,b" as one word
if (-not $Zip) { throw 'check-public-pack.ps1 <zip> [-Portwatch <zip>]' }
if (-not $WordsFile) { $w = Join-Path $PSScriptRoot 'tools\secrets-words.txt'; if (Test-Path -LiteralPath $w) { $WordsFile = $w } }
if (-not $To) { $To = Join-Path ([IO.Path]::GetTempPath()) "check-public-pack $(Get-Date -Format 'yyyy-MM-dd HHmmss')" }
if (Test-Path -LiteralPath $To) { throw "$To is there already: name a new folder" }
$To = (New-Item -ItemType Directory -Force $To).FullName
$bad = 0
function Ck($ok, [string]$id, [string]$s) { if ($ok) { Write-Host "PASS [$id] $s" } else { Write-Host "FAIL [$id] $s" -ForegroundColor Red; $script:bad++ } }
function Tale([string]$dir) {
    $t = @{}
    if (Test-Path -LiteralPath $dir) { $n = (Get-Item -LiteralPath $dir).FullName.Length + 1; foreach ($f in Get-ChildItem -LiteralPath $dir -Recurse -File -Force) { $t[$f.FullName.Substring($n)] = (Get-FileHash -LiteralPath $f.FullName).Hash } }
    $t
}
function Same($a, $b) { $a.Count -eq $b.Count -and -not @($a.Keys | Where-Object { $a[$_] -ne $b[$_] }) }
function Put([string]$path, [string]$what) { New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null; [IO.File]::WriteAllText($path, $what) }
function Short($list, [int]$n = 6) { $l = @($list); if (-not $l) { return '' }; ': ' + (@($l | Select-Object -First $n) -join ', ') + $(if ($l.Count -gt $n) { " and $($l.Count - $n) more" }) }
$PutIn = 'files\PUT THESE IN YOUR MODS FOLDER'

# ---- What is in the zip: the allow list ----
Add-Type -AssemblyName System.IO.Compression.FileSystem
function Get-Entries([string]$zip) { $z = [IO.Compression.ZipFile]::OpenRead((Get-Item -LiteralPath $zip).FullName); try { @($z.Entries | ForEach-Object { $_.FullName }) } finally { $z.Dispose() } }
$raw = Get-Entries $Zip
Ck (-not @($raw | Where-Object { $_ -match '\\|(^|/)\.\.(/|$)|^/|:' })) 'zip' 'every name in the zip uses / and stays in its own folder'
[IO.Compression.ZipFile]::ExtractToDirectory((Get-Item -LiteralPath $Zip).FullName, "$To\un")
function Test-ZipWhole([string]$zip) {  # nothing before, behind or written on the zip, and no empty folders: '' or what is wrong
    $b = [IO.File]::ReadAllBytes((Get-Item -LiteralPath $zip).FullName); $e = $b.Length - 22
    if ($e -lt 0 -or [BitConverter]::ToUInt32($b, $e) -ne 0x06054b50) { return 'something is written on it or glued behind it' }
    if ([BitConverter]::ToUInt32($b, 0) -ne 0x04034b50 -or [BitConverter]::ToUInt32($b, $e + 12) + [BitConverter]::ToUInt32($b, $e + 16) -ne $e) { return 'something is glued in front of it' }
    $d = @(Get-Entries $zip | Where-Object { $_.EndsWith('/') }); if ($d) { return "an empty folder ($($d[0]))" }
    ''
}
$odd = Test-ZipWhole $Zip; Ck (-not $odd) 'zip' "the zip holds files and nothing else$(if ($odd) { ": $odd" })"
$tops = @(Get-ChildItem -LiteralPath "$To\un" -Force)
Ck ($tops.Count -eq 1 -and $tops[0].PSIsContainer) 'zip' 'one folder in the zip'
$pack = $tops[0].FullName; $in = "$pack\$PutIn"
$files = @(Get-ChildItem -LiteralPath $pack -Recurse -File -Force); $rel = @{}; foreach ($f in $files) { $rel[$f.FullName.Substring($pack.Length + 1)] = $f }
$cmds = '1 INSTALL Rykers Mod.cmd', '2 PLAY GTA 6 with Rykers Mod.cmd', 'COPY MY SAVES NOW.cmd', 'GO BACK TO THE VERSION BEFORE.cmd'
. (Join-Path $PSScriptRoot 'refuse-rules.ps1')
$isSigned = [bool]$rel['files\pack.signed']; $look = $Looks[$(if ($isSigned) { 'signed' } else { 'unsigned' })]; $exeIs = $look.app; $hand = $look.hand
# What somebody sees who has just unzipped it: three or four things, and one of them says START HERE
$seen = @(Get-ChildItem -LiteralPath $pack -Force); $start1 = @($seen | Where-Object { $_.Name -match '(?i)start here' })
Ck ($seen.Count -eq $(if ($isSigned) { 4 } else { 3 }) -and @($seen | Where-Object { $_.PSIsContainer }).Count -eq 2 -and $start1.Count -eq 1 -and $start1[0].Name -ceq $(if ($isSigned) { $exeIs } else { $hand })) 'look' "unzipped it shows $($seen.Count) things, and one says START HERE: $(@($start1 | ForEach-Object Name) -join ', ')"
$longest = @($raw | Sort-Object Length)[-1]; Ck ($longest.Length -le 150) 'look' "the longest name in the zip has $($longest.Length) letters, so it can be unzipped nearly anywhere (Windows stops at 260)"
$pins = Read-OwnFiles $OwnFiles; $drawer = "$PutIn\RykersMapDraw.dll"
$need = @('READ ME FIRST.txt', 'files\WHATS NEW.txt', 'files\KNOWN-BUGS.txt', 'files\COPYING', 'files\CREDITS.md', 'files\SAVES.md', 'files\KNOWN-ISSUES.md', $exeIs) + @($cmds | ForEach-Object { "$hand\$_" }) +
    @('common', 'install', 'goback', 'play', 'saves', 'kerosene', 'backups', 'workshop-sync' | ForEach-Object { "files\$_.ps1" }) +
    @('Sandbox.asi', 'RykersOutfits.asi', 'SandboxSaves.dll', 'SandboxInput.dll', 'Rykers\glow.png', 'Rykers\props.txt', 'Rykers\version.txt', 'Rykers\COPYING.txt' | ForEach-Object { "$PutIn\$_" }) +
    @($pins.Keys | Where-Object { $pins[$_] -ne 'slot' })
$may = $need + 'files\pack.signed', 'files\tested.signed'  # those two only the owner can make: looked at below
$other = @($rel.Keys | Where-Object { $_ -cnotin $may } | Sort-Object)
Ck (-not $other) 'allow' "nothing but what is on the allow list$(Short $other)"
$gone = @($need | Where-Object { -not $rel[$_] -or -not $rel[$_].Length })
Ck (-not $gone) 'need' "everything is there$(if ($gone) { ', but not' + (Short $gone) })"
$changed = @($pins.Keys | Where-Object { $pins[$_] -ne 'slot' -and $rel[$_] -and (Get-FileHash -LiteralPath $rel[$_].FullName).Hash -ne $pins[$_] } | Sort-Object)
Ck ($pins.Count -gt 50 -and -not $changed) 'own' "the mounter's scripts, the app's film and its photo are exactly the ones in own-files.txt ($(@($pins.Keys | Where-Object { $pins[$_] -ne 'slot' }).Count) files)$(Short $changed)"
if ($pins[$drawer] -and $pins[$drawer] -ne 'slot') { Ck ($rel[$drawer] -and $drawer -notin $changed) 'drawer' 'the map drawer is the tested one' }
elseif ($NoDrawerOK) { Write-Host 'WARN [drawer] no map drawer yet (own-files.txt has an empty slot for it): the tab Maps says that maps can''t be shown. Never a release' -ForegroundColor Yellow }
else { Ck $false 'drawer' 'there is no map drawer yet: no launch without maps. Put its SHA-256 into own-files.txt when it is tested' }
$leaves = @($files | ForEach-Object Name)
Ck (-not @($leaves | Where-Object { $_ -match '^(Kerosene\.asi|ViceHook\.dll)$' }) -and -not @($rel.Keys | Where-Object { $_ -match '(^|\\)Kerosene\\' })) 'kerosene' 'no Kerosene or ViceHook in it (they come from Americas Launcher)'
$old = @($leaves | Where-Object { $_ -match '^(update\.ps1|update-key\.txt|CHECK FOR UPDATES\.cmd)$' }); Ck (-not $old) 'updates' "no CHECK FOR UPDATES, update.ps1 or update key file$(Short $old)"
Ck (-not @($leaves | Where-Object { $_ -match '\.(suit|look)$|^Fursuit' }) -and -not @($rel.Keys | Where-Object { $_ -match '(^|\\)Suits\\' })) 'suits' 'no suits, no Fursuit.asi, no FursuitTextures.dll'
Ck (-not @($leaves | Where-Object { $_ -match '^(server|multiplayer|mydupes|icons|keys|mounter|sandbox|favorites)\.txt$|^RykersOutfits-|^RykersMapDraw\.(ini|log|drawing)$|\.(ico|key|pem|pfx|xml|log|pyc|json)$' }) -and -not @($rel.Keys | Where-Object { $_ -match '(^|\\)icons\\' -and -not $pins[$_] })) 'nevers' "no server.txt, multiplayer.txt, unlisted icons or key files, nobody's settings, no logs or leftovers"
Ck (-not @($leaves | Where-Object { $_ -match '\.(mp3|m4a|wav|flac|ogg|opus|wma|aac|awc|wem)$' })) 'songs' 'no songs or sound files'

# The menu's pictures: exactly the listed ones ('own', 'allow' and 'need' above see to that), and each a plain PNG with nothing written in it
$pics = @($rel.Keys | Where-Object { $_ -like "$PutIn\Rykers\icons\*" })
$odd = @(foreach ($k in $pics) { $n = Split-Path -Leaf $k; $why = if ($n -cnotmatch "\A$IconName\z" -or $n -like '52594B45*') { 'a name that has no place there' } elseif ($rel[$k].Length -gt 65536) { 'too big' } else { Test-IconPng ([IO.File]::ReadAllBytes($rel[$k].FullName)) }; if ($why) { "$n ($why)" } })
Ck ($pics.Count -gt 0 -and -not $odd) 'icons' "the $($pics.Count) pictures of the menu are plain small PNGs, nothing written in them$(Short $odd)"

# ---- What is ruled out: the runner, its patches, maps and other files of games, suits, game pictures, relay files (refuse-rules.ps1) ----
if (Test-Path -LiteralPath $RefuseHashes) { Ck $true 'hashes' "the list of files that must never go out is there ($(@([IO.File]::ReadAllLines($RefuseHashes) | Where-Object { $_ -match '^[0-9A-F]{64} ' }).Count) hashes)" }
elseif ($NoHashListOK) { Write-Host 'WARN [hashes] no refuse-hashes.txt: files are only told by name and content' -ForegroundColor Yellow }
else { Ck $false 'hashes' 'refuse-hashes.txt is missing: run make-refuse-hashes.ps1 first' }
$refused = @(Test-Refused $rel $RefuseHashes $OwnGlb $pins)
foreach ($id in $RefuseSay.Keys) {
    $l = @($refused | Where-Object { $_.StartsWith("$id|") } | ForEach-Object { $_.Substring($id.Length + 1) })
    foreach ($x in @($l | Select-Object -First 12)) { Write-Host "  [$id] $x" -ForegroundColor DarkYellow }
    Ck (-not $l) $id $RefuseSay[$id]
}

# ---- What is in the files ----
$latin = [Text.Encoding]::GetEncoding(28591)
$texts = '\.(txt|md|ps1|cmd)$|(^|\\)COPYING$'
$words = @()  # @{ re; n }: the private ones are only ever shown by number
$n = 0
if ($WordsFile) {
    foreach ($l in [IO.File]::ReadAllLines($WordsFile)) {
        $l = ($l -replace '\s+#.*$', '').Trim(); if (-not $l -or $l.StartsWith('#')) { continue }; $n++
        if ($l -match '^/(.+)/$') { $re = "(?i)$($Matches[1])" }
        else {
            $exact = $l.StartsWith('='); if ($exact) { $l = $l.Substring(1) }
            $parts = @($l -split '[\\/ _-]+' | Where-Object { $_ } | ForEach-Object { [regex]::Escape($_) })
            $re = $(if ($exact) { '' } else { '(?i)' }) + ($parts -join '[\\/ _-]?')
        }
        $words += @{ re = $re; n = "private word #$n" }
    }
}
foreach ($x in $Names) { if ($x) { $n++; $words += @{ re = '(?i)' + (@($x -split '[\\/ _-]+' | Where-Object { $_ } | ForEach-Object { [regex]::Escape($_) }) -join '[\\/ _-]?'); n = "private word #$n" } } }
if ($env:USERNAME.Length -ge 3) { $words += @{ re = '(?i)' + [regex]::Escape($env:USERNAME); n = "this PC's user name" } }
if ($env:COMPUTERNAME.Length -ge 5) { $words += @{ re = '(?i)' + [regex]::Escape($env:COMPUTERNAME); n = "this PC's name" } }
foreach ($d in ($PSScriptRoot -split '\\') | Where-Object { $_.Length -ge 6 -and $_ -notmatch '^(Users|AppData|Local|Roaming|Temp|public|pack|Documents|Desktop|Program Files.*|rykers.*|launch|mounter|pubpack)$' }) {
    $words += @{ re = '(?i)' + [regex]::Escape($d); n = 'a folder name of this PC' }  # the folders this pack was made in name the project and its owner
}
$secret = @()  # exact strings, compared, never shown
if ($UpdateKeyFile) { if ([IO.File]::ReadAllText($UpdateKeyFile) -match '([A-Za-z0-9+/]{512})') { $secret += @{ s = $Matches[1]; n = "the friends' update key" } } else { Ck $false 'keys' "no key found in -UpdateKeyFile" } }
if ($Keys) {
    $rk = ''
    foreach ($l in [IO.File]::ReadAllLines($Keys)) { if ($l -match '^(relaykey|address|password|relay)=(.{4,}?)\s*$') { $secret += @{ s = $Matches[2]; n = "a value from -Keys ($($Matches[1]))" }; if ($Matches[1] -eq 'relaykey') { $rk = $Matches[2] } } }
    if ($rk) { $h = New-Object Security.Cryptography.HMACSHA256 (, [Text.Encoding]::UTF8.GetBytes($rk)); foreach ($w in 'rykers list', 'rykers friends host') { $secret += @{ s = (-join ($h.ComputeHash([Text.Encoding]::ASCII.GetBytes($w)) | ForEach-Object { $_.ToString('x2') })).Substring(0, 32); n = "a key made from the relay's key" } } }
}
$keyRes = @(
    @{ re = '-----BEGIN [A-Z ]*PRIVATE KEY'; n = 'a private key block' }, @{ re = '<RSAKeyValue>|<(D|P|Q|DP|DQ|InverseQ)>[A-Za-z0-9+/=\s]{40}'; n = 'an RSA key in XML' },
    @{ re = '(?i)(relaykey|listkey|hostkey|secret|password|passwd|token|apikey|api_key)\s*[=:]\s*["'']?[A-Za-z0-9+/_-]{8,}'; n = 'a key= line' },
    @{ re = 'ssh-(rsa|ed25519|dss) AAAA|ecdsa-sha2-nistp\d+ AAAA'; n = 'an SSH key' }, @{ re = '\b(gh[pousr]_[A-Za-z0-9]{30,}|github_pat_[A-Za-z0-9_]{30,}|AKIA[0-9A-Z]{16}|xox[abprs]-[A-Za-z0-9-]{10,}|sk-[A-Za-z0-9]{32,})'; n = 'an access token' },
    @{ re = '[A-Za-z0-9+/]{300,}={0,2}'; n = 'a long base64 run (a key or hidden data)' }, @{ re = '(?i)\.ssh[\\/]|multiplayer\.txt.{0,40}relaykey'; n = 'a pointer to a private key file' })
$keyRes += @{ re = '(?i)\b(?!0+\b)[0-9a-f]{40,}\b'; n = 'a long hex string (a key or a fingerprint)' }
$keyRes += @{ t = 1; re = '(?<![A-Za-z0-9+/])[A-Za-z0-9+/]{43}=(?![A-Za-z0-9+/=])'; n = 'a 32-byte key in base64' }, @{ t = 1; re = '(?i)\b[0-9a-f]{32}\b'; n = '32 hex letters (a key)' }, @{ t = 1; re = '\bRYKERS-(?=[A-Z0-9-]*\d)[A-Z0-9]{4,}'; n = 'a join code' }  # t: in texts only
$oldRes = @(@{ re = '(?i)physics gun|gravity gun|tool ?gun'; n = 'Physics/Gravity/Tool Gun' }, @{ re = "(?i)garry'?s|\bgmod\b|\bgm_(flatgrass|construct)"; n = "the other game's name"; names = 1 },
    @{ re = '(?<![A-Za-z_])Flatgrass(?![a-z])'; n = 'Flatgrass' }, @{ re = '(?<![A-Za-z_])Construct(?![a-z_])'; n = 'Construct (removed for this release)' }, @{ re = '(?<![A-Za-z_])Pills(?![a-z])'; n = 'the Pills tab' })
$okIn = @{ $exeIs = @('system.io', 'system.net', 'rykersmod.app'); "$Put\Sandbox.asi" = @('store.steampowered.com') }  # no coffee link anywhere in the pack. These are .NET's names and its own
$okHosts = @('github.com', 'striatagames.com', 'githubusercontent.com', 'kerosene.gg', 'gnu.org', 'fsf.org', 'creativecommons.org', 'microsoft.com') + $AllowHost
# The Workshop helper has two public keys in it. They may stand there, and only there: the Workshop's by its fingerprint, the update list's as given
$WorkshopKeySha = '0B3BEA283DEF624FADFE3427CF1A99B682F383A9F185776AE6E5095AD571D8BA'; $wsFile = 'files\workshop-sync.ps1'
$newsKey = if ($NewsKeyFile -and [IO.File]::ReadAllText($NewsKeyFile) -match '(?:\A|\s)([A-Za-z0-9+/]{512})\s*\z') { $Matches[1] } else { '' }
function Hide-PublicKeys([string]$s) {
    $sha = [Security.Cryptography.SHA256]::Create()
    foreach ($m in [regex]::Matches($s, '(?<![A-Za-z0-9+/])[A-Za-z0-9+/]{512}(?![A-Za-z0-9+/=])')) { if (($newsKey -and $m.Value -ceq $newsKey) -or [BitConverter]::ToString($sha.ComputeHash([Convert]::FromBase64String($m.Value))).Replace('-', '') -eq $WorkshopKeySha) { $s = $s.Replace($m.Value, '.' * 512) } }
    $s.Replace($WorkshopKeySha, '.' * 64)
}
$hostRe = '(?i)(?<![A-Za-z0-9.-])(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+(?:com|net|org|io|gg|xyz|dev|app|me|co|uk|de|tv|info|biz|cloud|site|online|host|eu|us|ca|fr|nl|ru|cn|jp|ly|to|sh|gl|link|page|live|ovh|cc|ws|club|games)(?![A-Za-z0-9-])'
$appKey = if ($AppKeyFile -and [IO.File]::ReadAllText($AppKeyFile) -match '(?<![A-Za-z0-9+/])([A-Za-z0-9+/]{512})(?![A-Za-z0-9+/])') { $Matches[1] } else { '' }
$signed = 'files\pack.signed', 'files\tested.signed'; $class = @{}; foreach ($k in $rel.Keys) { $class[$k] = Get-Class $k (Get-FileHash -LiteralPath $rel[$k].FullName).Hash $pins }
# The app's own version, such as 1.0.1.0, has three dots like an address. It may stand in the app, and only where Windows and .NET keep it: behind the words FileVersion, ProductVersion and
# Assembly Version of its version block, and once as the attribute with nothing but that text in it. It has to be the one Windows reads there, and to end in .0. Everywhere else it is an address
$appVersion = if ($rel[$exeIs]) { "$([Diagnostics.FileVersionInfo]::GetVersionInfo($rel[$exeIs].FullName).FileVersion)" } else { '' }; if ($appVersion -notmatch '\A[1-9]\d?(\.\d{1,3}){2}\.0\z') { $appVersion = '' }
function Test-OwnVersion([string]$k, [string]$s, $m, [int]$scale) {
    if ($k -ne $exeIs -or -not $appVersion -or $m.Value -cne $appVersion) { return $false }
    $before = $s.Substring([Math]::Max(0, $m.Index - 24), [Math]::Min(24, $m.Index)); $after = $s.Substring($m.Index + $m.Length, [Math]::Min(2, $s.Length - $m.Index - $m.Length))
    if ($scale -eq 2) { return $before -cmatch '\0(FileVersion|ProductVersion|Assembly Version)\0{1,3}\z' -or $before -cmatch '[\x01](FileVersion|ProductVersion|Assembly Version)\0{1,3}\z' }
    $before.EndsWith("$([char]1)$([char]0)$([char]$m.Length)", [StringComparison]::Ordinal) -and $after -ceq "$([char]0)$([char]0)"
}
$pyFiles = "$PutIn\Rykers\mounter\python\files.txt"; $pyList = if ($class[$pyFiles] -eq 'python') { (Get-FileHash -LiteralPath $rel[$pyFiles].FullName).Hash.ToLowerInvariant() } else { '' }
$found = @{}  # id -> list of "file line/byte"
function Hit([string]$id, [string]$where) { if (-not $found[$id]) { $found[$id] = New-Object Collections.ArrayList }; [void]$found[$id].Add($where); if ($script:mine) { [void]$script:mine.Add(@($id, $where)) } }
# The planted cases check the same 150 files a hundred times. They set $global:RykersMemo, and what was found in a file is remembered by its path, SHA-256 and everything it was looked at with. A normal check never has that
$with = "$(($words | ForEach-Object { $_.re }) -join ' ')|$(($secret | ForEach-Object { $_.s.GetHashCode() }) -join ' ')|$($AllowHost -join ' ')|$($AllowEmail -join ' ')|$($appKey.GetHashCode())"
function Where-At([string]$k, [string]$s, [int]$at, [int]$scale) { if ($k -match $texts) { "$k line $(([regex]::Matches($s.Substring(0, $at), "`n")).Count + 1)" } else { "$k byte $($at * $scale)" } }
foreach ($k in ($rel.Keys | Sort-Object)) {
    if ($k -in $signed -or $class[$k] -in 'film', 'python', 'icon') { continue }  # the lists: read as what they are, below. The film, the photo and python.org's files: told by their hashes
    if ($global:RykersMemo) { $memo = "$k|$((Get-FileHash -LiteralPath $rel[$k].FullName).Hash)|$($class[$k])|$with"; if ($global:RykersMemo.ContainsKey($memo)) { foreach ($x in $global:RykersMemo[$memo]) { Hit $x[0] $x[1] }; continue }; $mine = New-Object Collections.ArrayList; $global:RykersMemo[$memo] = $mine }
    $b = [IO.File]::ReadAllBytes($rel[$k].FullName); $isText = $k -match $texts
    $views = @(@{ s = $latin.GetString($b); scale = 1 })
    if (-not $isText) { $views += @{ s = [Text.Encoding]::Unicode.GetString($b); scale = 2 }; if ($b.Length -gt 1) { $views += @{ s = [Text.Encoding]::Unicode.GetString($b, 1, $b.Length - 1); scale = 2 } } }
    foreach ($v in $views) {
        $s = $v.s; if ($k -eq $wsFile) { $s = Hide-PublicKeys $s }
        foreach ($w in $words) { $m = (Re $w.re).Match($s); if ($m.Success) { Hit 'words' "$(Where-At $k $s $m.Index $v.scale) ($($w.n))" } }
        if ($k -eq $exeIs -and $appKey) { $s = $s.Replace($appKey, '(the key the app knows)') }  # public, and the app has to have it. Nothing else may
        if ($pyList -and $k -eq "$PutIn\Sandbox.asi") { $s = $s.Replace($pyList, '(the list of the Python files)') }  # kPythonList: this one number, in this one file
        foreach ($x in $secret) { $i = $s.IndexOf($x.s, [StringComparison]::Ordinal); if ($i -ge 0) { Hit 'keys' "$(Where-At $k $s $i $v.scale) ($($x.n))" } }
        foreach ($x in $keyRes) { if ($x.t -and -not $isText) { continue }; foreach ($m in (Re $x.re).Matches($s)) { if ($class[$k] -eq 'drawer' -and ($s.IndexOf('/library/', $m.Index + $m.Length) -eq $m.Index + $m.Length -or $m.Value -cmatch '^NotFoundPermissionDenied[A-Za-z]+$')) { continue }  # Rust's own: the number of its version, and its names run together
            if ($k -ne 'files\COPYING' -or $x.n -notmatch 'base64') { Hit 'keys' "$(Where-At $k $s $m.Index $v.scale) ($($x.n))"; break } } }
        if ($s -match '(?i)[A-Za-z]:[\\/]+(Users|Documents and Settings)[\\/]+[^\\/\s"]+') { Hit 'paths' "$(Where-At $k $s $s.IndexOf($Matches[0]) $v.scale) (a folder of somebody's PC)" }
        if ($isText -and $s -match '(?<![A-Za-z0-9])/[a-z]/[Uu]sers/\w|(?<![A-Za-z])[D-Zd-z]:[\\/]\w|/home/\w') { Hit 'paths' "$(Where-At $k $s $s.IndexOf($Matches[0]) $v.scale) (a folder of somebody's PC)" }
        foreach ($m in (Re '(?i)[A-Za-z0-9._%+-]+@[A-Za-z0-9-]+(\.[A-Za-z0-9-]+)*\.[A-Za-z]{2,}').Matches($s)) { if ($m.Value -notin $AllowEmail -and $m.Value -notmatch '^[^@]+@\d') { Hit 'emails' "$(Where-At $k $s $m.Index $v.scale) (an e-mail address)" } }
        foreach ($m in (Re $(if ($class[$k] -eq 'mounter') { '(?i)(?<=(https?|ftp)://)[a-z0-9.-]+' } else { $hostRe })).Matches($s)) { $h = $m.Value.ToLowerInvariant(); if ($k -eq $wsFile -and ($m.Value -ceq 'System.IO' -or ($m.Index -and $s[$m.Index - 1] -eq '$'))) { continue }; if (-not @($okHosts + $okIn[$k] | Where-Object { $_ -and ($h -eq $_ -or $h.EndsWith(".$_")) })) { Hit 'hosts' "$(Where-At $k $s $m.Index $v.scale) (a web address not on the allow list)" } }
        foreach ($m in (Re '(?<![\d.])(\d{1,3})\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})(?![\d.])').Matches($s)) {
            $o = 1..4 | ForEach-Object { [int]$m.Groups[$_].Value }
            if (@($o | Where-Object { $_ -gt 255 })) { continue }
            $fine = $m.Value -eq '1.0.2.1' -or ($k -eq $exeIs -and $m.Value -eq '1.0.0.0') -or $o[0] -in 0, 10, 127 -or $o[0] -ge 224 -or ($o[0] -eq 192 -and $o[1] -eq 168) -or ($o[0] -eq 172 -and $o[1] -ge 16 -and $o[1] -le 31) -or ($o[0] -eq 169 -and $o[1] -eq 254) -or
                ($o[0] -eq 192 -and $o[1] -eq 0 -and $o[2] -eq 2) -or ($o[0] -eq 198 -and $o[1] -eq 51 -and $o[2] -eq 100) -or ($o[0] -eq 203 -and $o[1] -eq 0 -and $o[2] -eq 113) -or ($o[0] -eq 100 -and $o[1] -ge 64 -and $o[1] -le 127)
            if (-not $fine -and -not (Test-OwnVersion $k $s $m $v.scale)) { Hit 'ips' "$(Where-At $k $s $m.Index $v.scale) (a public IP address)" }
        }
        foreach ($x in $oldRes) {
            if ($k -eq 'files\CREDITS.md' -or ($x.names -and $class[$k] -in 'sandbox', 'mounter')) { continue }
            $m = (Re $x.re).Match($(if ($class[$k] -eq 'texts') { $s.Replace("Garry's Mod", 'that game') } else { $s })); if ($m.Success) { Hit 'oldnames' "$(Where-At $k $s $m.Index $v.scale) ($($x.n))" } }
    }
    $head = $latin.GetString($b, 0, [Math]::Min(16, $b.Length))
    $magic = if ($head -match '^(RPF\d|TTPF|RSC\d|SARC|DDS |OggS|RIFF|ID3|fLaC|PK\x03\x04|Rar!|7z)' -or ($b.Length -gt 8 -and $latin.GetString($b, 4, 4) -eq 'ftyp')) { 'game or media data' }
        elseif ($head.StartsWith("$([char]0x89)PNG") -and $k -ne "$PutIn\Rykers\glow.png") { 'a picture' } elseif ($head.StartsWith('MZ') -and $k -notmatch '\.(asi|dll)$' -and $k -ne $exeIs) { 'a program' }
        elseif ($isText -and $b -contains 0) { 'a text file with binary bytes' } else { '' }
    if ($magic) { Hit 'gamefiles' "$k ($magic)" }
    if ($isText -and @($b | Where-Object { $_ -gt 126 -or ($_ -lt 32 -and $_ -notin 9, 10, 13) })) { Hit 'ascii' "$k (letters Windows PowerShell or Notepad could read wrongly)" }
    if ($isText -and $latin.GetString($b) -match '<(OWNER|VERSION|SECURITY-CONTACT|KEROSENE-TESTED|VICEHOOK-TESTED)>|\{(OWNER|VERSION|KEROSENE_MIN|KEROSENE_TESTED)\}|\{/?(COOP|SOON|NOCOOP|SELF|HAND|DRAWER|NEWLOCK|OLDLOCK)\}|LAUNCH STEP|<!--|\bTODO\b|\bXXX\b|\bTBD\b') { Hit 'unfinished' "$(Where-At $k $latin.GetString($b) $latin.GetString($b).IndexOf($Matches[0]) 1) ($($Matches[0]))" }
}
$say = @{ words = 'no private words, names of this PC or its folders'; keys = 'no keys, key lines, tokens or long key-like strings'; paths = "no folders of somebody's PC"; emails = 'no e-mail addresses'
    hosts = 'no web addresses but the allowed ones'; ips = 'no public IP addresses'; oldnames = "none of the other game's names (RENAMES.md)"; gamefiles = 'no game, media or other unexpected file kinds'
    ascii = 'texts are plain ASCII'; unfinished = 'no placeholders, LAUNCH STEP notes, HTML comments or TODO left' }
foreach ($id in 'words', 'keys', 'paths', 'emails', 'hosts', 'ips', 'oldnames', 'gamefiles', 'ascii', 'unfinished') {
    if ($found[$id]) { foreach ($x in @($found[$id] | Select-Object -Unique | Select-Object -First 12)) { Write-Host "  [$id] $x" -ForegroundColor DarkYellow } }
    Ck (-not $found[$id]) $id "$($say[$id])$(if ($found[$id]) { " ($(@($found[$id] | Select-Object -Unique).Count) found)" })"
}
# ---- And what a stranger could still find: stranger-rules.ps1 ----
. (Join-Path $PSScriptRoot 'stranger-rules.ps1')
if ($NewSaveLock) { if ($NewSaveLock -notmatch '\A[0-9A-Fa-f]{64}\z') { throw '-NewSaveLock is a SHA-256' }; $StrangerSaveLock = @($StrangerSaveLock, $NewSaveLock.ToUpperInvariant()); Write-Host 'WARN [savelock] a newer save lock is allowed in this pack: only for a try by the owner, until it is tried on real saves' -ForegroundColor Yellow }
$odd = @(Test-Stranger $rel $class $okHosts $Zip | Select-Object -Unique)
foreach ($id in $StrangerSay.Keys) { $l = @($odd | Where-Object { $_.StartsWith("$id|") } | ForEach-Object { $_.Substring($id.Length + 1) }); foreach ($x in @($l | Select-Object -First 12)) { Write-Host "  [$id] $x" -ForegroundColor DarkYellow }; Ck (-not $l) $id $StrangerSay[$id] }
if (-not $WordsFile -and -not $Names) { Write-Host 'WARN [words] no private word list was given: only this PC''s own names were looked for' -ForegroundColor Yellow }

# (In PowerShell -and and -or bind alike, from the left: brackets, always)
# ---- The owner's signature: files\pack.signed names every file with its SHA-256, and the app installs only what it names ----
function Read-Signed([string]$k, [string]$kind) {  # its text, or '' and why in $script:why
    $script:why = ''; if (-not $rel[$k]) { $script:why = "$k is missing"; return '' }
    if ([IO.File]::ReadAllText($rel[$k].FullName) -notmatch '\A\{"rykers":"([a-z ]+)","text":"([A-Za-z0-9+/]+={0,2})","signature":"([A-Za-z0-9+/]{512})"\}\z' -or $Matches[1] -ne $kind) { $script:why = "$k is no signed list, or has something else in it"; return '' }
    $b = [Convert]::FromBase64String($Matches[2]); $sig = [Convert]::FromBase64String($Matches[3])
    if ($appKey) {
        $rsa = New-Object Security.Cryptography.RSACryptoServiceProvider; $rsa.PersistKeyInCsp = $false
        try { $q = New-Object Security.Cryptography.RSAParameters; $q.Modulus = [Convert]::FromBase64String($appKey); $q.Exponent = [byte[]](1, 0, 1); $rsa.ImportParameters($q); if (-not $rsa.VerifyData($b, 'SHA256', $sig)) { $script:why = "$k isn't signed with the key the app knows" } } finally { $rsa.Dispose() }
    } else { $script:why = 'no -AppKeyFile was given' }
    [Text.Encoding]::UTF8.GetString($b)
}
$signedOk = $false
if ($UnsignedOK -and -not @($signed | Where-Object { $rel[$_] })) { Write-Host 'WARN [signed] not signed yet: the app installs nothing from such a folder. Never a release' -ForegroundColor Yellow }
else {
    $signedOk = $true
    $l = Read-Signed 'files\pack.signed' 'pack list'; $wrong = @(if ($why) { $why }); $has = @{}
    $n = 0; foreach ($x in $l.TrimEnd("`n") -split "`n") { $n++
        if (($n -eq 1 -and $x -eq 'rykers-mod-pack 1') -or ($n -eq 2 -and $x -match '^version=\d+\.\d+\.\d+$') -or ($n -eq 3 -and $x -eq 'edition=public') -or ($n -gt 3 -and $x -match '^older=[0-9A-F]{64}$')) { continue }
        if ($n -gt 3 -and $x -match '^file=([0-9A-F]{64}) (.+)$') { $has[$Matches[2]] = $Matches[1] } else { $wrong += "line $n is something else" } }
    $wrong += @($rel.Keys | Where-Object { $_ -notin $signed -and $has[$_] -ne (Get-FileHash -LiteralPath $rel[$_].FullName).Hash } | ForEach-Object { "$_ isn't in it as it is" }) + @($has.Keys | Where-Object { -not $rel[$_] } | ForEach-Object { "$_ is in the list only" })
    if (@($wrong).Count -gt 0) { $signedOk = $false }
    Ck (-not $wrong) 'signed' "files\pack.signed is the owner's and names exactly these files ($($has.Count))$(Short $wrong 3)"
    $l = Read-Signed 'files\tested.signed' 'tested list'; $wrong = @(if ($why) { $why }) + @($l.TrimEnd("`n") -split "`n" | Select-Object -Skip 1 | Where-Object { $_ -notmatch '^(serial=\d+|(runner|rdna)=[\d.]+|maps(rdna)?=(\*|[\d.]+)|(vicehook|kerosene)=[0-9A-F]{64} [\w.-]+)$' } | ForEach-Object { 'a line is something else' })
    if (@($wrong).Count -gt 0) { $signedOk = $false }
    Ck (-not $wrong) 'signed' "files\tested.signed is the owner's: versions and nothing else$(Short $wrong 3)"
}

# ---- The binaries ----
function Test-Pe([string]$f) {  # x64 PE, no packer's sections, no debug path
    $b = [IO.File]::ReadAllBytes($f); if ($b.Length -lt 512 -or $b[0] -ne 0x4D -or $b[1] -ne 0x5A) { return 'not a program' }
    $pe = [BitConverter]::ToInt32($b, 0x3C); if ($pe -lt 0 -or $pe + 24 -gt $b.Length -or $latin.GetString($b, $pe, 4) -ne "PE`0`0") { return 'no PE header' }
    $net = [BitConverter]::ToUInt16($b, $pe + 4) -eq 0x14C -and [IO.Path]::GetFileName($f) -eq [IO.Path]::GetFileName($exeIs)  # the app: a .NET program for any processor
    if (-not $net -and [BitConverter]::ToUInt16($b, $pe + 4) -ne 0x8664) { return 'not 64-bit' }
    if ($net -and -not [BitConverter]::ToUInt32($b, $pe + 24 + 96 + 14 * 8)) { return 'not the .NET app' }
    $count = [BitConverter]::ToUInt16($b, $pe + 6); $opt = [BitConverter]::ToUInt16($b, $pe + 20); $sec = $pe + 24 + $opt
    $secs = @(for ($i = 0; $i -lt $count; $i++) { $latin.GetString($b, $sec + 40 * $i, 8).TrimEnd([char]0) })
    $odd = @($secs | Where-Object { $_ -match '(?i)upx|aspack|themida|winlic|vmp|enigma|mpress|petite|nsp|packed|\.boom' }); if ($odd) { return "a packer's section ($($odd -join ', '))" }
    if ($latin.GetString($b) -match '(?i)[A-Za-z]:\\[^\x00]{0,200}\.pdb') { return 'a debug path' }
    $end = 0; for ($i = 0; $i -lt $count; $i++) { $end = [Math]::Max($end, [long][BitConverter]::ToUInt32($b, $sec + 40 * $i + 16) + [BitConverter]::ToUInt32($b, $sec + 40 * $i + 20)) }
    if ($b.Length -gt $end) { return "$($b.Length - $end) bytes glued behind it" }  # ours aren't signed. A signature stands there too: then allow just that
    ''
}
$pe = @(foreach ($k in $rel.Keys | Where-Object { $_ -match '\.(asi|dll|exe)$' -and $class[$_] -ne 'python' }) { $why = Test-Pe $rel[$k].FullName; if ($why) { "$k ($why)" } })
$doors = @(foreach ($k in $rel.Keys | Where-Object { $_ -match '\.(asi|dll)$' -and $class[$_] -ne 'python' }) { if ($latin.GetString([IO.File]::ReadAllBytes($rel[$k].FullName)) -cmatch '\0(editionDo|publicDo|mapsDo|menuFrame)\0') { $k } })
Ck (-not $doors) 'testbuild' "no test build (the tests' own doors are in it)$(Short $doors)"
$sl = if ($rel["$PutIn\SandboxSaves.dll"]) { [Text.Encoding]::Unicode.GetString([IO.File]::ReadAllBytes($rel["$PutIn\SandboxSaves.dll"].FullName)) } else { '' }
Ck ($sl.Contains('\larp\sandbox') -and $sl.Contains(' before sandbox (Vodka)')) 'savelock' 'SandboxSaves.dll is a real save lock, not the pretend one of the tests'
if (-not $SaveLock) { Write-Host 'WARN [savelock] no -SaveLock was given: not compared with the proven one' -ForegroundColor Yellow }
Ck (-not $pe) 'pe' "the .asi, the .dll and the app are plain programs: no packer, no debug path, nothing behind them$(Short $pe)"
# The app: the public one, for players, not the test app, and the very file that was built
function Wide([string]$t) { $t.ToCharArray() -join "`0" }  # as it lies in a file as UTF-16
$exe = if ($rel[$exeIs]) { [IO.File]::ReadAllBytes($rel[$exeIs].FullName) } else { [byte[]]@() }; $a1 = $latin.GetString($exe)
$wrong = @(if (-not $a1.Contains('PublicEdition')) { "it isn't the public edition" }) + @(if ($a1.Contains('FriendsEdition')) { "it is the friends' edition" }) + @(if (-not $a1.Contains((Wide 'Early Access'))) { 'it has another name than Early Access Alpha' }) + @(if ($a1.Contains((Wide '--test-root'))) { "it is the tests' app" })
if ($App) { if ((Get-FileHash -LiteralPath $App).Hash -ne (Get-FileHash -LiteralPath $rel[$exeIs].FullName).Hash) { $wrong += 'it is not the file from -App' } } else { Write-Host 'WARN [app] no -App was given: not compared with the one that was built' -ForegroundColor Yellow }
if ($appKey -and -not $a1.Contains((Wide $appKey))) { $wrong += "it knows another key than the owner's" }
Ck (-not $wrong) 'app' "$exeIs is our app for the public$(Short $wrong)"
# The public build: the marker RYKERS_PUBLIC_BUILD in both programs, and the parts the user put in or took out
function Get-Bin([string]$k) { if ($rel["$PutIn\$k"]) { $latin.GetString([IO.File]::ReadAllBytes($rel["$PutIn\$k"].FullName)) } else { '' } }
$sb = Get-Bin 'Sandbox.asi'; $fs = Get-Bin 'RykersOutfits.asi'
Ck ($sb -and $sb.IndexOf('CHECK FOR UPDATES', [StringComparison]::Ordinal) -lt 0) 'updates' 'Sandbox.asi never tells players to start CHECK FOR UPDATES'
$marker = @(if (-not $sb.Contains('RYKERS_PUBLIC_BUILD')) { 'Sandbox.asi' }) + @(if (-not $fs.Contains('RYKERS_PUBLIC_BUILD')) { 'RykersOutfits.asi' })
if ($marker -and $NotPublicBuildOK) { Write-Host "WARN [public] not the public build (build.bat public)$(Short $marker): allowed in a dry run only" -ForegroundColor Yellow }
else { Ck (-not $marker) 'public' "Sandbox.asi and RykersOutfits.asi are the public build (RYKERS_PUBLIC)$(Short $marker)" }
# The map mounter's Python: what its list names, and Sandbox.asi must know that very list (kPythonList in mounterpy.h), else no player could make a map
$py = "$PutIn\Rykers\mounter\python\"; $wrong = @(foreach ($x in 'python.exe', 'python313.dll', 'python313.zip', 'python313._pth', 'files.txt', 'LICENSE.txt', 'numpy-2.3.4.dist-info\LICENSE.txt') { if ($class["$py$x"] -ne 'python') { "$x isn't there as listed" } })
if ($rel["${py}files.txt"] -and -not $sb.Contains((Get-FileHash -LiteralPath $rel["${py}files.txt"].FullName).Hash.ToLowerInvariant())) { $wrong += 'Sandbox.asi was built for another one (kPythonList)' }
Ck (-not $wrong) 'python' "the map mounter's Python is the listed one, its licences are in, and Sandbox.asi knows it$(Short $wrong)"
$parts = @(if (-not $sb.Contains('Rykers\mounter\automount.py') -and -not $sb.Contains((Wide 'mounter\automount.py'))) { 'no maps in it (RYKERS_MAPS 0)' }) + @(if ($sb.Contains('Start The Race')) { 'races are in it (RYKERS_RACES 1)' }) + @(if ($sb.Contains('Rolling Ball')) { 'the ball is in it (RYKERS_BALL 1)' })
Ck (-not $parts) 'parts' "Sandbox.asi has the parts of the first version: maps in, races and the ball out$(Short $parts)"
if ($SaveLock) { Ck ((Get-FileHash -LiteralPath "$in\SandboxSaves.dll").Hash -eq (Get-FileHash -LiteralPath $SaveLock).Hash) 'savelock' "the save lock is $(if ($NewSaveLock) { 'the one that was named' } else { 'the proven one' })" }
if ((Test-Path -LiteralPath "$in\Sandbox.asi") -and (Test-Path -LiteralPath "$in\RykersOutfits.asi")) {
    $suit = $latin.GetString([IO.File]::ReadAllBytes("$in\RykersOutfits.asi")) + $(if (Test-Path -LiteralPath "$in\SandboxInput.dll") { $latin.GetString([IO.File]::ReadAllBytes("$in\SandboxInput.dll")) })  # what it asks for by name is in one of the two
    $suit += if (Test-Path -LiteralPath "$in\RykersMapDraw.dll") { $latin.GetString([IO.File]::ReadAllBytes("$in\RykersMapDraw.dll")) } else { "RykersMapDrawWhy`0RykersMapDrawNeeds`0" }  # the map drawer's own words why it can't: no drawer in a dry run
    $missing = @([regex]::Matches($latin.GetString([IO.File]::ReadAllBytes("$in\Sandbox.asi")), '(?<=\0)Rykers[A-Z][A-Za-z]+(?=\0)') | ForEach-Object Value | Select-Object -Unique | Where-Object { $suit.IndexOf("$_`0", [StringComparison]::Ordinal) -lt 0 })
    Ck (-not $missing) 'together' "Sandbox.asi, RykersOutfits.asi and SandboxInput.dll belong together$(Short $missing)"
}

# ---- The small files of the mod, the texts, the scripts ----
$f = "$in\Rykers\glow.png"
$png = if (-not (Test-Path -LiteralPath $f)) { 'missing' } else {
    $b = [IO.File]::ReadAllBytes($f); $why = ''
    if ($b.Length -gt 65536 -or $latin.GetString($b, 0, 8) -ne "$([char]0x89)PNG`r`n$([char]0x1A)`n") { $why = 'not a small PNG' } else {
        for ($i = 8; $i + 8 -le $b.Length -and -not $why;) {
            $len = ([int]$b[$i] -shl 24) -bor ([int]$b[$i + 1] -shl 16) -bor ([int]$b[$i + 2] -shl 8) -bor $b[$i + 3]; $type = $latin.GetString($b, $i + 4, 4)
            if ($type -notin 'IHDR', 'PLTE', 'tRNS', 'IDAT', 'IEND', 'sRGB', 'gAMA', 'pHYs', 'cHRM', 'bKGD') { $why = "a $type part (text or other data)" }
            $i += 12 + $len; if ($type -eq 'IEND') { if ($i -ne $b.Length) { $why = 'bytes after its end' }; break }
        }
    }
    if (-not $why -and (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash -ne $GlowPng) { $why = 'another picture than our own (refuse-rules.ps1, $GlowPng)' }
    if (-not $why) { try { Add-Type -AssemblyName System.Drawing; $img = [Drawing.Image]::FromFile($f); try { if ($img.Width -gt 512 -or $img.Height -gt 512) { $why = "too big ($($img.Width) x $($img.Height))" } } finally { $img.Dispose() } } catch { $why = "Windows cannot draw it" } }
    $why
}
Ck (-not $png) 'png' "Rykers\glow.png is a plain small PNG, nothing written in it$(if ($png) { ": $png" })"
$f = "$in\Rykers\props.txt"; $cats = 'Seats & Sofas', 'Street & Signs', 'Fences & Barriers', 'Food & Drink', 'Lights', 'Building & Tools', 'Barrels & Crates', 'Kitchen & Bathroom', 'TVs & Electronics', 'Tables & Desks', 'Sport & Games', 'Cupboards & Beds', 'Boats & Beach', 'Garden & Farm', 'Books & Other'
$pl = @(if (Test-Path -LiteralPath $f) { [IO.File]::ReadAllLines($f) }); $wrong = @(); $i = 0
foreach ($l in $pl) { $i++; if ($i -eq 1 -and $l.StartsWith('#')) { continue }; if ($l -notmatch '^([^|]+)\|([A-Za-z0-9 #&().,''/+-]{1,60})\|([0-9A-F]{16})$' -or $Matches[1] -notin $cats) { $wrong += "line $i" } }
Ck ($pl.Count -gt 100 -and -not $wrong) 'props' "Rykers\props.txt: $([Math]::Max(0, $pl.Count - 1)) lines, each a plain category, a plain name and a 16-digit key$(Short $wrong)"
$f = "$in\Rykers\version.txt"; $is = if ((Test-Path -LiteralPath $f) -and [IO.File]::ReadAllText($f) -match '\A(\d{1,4}\.\d{1,4}\.\d{1,4})\r\n\z') { $Matches[1] } else { '' }
Ck ($is -and (-not $Version -or $Version -eq $is -or $Version.StartsWith("$is-"))) 'version' "Rykers\version.txt says $(if ($is) { $is } else { 'nothing' })$(if ($Version) { ", the release is $Version" })"
Ck ($is -and (Test-Path -LiteralPath "$in\Sandbox.asi") -and $latin.GetString([IO.File]::ReadAllBytes("$in\Sandbox.asi")).IndexOf("$is`0", [StringComparison]::Ordinal) -ge 0) 'version' 'Sandbox.asi was built as that version'
$news = if ($rel['files\WHATS NEW.txt']) { [IO.File]::ReadAllText($rel['files\WHATS NEW.txt'].FullName) } else { '' }
Ck ($is -and $news -match '\A(\d+\.\d+\.\d+(-[A-Za-z0-9.]+)?)\r?\n- \S' -and $Matches[1].StartsWith($is) -and (-not $Version -or $Matches[1] -eq $Version)) 'version' 'WHATS NEW.txt begins with that version'
$read = if ($rel['READ ME FIRST.txt']) { [IO.File]::ReadAllText($rel['READ ME FIRST.txt'].FullName) } else { '' }
Ck ($read -match 'WHAT YOU NEED' -and $read -match 'KEROSENE' -and $read -match 'WHERE THE MOD GOES' -and $read -match 'BACK UP YOUR SAVES' -and $read -match 'PLAYING TOGETHER' -ne $sb.Contains('RYKERS_NO_COOP') -and $read -match 'TAKING IT OUT' -and $read -match "IF IT DOESN'T WORK" -and $read -match $(if ($isSigned) { 'Double-click START HERE - Install Rykers Mod\.' } else { 'Open the folder START HERE to install\.' }) -and $read -cnotmatch 'Without the app' -and ($isSigned -or $read -notmatch 'START HERE - Install') -and $read -match 'Early Access Alpha' -and $read -match 'Run anyway' -and $read -match 'Americas Launcher' -and $read -match '\bMAPS\b' -and $read -match 'unofficial' -and $read -match 'AI tools' -and $read -match 'WHAT EACH FILE DOES') 'readme' 'the instructions are whole: Kerosene, install, saves, playing together, maps, taking it out'
$start = $sb.Contains('Sandbox starts in %d'); $words = ($files | Where-Object { $_.FullName -match '\\(READ ME FIRST\.txt|SAVES\.md)$' } | ForEach-Object { [IO.File]::ReadAllText($_.FullName) }) -join "`n"
Ck ($start -eq ($words -match '(?i)starts by itself')) 'start' "how sandbox starts is the same in the program and in the texts ($(if ($start) { 'by itself' } else { 'by hand, with *' }))"
Ck ($words -match '0\.8\.1' -and $words -notmatch '0\.6\.3|0\.7\.\d or newer') 'tested' 'only Vodka 0.8.1 is called tested'
# Playing together: the texts say what the program does. In the first public version it is "coming soon"
$soon = $sb.Contains('RYKERS_COOP_SOON'); $words = ($files | Where-Object { $_.Extension -in '.txt', '.md' -and $_.Name -notlike 'COPYING*' -and $_.FullName -notlike '*\mounter\python\*' } | ForEach-Object { [IO.File]::ReadAllText($_.FullName) }) -join "`n"
if ($soon) { Ck ($words -match '(?i)coming soon' -and $words -notmatch '(?i)join code|Host A Game|\brelay\b|Tailscale') 'coop' 'playing together is "coming soon" in the program, and the texts say so with no how-to' }
elseif ($sb.Contains('RYKERS_NO_COOP')) { Ck ($words -notmatch '(?i)playing together|join code|\bco-?op\b') 'coop' "no playing together in the program, and the texts don't speak of it" }
else { Ck ([bool]$CoopOn) 'coop' 'playing together is ON in this program: only with -CoopOn, the first public version has it as coming soon' }
$keys = @([regex]::Matches($words, '(?im)^.*\b(suit keys?|fursuit key|key 0\b|keys? [0-9=-]( [0-9=-])+).*$') | ForEach-Object Value)
Ck (-not $keys) 'suitkeys' "the texts name no personal suit keys$(Short $keys)"
$long = @($read -split "`r?`n" | Where-Object { $_.Length -gt 78 }); Ck (-not $long -and $read -match "`r`n") 'readme' "every line of the instructions fits Notepad$(if ($long) { ': ' + $long[0] })"
Ck ($rel['files\COPYING'] -and [IO.File]::ReadAllText($rel['files\COPYING'].FullName) -match 'GNU GENERAL PUBLIC LICENSE\s+Version 3, 29 June 2007' -and $rel["$PutIn\Rykers\COPYING.txt"] -and (Get-FileHash -LiteralPath $rel['files\COPYING'].FullName).Hash -eq (Get-FileHash -LiteralPath $rel["$PutIn\Rykers\COPYING.txt"].FullName).Hash) 'licence' 'COPYING is the GPL 3 text, and the mods folder has the same copy'
$k = if ($rel['files\kerosene.ps1']) { [IO.File]::ReadAllText($rel['files\kerosene.ps1'].FullName) } else { '' }
$kmin = if ($k -match "(?m)^\`$KeroseneMin = '([^']+)'") { $Matches[1] } else { '' }; $ktest = if ($k -match "(?m)^\`$KeroseneTested = '([^']+)'") { $Matches[1] } else { '' }
Ck ($kmin -match '^\d+\.\d+\.\d+' -and $ktest -match '^\d+\.\d+\.\d+' -and (-not $KeroseneMin -or $kmin -eq $KeroseneMin) -and (-not $KeroseneTested -or $ktest -eq $KeroseneTested) -and $read.Contains($kmin) -and $read.Contains($ktest)) 'kerosene' "INSTALL wants Kerosene $kmin or newer (tested $ktest), and READ ME FIRST says the same"
$errors = 0; foreach ($x in Get-ChildItem -LiteralPath "$pack\files" -Filter *.ps1) { $e = $null; $null = [Management.Automation.Language.Parser]::ParseFile($x.FullName, [ref]$null, [ref]$e); $errors += @($e).Count }
Ck (-not $errors) 'scripts' 'the scripts can be read by Windows PowerShell'
$net = @(foreach ($x in $files | Where-Object { $_.Extension -in '.ps1', '.cmd', '.bat' -and $_.FullName -ne "$pack\$wsFile" }) { if ([IO.File]::ReadAllText($x.FullName) -match '(?i)Invoke-WebRequest|Invoke-RestMethod|WebRequest|WebClient|HttpClient|Net\.Sockets|WinHttp|MSXML|\bcurl\b|\bwget\b|\bi(wr|rm)\b|bitsadmin|BitsTransfer|certutil|mshta|DownloadFile|DownloadString|\biex\b|Invoke-Expression|FromBase64String|\s-e(nc|ncodedcommand)?\s') { $x.Name } })
Ck (-not $net) 'scripts' "no script but the Workshop helper downloads anything, none runs text as code$(Short $net)"
# ---- The Workshop helper: exactly ours, and with the keys in this pack it takes the real list and gets a real addon ----
$ws = if ($rel[$wsFile]) { [IO.File]::ReadAllText($rel[$wsFile].FullName) } else { '' }
$src = if (Test-Path -LiteralPath $WorkshopHelper) { [IO.File]::ReadAllText($WorkshopHelper) } else { '' }
if ($NewsAddress) { $src = $src.Replace("`$UpdateAddress = ''", "`$UpdateAddress = '$NewsAddress'").Replace("`$UpdateKey = ''", "`$UpdateKey = '$newsKey'") }
Ck ($ws -and $ws -ceq $src) 'workshop' 'the Workshop helper is ours, letter for letter, with the update address of this release'
Ck (([regex]::Matches($ws, '[A-Za-z0-9+/]{512}') | ForEach-Object Value | Select-Object -Unique).Count -eq $(if ($newsKey) { 2 } else { 1 }) -and (Hide-PublicKeys $ws) -notmatch '[A-Za-z0-9+/]{300}') 'workshop' 'it has the Workshop key in it, and no key nobody named'
$plays = if ($rel['files\play.ps1']) { [IO.File]::ReadAllText($rel['files\play.ps1'].FullName) } else { '' }
Ck ($plays -match 'workshop-sync\.ps1' -and $plays -match '-Until'', \$p\.Id') 'workshop' 'PLAY starts the helper with the game'
$def = @(foreach ($x in $files | Where-Object { $_.Extension -in '.ps1', '.cmd', '.bat' }) { if ([IO.File]::ReadAllText($x.FullName) -match '(?i)MpPreference|DisableRealtime|\bRunAs\b|Set-ExecutionPolicy|Unblock-File|netsh|New-NetFirewallRule|schtasks|reg(\.exe)? add|CurrentVersion\\Run') { $x.Name } })
Ck (-not $def) 'scripts' "no script touches Windows' protection, the firewall or what starts by itself$(Short $def)"

# ---- The Portwatch zip: the mods folder, at its top ----
if ($Portwatch) {
    $pw = Get-Entries $Portwatch
    Ck (-not @($pw | Where-Object { $_ -match '\\|(^|/)\.\.(/|$)|^/|:' })) 'portwatch' 'every name in the Portwatch zip uses / and stays in its own folder'
    [IO.Compression.ZipFile]::ExtractToDirectory((Get-Item -LiteralPath $Portwatch).FullName, "$To\pw")
    Ck (Same (Tale "$To\pw") (Tale $in)) 'portwatch' "the Portwatch zip is exactly the mods folder of the pack ($(@($pw | Where-Object { -not $_.EndsWith('/') }).Count) files, nothing else)"
}

if (-not $LooksOnly -and ($bad -gt 0 -or -not $signedOk)) {
    Write-Host 'SKIP [scripts] static checks failed or the pack is not signed with the owner''s key: scripts from the zip are not run' -ForegroundColor Yellow
}
if (-not $LooksOnly -and $bad -eq 0 -and $signedOk) {
# ---- The Workshop helper: exactly ours, and with the keys in this pack it takes the real list and gets a real addon ----
if (Test-Path -LiteralPath $WorkshopOffline) {
    $null = New-Item -ItemType Directory -Force "$To\ws\mods\Rykers\workshop"; [IO.File]::WriteAllText("$To\ws\mods\Rykers\workshop\wanted.txt", "RYKERS WORKSHOP WANTED 1`nmy_first_addon 1.0.0`n")
    $ErrorActionPreference = 'Continue'; $null = & powershell -NoProfile -ExecutionPolicy Bypass -File "$pack\$wsFile" -Mods "$To\ws\mods" -Addons "$To\ws\RykersMod\addons" -Offline $WorkshopOffline 2>&1; $ErrorActionPreference = 'Stop'
    $st = if (Test-Path -LiteralPath "$To\ws\mods\Rykers\workshop\status.txt") { [IO.File]::ReadAllText("$To\ws\mods\Rykers\workshop\status.txt") } else { '' }
    Ck ($st -match '(?m)^list ok \d+ addons' -and $st -match '(?m)^my_first_addon installed 100' -and (Test-Path -LiteralPath "$To\ws\RykersMod\addons\my_first_addon\addon.txt")) 'workshop' 'the helper in this pack takes the real signed list, and gets a real addon from it (no internet used)'
} else { Ck $false 'workshop' 'workshop-offline (the real signed list and one addon) is missing: the helper of this pack was not tried' }
# ---- INSTALL, GO BACK, PLAY and COPY MY SAVES, on made-up folders ----
$off = 'rykers-supply-check'; $want = Tale $in
$kerFiles = @{ 'Kerosene\settings.ini' = 's'; 'Kerosene\vehicles.txt' = 'my own list'; 'Kerosene\locales\en-US.ini' = 'en' }
function Set-Kerosene([string]$mods, [string]$v, [switch]$NoViceHook) {
    Put "$mods\Kerosene.asi" ("MZ pretend Kerosene" + $(if ($v) { "`0KEROSENE-VERSION:$($v):`0" }) + ('.' * 300)); if (-not $NoViceHook) { Put "$mods\ViceHook.dll" 'MZ pretend ViceHook' }
    foreach ($x in $kerFiles.Keys) { Put "$mods\$x" $kerFiles[$x] }
}
function Get-Ker([string]$mods) { $t = Tale $mods; $r = @{}; foreach ($x in $t.Keys) { if ($x -match '^(Kerosene\.asi|ViceHook\.dll|Kerosene\\.*)$') { $r[$x] = $t[$x] } }; $r }
function Stage([string]$name, [string]$ker = '0.11.0-alpha') {  # a PC of its own: Vodka's folders, the launcher, Documents, a story save, and Kerosene from the launcher
    $script:T = "$To\$name"; $script:larp = "$T\larp"; $script:docs = "$T\My Docs"; $script:mods = "$larp\mods"; $script:story = "$larp\data\7952987A\saves"
    New-Item -ItemType Directory -Force $docs, "$T\launcher", $mods | Out-Null
    foreach ($i in 0..3) { Put "$story\0009\SARC000$i~ab\v3\0" ("save $i " * 4000); Put "$story\0009\SARC000$i~ab\v3\manifest" "m $i" }
    if ($ker) { Set-Kerosene $mods $ker }
    Put "$mods\Other.asi" 'another mod'
    $script:was = Tale $story; $script:ker0 = Get-Ker $mods
}
function Go([string]$file, $more = @(), [string]$say = '') {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$pack\files\$file", '-Larp', $larp, '-Docs', $docs, '-Game', $off) + $more
    $script:out = ($say | & powershell @a) -join "`n"; $script:code = $LASTEXITCODE
}
function Whole([string]$where, $but = @()) { $t = Tale $where; -not @($want.Keys | Where-Object { $_ -notin $but -and $t[$_] -ne $want[$_] }) }
function Backups { @(Get-ChildItem -LiteralPath "$docs\GTA6 save backups" -Directory -ErrorAction SilentlyContinue | Sort-Object Name) }
function Copied { $c = Backups; $c.Count -and (Same (Tale "$($c[-1].FullName)\7952987A\saves") $was) -and (Same (Tale $story) $was) }
function KerSame { Same (Get-Ker $mods) $ker0 }
$l = @('-Launcher', "$T\launcher")

Stage 'no kerosene' ''; $l = @('-Launcher', "$T\launcher"); $before = Tale $mods
Go 'install.ps1' $l; Ck ($code -eq 1 -and $out -match 'IT DID NOT WORK' -and $out -notmatch 'IT WORKED' -and $out -match 'needs Kerosene' -and $out -match 'Americas Launcher: open Mods' -and (Same (Tale $mods) $before) -and -not (Backups)) 'install' 'no Kerosene: stops, says where to get it, changes nothing, copies nothing'
Set-Kerosene $mods '0.9.0'; $before = Tale $mods
Go 'install.ps1' $l; Ck ($code -eq 1 -and $out -match '0\.9\.0' -and $out -match 'or newer' -and (Same (Tale $mods) $before)) 'install' 'Kerosene too old: stops and says which one it needs, changes nothing'
Remove-Item -LiteralPath "$mods\ViceHook.dll"; Set-Kerosene $mods '0.11.0-alpha' -NoViceHook; Remove-Item -LiteralPath "$mods\ViceHook.dll" -ErrorAction SilentlyContinue; $before = Tale $mods
Go 'install.ps1' $l; Ck ($code -eq 1 -and $out -match 'ViceHook' -and (Same (Tale $mods) $before)) 'install' 'Kerosene without ViceHook: stops, changes nothing'
Set-Kerosene $mods ''; $before = Tale $mods
Go 'install.ps1' $l; Ck ($code -eq 1 -and $out -match "can't tell which version" -and (Same (Tale $mods) $before)) 'install' "Kerosene of a version it can't read, and no YES: stops, changes nothing"
Set-Kerosene $mods '0.99.0-alpha'; $ker0 = Get-Ker $mods; $before = Tale $mods
Go 'install.ps1' $l; Ck ($code -eq 0 -and $out -match 'newer than' -and (Whole $mods) -and (KerSame) -and (Copied)) 'install' 'a newer Kerosene: says so, the mod goes in, Kerosene untouched'
Start-Sleep 1; Go 'goback.ps1' @('-NoSaves'); Ck ($code -eq 0 -and (Same (Tale $mods) $before) -and (KerSame)) 'goback' 'GO BACK: the mod is out, Kerosene and the other mod stay exactly as they were'

Stage 'normal'; $l = @('-Launcher', "$T\launcher")
Go 'install.ps1' @('-Mods', "$T\none\vodka.exe"); Ck ($code -eq 1 -and $out -match 'needs Kerosene' -and -not (Test-Path -LiteralPath "$T\none\mods\Sandbox.asi")) 'install' 'vodka.exe dragged onto it, no Kerosene beside it: stops'
Set-Kerosene "$T\my vodka & co\mods" '0.11.0-alpha'; Start-Sleep 1
Go 'install.ps1' @('-Mods', "$T\my vodka & co\vodka.exe"); Ck ($code -eq 0 -and (Whole "$T\my vodka & co\mods") -and (Copied)) 'install' 'vodka.exe dragged onto it, Kerosene beside it: the mod goes beside that one'
Start-Sleep 1; Go 'install.ps1' $l; $first = Backups
Ck ($code -eq 0 -and $out -match 'IT WORKED' -and $out -match 'What to do now' -and $out -match '2 PLAY GTA 6 with Rykers Mod') 'install' 'at the end it says IT WORKED, and what to click next'
Ck ($code -eq 0 -and (Whole $mods) -and (KerSame) -and (Copied) -and (Test-Path -LiteralPath "$($first[-1].FullName)\rykers-backup.txt")) 'install' 'Kerosene there: every file is in, Kerosene untouched, the saves are copied, checked and listed'
Start-Sleep 1; Go 'install.ps1' $l; Ck ($code -eq 0 -and $out -match 'in already') 'install' 'twice: nothing to change'
Go 'play.ps1' @('-Check', '-Launcher', "$T\launcher"); Ck ($code -eq 1 -and $out -match 'Your saves are safe') 'play' 'PLAY without a launcher it knows: says what to do'
# The picture the player set in the launcher (wide screen and so on) goes along with PLAY; what makes no sense, or could change more than the picture, doesn't
$L2 = "$T\launcher2"; Put "$L2\sources\vodka\target\release\vodka.exe" 'x'; Put "$T\game\game_scarlett_master.exe" 'x'; Put "$L2\config.json" (@{ GameExe = "$T\game\game_scarlett_master.exe" } | ConvertTo-Json)
$pic = { param($json) if ($null -ne $json) { Put "$L2\launch-options.json" $json }; Go 'play.ps1' @('-Check', '-Launcher', $L2); if ($out -match 'would start: (?s:.*?) --console series-x(?: with ([^\r\n]*))?') { "$($Matches[1])".Trim() } else { "it didn't get to the start: $out" } }
$g0 = & $pic $null; $g1 = & $pic '{"runners": {"larp": {"env": {"LARP_HDR": "on"}}, "vodka": {"env": {"LARP_ULTRAWIDE": "1", "LARP_RESOLUTION": "3440x1440", "LARP_WEATHER_FIX": "1", "LARP_NO_MODS": "1", "LARP_MODS_DIR": "C:\\x"}, "extraArgs": "--no"}}}'
$g2 = & $pic '{"runners": {"vodka": {"env": {"LARP_ULTRAWIDE": "yes please", "LARP_RESOLUTION": "3440x1440 --x", "LARP_FRAME_RATE": 60}}}}'; $g3 = & $pic '{"runners": {"vodka": {"env": {"LARP_ULTRA'
Ck (-not $g0 -and $g1 -eq 'LARP_ULTRAWIDE=1 LARP_RESOLUTION=3440x1440' -and $g2 -eq 'LARP_FRAME_RATE=60' -and -not $g3) 'play' "PLAY uses the wide screen and resolution set in the launcher, and nothing else from there; without them, or with odd ones, it starts as before ($g0|$g1|$g2|$g3)"
Start-Sleep 1; Go 'saves.ps1'; Ck ($code -eq 0 -and $out -match 'copied and checked: 8 files' -and (Copied)) 'saves' 'COPY MY SAVES NOW'
# the story goes on: a save changes. GO BACK without SAVES leaves it; with SAVES the saves from before Rykers Mod come back, and nothing is lost
Put "$story\0009\SARC0001~ab\v3\0" 'played on'; $played = Tale $story
Start-Sleep 1; Go 'goback.ps1'; Ck ($code -eq 0 -and $out -match 'Type SAVES' -and $out -match 'stay as they are' -and (Same (Tale $story) $played) -and (KerSame) -and -not (Test-Path -LiteralPath "$mods\Sandbox.asi")) 'goback' 'GO BACK: the mod is out, Kerosene stays, and the saves stay unless SAVES is typed'
$ourOne = @(Backups | Where-Object { $_.Name -like '* before Rykers Mod' })[-1]
Put "$docs\GTA6 save backups\2020-01-01 000000 before Rykers Mod\7952987A\saves\0009\SARC0000~ab\v3\0" 'not ours'
Go 'goback.ps1' @('-Saves', '-SavesFrom', '2020-01-01 000000 before Rykers Mod'); Ck ($code -eq 1 -and $out -match 'no rykers-backup.txt' -and (Same (Tale $story) $played)) 'restore' 'a backup Rykers Mod did not make: refused, the saves untouched'
Copy-Item -LiteralPath $ourOne.FullName "$docs\GTA6 save backups\2020-01-02 000000 before Rykers Mod" -Recurse; Put "$docs\GTA6 save backups\2020-01-02 000000 before Rykers Mod\7952987A\saves\0009\SARC0002~ab\v3\0" 'changed since'
Go 'goback.ps1' @('-Saves', '-SavesFrom', '2020-01-02 000000 before Rykers Mod'); Ck ($code -eq 1 -and $out -match 'not what rykers-backup.txt says' -and (Same (Tale $story) $played)) 'restore' 'one of ours, but changed since: refused, the saves untouched'
Copy-Item -LiteralPath $ourOne.FullName "$docs\elsewhere" -Recurse
Go 'goback.ps1' @('-Saves', '-SavesFrom', '..\elsewhere'); Ck ($code -eq 1 -and $out -match "isn't right in" -and (Same (Tale $story) $played)) 'restore' 'a backup outside Documents\GTA6 save backups: refused, the saves untouched'
$g = Start-Process -FilePath (Copy-Item "$env:SystemRoot\System32\PING.EXE" "$To\$off.exe" -PassThru).FullName -ArgumentList '-n 60 127.0.0.1' -PassThru -WindowStyle Hidden
Go 'goback.ps1' @('-Saves'); Ck ($code -eq 1 -and $out -match 'running' -and (Same (Tale $story) $played)) 'restore' 'the game is running: refused, the saves untouched'
Go 'install.ps1' $l; Ck ($code -eq 1 -and $out -match 'running' -and -not (Test-Path -LiteralPath "$mods\Sandbox.asi")) 'install' 'the game is running: refuses'
Stop-Process -Id $g.Id; $g.WaitForExit()
Start-Sleep 1; $n0 = (Backups).Count; Go 'goback.ps1' @('-Saves')
$aside = @(Get-ChildItem -LiteralPath "$larp\data\7952987A" -Directory | Where-Object { $_.Name -like 'saves old *' })
$last = @(Backups | Where-Object { $_.Name -like '* before putting saves back' })
Ck ($code -eq 0 -and (Same (Tale $story) $was) -and $aside.Count -eq 1 -and (Same (Tale $aside[0].FullName) $played) -and $last.Count -eq 1 -and (Same (Tale "$($last[0].FullName)\7952987A\saves") $played) -and (KerSame)) 'restore' 'SAVES: the saves from before Rykers Mod are back; the newer ones are copied and kept beside them, nothing deleted'

Stage 'an older one'; $l = @('-Launcher', "$T\launcher")
foreach ($x in $want.Keys) { if ($x -ne 'SandboxSaves.dll') { Put "$mods\$x" "old $x" } }
$own = @{ 'Rykers\multiplayer.txt' = 'name=Me'; 'Rykers\sandbox.txt' = 'nospoilers=1'; 'Rykers\favorites.txt' = '0|1'; 'Rykers\builds\Build 1, 2 parts.txt' = 'build'; "Rykers\Ryker's Station\my song.mp3" = 'la'; 'Suits\suit2.suit' = 'my own suit'; 'FursuitTextures.dll' = 'from before'; 'Rykers\keys.txt' = 'my keys'; 'Rykers\mounter.txt' = 'on=0'; 'Rykers\mounter\my notes.txt' = 'mine' }
$gone = @{ 'Fursuit.asi' = 'MZ Rykers 0.9'; 'Rykers\mounter\mount\old_step.py' = 'pass' }; foreach ($x in $gone.Keys) { Put "$mods\$x" $gone[$x] }
foreach ($x in $own.Keys) { Put "$mods\$x" $own[$x] }
$before = Tale $mods
$lock = [IO.File]::Open("$mods\Sandbox.asi", 'Open', 'Read', 'Read'); Go 'install.ps1' $l; $lock.Close(); Ck ($code -eq 1 -and $out -match 'as it was before' -and (Same (Tale $mods) $before)) 'install' 'a file is in use halfway: stops, and everything is as it was'
Go 'install.ps1' ($l + '-NeedFree', '9000000000000000'); Ck ($code -eq 1 -and $out -match 'enough room' -and (Same (Tale $mods) $before)) 'install' 'the disk is full: says so, nothing installed'
Start-Sleep 1; Go 'install.ps1' $l; $now = Tale $mods
Ck ($code -eq 0 -and (Whole $mods) -and (Copied) -and -not @($own.Keys | Where-Object { $now[$_] -ne $before[$_] }) -and -not @($gone.Keys | Where-Object { $now[$_] }) -and (KerSame)) 'install' "over an older version: the new one is in, what this version has no more is out; the player's own files, Kerosene and the rest stay"
$g = if (Test-Path -LiteralPath "$mods\Rykers\mounter\python\python.exe") { Start-Process -FilePath "$mods\Rykers\mounter\python\python.exe" -ArgumentList '-I -B -c "import numpy, time; time.sleep(120)"' -PassThru -WindowStyle Hidden }; if ($g) { Start-Sleep 2; Ck (-not $g.HasExited) 'goback' "the map maker's Python runs while GO BACK starts" }  # it goes on after the game is closed
Start-Sleep 1; Go 'goback.ps1' @('-NoSaves'); Ck ($code -eq 0 -and (Same (Tale $mods) $before)) 'goback' 'GO BACK: the older version again, every file'
if ($g) { Ck ($g.WaitForExit(3000) -and -not (Get-ChildItem -LiteralPath $mods -Recurse -Filter '*.rykers-*')) 'goback' 'and the map maker is stopped first, nothing of it is left behind'; if (-not $g.HasExited) { Stop-Process -Id $g.Id -Confirm:$false } }
# an older INSTALL of the friends' pack also put Kerosene in: GO BACK of the public pack still never takes it out
Stage 'kerosene came with an older pack'; $l = @('-Launcher', "$T\launcher")
$c = "$docs\GTA6 mod backups\2020-01-01 000000 before Rykers Mod"; New-Item -ItemType Directory -Force "$c\files" | Out-Null; Put "$mods\Sandbox.asi" 'friends 0.9'
$h = @{}; foreach ($x in 'Kerosene.asi', 'ViceHook.dll', 'Kerosene\vehicles.txt', 'Sandbox.asi') { $h[$x] = (Get-FileHash -LiteralPath "$mods\$x").Hash }
[IO.File]::WriteAllLines("$c\changes.txt", [string[]](@("mods=$([IO.Path]::GetFullPath($mods))", 'what=before Rykers Mod', 'state=in') + @($h.Keys | ForEach-Object { "$($h[$_])|-|$_" })))
Go 'goback.ps1' @('-NoSaves'); Ck ($code -eq 0 -and (KerSame) -and -not (Test-Path -LiteralPath "$mods\Sandbox.asi") -and $out -match 'belongs to Kerosene') 'goback' "GO BACK over an INSTALL that had brought Kerosene: takes out the mod's files only, Kerosene stays"
Stage 'nothing yet'; Remove-Item -LiteralPath $larp -Recurse -Force; Go 'install.ps1'; Ck ($code -eq 1 -and $out -match "can't find Vodka's folder" -and -not (Test-Path -LiteralPath $larp)) 'install' 'Vodka never started: says so'
New-Item -ItemType Directory $larp | Out-Null; Go 'install.ps1' @('-Launcher', "$T\launcher"); Ck ($code -eq 1 -and $out -match 'needs Kerosene') 'install' 'Vodka started once, no Kerosene yet: says where to get it'
Set-Kerosene $mods '0.11.0-alpha'; Go 'install.ps1' @('-Yes', '-Launcher', "$T\launcher"); Ck ($code -eq 0 -and $out -match 'found no saves' -and (Whole $mods)) 'install' 'no save yet: says so, and goes on after YES'
Remove-Item -LiteralPath "$mods\Kerosene.asi"; Go 'play.ps1' @('-Check', '-Launcher', "$T\launcher"); Ck ($code -eq 1 -and $out -match "Kerosene isn't") 'play' 'PLAY with Kerosene gone: says so'
# The .cmd files, with something harmless in place of their scripts
Copy-Item -LiteralPath $pack "$To\cmds" -Recurse; foreach ($x in 'install', 'goback', 'play', 'saves') { Put "$To\cmds\files\$x.ps1" "param([string]`$Mods) `"$x got <`$Mods>`"" }
$said = @{}; foreach ($x in Get-ChildItem -LiteralPath "$To\cmds\$hand" -Filter *.cmd) { $said[$x.Name] = (('' | & $x.FullName) -join ' ') + (('' | & $x.FullName "$T\a b\mods") -join ' ') }
Ck ($said['1 INSTALL Rykers Mod.cmd'] -match 'install got <>.*install got <.*a b\\mods>' -and $said['GO BACK TO THE VERSION BEFORE.cmd'] -match 'goback got <>.*goback got <.*a b\\mods>' -and $said['2 PLAY GTA 6 with Rykers Mod.cmd'] -match 'play got' -and $said['COPY MY SAVES NOW.cmd'] -match 'saves got' -and $said.Count -eq 4) 'cmds' 'the four files to double-click start the right thing, also with a folder dragged onto them'
}
if ($bad) { Write-Host "$bad failed. What was unzipped is in $To" -ForegroundColor Red } else { Write-Host '0 failed'; Remove-Item -LiteralPath $To -Recurse -Force -Confirm:$false }
exit $bad
