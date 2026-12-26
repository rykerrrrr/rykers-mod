# More rules for check-public-pack.ps1, from the check of the launch join. A file of its own, so that it joins easily: one call in check-public-pack.ps1.
# Every rule here has a planted pack in test-public-pack.ps1 (its name begins with "a stranger: "): all of these went through before.
$StrangerSaveLock = 'F07C164AF126C81A8656FD2115457BAF8571DFF9E99FCE512EBC04D8EBBA0D6B'  # the save lock that was tried on real saves. Another one: only after another save test
$StrangerGpl = '3972DC9744F6499F0F9B2DBF76696F2AE7AD8AF9B23DDE66D6AF86C9DFB36986'       # the whole GPL 3 text, with LF line ends
$StrangerTexts = @(  # id, pattern, what it is, files it doesn't count for. One line of a text at a time
    @('slogan', '(?i)\bhard rule\b|anti-?cheat', 'talk about online or anti-cheat, or our own notes'),
    @('promise', "(?i)^(?!.*(\bnot\b|n't\b|\bnever\b|\bexperimental\b|\bonly\b)).*\b(works?|runs?|tested|fine|supports?|supported)\b.*\b(AMD|Radeon|Intel Arc)\b", 'a promise that nobody has tested'),
    @('promise', "(?i)\b(100 ?%|completely|totally) safe\b|\b(can't|cannot|never|won't) (be |get )(banned|hacked)\b|\bvirus[- ]free\b", 'a promise that nobody can keep'),
    @('promise', "(?i)^(?!.*(n't\b|\bnever\b|\bno need\b|\bnot\b)).*\b(turn|switch|shut)(ing)? (off|down)\b.*\b(defender|antivirus|anti-virus|smartscreen|firewall|virus (scanner|protection))\b", 'advice to switch protection off'),
    @('promise', "(?i)^(?!.*(n't\b|\bnever\b|\bno need\b|\bnot\b)).*\b(disable|exclude|whitelist|turn (defender|antivirus|smartscreen|the firewall) off)\b.*\b(defender|antivirus|anti-virus|smartscreen|firewall|off)\b", 'advice to switch protection off'),
    @('notyet', '(?i)\bgame ?modes?\b|\bscripted addons?\b|\blua\b|\bluau\b|\bsuits?\b', 'scripted addons, game modes or a suit: none of them is in this version', '^files\\[^\\]+\.ps1$'),
    @('savewords', '(?i)\bbottom (auto)?(save|slot)', 'the bottom save: in the game''s list that is the oldest one. The newest is at the top'),
    @('paths', '(?<![\\\w)\]])\\\\(?![.?]\\)[A-Za-z0-9][A-Za-z0-9-]+\\[A-Za-z0-9$]', "a folder on somebody's network"),
    @('ips', '(?i)(?<![0-9a-f:])(?!2001:0?db8:)[23][0-9a-f]{3}(:[0-9a-f]{1,4}){7}(?![0-9a-f:])|(?<![0-9a-f:])(?!2001:0?db8:)[23][0-9a-f]{3}:([0-9a-f]{1,4}:){1,6}(:[0-9a-f]{1,4})+(?![0-9a-f:])', 'a public IPv6 address'))
$StrangerSay = [ordered]@{ slogan = 'no talk about online, bans or anti-cheat'; promise = 'no promise that nobody tested, no advice against Windows'' protection'; notyet = 'nothing about scripted addons, game modes or suits'
    paths = 'no folder on a network'; savewords = 'the way back is by the newest save, at the top of the list, never "the bottom save"'; ips = 'no public IPv6 address'; hosts = 'no web address with any ending but the allowed ones'; scripts = 'no mounter script reaches the internet or writes the registry'; parts = 'no script engine in Sandbox.asi'
    appfiles = 'the app knows every program of this pack'; licence = 'the licence is whole'; savelock = 'the save lock is the one that was tried on real saves'; zip = 'no note on a file in the zip' }
