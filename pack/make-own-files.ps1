# make-own-files.ps1 -Mounter <the joined map mounter> -Film <folder with background.mp4 and still.jpg> [-Drawer RykersMapDraw.dll] [-Icons <folder with the menu's pictures>]: writes own-files.txt, the path in the pack and the
# SHA-256 of every file that goes into a public pack by exactly that. Run it only after somebody looked at what changed: from then on the check trusts these files.
# From the mounter: its .py files, README.txt and goldmount\steps.txt. Never its tests, tools, logs, lists, or anything it made. And its small Python (python\,
# made by the mounter's runtime\make-runtime.py from python.org's and numpy's downloads): exactly what its files.txt lists, each with the SHA-256 it has there. It stops at a file that looks like more than a script.
param([Parameter(Mandatory)][string]$Mounter, [Parameter(Mandatory)][string]$Film, [string]$Drawer, [string]$Icons, [string]$Out)  # empty: own-files.txt beside this script
if (-not $Out) { $Out = Join-Path $PSScriptRoot 'own-files.txt' }
$ErrorActionPreference = 'Stop'; . (Join-Path $PSScriptRoot 'refuse-rules.ps1')
$Mounter = (Get-Item -LiteralPath $Mounter).FullName.TrimEnd('\'); $l = New-Object Collections.ArrayList
function Add-One([string]$k, [string]$file) { [void]$l.Add("$((Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash) $k") }
foreach ($k in 'background.mp4', 'still.jpg') { Add-One "files\$k" (Join-Path $Film $k) }
$n = 0
foreach ($f in Get-ChildItem -LiteralPath $Mounter -Recurse -File | Sort-Object FullName) {
    $rel = $f.FullName.Substring($Mounter.Length + 1)
    if ($rel -match '^(\.git|tests?|runtime|python|t|out)\\|(^|\\)(__pycache__|logs)\\|^join_gold\.py$' -or $rel -notmatch '\.py$|^README\.txt$|^goldmount\\steps\.txt$') { continue }
    $t = [IO.File]::ReadAllText($f.FullName)
    if ($f.Length -gt 400KB -or $t.Contains([string][char]0) -or $t -match '[A-Za-z0-9+/]{400,}' -or $t -match '(?i)C:\\+Users\\') { throw "$rel is no plain script of ours: a big or binary one, a long run of letters in it, or a folder of this PC" }
    Add-One "$Put\Rykers\mounter\$rel" $f.FullName; $n++
}
$py = Join-Path $Mounter 'python'; if (-not (Test-Path -LiteralPath "$py\files.txt")) { throw "$py isn't there: make it with runtime\make-runtime.py first" }
$p = 0; $has = @{ 'files.txt' = 1 }
foreach ($x in [IO.File]::ReadAllLines("$py\files.txt") | Select-Object -Skip 1) {
    if ($x -notmatch '^([0-9a-f]{64}) (\d+) ([^\\/:.][^/:]*)$' -or $x -match '\.\.') { throw "a line of python\files.txt can't be read: $x" }
    $rel = $Matches[3]; $is = $Matches[1]; $f = Join-Path $py $rel; if (-not (Test-Path -LiteralPath $f) -or (Get-FileHash -LiteralPath $f).Hash -ne $is) { throw "python\$rel isn't the file its list names" }
    Add-One "$Put\Rykers\mounter\python\$rel" $f; $has[$rel] = 1; $p++
}
Add-One "$Put\Rykers\mounter\python\files.txt" "$py\files.txt"
$more = @(Get-ChildItem -LiteralPath $py -Recurse -File -Force | ForEach-Object { $_.FullName.Substring($py.Length + 1) } | Where-Object { -not $has[$_] -and $_ -notmatch '\.pyc$' }); if ($more) { throw "python\ has files its list doesn't name: $($more -join ', ')" }
if ($Drawer) { Add-One "$Put\RykersMapDraw.dll" $Drawer } else { [void]$l.Add("slot $Put\RykersMapDraw.dll") }
$i = 0; if ($Icons) { foreach ($f in Get-ChildItem -LiteralPath $Icons -File | Sort-Object Name) {  # only things the public menu lists by itself: whoever makes that folder leaves the rest out
    $why = if ($f.Name -cnotmatch "\A$IconName\z" -or $f.Name -like '52594B45*') { 'its name' } else { Test-IconPng ([IO.File]::ReadAllBytes($f.FullName)) }; if ($why) { throw "$($f.Name) is no picture for the menu: $why" }
    Add-One "$Put\Rykers\icons\$($f.Name)" $f.FullName; $i++ } }
[IO.File]::WriteAllLines($Out, [string[]](@('# own-files.txt: SHA-256 and path of what goes into a public pack by exactly that (make-own-files.ps1). "slot": may come later, isn''t there yet.') + $l), (New-Object Text.UTF8Encoding $false))
"$n files of the mounter, $p of its Python, the app's film and photo, $i pictures of the menu, the map drawer: $(if ($Drawer) { 'in' } else { 'an empty slot' }). Written: $Out"
