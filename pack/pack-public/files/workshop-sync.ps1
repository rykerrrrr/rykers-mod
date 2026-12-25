# The Workshop helper: the only part of the Workshop that goes online. The game never does: its Workshop tab (sandbox\workshop.h) only reads and
# writes small files in mods\Rykers\workshop\. PLAY starts this beside the game and it ends with the game. No admin rights, no window of its own.
# What comes from the network is trusted with nothing:
#   the Workshop list   from the owner's website, signed by the owner like an update (update.ps1): {"rykers":"workshop list","text":"<base64>","signature":"<base64>"}
#   addons              only https://github.com/OWNER/REPO/releases/download/TAG/FILE.zip as an entry of that list names it, refused unless its
#                       SHA-256 is the one in the list, unpacked only after the addon checker passed (txt, luau, wav, ogg, png; no paths out; sizes)
#   pictures            only <site>/workshop/pics/<id>.png, refused unless PNG and its SHA-256 is the one in the signed list
#   ratings, comments   <site>/workshop/data/social.json (from GitHub Discussions, made on the website's side): shown only, cut to plain short text
#   a newer version     <update address>/rykers-update.json, the same signed list the app Rykers Mod.exe updates from. Here it is only told: nothing is fetched or installed
# It writes only into mods\Rykers\workshop\ and %LOCALAPPDATA%\RykersMod\ (addons\, workshop-temp\, workshop-files\, "Your files from Workshop
# addons"\ and three small notes), and takes out only addons it put in itself. What the player added to one of those or changed in it is never deleted: Close-Kept.
# The notes in RykersMod\ outlive a new mods folder: workshop-installed.txt (which addons came from here), workshop-serial.txt (the highest number of the list
# this PC has seen: an older list is never taken again) and update.txt (the newest version of the mod, for the menu).
# Nothing is ever turned on here: an addon loads only after the player's Load now in the tab, one with scripts only after a second yes there.
param([Parameter(Mandatory = $true)][string]$Mods,  # the mods folder with Rykers\ in it
    [string]$Addons,                                 # another one only in tests
    [switch]$Watch, [int]$Until,                     # -Watch: rounds every 2 seconds until the process -Until (the game) has ended
    [string]$Game,                                   # or, when the launcher starts it: the names of the game's program. Waits 15 minutes for it, and ends with it
    [string]$Site = 'https://stream.striatagames.com',  # another one only in tests, then https://<host>/ is asked at <site>/<host>/. Never read from a file: somebody could change that
    [string]$Offline,                                # tests only: every download is read from this folder instead (<host>\<path>), with all the same checks
    [int]$Wait = 15)
$OwnerKey = 'Rykers Mod Workshop, the key catalogue.json is signed with, RSA 3072, exponent AQAB, SHA-256 of the modulus 0B3BEA283DEF624FADFE3427CF1A99B682F383A9F185776AE6E5095AD571D8BA 0O4rJwA5dcqokZRJ8DL14+UQvyXgdddS8qpiBK0KpF6ji9Z+BLf8fPZMr4biYnxFsCdIPA7EZpwcAT+Ex/Q7hUYFbZ2tytC47YDMB++hQpgA5XKzSx9vjSHawD+iZ7Er3uSJWAT6Wmz37lt3/QtJ3dk/co/31BFrtG4TMRjSb9bq/XVLbwG4x2QfJ8b4MRdc7LzXzJtFnI+0eTFAoVd6iFbV4tRRhzr5rQgj81akt7FcQ5gGYVH3obZQz1J23rfzZ01SBePAP7cakQ4KghsOGDyLVa0jt32Ub4WtRNe4JVN9HWyvewJpXNRfG6+mQu0mzzvjI7AC63YAXk9ryFiGj/WIRXzAAFhleZNvxwht/qgl+Z9cT80Fu5zSki/lJWAS3C2BgDUqRcVzBDnwd0haTtri78qNuixsYr4vR2FhM6vlQz7uW+cBuNRCUAQJReHLTpdrpgdhj1rPvjA9OTiq/tFJvDOGleMi5yD+YY90BQ8J3o5Ixbv4iVxv45wOVFmh'
# make-public-pack.ps1 fills these in: where the app's signed update list is, and the public half of the key it is signed with. Empty: no look for a newer version
$UpdateAddress = ''
$UpdateKey = ''
$Edition = 'public'
$ErrorActionPreference = 'Stop'
$MostList = 1MB; $MostZip = 4MB; $MostUnpacked = 2MB; $MostPic = 256KB; $MostSocial = 256KB; $MostFiles = 64; $MostNames = 300
$Kinds = 'txt', 'luau', 'wav', 'ogg', 'png'
$Types = 'tool', 'gamemode', 'map', 'dupe', 'spawnlist', 'race', 'pill', 'model', 'other'
$Utf8 = New-Object Text.UTF8Encoding $false, $true
$Ascii = [Text.Encoding]::ASCII

