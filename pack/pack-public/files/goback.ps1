# Puts back what was in the mods folder before the last INSTALL. If the mod wasn't there before, it is taken out. The saves are copied first, as always.
# Kerosene and ViceHook are never taken out or changed (kerosene.ps1, $KeepOut). Then, only if the player asks: the saves as they were before Rykers Mod, from our own backup (backups.ps1).
#   -Saves: ask no question, put the saves back too (with -SavesFrom <folder name in Documents\GTA6 save backups>: that one, else the newest "before Rykers Mod")
param([string]$Mods, [string]$Larp, [string]$Docs, [string[]]$Game, [long]$NeedFree, [switch]$Saves, [string]$SavesFrom, [switch]$NoSaves)
. (Join-Path $PSScriptRoot 'common.ps1')
. (Join-Path $PSScriptRoot 'kerosene.ps1')
. (Join-Path $PSScriptRoot 'backups.ps1')
try {
    Enter-UpdateLock
    if (Test-GameRuns) { throw 'The game is running. Save, close it, then try again.' }
    if ($Mods -like '*.exe') { $Mods = Join-Path (Split-Path -Parent $Mods) 'mods' }
    $kept = Join-Path $Docs 'GTA6 mod backups'
    if (-not $Mods) { $Mods = Get-UsualMods; if (-not $Mods -or -not (Get-Before $kept $Mods)) { $Mods = Join-Path $Larp 'mods' } }  # the last INSTALL may be from before a newer launcher
    Repair-Saves; Repair-Mods $kept $Mods
    if ($PutRight) {  # that was the way back already. A second step would go one version too far
        if (Test-Path -LiteralPath (Join-Path $Mods 'Sandbox.asi')) { Write-Host "`nDone: the version from before the last INSTALL is in again. If you want the one before that, start this once more." -ForegroundColor Green }
        else { Write-Host "`nDone: Rykers Mod is out again, as it was before the last INSTALL." -ForegroundColor Green }
    } elseif (-not @(Get-Before $kept $Mods | Where-Object { $_.state -eq 'in' -and $_.what -notin $NotAnInstall })) {
        Write-Host "`nThere is no INSTALL of Rykers Mod to take back in $Mods" -ForegroundColor Yellow
    } else {
        $null = Copy-Saves 'before going back'
        $n = Undo-Install $Mods $kept; Clear-EmptyFolders $Mods
        Write-Host "`nDone: $n files are as they were before the last INSTALL." -ForegroundColor Green
        Assert-SavesUntouched
    }
    Write-Host 'Kerosene and ViceHook were not touched: they are not part of Rykers Mod.'
    if ($NoSaves) { return }
    # Only now, and only if asked: sandbox never writes into the story's saves, so most players never need this
    $b = if ($SavesFrom) { Read-OurBackup (Join-Path (Get-BackupRoot) $SavesFrom) } else { @(Get-OurBackups 'before Rykers Mod')[0] }
    if ($SavesFrom -and $b -isnot [hashtable]) { throw "I don't put saves back from $SavesFrom`: $b. Your saves were not changed." }
    if (-not $b) { return }
    if (-not $Saves) {
        Write-Host "`nYour saves were not changed. Only if you want ALL your saves exactly as they were on $((Split-Path -Leaf $b.folder).Substring(0, 10)), before Rykers Mod:"
        Write-Host "  $($b.folder)"
        Write-Host 'Everything you saved since then would be put aside (not deleted: it is copied to Documents\GTA6 save backups first).'
        Write-Host 'Type SAVES to put those saves back, or just press Enter to leave them:'
        if ((Read-Host) -ne 'SAVES') { Write-Host 'Your saves stay as they are.'; return }
    }
    $n = Restore-Saves $b.folder
    Write-Host "`nYour saves are back as they were: $n files from`n  $($b.folder)" -ForegroundColor Green
    Write-Host 'The ones from just before are copied in Documents\GTA6 save backups, and their folder is beside the saves as "saves old ...".'
} catch { Write-Host "`n$($_.Exception.Message)" -ForegroundColor Red; exit 1 } finally { Exit-UpdateLock }
