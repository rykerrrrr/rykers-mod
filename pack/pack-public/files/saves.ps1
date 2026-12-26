param([string]$Larp, [string]$Docs, [string[]]$Game)
. (Join-Path $PSScriptRoot 'common.ps1')
try {
    Enter-UpdateLock
    if (Test-GameRuns) { throw 'The game is running. Save, close it, then start this again: reading the saves now could be in the way of the game saving.' }
    if (-not (Copy-Saves 'by hand' -Always)) { Write-Host "No saves found in $(@(Get-DataFolders) -join ' or ')." -ForegroundColor Yellow }
}
catch { Write-Host "`n$($_.Exception.Message)" -ForegroundColor Red; exit 1 }
finally { Exit-UpdateLock }