# ---- Where ----
$Rykers = Join-Path $Mods 'Rykers'
if (-not (Test-Path -LiteralPath $Rykers -PathType Container)) { throw "Rykers Mod isn't in $Mods" }
$Ws = Join-Path $Rykers 'workshop'
if (-not $Addons) { $Addons = Join-Path $env:LOCALAPPDATA 'RykersMod\addons' }
$Addons = [IO.Path]::GetFullPath($Addons).TrimEnd('\')
$Own = Split-Path -Parent $Addons
$Temp = Join-Path $Own 'workshop-temp'  # beside the addons: a folder moves in whole, never half
foreach ($d in $Ws, (Join-Path $Ws 'pics'), $Addons, $Temp) {
    $null = [IO.Directory]::CreateDirectory($d)
    if ([IO.File]::GetAttributes($d) -band [IO.FileAttributes]::ReparsePoint) { throw "$d is a link or junction: the Workshop helper doesn't go through links" }
}

# ---- Small files of the tab ----
# "It isn't there" and "it can't be read" are never the same: the second one must not look as if the player had unsubscribed from everything
function Read-Lines([string]$file, [string]$head) {  # @{ there; ok; lines }: the lines after the head line, each in words
    $v = New-Object Collections.ArrayList
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) { return @{ there = $false; ok = $true; lines = $v } }
    $l = $null; $big = $false
    for ($k = 0; $k -lt 5 -and $null -eq $l; $k++) {  # the game may be writing it just now
        try {
            $s = New-Object IO.FileStream $file, 'Open', 'Read', 'ReadWrite, Delete'
            try { if ($s.Length -gt 64KB) { $big = $true; break }; $l = (New-Object IO.StreamReader $s, $Ascii).ReadToEnd() -split "`r?`n" } finally { $s.Dispose() }
        } catch { Start-Sleep -Milliseconds 40 }
    }
    if (-not $l -or $l[0] -cne $head) { return @{ there = $true; ok = $false; held = $null -eq $l -and -not $big; lines = $v } }  # held: another program has it just now; else it is damaged
    foreach ($x in $l | Select-Object -Skip 1) { if ($x -and $x.Length -le 400 -and $x[0] -ne '#') { [void]$v.Add([string[]]@($x -split ' +' | Where-Object { $_ })) } }
    @{ there = $true; ok = $true; lines = $v }
}
function Write-File([string]$file, [byte[]]$bytes) {  # whole or not at all: the game may read it at any moment
    $part = "$file.part"; [IO.File]::WriteAllBytes($part, $bytes)
    for ($k = 0; ; $k++) {
        try { if (Test-Path -LiteralPath $file) { [IO.File]::Replace($part, $file, [NullString]::Value) } else { [IO.File]::Move($part, $file) }; return }
        catch { if ($k -ge 10) { throw }; Start-Sleep -Milliseconds 50 }  # the game has it open for a moment
    }
}
function Write-Text([string]$name, [string]$text) { Write-File (Join-Path $Ws $name) $Ascii.GetBytes($text) }
$WantedHead = 'RYKERS WORKSHOP WANTED 1'; $InstalledHead = 'RYKERS WORKSHOP INSTALLED 1'
$IdRx = '\A[a-z0-9_-]{1,32}\z'; $VerRx = '\A\d{1,4}\.\d{1,4}\.\d{1,4}\z'
function Read-Wanted {
    $w = [ordered]@{}; $f = Join-Path $Ws 'wanted.txt'
    $r = Read-Lines $f $WantedHead
    if (-not $r.ok) { return $null }  # not known: this round changes nothing
    if (-not $r.there -and $Installed.Count) {  # a new mods folder: what is installed is what the player wanted. Written down, so the tab knows it as well
        $t = "$WantedHead`n" + (-join ($Installed.Keys | Sort-Object | ForEach-Object { "$_ $($Installed[$_].version)`n" })); $part = "$f.new"
        [IO.File]::WriteAllText($part, $t, $Ascii); try { [IO.File]::Move($part, $f) } catch { [IO.File]::Delete($part) }  # the game wrote one just now: that one counts
        return $null
    }
    foreach ($x in $r.lines) { if ($x.Count -ge 2 -and $x[0] -cmatch $IdRx -and $x[1] -match $VerRx -and $w.Count -lt 200) { $w[$x[0]] = $x[1] } }
    $w
}
function Read-Installed {
    $h = [ordered]@{}
    $r = Read-Lines $InstalledFile $InstalledHead
    if ($r.held) { return $null }
    if (-not $r.there -or -not $r.ok) { $r = Read-Lines (Join-Path $Ws 'installed.txt') $InstalledHead; if ($r.held) { return $null } }  # from before the note lay beside the addons, or damaged
    # both damaged: nothing is known, and Install-One takes over what is still file for file as on the list
    foreach ($x in $r.lines) { if ($x.Count -ge 4 -and $x[0] -cmatch $IdRx -and $x[1] -match $VerRx -and $x[2] -cmatch '\A[0-9a-f]{64}\z' -and $x[3] -in 'yes', 'no') {
        $h[$x[0]] = @{ version = $x[1]; sha = $x[2]; code = $x[3] -eq 'yes' }
        if ($x.Count -ge 6 -and $x[4] -ceq 'going' -and $x[5] -cmatch '\A[0-9a-f]{64}\z') { $h[$x[0]].going = $x[5]; if ($x.Count -ge 9 -and $x[6] -match $VerRx) { $h[$x[0]].was = @{ version = $x[6]; sha = $x[7]; code = $x[8] -eq 'yes' } } }
    } }
    $h
}
$InstalledFile = Join-Path $Own 'workshop-installed.txt'  # beside the addons and not with the mods: a new mods folder must not make a Workshop addon look like one put in by hand
function Get-Line($e) { "$($e.version) $($e.sha) $(if ($e.code) { 'yes' } else { 'no' })" }
# "going": its folder is just changing places. Then come the fingerprint of the new addon.txt and what was there before, so that a run cut off there is seen: Complete-CutOff. The game and 0.10.0 read only the first four words
function Save-Installed($h) { $t = ("$InstalledHead`n" + (-join ($h.Keys | Sort-Object | ForEach-Object { "$_ $(Get-Line $h[$_])$(if ($h[$_].going) { " going $($h[$_].going)$(if ($h[$_].was) { " $(Get-Line $h[$_].was)" })" })`n" }))); Write-File $InstalledFile $Ascii.GetBytes($t); Write-Text 'installed.txt' $t }
$Status = [ordered]@{}; $ListSays = 'none'
function Set-Status([string]$id, [string]$state, [int]$pct, [string]$text) { $Status[$id] = "$id $state $pct $(Get-Plain $text 120)"; Save-Status }
function Save-Status { $script:SaidAt = Get-Date; Write-Text 'status.txt' ("RYKERS WORKSHOP STATUS 1`nlist $ListSays`n" + (-join ($Status.Values | ForEach-Object { "$_`n" }))) }  # also each round: its time says the helper runs
function Get-Plain([string]$s, [int]$most) {  # printable ASCII only, without the signs the game reads as its own codes; one line
    $s = ($s -replace '[^\x20-\x7E]', ' ' -replace '[~<>%\\{}|^]', ' ' -replace ' {2,}', ' ').Trim()
    if ($s.Length -gt $most) { $s.Substring(0, $most) } else { $s }
}

