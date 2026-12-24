# Puts Rykers Mod into Vodka's mods folder, or a newer version over an older one. First: Kerosene must be there (it is not in this pack), then the saves are copied
# and the copy is checked; without that nothing else happens. Either everything goes in or nothing does (common.ps1), and GO BACK puts back what was there before.
param([string]$Mods, [string]$Larp, [string]$Docs, [string]$Launcher, [string[]]$Game, [long]$NeedFree, [switch]$Yes, [switch]$AnyKerosene)
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'kerosene.ps1')
function Write-Big([string[]]$rows, [string]$words, [string]$colour) {  # big letters, so nobody has to read the lines above to know how it went. The words once more in plain letters, for who can't see the picture
    Write-Host ''; foreach ($r in $rows) { Write-Host "   $r" -ForegroundColor $colour }; Write-Host "`n   $words`n" -ForegroundColor $colour
    try { while ([Console]::KeyAvailable) { $null = [Console]::ReadKey($true) } } catch { }  # keys pressed while it worked must not close the window now
}
$Worked = '#### #####   #   #  ###  ####  #   # ##### ####  #', ' ##    #     #   # #   # #   # #  #  #     #   # #', ' ##    #     # # # #   # ####  ###   ####  #   # #', ' ##    #     ## ## #   # #  #  #  #  #     #   #', '####   #     #   #  ###  #   # #   # ##### ####  #'
try {
    $from = Join-Path $PSScriptRoot 'PUT THESE IN YOUR MODS FOLDER'
    foreach ($f in 'Sandbox.asi', 'SandboxSaves.dll', 'SandboxInput.dll', 'RykersOutfits.asi', 'Rykers\version.txt', 'Rykers\mounter\README.txt') {
        if (-not (Test-Path -LiteralPath (Join-Path $from $f))) { throw "The mod files are missing ($f). Unzip the whole zip first (right-click it, Extract All), then start INSTALL from the unzipped folder." }
    }
    if (Test-GameRuns) { throw 'The game is running. Save, close it, then start INSTALL again.' }
    if ($Mods) { $Mods = Get-ModsFolder $Mods }  # vodka.exe was dragged onto INSTALL: it looks for mods beside itself
    if (-not $Mods) {
        if (-not (Test-Path -LiteralPath $Larp)) { throw "I can't find Vodka's folder ($Larp). Start the game once with Vodka, close it and try again. Or drag your mods folder onto INSTALL." }
        $Mods = Join-Path $Larp 'mods'
        if (-not $Launcher) { $Launcher = Join-Path $env:LOCALAPPDATA 'AmericasLauncher' }
        if (-not (Test-Path -LiteralPath $Mods) -and -not (Test-Path -LiteralPath $Launcher)) { throw "I can't find your mods folder. Vodka may look for mods beside itself: find your vodka.exe and drag it onto 1 INSTALL Rykers Mod." }
    }
    $null = Assert-Kerosene $Mods -Yes:$AnyKerosene  # before anything is copied or changed
    $kept = Join-Path $Docs 'GTA6 mod backups'
    Repair-Mods $kept $Mods
    if (-not (Copy-Saves 'before Rykers Mod')) {
        Write-Host "I found no saves in $(@(Get-DataFolders) -join ' or ')." -ForegroundColor Yellow
        Write-Host "That is fine if you haven't played with Vodka yet. If you HAVE saves, close this window and copy them yourself first."
        if (-not $Yes -and (Read-Host 'Type YES to go on without a copy') -ne 'YES') { throw 'Stopped. Nothing was changed.' }
    }
    $plan = foreach ($f in Get-ChildItem -LiteralPath $from -Recurse -File) {
        $rel = $f.FullName.Substring($from.Length + 1)
        if ($rel -match $KeepOut) { continue }  # never in this pack; and if it were, Kerosene's files stay Kerosene's
        @{ rel = $rel; from = $f.FullName }
    }
    $plan = @($plan) + @(Get-Outdated $from $Mods)
    $n = Install-Files $plan $Mods $kept 'before Rykers Mod'
    if ($n) { Write-Host "`nRykers Mod is in: $n files put in $Mods" -ForegroundColor Green; Write-Host "What was there before is in $KeptIn" }
    else { Write-Host "`nThis version is in already: nothing had to be changed in $Mods" -ForegroundColor Green }
    Write-Host 'Kerosene and ViceHook were not touched.'
    try { Assert-SavesUntouched } catch { Write-Host "`nLook out: $($_.Exception.Message)" -ForegroundColor Yellow }  # the mod is in all the same, so this is no failure
    Write-Big $Worked "IT WORKED! Rykers Mod $([IO.File]::ReadAllText((Join-Path $from 'Rykers\version.txt')).Trim()) is installed." 'Green'
    Write-Host '   What to do now:'
    if ($PSBoundParameters.ContainsKey('Mods')) { Write-Host "   1. Start the game the way you always do.`n      (For addons from the Workshop, drag your vodka.exe onto 2 PLAY first.)" }
    else { Write-Host '   1. Double-click "2 PLAY GTA 6 with Rykers Mod", in the folder this one was in.' }
    Write-Host "   2. Load your story and walk. The mod says on the screen what it does.`n"
} catch { Write-Host "`n   IT DID NOT WORK. Rykers Mod was not installed. Here is why:`n" -ForegroundColor Red; Write-Host "$($_.Exception.Message)`n" -ForegroundColor Red; exit 1 }
