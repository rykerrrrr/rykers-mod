# Shared by INSTALL, PLAY, GO BACK and COPY MY SAVES (the public pack's copy of pack\files\common.ps1: small changes, marked "public").
# Saves are only ever read and copied here, never changed or deleted. Putting a backup back is in backups.ps1, and only GO BACK asks for it; when that was cut off, Repair-Saves gives the folder from before its name back.
$ErrorActionPreference = 'Stop'
$KeepOut = '^(Kerosene\.asi|ViceHook\.dll|Kerosene\\.*)$'  # public: never put in, changed or taken out (kerosene.ps1 sets the same rule)
# where the launchers have their settings; beside a folder given with -Larp they are the made-up ones of a test
$Skuza = if ($Larp) { Join-Path (Split-Path -Parent (Split-Path -Parent $Larp)) 'Roaming\app.skuza.vodka' } else { Join-Path $env:APPDATA 'app.skuza.vodka' }
$AtLauncher = if ($Launcher) { $Launcher } elseif ($Larp) { Join-Path (Split-Path -Parent $Larp) 'AmericasLauncher' } else { Join-Path $env:LOCALAPPDATA 'AmericasLauncher' }
if (-not $Larp) { $Larp = Join-Path $env:LOCALAPPDATA 'larp' }
if (-not $Docs) { $Docs = [Environment]::GetFolderPath('MyDocuments') }
if (-not $Docs) { $Docs = Join-Path $env:USERPROFILE 'Documents' }  # Windows gives nothing when its Documents folder is gone, as after taking OneDrive away
if (-not $Game) { $Game = 'vodka', 'larp' }  # names of the game's program; another one only in tests
function Test-GameRuns { [bool](Get-Process -Name $Game -ErrorAction SilentlyContinue) }
# The map maker (Rykers\mounter) goes on by itself after the game is closed, out of the very files that change here. Only the programs of that one folder are stopped; the map it was at is made anew the next time
function Stop-MapMaker([string]$mods) {
    $at = [IO.Path]::GetFullPath((Join-Path $mods 'Rykers\mounter\python')).TrimEnd('\') + '\'
    for ($i = 0; $i -lt 10; $i++) {
        $on = @(Get-Process -Name python -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($at, [StringComparison]::OrdinalIgnoreCase) })
        if (-not $on) { return }
        if (-not $i) { Write-Host 'The map maker is still at work. I stop it. It makes that map the next time you play.' }
        $on | Stop-Process -Force -Confirm:$false -ErrorAction SilentlyContinue; Start-Sleep -Milliseconds 400
    }
    throw "The map maker is still at work, and Windows doesn't let me stop it. Nothing was changed. Start your PC again, then try again."
}
function Get-Stamp([string]$parent) {  # later than every name in $parent, also when the clock was put back or two things happen in one second
    $t = [DateTime]::Now; $t = $t.AddTicks(-($t.Ticks % [TimeSpan]::TicksPerSecond))
    if ($parent -and (Test-Path -LiteralPath $parent -PathType Container)) {
        $last = [DateTime]::MinValue
        foreach ($d in Get-ChildItem -LiteralPath $parent -Directory -Force -ErrorAction SilentlyContinue) {
            if ($d.Name -match '(\d{4}-\d\d-\d\d \d{6})') {
                $x = [DateTime]::MinValue
                if ([DateTime]::TryParseExact($Matches[1], 'yyyy-MM-dd HHmmss', [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::None, [ref]$x) -and $x.Year -gt 1 -and $x.Year -lt 9000 -and $x -gt $last) { $last = $x }
            }
        }
        if ($t -le $last) { $t = $last.AddSeconds(1) }
    }
    $t.ToString('yyyy-MM-dd HHmmss', [Globalization.CultureInfo]::InvariantCulture)
}
# ---- One piece of work at a time, beside the app and CHECK FOR UPDATES.cmd (Work.cs, Place.Lock) ----
$script:UpdateLock = $null; $script:UpdateLockMine = $false
function Enter-UpdateLock {
    if ($script:UpdateLock) { return }
    $script:UpdateLock = [System.Threading.Mutex]::new($false, 'RykersModUpdate')
    try { $script:UpdateLockMine = $script:UpdateLock.WaitOne(700) } catch [System.Threading.AbandonedMutexException] { $script:UpdateLockMine = $true }
    if (-not $script:UpdateLockMine) { try { $script:UpdateLock.Dispose() } catch { }; $script:UpdateLock = $null; throw 'Another install or update of Rykers Mod is at work, in another window. Wait until it is done. Nothing was changed.' }
}
function Exit-UpdateLock {
    if (-not $script:UpdateLock) { return }
    if ($script:UpdateLockMine) { try { $script:UpdateLock.ReleaseMutex() } catch { } }
    try { $script:UpdateLock.Dispose() } catch { }
    $script:UpdateLock = $null; $script:UpdateLockMine = $false
}
function Test-IsLink([string]$path, [hashtable]$cache = $null) {  # a junction or symbolic link, not OneDrive's folders that carry the same attribute
    if ($null -ne $cache -and $cache.ContainsKey($path)) { return $cache[$path] }
    $i = Get-Item -LiteralPath $path -Force -ErrorAction SilentlyContinue; $r = $false
    if ($i -and ($i.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        $lt = $i.PSObject.Properties['LinkType']; if ($lt -and "$($lt.Value)") { $r = [string]$lt.Value -in 'Junction', 'SymbolicLink' }
    }
    if ($null -ne $cache) { $cache[$path] = $r }
    $r
}
function Test-Under([string]$path, [string]$root) {
    $p = [IO.Path]::GetFullPath($path).TrimEnd('\'); $r = [IO.Path]::GetFullPath($root).TrimEnd('\')
    $p.Equals($r, [StringComparison]::OrdinalIgnoreCase) -or $p.StartsWith($r + '\', [StringComparison]::OrdinalIgnoreCase)
}
function Test-LinkInPath([string]$root, [string]$rel, [hashtable]$cache = $null) {  # a link at the root or at any part of rel below it
    $at = [IO.Path]::GetFullPath($root).TrimEnd('\')
    if (Test-IsLink $at $cache) { return $true }
    foreach ($part in ($rel -split '[\\/]+')) {
        if (-not $part) { continue }
        $at = Join-Path $at $part
        if (Test-IsLink $at $cache) { return $true }
    }
    $false
}
function Test-SafeRel([string]$rel) {  # the same names as Files.SafeName in the app: stays inside its folder
    if (-not $rel -or $rel.Length -gt 200) { return $false }
    foreach ($part in $rel.Split('\')) {
        if (-not $part -or $part -match '[\x00-\x1F<>:"/|?*]' -or $part.EndsWith('.') -or $part.EndsWith(' ')) { return $false }
        $stem = ($part.Split('.')[0]).TrimEnd().ToUpperInvariant()
        if ($stem -in 'CON', 'PRN', 'AUX', 'NUL', 'CONIN$', 'CONOUT$') { return $false }
        if ($stem.Length -eq 4 -and ($stem.StartsWith('COM') -or $stem.StartsWith('LPT')) -and -not [char]::IsLetter($stem[3])) { return $false }
    }
    $true
}
function Get-PathInMods([string]$mods, [string]$rel) {  # full path of rel under mods, or $null when it isn't a safe name or leaves mods
    if (-not (Test-SafeRel $rel)) { return $null }
    $root = [IO.Path]::GetFullPath($mods).TrimEnd('\'); $full = [IO.Path]::GetFullPath((Join-Path $root $rel))
    if (-not $full.StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) { return $null }
    $full
}
function Get-FilesNoLinks([string]$dir) {  # every file below it, not going through a link
    foreach ($f in Get-ChildItem -LiteralPath $dir -File -Force) { $f }
    foreach ($d in Get-ChildItem -LiteralPath $dir -Directory -Force) { if (-not (Test-IsLink $d.FullName)) { Get-FilesNoLinks $d.FullName } }
}
function Get-DirsNoLinks([string]$dir) {  # every folder below it, not going through a link
    foreach ($d in Get-ChildItem -LiteralPath $dir -Directory -Force -ErrorAction SilentlyContinue) {
        if (Test-IsLink $d.FullName) { continue }
        $d
        Get-DirsNoLinks $d.FullName
    }
}
function Get-Hash([string]$file) {
    $sha = [Security.Cryptography.SHA256]::Create(); $s = [IO.File]::Open($file, 'Open', 'Read', 'Read')
    try { [BitConverter]::ToString($sha.ComputeHash($s)).Replace('-', '') } finally { $s.Dispose(); $sha.Dispose() }
}
function Get-Tale([string]$dir) {  # every file below it with its contents' hash
    $t = @{}
    $dir = (Get-Item -LiteralPath $dir -Force).FullName.TrimEnd('\')
    foreach ($f in Get-ChildItem -LiteralPath $dir -Recurse -File -Force) { $t[$f.FullName.Substring($dir.Length + 1)] = Get-Hash $f.FullName }
    $t
}
function Test-SameTale($a, $b) {
    if ($a.Count -ne $b.Count) { return $false }
    foreach ($k in $a.Keys) { if ($a[$k] -ne $b[$k]) { return $false } }
    $true
}
function Assert-Room([string]$dir, [long]$bytes) {  # with some to spare: the game and Windows need room as well
    $root = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($dir))
    if ($root -notmatch '^[A-Za-z]:') { return }
    $spare = if ($NeedFree) { [long]$NeedFree } else { 200MB }
    if (([IO.DriveInfo]$root).AvailableFreeSpace -lt $bytes + $spare) { throw "There isn't enough room on drive $root. Nothing was changed. Make some room ({0:n0} MB) and try again." -f (($bytes + $spare) / 1MB) }
}
function Get-ModsFolder([string]$given) {  # what was dragged onto a .cmd: a mods folder, or vodka.exe, which looks for mods beside itself. Any other file isn't it
    if ($given -notlike '*.exe' -and -not (Test-Path -LiteralPath $given -PathType Leaf)) { return $given }
    $dir = Split-Path -Parent $given
    if ($given -notlike '*.exe' -or -not ((Split-Path -Leaf $given) -in 'vodka.exe', 'larp.exe' -or (Test-Path -LiteralPath (Join-Path $dir 'vodka.exe')) -or (Test-Path -LiteralPath (Join-Path $dir 'larp.exe')))) {
        throw 'That is not vodka.exe. Nothing was changed. Find vodka.exe itself, not a shortcut to it, and drag that one here.'
    }
    Join-Path $dir 'mods'
}
# Where the mods belong when nothing was dragged here, as the app finds it (Look.cs, Usual): "mods" beside the vodka.exe that Americas Launcher starts, which is the player's own copy, the
# downloaded one (3.5.4 and newer) or the one it built. With that last one it is larp\mods as long as the player's mods are there. Nothing: vodka.exe has to be dragged here
function Get-UsualMods {
    $has = { param($d) $d -and ((Test-Path -LiteralPath (Join-Path $d 'vodka.exe')) -or (Test-Path -LiteralPath (Join-Path $d 'larp.exe'))) }
    $whole = { param($d) (Test-Path -LiteralPath (Join-Path $d 'ViceHook.dll')) -and (Test-Path -LiteralPath (Join-Path $d 'Kerosene.asi')) }
    $c = Read-Setting (Join-Path $AtLauncher 'config.json'); $built = Join-Path $AtLauncher 'sources\vodka\target\release'; $old = Join-Path $Larp 'mods'
    $own = "$($c.LinkedRunners.vodka)"; if ($own -match '\A[A-Za-z]:[\\/]' -and (Test-Path -LiteralPath $own) -and (& $has (Split-Path -Parent $own))) { return Join-Path (Split-Path -Parent $own) 'mods' }
    $got = if ("$($c.VodkaInstallDir)" -match '\A[A-Za-z]:[\\/]') { "$($c.VodkaInstallDir)" } else { Join-Path (Split-Path -Parent $Larp) 'vodka' }
    $note = try { [IO.File]::ReadAllText((Join-Path $got '.al-release.txt')) } catch { '' }
    if ((& $has $got) -and (-not (& $has $built) -or ($note -and $note -notmatch '(?m)^\s*active\s*=\s*0\s*$'))) { return Join-Path $got 'mods' }
    $used = @(Get-ChildItem -LiteralPath $old -File -ErrorAction SilentlyContinue | Where-Object { $_.Extension -in '.asi', '.dll' }).Count -gt 0
    if (& $has $built) {
        $new = Join-Path $built 'mods'
        if (& $whole $new) { if (-not (& $whole $old) -or (Test-Path -LiteralPath (Join-Path $built 'xinput1_4.dll'))) { return $new } else { return $old } }
        if ($used) { return $old } else { return $new }
    }
    if ($used -or (-not (Test-Path -LiteralPath $AtLauncher) -and (Test-Path -LiteralPath $old))) { return $old }
}

# ---- Saves ----
# Where Vodka may keep them: LARP_DATA_DIR (in Windows, or in the launcher's options for Vodka), the launcher's own Vodka folder, "data" beside vodka.exe
# (which has the mods folder beside it), what Vodka's own launcher says, larp\data. The same places as the app looks in (SavePlaces.cs).
# Every one that has saves is copied: which vodka.exe a friend starts isn't known here
function Read-Setting([string]$file) { try { [IO.File]::ReadAllText($file) | ConvertFrom-Json } catch { } }  # UTF-8, as the launchers write it: Get-Content would misread every letter that isn't English. Nothing if it isn't there or can't be read
function Get-DataFolders {
    $seen = @{}; $c = Read-Setting (Join-Path $AtLauncher 'config.json'); $o = Read-Setting (Join-Path $AtLauncher 'launch-options.json')
    $release = Join-Path $AtLauncher 'sources\vodka\target\release'; $own = @($Skuza); if ($Mods) { $own += Split-Path -Parent ([IO.Path]::GetFullPath($Mods).TrimEnd('\')) }
    $all = @($env:LARP_DATA_DIR, $(if ($o) { $o.runners.vodka.env.LARP_DATA_DIR }), $(if ($c.VodkaRoot) { "$($c.VodkaRoot)\data" }), $(if ($Mods) { Join-Path $own[1] 'data' }), "$release\data")
    foreach ($s in $own) { $paths = (Read-Setting (Join-Path $s 'launcher-config.json')).paths; $all += $paths.dataDir; if ($paths.gameDir) { $all += "$($paths.gameDir)\data" } }
    foreach ($d in $all + "$Skuza\data" + (Join-Path (Split-Path -Parent $Larp) 'vodka\data') + (Join-Path $Larp 'data')) {
        if (-not $d -or "$d" -notmatch '\A([A-Za-z]:|\\)[\\/]') { continue }
        try { $d = [IO.Path]::GetFullPath($d).TrimEnd('\') } catch { continue }
        if (-not $seen[$d.ToLowerInvariant()]) { $seen[$d.ToLowerInvariant()] = $true; $d }
    }
}
function Get-SaveFolders([string[]]$In = @(Get-DataFolders)) {
    @(foreach ($d in $In) { Get-ChildItem -LiteralPath $d -Directory -ErrorAction SilentlyContinue | ForEach-Object { Join-Path $_.FullName 'saves' } | Where-Object { Test-Path -LiteralPath $_ } })
}
$SavesCopied = @{}  # where the saves are -> where their copy is
$Half = ' (not finished)'  # in the name of a copy until it is whole and compared, the same as Files.cs; one cut off halfway never looks like a good one
$OldHalf = ', not finished'  # what older scripts wrote: also never taken for a whole copy
$HalfNote = 'rykers-backup.half'  # inside a half copy while it is being made: proves it is ours, the same as Files.cs
$HalfMark = 'rykers-backup=half'  # what the mark inside a half copy says
$OurNote = 'rykers-backup.txt'  # public: why, where the saves are from, and every file with its hash, so GO BACK can later prove that a backup is one of ours and whole
function Get-HalfName([string]$dst) {  # the date and time are enough, so the paths in it aren't longer than in the end
    $leaf = Split-Path -Leaf $dst; if ($leaf -match '^\d{4}-\d\d-\d\d \d{6}') { $leaf = $Matches[0] }
    Join-Path (Split-Path -Parent $dst) ($leaf + $Half)
}
function Test-HalfName([string]$name) {  # a half name: stamped, with one of the two exact endings the app and scripts give it
    $n = Split-Path -Leaf $name
    $suffix = if ($n.EndsWith($Half, [StringComparison]::OrdinalIgnoreCase)) { $Half } elseif ($n.EndsWith($OldHalf, [StringComparison]::OrdinalIgnoreCase)) { $OldHalf } else { return $false }
    $stem = $n.Substring(0, $n.Length - $suffix.Length)
    if ($stem.Length -lt 17 -or ($stem.Length -gt 17 -and $stem[17] -ne ' ')) { return $false }
    $t = [DateTime]::MinValue
    [DateTime]::TryParseExact($stem.Substring(0, 17), 'yyyy-MM-dd HHmmss', [Globalization.CultureInfo]::InvariantCulture, [Globalization.DateTimeStyles]::None, [ref]$t) -and $t.Year -gt 1 -and $t.Year -lt 9000
}
function Test-HalfMark([string]$dir) {  # a half copy we made: its mark inside, a plain file, not a link
    try {
        $d = Get-Item -LiteralPath $dir -Force -ErrorAction Stop
        if ($d -isnot [IO.DirectoryInfo] -or (Test-IsLink $d.FullName)) { return $false }
        $m = Join-Path $d.FullName $HalfNote
        if (-not (Test-Path -LiteralPath $m -PathType Leaf) -or (Test-IsLink $m)) { return $false }
        if ((Get-Item -LiteralPath $m -Force).Length -gt 64) { return $false }
        ([IO.File]::ReadAllText($m)).Trim() -eq $HalfMark
    } catch { return $false }
}
function Remove-HalfCopies([string]$root) {  # only our marked half copies with a stamped name; old ones without the mark stay
    if (-not $root -or (Test-IsLink $root) -or -not (Test-Path -LiteralPath $root -PathType Container)) { return }
    foreach ($d in Get-ChildItem -LiteralPath $root -Directory -Force -ErrorAction SilentlyContinue) {
        if (-not (Test-HalfName $d.Name) -or -not (Test-HalfMark $d.FullName)) { continue }
        try { Remove-Item -LiteralPath $d.FullName -Recurse -Force -Confirm:$false -ErrorAction Stop } catch { }
    }
}
function Complete-Copy([string]$from, [string]$to) {
    for ($i = 1; ; $i++) {  # a few times: OneDrive or a virus scanner may be reading in it
        try { [IO.Directory]::Move($from, $to); return } catch { if ($i -ge 20) { throw "The copy of your saves in $from is whole, but it couldn't get its name: another program is using it. Nothing was changed. Try again in a minute." }; Start-Sleep -Milliseconds 300 }
    }
}
function Copy-Checked([string]$src, [string]$dst) {  # a whole folder, read back and compared. Returns how many files
    if (Test-Path -LiteralPath $dst) { throw "$dst is there already. Wait a second and try again." }
    $h = Get-HalfName $dst; $n = Copy-Compared $src $h
    if ($n) {
        [IO.File]::WriteAllText((Join-Path $h $HalfNote), $HalfMark)
        Complete-Copy $h $dst
        try { [IO.File]::Delete((Join-Path $dst $HalfNote)) } catch { }
        $SavesCopied[$src] = $dst
    }
    $n
}
function Copy-Compared([string]$src, [string]$dst) {
    $is = Get-Tale $src
    if ($is.Count -eq 0) { return 0 }
    if (Test-Path -LiteralPath $dst) { throw "$dst is there already. Wait a second and try again." }
    Assert-Room $dst ((Get-ChildItem -LiteralPath $src -Recurse -File -Force | Measure-Object Length -Sum).Sum)
    New-Item -ItemType Directory -Force (Split-Path -Parent $dst) | Out-Null
    Copy-Item -LiteralPath $src -Destination $dst -Recurse -Force
    if (-not (Test-SameTale $is (Get-Tale $dst)) -or -not (Test-SameTale $is (Get-Tale $src))) { throw "The copy of your saves isn't complete, so I stopped here. Nothing was changed. Close the game and try again." }
    $is.Count
}
# public: GO BACK was cut off (the PC went off) while it put saves back. Between its two renames there is no folder "saves" at all, and the game would begin with none: the one
# from before gets its name again. Only renamed, nothing is deleted, and only when GO BACK's own half copy (saves.rykers-new) says that this is what happened
function Repair-Saves {
    foreach ($d in Get-DataFolders) { foreach ($id in @(Get-ChildItem -LiteralPath $d -Directory -ErrorAction SilentlyContinue)) {
        $saves = Join-Path $id.FullName 'saves'; if (-not (Test-Path -LiteralPath "$saves$New")) { continue }
        $was = @(Get-ChildItem -LiteralPath $id.FullName -Directory | Where-Object { $_.Name -match '\Asaves old \d{4}-\d\d-\d\d \d{6}\z' } | Sort-Object Name)
        try {
            if (-not (Test-Path -LiteralPath $saves) -and $was) { [IO.Directory]::Move($was[-1].FullName, $saves); Write-Host "Putting your saves back was cut off halfway the last time. Your saves from before that are in place again:`n  $saves" -ForegroundColor Yellow }
            [IO.Directory]::Move("$saves$New", (Join-Path $id.FullName "saves not finished $(Get-Stamp $id.FullName)"))
        } catch { throw "Putting your saves back was cut off halfway the last time, and another program is using their folder now. Nothing is lost. Don't start the game yet: close other programs and start this again.`n  $($id.FullName)" }
    } }
}
# Copies all saves to Documents\GTA6 save backups, reads the copy back and compares it. Returns how many files; stops with an error if one differs.
function Copy-Saves([string]$why, [switch]$Always) {
    Repair-Saves
    $root = Join-Path $Docs 'GTA6 save backups'; $to = Join-Path $root "$(Get-Stamp $root) $why"; $h = Get-HalfName $to; Remove-HalfCopies $root
    $from = New-Object Collections.ArrayList; $want = @{}
    foreach ($src in Get-SaveFolders) {
        $is = Get-Tale $src; if (-not $is.Count) { continue }
        $rel = Join-Path (Split-Path -Leaf (Split-Path -Parent $src)) 'saves'; if ($from | Where-Object { $_.rel -eq $rel }) { $rel = "other place $($from.Count + 1)\$rel" }
        foreach ($k in $is.Keys) { $want["$rel\$k"] = $is[$k] }
        $new = Get-ChildItem -LiteralPath $src -Recurse -File -Force | Sort-Object LastWriteTime | Select-Object -Last 1
        [void]$from.Add(@{ src = $src; rel = $rel; is = $is; text = "$src (the newest is of $($new.LastWriteTime.ToString('yyyy-MM-dd HH:mm')))" })
    }
    if (-not $from.Count) { return 0 }
    $all = @(Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^\d{4}-\d\d-\d\d \d{6} ' } | Sort-Object Name)
    $note = [string[]](@('rykers-backup=1', "why=$why") + @($from | ForEach-Object { "from=$($_.rel)|$($_.src)" }) + @($want.GetEnumerator() | Sort-Object Name | ForEach-Object { "$($_.Value)|$($_.Name)" }))
    $mine = if ($Always) { @() } else { @($all | Where-Object { $_.Name -like "* $why" -and -not (Test-HalfName $_.Name) }) }; $last = if ($mine) { $mine[-1].FullName } else { '' }; $same = $false
    if ($last) {  # public: only one made for the same reason, as GO BACK looks for the newest "before Rykers Mod"
        try { $there = Get-Tale $last; $there.Remove($OurNote); $there.Remove($HalfNote); $same = ([IO.File]::ReadAllLines((Join-Path $last $OurNote)) -join "`n") -ceq ($note -join "`n") -and (Test-SameTale $want $there) } catch { }
    }
    if ($same) { $to = $last } else {
        if (Test-Path -LiteralPath $to) { throw "$to is there already. Wait a second and try again." }
        New-Item -ItemType Directory -Force $h | Out-Null
        [IO.File]::WriteAllText((Join-Path $h $HalfNote), $HalfMark)
        foreach ($f in $from) { if ((Copy-Compared $f.src (Join-Path $h $f.rel)) -ne $f.is.Count) { throw "Your saves changed while they were copied, so I stopped here. Nothing was changed. Close the game and try again." } }
        [IO.File]::WriteAllLines((Join-Path $h $OurNote), $note)
        Complete-Copy $h $to
        try { [IO.File]::Delete((Join-Path $to $HalfNote)) } catch { }  # its mark goes: a half copy that never got its name keeps it
    }
    foreach ($f in $from) { $SavesCopied[$f.src] = Join-Path $to $f.rel }
    Remove-HalfCopies $root
    Write-Host "Your saves are copied and checked: $($want.Count) files in`n  $to" -ForegroundColor Green
    if ($same) { Write-Host '  (That copy is from before: nothing has changed since, so there is no new one.)' }
    foreach ($f in $from) { Write-Host "  They are from $($f.text)" }
    if ($from.Count -gt 1) { Write-Host 'There are saves in more than one place, and all of them were copied. Is the date of your last game among them? If not, your Vodka keeps its files somewhere else: copy them yourself first.' -ForegroundColor Yellow }
    if ($all.Count -ge 100) {
        $mb = (Get-ChildItem -LiteralPath $root -Recurse -File -Force -ErrorAction SilentlyContinue | Measure-Object Length -Sum).Sum / 1MB
        Write-Host ("There are {0} copies in $root by now ({1:n0} MB). You may delete old ones yourself; keep the newest few." -f $all.Count, $mb)
    }
    $want.Count
}
function Assert-SavesUntouched {  # once more at the end: what is there now against the copy from the beginning
    foreach ($src in $SavesCopied.Keys) {
        if (-not (Test-SameTale (Get-Tale $src) (Get-Tale $SavesCopied[$src]))) { throw "Your saves in $src are no longer what they were a moment ago. The game or another program wrote there. The copy from before is in $($SavesCopied[$src])" }
    }
}

# ---- Files into the mods folder: all of them or none ----
# Every new file is first put beside its place under another name, so a full disk shows before anything is changed. Then they change places by renaming, which
# needs no room and can be taken back. What was there before is kept in $before\files, and what was done in $before\changes.txt:
#   mods=<folder>, what=<words>, state=going | in | nothing changed | put back, then a line for each file: hash now|hash before|name ("-": no such file)
$New = '.rykers-new'; $Old = '.rykers-old'
function Remove-File([string]$at) {  # one of ours. Read only came along from a pack that was marked so, and Windows doesn't delete such a file
    if (-not (Test-Path -LiteralPath $at)) { return }
    if ([IO.File]::GetAttributes($at) -band 1) { [IO.File]::SetAttributes($at, 'Normal') }
    [IO.File]::Delete($at)
}
function Read-Changes([string]$folder) {
    if (Test-IsLink $folder) { return $null }
    $file = Join-Path $folder 'changes.txt'
    try { if (-not (Test-Path -LiteralPath $file)) { return $null }; $lines = [IO.File]::ReadAllLines($file) } catch { return $null }  # a note that can't be read now is left out, like the app does
    $c = @{ folder = $folder; mods = ''; what = ''; state = ''; files = New-Object Collections.ArrayList }
    foreach ($l in $lines) {
        if ($l -match '^(mods|what|state)=(.*)$') { $c[$Matches[1]] = $Matches[2] }
        elseif ($l -match '^([0-9A-F]+|-)\|([0-9A-F]+|-)\|(.+)$') { $now = $Matches[1]; $was = $Matches[2]; $rel = $Matches[3]; if (Test-SafeRel $rel) { [void]$c.files.Add(@{ now = $now; was = $was; rel = $rel }) } }
    }
    $c
}
function Write-Changes($c) {
    $l = @("mods=$($c.mods)", "what=$($c.what)", "state=$($c.state)") + @($c.files | ForEach-Object { "$($_.now)|$($_.was)|$($_.rel)" })
    $file = Join-Path $c.folder 'changes.txt'
    for ($i = 1; ; $i++) {  # a few times: OneDrive or a virus scanner may be reading the one from a moment ago
        try {
            [IO.File]::WriteAllLines("$file.new", [string[]]$l)
            if (Test-Path -LiteralPath $file) { [IO.File]::Replace("$file.new", $file, [NullString]::Value) } else { [IO.File]::Move("$file.new", $file) }
            return
        } catch { if ($i -ge 10) { throw }; Start-Sleep -Milliseconds 300 }
    }
}
function Get-Before([string]$root, [string]$mods) {  # what was done to this mods folder, the newest first
    $full = [IO.Path]::GetFullPath($mods).TrimEnd('\')
    @(Get-ChildItem -LiteralPath $root -Directory -ErrorAction SilentlyContinue | Where-Object { -not (Test-IsLink $_.FullName) } | Sort-Object Name -Descending | ForEach-Object { Read-Changes $_.FullName } | Where-Object { $_ -and $_.mods -eq $full })
}
function Undo-Changes($c) {  # after a mistake halfway, or when the PC went off halfway: exactly as before
    $root = [IO.Path]::GetFullPath($c.mods).TrimEnd('\')
    foreach ($f in $c.files) {
        if ($f.rel -match $KeepOut) { continue }  # Kerosene and ViceHook are never changed, not even by an old note
        $at = Get-PathInMods $root $f.rel; if (-not $at) { continue }
        if (Test-LinkInPath $root $f.rel) { throw "There is a link in the way of $($f.rel), so I stopped. Nothing was changed. Take that link away and try again." }
        if (Test-Path -LiteralPath "$at$Old") {
            Remove-File $at
            [IO.File]::Move("$at$Old", $at)
        } elseif ($f.was -eq '-' -and (Test-Path -LiteralPath $at) -and (Get-Hash $at) -eq $f.now) { Remove-File $at }
        try { Remove-File "$at$New" } catch { }  # does no harm, and Repair-Mods tries again
    }
    $c.state = 'nothing changed'
    Write-Changes $c
}
function Repair-Mods([string]$root, [string]$mods) {  # the last time didn't get to its end
    $script:PutRight = $false  # true: an INSTALL or update was undone here, so the version before it is back already
    $all = @(Get-Before $root $mods)
    foreach ($c in $all) {
        if ($c.state -ne 'going') { continue }
        Undo-Changes $c; Write-Host 'The last time was cut off halfway: that is put right now.' -ForegroundColor Yellow
        if ($c.what -notin $NotAnInstall) { $script:PutRight = $true }
    }
    foreach ($c in $all) {  # only tidying: what can't be deleted now may stay until the next time
        $rt = [IO.Path]::GetFullPath($c.mods).TrimEnd('\')
        foreach ($f in $c.files) {
            if ($f.rel -match $KeepOut) { continue }
            $at = Get-PathInMods $rt $f.rel; if (-not $at -or (Test-LinkInPath $rt $f.rel)) { continue }
            foreach ($x in $New, $Old) { if ($x -eq $New -or $c.state -eq 'in') { try { Remove-File "$at$x" } catch { } } }
        }
    }
}
# $plan: a list of @{ from = a file, or empty to take it out; rel = its name in the mods folder }. Returns how many files changed.
function Install-Files($plan, [string]$mods, [string]$root, [string]$what) {
    $mods = [IO.Path]::GetFullPath($mods).TrimEnd('\')
    if (Test-IsLink $root) { throw "The folder $root is a link to another place, so I put nothing there. Nothing was changed. Take that link away and try again." }
    $c = @{ folder = Join-Path $root "$(Get-Stamp $root) $what"; mods = $mods; what = $what; state = 'going'; files = New-Object Collections.ArrayList }
    $from = @{}; $newBytes = 0; $oldBytes = 0; $data = @(Get-DataFolders); $linkCache = @{}
    foreach ($p in $plan) {
        if ($KeepOut -and $p.rel -match $KeepOut) { Write-Host "$($p.rel) stays as it is: it belongs to Kerosene."; continue }  # public: never put in, changed or taken out here
        $at = Get-PathInMods $mods $p.rel
        if (-not $at) { throw "There is a name in these files that I don't trust, so I stopped. Nothing was changed." }
        if (Test-LinkInPath $mods $p.rel $linkCache) { throw "The folder for $($p.rel) is a link to another place, so I put nothing there. Nothing was changed. Take that link away and try again." }
        $parent = Split-Path -Parent $at
        foreach ($d in $data) { if ($d -and (Test-Path -LiteralPath $d -ErrorAction SilentlyContinue) -and (Test-Under $parent $d)) { throw "The folder $(Split-Path -Leaf $parent) is a link that leads into your saves, so I put nothing there. Nothing was changed. Take that link away and try again." } }
        $there = Test-Path -LiteralPath $at
        $now = if ($p.from) { Get-Hash $p.from } else { '-' }
        $was = if ($there) { Get-Hash $at } else { '-' }
        if ($now -eq $was) { continue }
        [void]$c.files.Add(@{ now = $now; was = $was; rel = $p.rel }); $from[$p.rel] = $p.from
        if ($p.from) { $newBytes += (Get-Item -LiteralPath $p.from -Force).Length }
        if ($there) { $oldBytes += (Get-Item -LiteralPath $at -Force).Length }
    }
    if ($c.files.Count -eq 0) { return 0 }
    if (@($c.files | Where-Object { $_.rel -like 'Rykers\mounter\*' })) { Stop-MapMaker $mods }
    Assert-Room $mods $newBytes; Assert-Room $root ($newBytes + $oldBytes)
    foreach ($f in $c.files) {  # none from another time may lie there: undoing would take it for the one from now
        try { Remove-File ((Get-PathInMods $mods $f.rel) + $Old) } catch { throw "$($f.rel)$Old is left from last time and can't be deleted: another program is using it. Nothing was changed. Close the game and try again." }
    }
    if (Test-Path -LiteralPath $c.folder) { throw "$($c.folder) is there already. Wait a second and try again." }
    New-Item -ItemType Directory -Force $mods, (Join-Path $c.folder 'files') | Out-Null
    foreach ($f in $c.files) {
        if ($f.was -eq '-') { continue }
        $keep = Join-Path (Join-Path $c.folder 'files') $f.rel
        New-Item -ItemType Directory -Force (Split-Path -Parent $keep) | Out-Null
        [IO.File]::Copy((Get-PathInMods $mods $f.rel), $keep); [IO.File]::SetAttributes($keep, 'Normal')
        if ((Get-Hash $keep) -ne $f.was) { throw "The old $($f.rel) couldn't be kept, so I stopped here. Nothing was changed." }
    }
    Write-Changes $c
    try {
        foreach ($f in $c.files) {
            if ($f.now -eq '-') { continue }
            $at = Get-PathInMods $mods $f.rel
            New-Item -ItemType Directory -Force (Split-Path -Parent $at) | Out-Null
            Remove-File "$at$New"
            [IO.File]::Copy($from[$f.rel], "$at$New"); [IO.File]::SetAttributes("$at$New", 'Normal')  # a read only one could never be renewed or taken out again
            if ((Get-Hash "$at$New") -ne $f.now) { throw "$($f.rel) wasn't copied properly." }
        }
        if (Test-GameRuns) { throw 'The game was started meanwhile.' }
        foreach ($f in $c.files) {
            $at = Get-PathInMods $mods $f.rel
            try {
                if ($f.was -ne '-') { [IO.File]::Move($at, "$at$Old") }
                if ($f.now -ne '-') { [IO.File]::Move("$at$New", $at) }
            } catch { throw "$($f.rel) can't be changed. Is the game, or another program, still using it?" }
        }
        foreach ($f in $c.files) {
            $at = Get-PathInMods $mods $f.rel
            if ($f.now -ne $(if (Test-Path -LiteralPath $at) { Get-Hash $at } else { '-' })) { throw "$($f.rel) isn't what it should be." }
        }
        $c.state = 'in'  # first this, then the old ones beside the new go: cut off in between, nothing is half
        try { Write-Changes $c } catch { throw "The note in $($c.folder) can't be written. Is another program using it?" }
    } catch {
        $why = $_.Exception.Message
        # with the files back, a note that can't be written changes nothing: undoing the same once more does no harm
        try { Undo-Changes $c } catch { if ($c.state -ne 'nothing changed') { throw "$why`nNot everything could be put back. Close the game and start INSTALL again: it puts that right first." } }
        throw "$why`nEverything is as it was before. Close the game and try again."
    }
    foreach ($f in $c.files) { try { Remove-File ((Get-PathInMods $mods $f.rel) + $Old) } catch { } }
    $script:KeptIn = $c.folder
    $c.files.Count
}
# The version before this one again: what was replaced comes back, what was new goes. What is there now is kept as well. Returns how many files changed.
# With $folder (one of those in $root, its name is enough) everything that was put in since then is undone as well, in one go: else it would be a mixture.
function Undo-Install([string]$mods, [string]$root, [string]$folder) {
    $all = @(Get-Before $root $mods | Where-Object { $_.state -eq 'in' -and $_.what -notin $NotAnInstall })
    $k = 0
    if ($folder) {
        if (-not [IO.Path]::IsPathRooted($folder)) { $folder = Join-Path $root $folder }
        $k = [Array]::IndexOf(@($all | ForEach-Object { $_.folder.ToLowerInvariant() }), [IO.Path]::GetFullPath($folder).TrimEnd('\').ToLowerInvariant())
    }
    if (-not $all -or $k -lt 0) { throw "There is nothing to put back for $mods" }
    $undo = @($all[0..$k]); $plan = [ordered]@{}  # from the newest down: for a file in more than one of them the oldest counts
    foreach ($c in $undo) { foreach ($f in $c.files) { if (-not (Test-SafeRel $f.rel)) { continue }; $plan[$f.rel] = @{ rel = $f.rel; was = $f.was; folder = $c.folder; from = $(if ($f.was -ne '-') { Join-Path (Join-Path $c.folder 'files') $f.rel } else { '' }) } } }
    foreach ($p in $plan.Values) { if ($p.rel -notmatch $KeepOut -and $p.from -and (Get-Hash $p.from) -ne $p.was) { throw "The kept $($p.rel) in $($p.folder) was changed, so I stopped here. Nothing was changed." } }
    $n = Install-Files @($plan.Values) $mods $root $PutBack
    foreach ($c in $undo) {
        $c.state = 'put back'
        try { Write-Changes $c } catch {  # it is back all the same. With only one, doing it once more would change nothing
            if ($k) { Write-Host "The files are back, but the note in $($c.folder) still says 'state=in'. Change that to 'state=put back' before you put anything back again." -ForegroundColor Yellow }
        }
    }
    $n
}
$PutBack = 'before putting back'
# What isn't an INSTALL to take back. The player's own dupes and lists that the app brought along from another mods folder are never taken out again
$NotAnInstall = $PutBack, 'before bringing your own things along', 'before renewing the folder of the mod'
# What an older version of ours left that this one doesn't have any more, as a plan for Install-Files: the old file for the clothes (RykersOutfits.asi took its place, and two
# of them would both dress people), the .dll that came with it, map mounter scripts that are gone, and what isn't ours in its Python's folder (Sandbox
# starts no Python with strange parts in it). Kept like everything else, so GO BACK brings them back
function Get-Outdated([string]$from, [string]$mods) {
    foreach ($f in 'Fursuit.asi', 'FursuitTextures.dll') {
        $at = Join-Path $mods $f
        if (-not (Test-Path -LiteralPath $at -PathType Leaf) -or (Test-Path -LiteralPath (Join-Path $from $f))) { continue }
        if ((Get-Hash $at).StartsWith('7A1CD9EF5D1BB5A5') -or [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($at)).Contains('Rykers')) { @{ rel = $f; from = '' } }  # the hash: 0.9.0's FursuitTextures.dll, which has no name in it
    }
    $m = Join-Path $mods 'Rykers\mounter'
    if ((Test-Path -LiteralPath $m) -and -not (Test-LinkInPath $mods 'Rykers\mounter')) {
        $n = (Get-Item -LiteralPath $mods -Force).FullName.TrimEnd('\').Length + 1
        foreach ($f in Get-FilesNoLinks $m) { $rel = $f.FullName.Substring($n)
            if ($f.Extension -ne '.py' -and -not ($rel -like 'Rykers\mounter\python\*' -and $f.Extension -in '.pyd', '.dll', '.exe', '.pth', '._pth')) { continue }; if (-not (Test-Path -LiteralPath (Join-Path $from $rel))) { @{ rel = $rel; from = '' } } }
    }
}
function Clear-EmptyFolders([string]$mods) {  # only ours, only empty ones: the map mounter has folders in folders
    $at = Join-Path $mods 'Rykers'; if (-not (Test-Path -LiteralPath $at)) { return }
    if (Test-LinkInPath $mods 'Rykers') { return }
    $all = @(Get-DirsNoLinks $at | Sort-Object { $_.FullName.Length } -Descending) + (Get-Item -LiteralPath $at -Force)
    foreach ($d in $all) { if (-not (Test-IsLink $d.FullName)) { try { [IO.Directory]::Delete($d.FullName) } catch { } } }  # Delete takes no folder that has something in it
}