# ---- The network, or the test's folder ----
function Get-Bytes([string]$url, [long]$most, [string[]]$hops = @(), [string]$id) {  # the body, or $null if it isn't there (404). $hops: hosts a redirect may lead to; $id: its progress goes to the tab
    if ($Offline) {
        if ($url -notmatch '\Ahttps://([a-z0-9.-]+(?::\d+)?)/([A-Za-z0-9._/-]+)\z' -or $url.Contains('..')) { throw "refused address $url" }
        $f = Join-Path $Offline ($Matches[1].Replace(':', '_') + '\' + $Matches[2].Replace('/', '\'))
        if (-not (Test-Path -LiteralPath $f -PathType Leaf)) { return $null }
        if ((Get-Item -LiteralPath $f).Length -gt $most) { throw 'it is bigger than it may be' }
        return , [IO.File]::ReadAllBytes($f)
    }
    for ($n = 0; ; $n++) {
        $q = [Net.WebRequest]::Create($(if ($Site -like 'http://127.0.0.1*') { $url -replace '\Ahttps://([a-z0-9.-]+)/', "$Site/`$1/" } else { $url }))  # tests: a web server on this PC plays every host
        $q.Proxy = $null; $q.AllowAutoRedirect = $false; $q.KeepAlive = $false; $q.Timeout = $q.ReadWriteTimeout = $Wait * 1000; $q.UserAgent = 'RykersModWorkshop'
        try {
            $a = $q.BeginGetResponse($null, $null); $clock = [Diagnostics.Stopwatch]::StartNew()
            while (-not $a.AsyncWaitHandle.WaitOne(2000)) { Save-Status; if ($clock.Elapsed.TotalSeconds -ge $Wait) { $q.Abort(); break } }  # the tab sees that the helper runs, also while a website is silent
            $r = $q.EndGetResponse($a)
        } catch {
            $e = $_.Exception; while ($e -and $e -isnot [Net.WebException]) { $e = $e.InnerException }
            if (-not $e -or -not $e.Response) { throw 'the website can''t be reached' }
            $r = $e.Response
        }
        try {
            $c = [int]$r.StatusCode  # a redirect comes as an ordinary answer here, 404 and 500 as errors
            if ($c -eq 404) { return $null }
            if ($c -in 301, 302, 303, 307, 308) {
                $at = $r.Headers['Location']
                if ($n -lt 2 -and $at -match '\Ahttps://([a-z0-9.-]+)/\S+\z' -and $Matches[1] -in $hops) { $url = $at; continue }
                throw 'the website sent me to another address than an addon may come from'
            }
            if ($c -ne 200) { throw "the website answered $c" }
            $s = $r.GetResponseStream(); $m = New-Object IO.MemoryStream; $b = New-Object byte[] 65536; $clock = [Diagnostics.Stopwatch]::StartNew(); $all = $r.ContentLength; $said = 0
            while (($k = $s.Read($b, 0, $b.Length)) -gt 0) {
                $m.Write($b, 0, $k); if (((Get-Date) - $SaidAt).TotalSeconds -ge 2) { Save-Status }
                if ($id -and $all -gt 0 -and [int](100 * $m.Length / $all) -ge $said + 10) { $said = [Math]::Min(99, [int](100 * $m.Length / $all)); Set-Status $id 'downloading' $said '' }
                if ($m.Length -gt $most) { throw 'it is bigger than it may be' }
                if ($clock.Elapsed.TotalSeconds -gt 600) { throw 'the download is far too slow' }
            }
            return , $m.ToArray()
        } finally { $r.Close() }
    }
}
function Get-Sha([byte[]]$b) { $h = [Security.Cryptography.SHA256]::Create(); try { [BitConverter]::ToString($h.ComputeHash($b)).Replace('-', '').ToLowerInvariant() } finally { $h.Dispose() } }
function Test-Signed([byte[]]$bytes, [byte[]]$signature, [string]$KeyNumber) {
    $rsa = New-Object Security.Cryptography.RSACryptoServiceProvider
    try { $rsa.PersistKeyInCsp = $false; $k = New-Object Security.Cryptography.RSAParameters; $k.Modulus = [Convert]::FromBase64String($KeyNumber); $k.Exponent = [byte[]](1, 0, 1); $rsa.ImportParameters($k); $rsa.VerifyData($bytes, 'SHA256', $signature) -eq $true } catch { $false } finally { $rsa.Dispose() }
}
function Open-Signed([byte[]]$b, [string]$kind, [string]$key, [string]$what) {  # the bytes the owner signed, or why not. By hand and not with ConvertFrom-Json: nobody has vouched for this yet
    if ($Ascii.GetString($b) -cnotmatch "\A\{`"rykers`":`"$kind`",`"text`":`"([A-Za-z0-9+/]{4,1500000}={0,2})`",`"signature`":`"([A-Za-z0-9+/]{512})`"\}\s*\z") { throw "what the website sent is no $what" }
    try { $text = [Convert]::FromBase64String($Matches[1]); $sign = [Convert]::FromBase64String($Matches[2]) } catch { throw "what the website sent is no $what" }
    if (-not (Test-Signed $text $sign $key)) { throw "the $what is NOT signed by the owner of Rykers Mod, so it is not used" }
    , $text
}
# The only addresses an addon may come from: a release file of the repo the signed list names, at its tag
function Get-ReleaseUrl($e) { "$($e.repo)/releases/download/$($e.tag)/$($e.asset)" }
function Test-ReleaseUrl([string]$u) { $u -cmatch '\Ahttps://github\.com/[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})/[A-Za-z0-9_.-]{1,100}/releases/download/[A-Za-z0-9_.-]{1,64}/[A-Za-z0-9_.-]{1,100}\.zip\z' -and -not $u.Contains('..') }
$AssetHosts = 'objects.githubusercontent.com', 'release-assets.githubusercontent.com'  # where github.com sends a release file on to (the fingerprint is checked all the same)

# ---- The list ----
function Test-Entry($a) {  # the entry as the game may see it, or why not. Strict, as the site's validate.js: anything odd and it is left out
    if ($a -isnot [Management.Automation.PSCustomObject]) { return 'not an object' }
    $s = { param($k, $most) $v = $a.$k; if ($v -is [string] -and $v.Length -le $most) { $v } else { $null } }
    $e = @{ id = & $s 'id' 32; title = & $s 'title' 60; author = & $s 'author' 40; type = & $s 'type' 16; summary = & $s 'summary' 140; description = & $s 'description' 4000
        repo = & $s 'repo' 200; tag = & $s 'tag' 64; asset = & $s 'asset' 100; sha256 = & $s 'sha256' 64; version = & $s 'version' 14; worksWith = & $s 'worksWith' 14
        license = & $s 'license' 32; created = & $s 'created' 10; updated = & $s 'updated' 10; pictureSha256 = & $s 'pictureSha256' 64 }
    if ($e.id -cnotmatch $IdRx) { return 'no good id' }
    if (-not $e.title -or -not $e.author -or -not $e.summary) { return 'no title, author or summary' }
    if ($e.type -notin $Types) { $e.type = 'other' }
    if ($e.repo -cnotmatch '\Ahttps://github\.com/[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})/[A-Za-z0-9_.-]{1,100}\z' -or $e.repo -match '/\.{1,2}\z|\.git\z') { return 'the repo is no github.com/owner/repo' }
    # official: only in this signed list, and only for the mod maker's own account. What an addon says about itself is never asked
    $e.official = $a.official -is [bool] -and $a.official -and $e.repo -cmatch '\Ahttps://github\.com/rykerrrrr/'
    if ($a.PSObject.Properties['soon'] -and $a.soon -isnot [bool]) { return 'soon must be true or false' }
    $e.soon = $a.soon -eq $true
    if ($e.soon) {  # not out yet: shown grey in the tab, with nothing to download and no date
        if (-not $e.official) { return 'only official addons can be coming soon' }
        foreach ($k in 'tag', 'asset', 'sha256', 'version', 'worksWith', 'created', 'updated') { $e[$k] = $null }
        if ($e.pictureSha256 -and $e.pictureSha256 -cnotmatch '\A[0-9a-f]{64}\z') { $e.pictureSha256 = $null }
        $e.api = $e.stars = $e.size = 0; $e.spoilers = $a.spoilers -eq $true; $e.requires = @()
        return $e
    }
    if ($e.tag -cnotmatch '\A[A-Za-z0-9_.-]{1,64}\z' -or $e.tag.Contains('..') -or $e.tag -match '\.\z|\.lock\z') { return 'no good release tag' }
    if ($e.asset -cnotmatch '\A[A-Za-z0-9_.-]{1,100}\.zip\z' -or $e.asset.Contains('..')) { return 'no release file (.zip) named' }
    if ($e.sha256 -cnotmatch '\A[0-9a-f]{64}\z') { return 'no good fingerprint' }
    if ($e.version -notmatch $VerRx) { return 'no good version' }
    if (-not (Test-ReleaseUrl (Get-ReleaseUrl $e))) { return 'no good release address' }
    foreach ($k in 'created', 'updated') { if ($e[$k] -and $e[$k] -notmatch '\A\d{4}-\d\d-\d\d\z') { $e[$k] = $null } }
    if ($e.pictureSha256 -and $e.pictureSha256 -cnotmatch '\A[0-9a-f]{64}\z') { $e.pictureSha256 = $null }
    $n = { param($k, $hi) $v = $a.$k; if (($v -is [int] -or $v -is [long]) -and $v -ge 0 -and $v -le $hi) { [long]$v } else { 0 } }
    $e.api = & $n 'api' 999; $e.stars = & $n 'stars' 100000000; $e.size = & $n 'size' $MostZip
    $e.spoilers = $a.spoilers -eq $true
    $e.requires = @($a.requires | Where-Object { $_ -is [string] -and $_ -cmatch $IdRx } | Select-Object -First 8)
    $e
}
function Get-Social {  # ratings and the newest comments, per id: shown only, so anything odd is just left out
    $soc = @{}
    try { $b = Get-Bytes "$Site/workshop/data/social.json" $MostSocial } catch { return $soc }
    if (-not $b) { return $soc }
    try { $j = $Utf8.GetString($b) | ConvertFrom-Json } catch { return $soc }
    if ($j.format -ne 1 -or $j.addons -isnot [Management.Automation.PSCustomObject]) { return $soc }
    foreach ($p in $j.addons.PSObject.Properties) {
        if ($p.Name -cnotmatch $IdRx -or $p.Value -isnot [Management.Automation.PSCustomObject] -or $soc.Count -ge 2000) { continue }
        $v = $p.Value; $r = @{ comments = @() }
        if (($v.up -is [int] -or $v.up -is [long]) -and ($v.down -is [int] -or $v.down -is [long]) -and $v.up -ge 0 -and $v.down -ge 0 -and $v.up -le 10000000 -and $v.down -le 10000000) { $r.up = [long]$v.up; $r.down = [long]$v.down }
        foreach ($c in @($v.comments)) {
            if ($r.comments.Count -ge 3) { break }
            if ($c -isnot [Management.Automation.PSCustomObject] -or $c.who -isnot [string] -or $c.who -cnotmatch '\A[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})\z' -or $c.text -isnot [string]) { continue }
            $t = Get-Plain ($c.text -replace '\|\|[\s\S]*?(\|\||\z)', ' (hidden) ') 280; if (-not $t) { continue }  # ||spoiler|| as on the website: before Get-Plain takes the | out
            $r.comments += @{ who = $c.who; date = $(if ($c.date -is [string] -and $c.date -match '\A\d{4}-\d\d-\d\d\z') { $c.date } else { '' }); text = $t }
        }
        $soc[$p.Name] = $r
    }
    $soc
}
function ConvertTo-J($v) {  # JSON as the game reads it: plain ASCII, nothing else
    if ($null -eq $v) { return 'null' }
    if ($v -is [bool]) { return $(if ($v) { 'true' } else { 'false' }) }
    if ($v -is [int] -or $v -is [long]) { return "$v" }
    if ($v -is [string]) { return '"' + (($v -replace "`r", '' -replace '[^\x0A\x20-\x7E]', '?').Replace('\', '\\').Replace('"', '\"').Replace("`n", '\n')) + '"' }
    if ($v -is [Collections.IDictionary]) { return '{' + (($v.Keys | ForEach-Object { (ConvertTo-J "$_") + ':' + (ConvertTo-J $v[$_]) }) -join ',') + '}' }
    '[' + ((@($v) | ForEach-Object { ConvertTo-J $_ }) -join ',') + ']'
}
$List = @{}  # id: the checked entry, as last read
$Revoked = @{}  # id: what the owner took off the Workshop: @( @{ sha256; reason } ). No sha256: every version of it
$Ended = ''    # the list is older than the owner lets it get: nothing new is downloaded
$SerialFile = Join-Path $Own 'workshop-serial.txt'; $SerialHead = 'RYKERS WORKSHOP SERIAL 1'
function Get-Revoked([string]$id, [string]$sha) { foreach ($x in @($Revoked[$id])) { if ($x -and (-not $x.sha256 -or $x.sha256 -ceq $sha)) { return "taken off the Workshop: $($x.reason)" } }; '' }
function Read-List([byte[]]$b, [string]$key) {  # what the owner signed, or why it isn't used
    $text = Open-Signed $b 'workshop list' $key 'Workshop list'
    if ($text.Length -gt $MostList) { throw 'the Workshop list is bigger than it may be' }
    try { $j = $Utf8.GetString($text) | ConvertFrom-Json } catch { throw 'the signed Workshop list can''t be read' }
    if ($j.format -ne 1 -or $null -eq $j.addons) { throw 'the Workshop list is of a newer kind: this needs a newer Rykers Mod' }
    if ($j.catalogue -cne 'rykers-workshop' -or ($j.serial -isnot [int] -and $j.serial -isnot [long]) -or $j.serial -lt 1 -or $j.serial -gt [int]::MaxValue -or $j.generated -isnot [string] -or $j.generated -notmatch '\A\d{4}-\d\d-\d\dT[\d:.]+Z\z') { throw 'the signed Workshop list isn''t whole' }
    $j
}
function Update-List {  # the signed list from the website into catalogue.json. Offline, or when what came is no good: the copy from last time, checked again
    try {
        if ($OwnerKey -notmatch '(?:\A| )([A-Za-z0-9+/]{512})\z') { throw 'this copy of the mod can''t check the Workshop list: the owner''s key isn''t in it' }
        $key = $Matches[1]
        $keep = Join-Path $Ws 'catalogue-signed.json'; $kept = $null; $j = $null; $b = $null; $bad = ''; $why = ''
        if ((Test-Path -LiteralPath $keep -PathType Leaf) -and (Get-Item -LiteralPath $keep).Length -le 2 * $MostList) { try { $kept = Read-List ([IO.File]::ReadAllBytes($keep)) $key } catch { } }
        # an old list was signed once as well: served again it would bring back what was taken off since. The number is kept twice, so one lost or damaged file doesn't forget it
        $r = Read-Lines $SerialFile $SerialHead; $high = if ($r.there -and $r.lines.Count -and $r.lines[0][0] -match '\A\d{1,10}\z') { [long]$r.lines[0][0] } else { 0 }
        if ($kept) { if ($kept.serial -lt $high) { $kept = $null } else { $high = [long]$kept.serial } }
        try { $b = Get-Bytes "$Site/workshop/data/catalogue-signed.json" (2 * $MostList); if (-not $b) { $why = 'there is no Workshop list on the website yet' } } catch { $why = $_.Exception.Message }
        if ($b) {
            try {
                $j = Read-List $b $key
                if ($j.serial -lt $high) { throw "the website sent an older Workshop list (number $($j.serial)) than this PC had (number $high), so it is not used" }
            } catch { $j = $null; $bad = $_.Exception.Message }
        }
        $fresh = [bool]$j; if (-not $j) { $j = $kept }
        if (-not $j) { throw $(if ($bad) { $bad } else { $why }) }
        $script:Ended = if ($j.expires -is [string] -and $j.expires -match '\A\d{4}-\d\d-\d\d\z' -and $j.expires -lt [DateTime]::UtcNow.ToString('yyyy-MM-dd')) { $j.expires } else { '' }
        $off = @{}; $gone = New-Object Collections.ArrayList
        foreach ($x in @($j.revoked)) {
            if ($x -isnot [Management.Automation.PSCustomObject] -or $x.id -isnot [string] -or $x.id -cnotmatch $IdRx -or $gone.Count -ge 2000) { continue }
            $y = @{ sha256 = $(if ($x.sha256 -is [string] -and $x.sha256 -cmatch '\A[0-9a-f]{64}\z') { $x.sha256 } else { '' }); reason = $(if ($x.reason -is [string]) { Get-Plain $x.reason 140 } else { '' }) }
            if ($x.sha256 -and -not $y.sha256) { $y.sha256 = '' }  # a fingerprint that can't be read: better all versions than none
            if (-not $y.reason) { $y.reason = 'it broke the rules' }
            $off[$x.id] = @($off[$x.id] | Where-Object { $_ }) + $y; [void]$gone.Add([ordered]@{ id = $x.id; sha256 = $y.sha256; reason = $y.reason })
        }
        $script:Revoked = $off
        $social = Get-Social; $out = New-Object Collections.ArrayList; $seen = @{}; $skipped = 0; $new = @{}; $pics = @{}
        foreach ($a in @($j.addons)) {
            $e = Test-Entry $a
            if ($e -is [string] -or $seen.ContainsKey($e.id) -or $out.Count -ge 2000) { $skipped++; continue }
            if (-not $e.soon -and (Get-Revoked $e.id $e.sha256)) { $skipped++; continue }
            if ($j.test -eq $true -and -not $e.soon -and $a.live -ne $true) { $skipped++; continue }  # a test list: only the real test addons
            $seen[$e.id] = 1
            if (-not $e.soon) { $new[$e.id] = $e }  # one that isn't out can't be subscribed to
            if ($e.pictureSha256) { $pics[$e.id] = 1 }
            $g = [ordered]@{ id = $e.id; title = $e.title; author = $e.author; type = $e.type; summary = $e.summary; description = $e.description; version = $e.version
                api = $e.api; worksWith = $e.worksWith; license = $e.license; spoilers = $e.spoilers; stars = $e.stars; size = $e.size; requires = $e.requires; created = $e.created; updated = $e.updated }
            if ($e.official) { $g.official = $true; if ($e.sha256) { $g.sha256 = $e.sha256 } }  # the tab puts the badge only on an installed one with this fingerprint
            if ($e.soon) { $g.soon = $true }
            $g.picture = [bool]$e.pictureSha256 -and (Get-Picture $e)
            if (-not $e.soon -and $social.ContainsKey($e.id)) { $r = $social[$e.id]; if ($r.ContainsKey('up')) { $g.rating = [ordered]@{ up = $r.up; down = $r.down } }; $g.comments = @($r.comments | ForEach-Object { [ordered]@{ who = $_.who; date = $_.date; text = $_.text } }) }
            [void]$out.Add($g)
        }
        $null = [IO.Directory]::CreateDirectory((Join-Path $Ws 'pics'))
        foreach ($f in Get-ChildItem -LiteralPath (Join-Path $Ws 'pics') -File -Force) { if ($f.BaseName -cnotmatch $IdRx -or -not $pics.ContainsKey($f.BaseName) -or $f.Extension -cne '.png') { $f.Delete() } }
        if ($fresh) { Write-File $keep $b }
        Write-Text 'catalogue.json' (ConvertTo-J ([ordered]@{ format = 1; updated = $j.generated.Substring(0, 10); ended = [bool]$Ended; revoked = @($gone); addons = @($out) }))
        if ($j.serial -gt $high -or -not $r.ok -or -not $r.there) { Write-File $SerialFile $Ascii.GetBytes("$SerialHead`n$($j.serial)`n") }
        $script:List = $new
        $many = "$($out.Count) addons$(if ($skipped) { ", $skipped left out" })"
        $script:ListSays = if ($bad) { "failed $(Get-Plain $bad 100)" } elseif (-not $fresh) { "old the website can't be reached: this is the list from last time, $many" } elseif ($Ended) { "old the list ended on ${Ended}: nothing new is downloaded, $many" } else { "ok $many, checked $(Get-Date -Format 'yyyy-MM-dd HH:mm')" }
    } catch {
        $script:ListSays = "failed $(Get-Plain $_.Exception.Message 100)"
    }
    Save-Status
}
function Update-News {  # is there a newer Rykers Mod? The app's own signed list says it; here it is only written down for the menu (news.h)
    if (-not $UpdateAddress -or $UpdateKey -notmatch '(?:\A| )([A-Za-z0-9+/]{512})\z') { return }
    $key = $Matches[1]
    try {
        $b = Get-Bytes "$($UpdateAddress.TrimEnd('/'))/rykers-update.json" 64KB (@('github.com') + $AssetHosts)
        if (-not $b) { return }  # no list there: nothing is known, and what was written down stays
        $l = $Utf8.GetString((Open-Signed $b 'update list' $key 'update list')) -split "`n"; $v = @{}
        foreach ($x in $l) { if ($x -match '\A(version|edition|safe)=(.*)\z' -and -not $v[$Matches[1]]) { $v[$Matches[1]] = $Matches[2] } }
        if ($l[0] -cne 'rykers-mod-update 2' -or $v.edition -cne $Edition -or "$($v.version)" -notmatch $VerRx) { return }
        Write-File (Join-Path $Own 'update.txt') $Ascii.GetBytes("RYKERS UPDATE 1`nversion $($v.version)`n" + $(if ("$($v.safe)" -match $VerRx) { "safe $($v.safe)`n" }))
    } catch { }  # only a hint: the Workshop goes on without it
}
function Get-Picture($e) {  # true when pics\<id>.png is the one the list names
    $to = Join-Path $Ws "pics\$($e.id).png"
    if ((Test-Path -LiteralPath $to -PathType Leaf) -and (Get-Sha ([IO.File]::ReadAllBytes($to))) -ceq $e.pictureSha256) { return $true }
    try { $b = Get-Bytes "$Site/workshop/pics/$($e.id).png" $MostPic } catch { return $false }
    if (-not $b -or $b.Length -lt 8 -or (Get-Sha $b) -cne $e.pictureSha256 -or $b[0] -ne 137 -or $b[1] -ne 80 -or $b[2] -ne 78 -or $b[3] -ne 71) { return $false }
    Write-File $to $b
    $true
}

# ---- The addon checker (ADDON-API.md section 16, the part that fits a zip): what may be in an addon, before anything is unpacked ----
function Test-Part([string]$p) {  # one name in a path: plain signs, no "." or "..", no device names, nothing Windows reads differently
    $p -cmatch '\A[A-Za-z0-9 _.-]{1,64}\z' -and $p -ne '.' -and $p -ne '..' -and $p -notmatch '[. ]\z' -and $p -notmatch '\A(CON|PRN|AUX|NUL|COM\d|LPT\d|CONIN\$|CONOUT\$)(\.|\z)'
}
function Get-Plan([byte[]]$zip, $e) {  # the files to unpack: @{ rel; entry }. Throws the reason it is refused
    Add-Type -AssemblyName System.IO.Compression
    $z = New-Object IO.Compression.ZipArchive (New-Object IO.MemoryStream (, $zip)), ([IO.Compression.ZipArchiveMode]::Read)
    $names = @{}; $plan = New-Object Collections.ArrayList; $tops = @{}; $all = @()
    if ($z.Entries.Count -gt $MostNames) { throw "more than $MostNames files and folders" }
    foreach ($x in $z.Entries) {
        $rel = $x.FullName.Replace('/', '\'); $dir = $rel.EndsWith('\'); $rel = $rel.TrimEnd('\')
        if (-not $rel -or $rel.Length -gt 200 -or $rel.StartsWith('\')) { throw 'a name in it isn''t allowed' }
        $all += , @{ rel = $rel; dir = $dir; entry = $x }; $tops[$rel.Split('\')[0].ToLowerInvariant()] = 1
    }
    # either the files themselves, or all of them in one folder (as GitHub's own zips are): that folder is left out
    $cut = if ($tops.Count -eq 1 -and -not @($all | Where-Object { -not $_.dir -and -not $_.rel.Contains('\') })) { ($all[0].rel.Split('\')[0]).Length + 1 } else { 0 }
    $bytes = 0L
    foreach ($a in $all) {
        if ($a.rel.Length -le $cut) { continue }
        $rel = $a.rel.Substring($cut); $parts = $rel.Split('\')
        if ($parts.Count -gt 4) { throw 'its folders go too deep' }
        foreach ($p in $parts) { if (-not (Test-Part $p)) { throw "the name $(Get-Plain $rel 60) isn't allowed" } }
        $low = $rel.ToLowerInvariant()
        if ($names.ContainsKey($low)) { throw 'two names in it differ only in big and small letters' }
        $names[$low] = 1
        if ($a.dir) { continue }
        if ($parts[-1] -in 'Thumbs.db', 'desktop.ini', '.DS_Store') { continue }
        $ext = [IO.Path]::GetExtension($rel).TrimStart('.').ToLowerInvariant()
        if ($ext -notin $Kinds) { throw "it has a file of a kind addons may never have ($(Get-Plain $rel 60)): only txt, luau, wav, ogg and png" }
        if ($a.entry.Length -gt $MostUnpacked) { throw 'it is bigger than an addon may be' }
        $bytes += $a.entry.Length
        [void]$plan.Add(@{ rel = $rel; entry = $a.entry })
    }
    if ($plan.Count -gt $MostFiles) { throw "more than $MostFiles files" }
    if ($bytes -gt $MostUnpacked) { throw 'it is bigger than an addon may be (2 MB unpacked)' }
    $m = @($plan | Where-Object { $_.rel -ieq 'addon.txt' })
    if (-not $m) { throw 'there is no addon.txt in it' }
    $t = Read-Entry $m[0].entry 65536
    if ($t -notmatch '(?m)^\s*id\s*=\s*(\S+)\s*$' -or $Matches[1] -cne $e.id) { throw 'its addon.txt has another id than the Workshop list' }
    if ($t -notmatch '(?m)^\s*version\s*=\s*(\S+)\s*$' -or $Matches[1] -ne $e.version) { throw 'its addon.txt has another version than the Workshop list' }
    @{ zip = $z; plan = $plan; code = [bool]@($plan | Where-Object { $_.rel -match '\.luau\z' }) }
}
function Read-Entry($x, [long]$most) {  # its bytes, never more than it says nor more than $most, whatever the zip claims
    $s = $x.Open(); $m = New-Object IO.MemoryStream; $b = New-Object byte[] 65536
    try { while (($k = $s.Read($b, 0, $b.Length)) -gt 0) { $m.Write($b, 0, $k); if ($m.Length -gt $most -or $m.Length -gt $x.Length) { throw 'it is bigger than it says' } } } finally { $s.Dispose() }
    $Utf8.GetString($m.ToArray())
}
function Expand-Plan($p, [string]$to) {
    $root = [IO.Path]::GetFullPath($to).TrimEnd('\') + '\'; $left = $MostUnpacked; $b = New-Object byte[] 65536
    foreach ($f in $p.plan) {
        $at = [IO.Path]::GetFullPath($root + $f.rel)
        if (-not $at.StartsWith($root, [StringComparison]::OrdinalIgnoreCase)) { throw 'a name in it leads out of its folder' }
        $null = [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($at))
        $in = $f.entry.Open(); $out = New-Object IO.FileStream $at, 'CreateNew', 'Write', 'None'; $n = 0L
        try { while (($k = $in.Read($b, 0, $b.Length)) -gt 0) { $n += $k; $left -= $k; if ($left -lt 0 -or $n -gt $f.entry.Length) { throw 'it is bigger than it says' }; $out.Write($b, 0, $k) } } finally { $out.Dispose(); $in.Dispose() }
    }
}
function Test-Link([string]$d) { (Test-Path -LiteralPath $d) -and ([IO.File]::GetAttributes($d) -band [IO.FileAttributes]::ReparsePoint) }
function Get-TreeOf([string]$d, [string]$rel = '') {  # "name hash" of every file below it; a link stops it
    foreach ($x in [IO.Directory]::GetFileSystemEntries($d)) {
        $a = [IO.File]::GetAttributes($x); $n = $rel + [IO.Path]::GetFileName($x).ToLowerInvariant()
        if ($a -band [IO.FileAttributes]::ReparsePoint) { throw 'there is a link in it' }
        if ($a -band [IO.FileAttributes]::Directory) { Get-TreeOf $x "$n\" } else { "$n $(Get-Sha ([IO.File]::ReadAllBytes($x)))" }
    }
}
function Test-SameTree([string]$a, [string]$b) { try { (@(Get-TreeOf $a | Sort-Object) -join "`n") -ceq (@(Get-TreeOf $b | Sort-Object) -join "`n") } catch { $false } }
function Remove-Tree([string]$d) {  # by hand: a link inside is taken away itself, and never gone into
    foreach ($x in [IO.Directory]::GetFileSystemEntries($d)) {
        $a = [IO.File]::GetAttributes($x)
        if ($a -band [IO.FileAttributes]::Directory) { if ($a -band [IO.FileAttributes]::ReparsePoint) { [IO.Directory]::Delete($x) } else { Remove-Tree $x } }
        else { [IO.File]::SetAttributes($x, 'Normal'); [IO.File]::Delete($x) }
    }
    [IO.Directory]::Delete($d)
}
# ---- What the player put into an addon ----
# Players try things out in an addon's folder: a list of their own, a changed line. An update or unsubscribing must never take that away. So the folder is never deleted where it
# is: it moves, whole and in one step, to "Your files from Workshop addons", which nothing of ours touches again. Only then goes what is, byte for byte, what the Workshop had put in;
# workshop-files\<id>.txt says what that was. Without that note (an addon that came with 0.10.0) nobody can tell, so all of it stays. Cut off at any moment, too much is kept, never too little
$Kept = Join-Path $Own 'Your files from Workshop addons'; $Notes = Join-Path $Own 'workshop-files'; $KeptHead = 'RYKERS WORKSHOP KEPT 1'
# Beside <id>.txt: <id>.new.txt the same for a version that is just coming in, <id>.kept.txt the name of a folder that moved there and the player wasn't told of yet, <id>.told.txt the player knows it can't be taken out
function Save-Note([string]$name, $lines) { try { $null = [IO.Directory]::CreateDirectory($Notes); Write-File (Join-Path $Notes "$name.txt") $Utf8.GetBytes((@($lines) -join "`n") + "`n") } catch { } }  # no note: all of it is kept
function Remove-Note([string]$name) { $f = Join-Path $Notes "$name.txt"; if (Test-Path -LiteralPath $f) { [IO.File]::Delete($f) } }  # there is no folder for them before this version has put something in, and Delete throws then
function Read-Ours([string]$id) {  # name -> SHA-256, or $null: not known
    try { $l = [IO.File]::ReadAllLines((Join-Path $Notes "$id.txt")) } catch { return $null }
    $h = @{}; foreach ($x in $l) { if ($x -cmatch '\A(.+) ([0-9a-f]{64})\z') { $h[$Matches[1]] = $Matches[2] } }
    if ($h.Count) { $h } else { $null }
}
function Move-Kept([string]$d, [string]$name, [string]$id) {  # where it is now; nothing when there was no folder
    if (-not (Test-Path -LiteralPath $d)) { return }
    if (Test-Link $d) { [IO.Directory]::Delete($d); return }  # the link itself, never what it points at
    $null = [IO.Directory]::CreateDirectory($Kept); if (Test-Link $Kept) { throw "$Kept is a link: the Workshop helper doesn't go through links" }
    $to = Join-Path $Kept $name; for ($k = 2; Test-Path -LiteralPath $to; $k++) { $to = Join-Path $Kept "$name ($k)" }
    Save-Note "$id.kept" ([IO.Path]::GetFileName($to))
    try { [IO.Directory]::Move($d, $to) } catch { try { Remove-Note "$id.kept" } catch { }; throw 'another program has its folder open, or Windows doesn''t allow it. Nothing in it was changed' }
    $to
}
function Clear-Ours([string]$d, $ours, [string]$rel = '') {  # takes out what is ours, and folders that are empty then. How many files stay
    $n = 0
    foreach ($x in [IO.Directory]::GetFileSystemEntries($d)) {
        try {
            $a = [IO.File]::GetAttributes($x); $name = $rel + [IO.Path]::GetFileName($x).ToLowerInvariant()
            if ($a -band [IO.FileAttributes]::ReparsePoint) { $n++; continue }
            if ($a -band [IO.FileAttributes]::Directory) { $n += Clear-Ours $x $ours "$name\"; continue }
            if (($ours -and $ours.ContainsKey($name) -and (Get-Sha ([IO.File]::ReadAllBytes($x))) -ceq $ours[$name]) -or $name -match '(\A|\\)thumbs\.db\z') { [IO.File]::SetAttributes($x, 'Normal'); [IO.File]::Delete($x) } else { $n++ }
        } catch { $n++ }  # in use, not allowed, or a name Windows itself doesn't open (one that ends in a dot): it stays, and the player is told
    }
    if (-not $n) { try { [IO.Directory]::Delete($d) } catch { } }
    $n
}
function Send-Kept([string]$id, [string]$how) {  # the tab tells the player, from kept.txt. mine: their own files, all: perhaps, here: it couldn't be taken out
    $r = Read-Lines (Join-Path $Ws 'kept.txt') $KeptHead
    Write-Text 'kept.txt' ("$KeptHead`n" + (-join (@($r.lines | ForEach-Object { $_ -join ' ' }) + "$id $how" | ForEach-Object { "$_`n" })))
}
function Close-Kept([string]$to, [string]$id, $ours) {
    if (-not $to) { return }
    try {
        $left = try { Clear-Ours $to $ours } catch { 1 }  # not even its names can be read: then it counts as the player's
        if ($left) { Send-Kept $id $(if ($ours) { 'mine' } else { 'all' }) } elseif (-not [IO.Directory]::GetFileSystemEntries($Kept).Count) { try { [IO.Directory]::Delete($Kept) } catch { } }
        Remove-Note "$id.kept"
    } catch { }  # it is kept all the same, and the next start tells
}

# ---- One round ----
$Told = @{}  # id: the player was told in this run that it can't be taken out
$Tried = @{}  # id + fingerprint: failed in this run, tried again only when the player asks again (or after 10 minutes)
$Cut = $false  # an addon that the last run left halfway couldn't be looked at yet
$Installed = $null  # what the helper put in. Read before the first round; until it can be read nothing is changed
function Install-One($e, [string]$why) {
    $id = $e.id; $key = "$id $($e.sha256)"
    if ($Tried.ContainsKey($key) -and $Tried[$key] -gt (Get-Date)) { return }
    $work = $null
    try {
        $dest = Join-Path $Addons $id
        if ($Ended) { throw "the Workshop list ended on ${Ended}: nothing new is downloaded until there is a new one" }
        if (Test-Link $dest) { throw 'its addon folder is a link: it is left alone' }
        Set-Status $id 'downloading' 0 $why
        $url = Get-ReleaseUrl $e
        if (-not (Test-ReleaseUrl $url)) { throw 'that address isn''t a GitHub release' }
        $zip = Get-Bytes $url $MostZip $AssetHosts $id
        if (-not $zip) { throw 'the release file isn''t on GitHub (any more)' }
        Set-Status $id 'checking' 100 ''
        if ((Get-Sha $zip) -cne $e.sha256) { throw 'the file from GitHub isn''t the one on the Workshop list (another fingerprint), so it was thrown away' }
        try { $p = Get-Plan $zip $e } catch { throw "the addon checker refused it: $($_.Exception.Message)" }
        try {
            $work = Join-Path $Temp "new-$([guid]::NewGuid().ToString('n'))"; $null = [IO.Directory]::CreateDirectory($work)
            Expand-Plan $p $work
        } finally { $p.zip.Dispose() }
        if ((Test-Path -LiteralPath $dest) -and -not $Installed.Contains($id)) {  # put in by hand. If it is, file for file, this very version, it may count as ours from now on; else it is the player's own
            if (-not (Test-SameTree $work $dest)) { throw 'an addon folder of that name was put in by hand: it is left alone' }
            $Installed[$id] = @{ version = $e.version; sha = $e.sha256; code = $p.code }; Save-Installed $Installed; Save-Note $id @(Get-TreeOf $work)
            Set-Status $id 'installed' 100 $(if ($p.code) { 'has scripts' } else { '' }); return
        }
        # written down before the folder is there: a run cut off in between must never leave a Workshop addon the game takes for one put in by hand (those load by themselves)
        $was = $Installed[$id]; $old = $null; $ours = Read-Ours $id; $tree = @(Get-TreeOf $work)
        try {
            Save-Note "$id.new" $tree
            $Installed[$id] = @{ version = $e.version; sha = $e.sha256; code = $p.code; going = Get-Sha ([IO.File]::ReadAllBytes((Join-Path $work 'addon.txt'))); was = $was }; Save-Installed $Installed
            $old = Move-Kept $dest "$id $(if ($was) { $was.version })".Trim() $id
            try { [IO.Directory]::Move($work, $dest); $work = $null } catch { if ($old) { [IO.Directory]::Move($old, $dest); $old = $null; Remove-Note "$id.kept" }; throw }
        } catch { if ($was) { $Installed[$id] = $was } else { $Installed.Remove($id) }; Save-Installed $Installed; throw }
        Close-Kept $old $id $ours; Complete-Install $id
        Set-Status $id 'installed' 100 $(if ($p.code) { 'has scripts' } else { '' })
    } catch {
        $Tried[$key] = (Get-Date).AddMinutes(10)
        Set-Status $id 'failed' 0 $_.Exception.Message
    } finally { if ($work -and (Test-Path -LiteralPath $work)) { try { Remove-Tree $work } catch { } } }
}
function Complete-Install([string]$id) {  # the new one is in its place: from now on its own note counts
    $new = Join-Path $Notes "$id.new.txt"
    if (Test-Path -LiteralPath $new) { try { Write-File (Join-Path $Notes "$id.txt") ([IO.File]::ReadAllBytes($new)); [IO.File]::Delete($new) } catch { } }
    try { Remove-Note "$id.told" } catch { }
    $Installed[$id].Remove('going'); $Installed[$id].Remove('was'); Save-Installed $Installed
}
function Complete-CutOff {  # the last run ended in the middle: a power cut, the PC switched off. What moved is told, and an addon counts as the version that is really there: Invoke-Round goes on from that
    if (Test-Path -LiteralPath $Notes) {
        foreach ($f in [IO.Directory]::GetFiles($Notes, '*.kept.txt')) {
            $id = [IO.Path]::GetFileName($f) -replace '\.kept\.txt\z'
            try { $to = Join-Path $Kept ([IO.File]::ReadAllText($f).Trim()); if (Test-Path -LiteralPath $to) { Close-Kept $to $id (Read-Ours $id) } else { [IO.File]::Delete($f) } } catch { }
        }
    }
    foreach ($id in @($Installed.Keys)) {
        $h = $Installed[$id]; if (-not $h.going) { continue }
        $f = Join-Path $Addons "$id\addon.txt"; $is = ''
        if (Test-Path -LiteralPath $f) { try { $is = Get-Sha ([IO.File]::ReadAllBytes($f)) } catch { continue } }  # held just now: the next round
        if ($is -ceq $h.going) { Complete-Install $id; continue }
        if ($h.was) { $Installed[$id] = $h.was } else { $Installed.Remove($id) }
        try { Remove-Note "$id.new" } catch { }
        Save-Installed $Installed
    }
}
function Invoke-Round {
    $null = [IO.Directory]::CreateDirectory($Addons)  # the player may have thrown the folder away while the game runs
    if ($null -eq $Installed) { $script:Installed = Read-Installed; if ($null -eq $Installed) { return Save-Status }; $script:Cut = $true }
    if ($Cut) { Complete-CutOff; $script:Cut = [bool]@($Installed.Values | Where-Object { $_.going }) }
    if (($Installed.Count -or (Test-Path -LiteralPath $InstalledFile)) -and -not ((Read-Lines $InstalledFile $InstalledHead).ok -and (Test-Path -LiteralPath $InstalledFile) -and (Test-Path -LiteralPath $InstalledFile) -and (Test-Path -LiteralPath (Join-Path $Ws 'installed.txt')))) { Save-Installed $Installed }
    $wanted = Read-Wanted
    if ($null -eq $wanted) { return Save-Status }  # wanted.txt is there and can't be read: that isn't "unsubscribed from everything"
    foreach ($id in @($wanted.Keys)) {
        $e = $List[$id]; $have = $Installed[$id]; if ($have.going) { continue }
        $off = Get-Revoked $id $(if ($have) { $have.sha } else { '' })
        if ($off -and ($have -and $have.version -eq $wanted[$id] -or -not $e)) { $s = "$id gone 0 $(Get-Plain $off 120)"; if ($Status[$id] -ne $s) { $Status[$id] = $s; Save-Status }; continue }  # the game turns it off and says why
        if (-not $e) { $s = "$id gone 0 $(if ($List.Count) { 'not on the Workshop list (any more)' } else { 'the Workshop list isn''t here yet' })"; if ($Status[$id] -ne $s) { $Status[$id] = $s; Save-Status }; continue }
        if ($have -and ($have.version -eq $wanted[$id] -or $e.version -ne $wanted[$id]) -and (Test-Path -LiteralPath (Join-Path $Addons $id))) {  # or it was asked for a version the list doesn't have (any more): nothing changes
            $s = if ($e.version -ne $have.version) { "$id update 0 new version $($e.version): the tab asks first" } else { "$id installed 100 $(if ($have.code) { 'has scripts' })".TrimEnd() }
            if ($Status[$id] -ne $s) { $Status[$id] = $s; Save-Status }
            continue
        }
        Install-One $e $(if ($have) { "version $($e.version)" } else { '' })
    }
    foreach ($id in @($Installed.Keys)) {
        if ($wanted.Contains($id)) { continue }
        try {
            Close-Kept (Move-Kept (Join-Path $Addons $id) "$id $($Installed[$id].version)" $id) $id (Read-Ours $id)
            foreach ($x in $id, "$id.new", "$id.told") { Remove-Note $x }
            $Installed.Remove($id); Save-Installed $Installed; Set-Status $id 'removed' 0 ''
        } catch {
            Set-Status $id 'failed' 0 "couldn't be taken out: $($_.Exception.Message)"
            if (-not $Told[$id] -and (Test-Path -LiteralPath (Join-Path $Addons $id)) -and -not (Test-Path -LiteralPath (Join-Path $Notes "$id.told.txt"))) { $Told[$id] = 1; Save-Note "$id.told" 'yes'; try { Send-Kept $id 'here' } catch { } }  # once, and not at every start again
        }
    }
    foreach ($id in @($Status.Keys)) { if (-not $wanted.Contains($id) -and -not $Installed.Contains($id) -and $Status[$id] -notmatch '\A\S+ removed ') { $Status.Remove($id) } }
    Save-Status
}

# ---- Run ----
function Stop-Here([string]$why) { $script:ListSays = "off $(Get-Plain $why 100)"; try { Save-Status } catch { }; throw $why }  # the tab can say why there is no helper
if (([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Stop-Here 'it doesn''t run as administrator: start the game the normal way' }
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]3072  # TLS 1.2
if ($Watch -and -not $Until -and -not $Game) { throw '-Watch needs -Until <the game''s process id> or -Game <its name>' }
if ($Site -notmatch '\A(https://[\w.-]+|http://127\.0\.0\.1)(:\d+)?\z') { throw 'That isn''t an address I may ask.' }
$begin = Get-Date; $seen = $false
function Test-Goes {  # is the game still there?
    if ($Until) { return [bool](Get-Process -Id $Until -ErrorAction SilentlyContinue) }
    $runs = [bool](Get-Process -Name ($Game -split ',') -ErrorAction SilentlyContinue); if ($runs) { $script:seen = $true }
    $runs -or (-not $seen -and ((Get-Date) - $begin).TotalMinutes -lt 15)
}
$mutex = New-Object Threading.Mutex $false, "RykersModWorkshop $(Get-Sha ($Utf8.GetBytes($Addons.ToLowerInvariant())))"; $mine = $false  # one for each addons folder
try { $mine = $mutex.WaitOne(3000) } catch [Threading.AbandonedMutexException] { $mine = $true }  # a helper that is just ending has a moment
if (-not $mine) { throw 'The Workshop helper is running already.' }
try {
    foreach ($x in [IO.Directory]::GetDirectories($Temp)) {  # left from a run that was cut off. new-: only downloaded. The others are 0.10.0's, which put an addon's old folder in here before it deleted it
        try { if (Test-Link $x) { [IO.Directory]::Delete($x) } elseif ([IO.Path]::GetFileName($x) -like 'new-*') { Remove-Tree $x } else { Close-Kept (Move-Kept $x 'an addon from before' 'an-addon') 'an-addon' $null } } catch { }
    }
    Save-Status  # the tab sees the helper at once, before any website has answered
    Update-List; $listAt = Get-Date; Update-News; $newsAt = Get-Date; $wantedAt = $null; $misses = 0
    do {
        $st = Get-Item -LiteralPath (Join-Path $Ws 'wanted.txt') -ErrorAction SilentlyContinue
        $now = if ($st) { "$($st.LastWriteTimeUtc.Ticks) $($st.Length)" } else { '' }
        $asked = $now -ne $wantedAt -and $null -ne $wantedAt
        if ($now -ne $wantedAt) { $Tried.Clear() }  # the player asked again
        $wantedAt = $now
        Invoke-Round
        if (-not $Watch) { break }
        Start-Sleep -Seconds 2
        # every 30 minutes; offline sooner: after 1 minute, 2, 4 and so on, and when the player asks for something
        $fine = $ListSays -like 'ok *'; if ($fine) { $misses = 0 }
        if (((Get-Date) - $listAt).TotalMinutes -ge $(if ($fine) { 30 } elseif ($asked) { 0.2 } else { [Math]::Min(30, [Math]::Pow(2, $misses)) })) { Update-List; $misses++; $listAt = Get-Date }
        if (((Get-Date) - $newsAt).TotalHours -ge 6) { Update-News; $newsAt = Get-Date }
    } while (Test-Goes)
} finally {
    $mutex.ReleaseMutex(); $mutex.Dispose()
}
