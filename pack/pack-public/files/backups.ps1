# Putting saves back from a backup, for GO BACK, and only when the player asks for it. Only from our own backups: a folder right in
# Documents\GTA6 save backups with the rykers-backup.txt that INSTALL, PLAY, GO BACK or COPY MY SAVES wrote, and every file in it still exactly as listed there.
# The way SAVES.md says to do it by hand: the saves there now are first copied and checked, then their folder is only renamed ("saves old <date time>"), never deleted.
function Get-BackupRoot { Join-Path $Docs 'GTA6 save backups' }
function Read-OurBackup([string]$folder) {  # @{ folder; why; files = rel -> hash } when it is one of ours and whole; else a string that says why not
    $root = [IO.Path]::GetFullPath((Get-BackupRoot)).TrimEnd('\')
    if (-not (Test-Path -LiteralPath $folder -PathType Container)) { return 'there is no such folder' }
    $item = Get-Item -LiteralPath $folder -Force; $folder = $item.FullName.TrimEnd('\')
    if ((Split-Path -Parent $folder) -ne $root) { return "it isn't right in $root" }
    if (Test-IsLink $folder) { return 'it is a link to somewhere else' }
    if ($item.Name -and (Test-HalfName $item.Name)) { return 'it is not finished' }
    $note = Join-Path $folder 'rykers-backup.txt'
    if (-not (Test-Path -LiteralPath $note -PathType Leaf)) { return 'it has no rykers-backup.txt, so Rykers Mod did not make it' }
    try { $l = [IO.File]::ReadAllLines($note) } catch { return 'its rykers-backup.txt cannot be read' }
    if ($l.Count -lt 3 -or $l[0] -ne 'rykers-backup=1' -or $l[1] -notmatch '^why=(.*)$') { return 'its rykers-backup.txt is not ours' }
    $b = @{ folder = $folder; why = $Matches[1]; files = @{}; from = @{} }
    foreach ($x in $l[2..($l.Count - 1)]) {
        if ($x -match '^from=((?:other place \d+\\)?[0-9A-Za-z_.~-]+\\saves)\|(.+)$') { $b.from[$Matches[1]] = $Matches[2]; continue }
        if ($x -notmatch '^([0-9A-F]{64})\|((?:other place \d+\\)?[0-9A-Za-z_.~ -]+\\saves\\[^:*?"<>|]+)$' -or $Matches[2] -match '(^|\\)\.\.(\\|$)') { return 'its rykers-backup.txt has a line that is not ours' }
        $b.files[$Matches[2]] = $Matches[1]
    }
    $now = Get-Tale $folder; $now.Remove('rykers-backup.txt'); $now.Remove($HalfNote)
    if (-not (Test-SameTale $now $b.files)) { return 'its files are not what rykers-backup.txt says (changed, missing or added since)' }
    $b
}
function Get-OurBackups([string]$why) {  # the newest first
    @(Get-ChildItem -LiteralPath (Get-BackupRoot) -Directory -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '^\d{4}-\d\d-\d\d \d{6} ' -and -not (Test-HalfName $_.Name) } | Sort-Object Name -Descending |
        ForEach-Object { Read-OurBackup $_.FullName } | Where-Object { $_ -is [hashtable] -and (-not $why -or $_.why -eq $why) })
}
# Puts the saves in $folder back. Returns how many files. Stops, with everything as it was, when anything isn't right.
function Restore-Saves([string]$folder) {
    if (Test-GameRuns) { throw 'The game is running. Close it, then try again.' }
    $b = Read-OurBackup $folder
    if ($b -isnot [hashtable]) { throw "I don't put saves back from $folder`: $b. Nothing was changed." }
    $rels = @($b.files.Keys | ForEach-Object { $_ -replace '^((?:other place \d+\\)?[^\\]+\\saves)\\.*$', '$1' } | Sort-Object -Unique)
    if (-not $rels) { throw "There are no saves in $folder. Nothing was changed." }
    $where = @{}  # each goes back to where it is from, and only if that is a place where Vodka keeps saves on this PC now: the list is only a text file
    foreach ($rel in $rels) {
        $id = Split-Path -Leaf (Split-Path -Parent $rel); $where[$rel] = if ($b.from[$rel]) { $b.from[$rel] } else { Join-Path (Join-Path $Larp 'data') "$id\saves" }
        if (-not @(Get-DataFolders | Where-Object { (Join-Path $_ "$id\saves") -eq $where[$rel] })) { throw "The saves in this backup are from $($where[$rel]), and Vodka doesn't look there now. If you want them, copy them back by hand as SAVES.md says. Nothing was changed." }
    }
    $null = Copy-Saves 'before putting saves back'  # what is there now, copied and checked first: putting back can be undone with this one
    $done = @(); $n = 0
    try {
        foreach ($rel in $rels) {
            $saves = $where[$rel]; $data = Split-Path -Parent $saves
            $s = @{ saves = $saves; new = "$saves$New"; old = Join-Path $data "saves old $(Get-Stamp $data)"; moved = $false; swapped = $false }
            $want = @{}; foreach ($k in $b.files.Keys) { if ($k.StartsWith("$rel\")) { $want[$k.Substring($rel.Length + 1)] = $b.files[$k] } }
            if (Test-Path -LiteralPath $s.new) { throw "$($s.new) is left from another time. Move it away, then try again." }
            if (Test-Path -LiteralPath $s.old) { throw "$($s.old) is there already. Wait a second and try again." }
            Assert-Room $data ((Get-ChildItem -LiteralPath (Join-Path $b.folder $rel) -Recurse -File -Force | Measure-Object Length -Sum).Sum)
            New-Item -ItemType Directory -Force $data | Out-Null
            $done += $s  # from here on, a mistake takes this one back as well
            Copy-Item -LiteralPath (Join-Path $b.folder $rel) -Destination $s.new -Recurse -Force
            if (-not (Test-SameTale (Get-Tale $s.new) $want)) { throw "The copy of the backup in $($s.new) isn't complete." }
            if (Test-GameRuns) { throw 'The game was started meanwhile.' }
            if (Test-Path -LiteralPath $saves) { [IO.Directory]::Move($saves, $s.old); $s.moved = $true }
            [IO.Directory]::Move($s.new, $saves); $s.swapped = $true
            if (-not (Test-SameTale (Get-Tale $saves) $want)) { throw "$saves isn't what the backup is." }
            $n += $want.Count
        }
    } catch {
        $why = $_.Exception.Message
        foreach ($s in $done) {  # back as it was: the saves folder from before gets its name again. Only our own new copy is deleted
            try {
                if ($s.swapped) { [IO.Directory]::Move($s.saves, $s.new); $s.swapped = $false }
                if ($s.moved) { [IO.Directory]::Move($s.old, $s.saves); $s.moved = $false }
                if (Test-Path -LiteralPath $s.new) { Remove-Item -LiteralPath $s.new -Recurse -Force -Confirm:$false }
            } catch { throw "$why`nNot everything could be put back by itself. Your saves from before are in $(if ($s.moved) { $s.old } else { $s.saves }), and copied in $($SavesCopied.Values -join ', '). Copy them back by hand as SAVES.md says." }
        }
        throw "$why`nYour saves are as they were before."
    }
    $n
}