function Test-Stranger($rel, $class, $okHosts, [string]$zip) {  # returns lines "id|what"
    $latin = [Text.Encoding]::GetEncoding(28591); $mods = $Put; $appIs = $Looks.signed.app, $Looks.unsigned.app | Where-Object { $rel[$_] } | Select-Object -First 1
    foreach ($k in ($rel.Keys | Sort-Object)) {
        if ($class[$k] -in 'film', 'python', 'icon' -or $k -match '^files\\(pack|tested)\.signed$') { continue }
        $b = [IO.File]::ReadAllBytes($rel[$k].FullName); $s = $latin.GetString($b)
        $views = @($s); if ($k -match '\.(exe|dll|asi)$') { $views += [Text.Encoding]::Unicode.GetString($b); if ($b.Length -gt 1) { $views += [Text.Encoding]::Unicode.GetString($b, 1, $b.Length - 1) } }
        foreach ($v in $views) { foreach ($m in [regex]::Matches($v, '(?i)(?<=\b(https?|ftp)://)[a-z0-9][a-z0-9.-]*\.[a-z][a-z0-9-]+')) { $h = $m.Value.ToLowerInvariant(); if (-not @($okHosts + 'schemas.microsoft.com' + $script:okIn[$k] | Where-Object { $_ -and ($h -eq $_ -or $h.EndsWith(".$_")) })) { "hosts|$k ($h)" } } }
        if ($k -match '\.(txt|md|ps1|cmd)$' -and $k -notmatch '(^|\\)(props|COPYING)(\.txt)?$' -and $class[$k] -ne 'mounter') {
            $n = 0; foreach ($l in $s -split "`r?`n") { $n++; foreach ($r in $StrangerTexts) { if ($r[3] -and $k -match $r[3]) { continue }; if ($l -match $r[1]) { "$($r[0])|$k line $n ($($r[2]))" } } }
        }
        if ($class[$k] -eq 'mounter' -and $k -like '*.py' -and $s -match '(?m)^[^#\r\n]*\b(import|from)\s+([\w., ]*[ ,])?(urllib|socket|http|requests|ftplib|smtplib|ssl|asyncio|webbrowser|xmlrpc|telnetlib)\b|\bwinreg\.(Set|Create|Delete|Save|Load)|\b(CreateKey|SetValue|DeleteKey|DeleteValue)(Ex)?\(') { "scripts|$k ($($Matches[0].Trim()))" }
        if ($k -eq "$mods\Sandbox.asi" -or $k -eq $appIs) { foreach ($v in $views) { if ($v -match '(?i)\bbottom (auto)?(save|slot)') { "savewords|$k (the bottom save: the newest is at the top)" } } }
        if ($k -eq "$mods\Sandbox.asi" -and $s -cmatch 'attempt to perform arithmetic') { "parts|$k (a script engine)" }
    }
    if ($appIs) { $app = [Text.Encoding]::Unicode; $b = [IO.File]::ReadAllBytes($rel[$appIs].FullName); $all = $app.GetString($b) + $(if ($b.Length -gt 1) { "`n" + $app.GetString($b, 1, $b.Length - 1) } else { '' })
        foreach ($k in $rel.Keys | Where-Object { $_ -match '^files\\PUT THESE IN YOUR MODS FOLDER\\[^\\]+\.(asi|dll)$' } | Sort-Object) { $f = Split-Path $k -Leaf; if ($all.IndexOf($f, [StringComparison]::OrdinalIgnoreCase) -lt 0) { "appfiles|The app doesn't know $f, so it can't install this pack" } } }
    foreach ($k in 'files\COPYING', "$mods\Rykers\COPYING.txt") { if ($rel[$k]) { $h = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($latin.GetBytes($latin.GetString([IO.File]::ReadAllBytes($rel[$k].FullName)).Replace("`r", '')))).Replace('-', ''); if ($h -ne $StrangerGpl) { "licence|$k isn't the whole GPL 3 text" } } }
    if ($rel['files\CREDITS.md']) { $c = [IO.File]::ReadAllText($rel['files\CREDITS.md'].FullName); $own = @('Copyright (c) 2026 ACDevkit and the Kerosene contributors', 'Copyright (c) 2026 Ethan Aldrich'); if ($rel["$mods\RykersMapDraw.dll"]) { $own += 'Copyright (c) Microsoft Corporation' }  # MIT: both go along with every copy
        if ($c -notmatch 'Permission is hereby granted, free of charge[\s\S]+OTHER DEALINGS IN THE\s+SOFTWARE\.' -or @($own | Where-Object { -not $c.Contains($_) })) { "licence|files\CREDITS.md lacks the MIT licence or a name in it" } }
    $k = "$mods\SandboxSaves.dll"; if ($rel[$k] -and $rel['files\SAVES.md'] -and $rel['files\KNOWN-ISSUES.md']) {  # an older lock knows only larp\data: the texts have to say so, and only then
        $new = $latin.GetString([IO.File]::ReadAllBytes($rel[$k].FullName)).Contains("SandboxStory"); foreach ($t in 'files\SAVES.md', 'files\KNOWN-ISSUES.md') { if ([IO.File]::ReadAllText($rel[$t].FullName) -match "can lock only the usual one|start yet if your saves aren't in Vodka's usual folder" -eq $new) { "savelock|$t doesn't fit the save lock in the pack" } } }
    $k = "$mods\SandboxSaves.dll"; if ($rel[$k] -and (Get-FileHash -LiteralPath $rel[$k].FullName).Hash -notin $StrangerSaveLock) { "savelock|$k isn't the proven one" }
    $b = [IO.File]::ReadAllBytes($zip); $e = $b.Length - 22; if ($e -lt 0 -or [BitConverter]::ToUInt32($b, $e) -ne 0x06054B50) { 'zip|the end of its list is not where it should be (a note)'; return }
    $at = [long][BitConverter]::ToUInt32($b, $e + 16); for ($i = [BitConverter]::ToUInt16($b, $e + 10); $i -gt 0 -and $at + 46 -le $b.Length; $i--) { $name = [BitConverter]::ToUInt16($b, $at + 28); $extra = [BitConverter]::ToUInt16($b, $at + 30); $note = [BitConverter]::ToUInt16($b, $at + 32)
        if ($note) { "zip|a note is written on $($latin.GetString($b, $at + 46, $name))" }; $at += 46 + $name + $extra + $note }
}
