# Shared by sign-pack.ps1 and make-update.ps1
function Open-Key([string]$file) {
    $rsa = New-Object Security.Cryptography.RSACryptoServiceProvider; $rsa.PersistKeyInCsp = $false
    try { $rsa.FromXmlString([IO.File]::ReadAllText($file)) } catch { throw 'That file can''t be read as a key' }  # without the reason: it could hold a piece of the file
    if ($rsa.PublicOnly -or $rsa.KeySize -ne 3072) { throw 'That file holds no private key of 3072 bits' }
    $rsa
}
function Get-Lines([string]$file) { if ($file -and (Test-Path -LiteralPath $file)) { [IO.File]::ReadAllLines($file) | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') } } }
function Write-Signed([string]$kind, [string]$text, $rsa, [string]$to) {
    $b = (New-Object Text.UTF8Encoding $false).GetBytes($text)
    [IO.File]::WriteAllText($to, "{`"rykers`":`"$kind`",`"text`":`"$([Convert]::ToBase64String($b))`",`"signature`":`"$([Convert]::ToBase64String($rsa.SignData($b, 'SHA256')))`"}")
}
function Read-SignedText([string]$file) { if ([IO.File]::ReadAllText($file) -notmatch '"text":"([A-Za-z0-9+/=]+)"') { throw "$file is no signed list" }; [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($Matches[1])) }
