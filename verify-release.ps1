# verify-release.ps1 "Rykers Mod <version>.zip": checks that a Rykers Mod download is exactly the one that was released.
#   powershell -ExecutionPolicy Bypass -File verify-release.ps1 "Rykers Mod 1.0.0-beta.zip"
# It needs SHA256SUMS.txt and SHA256SUMS.txt.sig from the same GitHub release, in the same folder as the zip (or say where with -Sums / -Signature).
# 1. The signature: SHA256SUMS.txt was signed with the project's release key (its public half is the line below; it is also in release-key.txt in the repo).
# 2. The zip's SHA-256 is the one SHA256SUMS.txt lists for it.
# Take this script from the repo itself, not from the same place as the download. It only reads: nothing is changed, installed or sent anywhere.
param([Parameter(Mandatory = $true, Position = 0)][string]$Zip, [string]$Sums, [string]$Signature)
$ReleaseKey = 'zE6560xhAV78pIyC/yIoXV7TvHawsPYAvox79cuuDGTtHquV362MsoYxvXB/n2FuHRCafhNcGFN64ut1c88tyrx8oN92lrw0D6zil7+2oBI6JtCQxFQy25EVJkx9fDvll/HIKxSZNngrOndEOy4xNVCIjmXrHVGSCVXNABb5DdUK4Y+opJx3U0pVv+DHJ07jHAVzMibtkgidjYsUeESc54yQAnFou9BG3NPw6kjt0wVzcfentNp0T8saHVc5UnRgId8abXFrrCLmvW8sJi+5lAgxlVx9smXPOSCM2Wggpmpl4H92xaM0WQE8xjl39C49LUqB1Kh5nLqXuWUeISE3xZTh97B70MsXkeD/28FMQT2IXluVO1uD4MYhsV+Z/XljrAB9gK/7e09iqjYgNKRf0sCWLJqzu3y7wX9Ro8dinYnQc/QT2DdMMBOssrnL4adZ9iyTZ6wtJIVZGA6uXawS2tQxHyiEeJTbPzG+O0lsWFtZlXyIInCBSNjbAPhDvwrt'
$ErrorActionPreference = 'Stop'
function Fail([string]$s) { Write-Host "NOT OK: $s" -ForegroundColor Red; exit 1 }
try {
    if ($ReleaseKey -notmatch '^[A-Za-z0-9+/]{512}$') { Fail 'this copy of verify-release.ps1 holds no release key. Take it from the repo.' }
    if (-not (Test-Path -LiteralPath $Zip -PathType Leaf)) { Fail "there is no file $Zip" }
    $Zip = (Get-Item -LiteralPath $Zip).FullName; $dir = Split-Path -Parent $Zip
    if (-not $Sums) { $Sums = Join-Path $dir 'SHA256SUMS.txt' }
    if (-not $Signature) { $Signature = "$Sums.sig" }
    foreach ($f in $Sums, $Signature) { if (-not (Test-Path -LiteralPath $f -PathType Leaf)) { Fail "there is no $f. Download it from the same release as the zip." } }
    $sumsBytes = [IO.File]::ReadAllBytes($Sums)
    $sig = [IO.File]::ReadAllText($Signature)
    if ($sig -notmatch '(?m)^signature=([A-Za-z0-9+/]{512})\s*$') { Fail "$Signature is not a Rykers Mod release signature" }
    $sigBytes = [Convert]::FromBase64String($Matches[1])
    $rsa = New-Object Security.Cryptography.RSACryptoServiceProvider
    try {
        $rsa.PersistKeyInCsp = $false
        $rsa.FromXmlString("<RSAKeyValue><Modulus>$ReleaseKey</Modulus><Exponent>AQAB</Exponent></RSAKeyValue>")
        $signed = $rsa.VerifyData($sumsBytes, 'SHA256', $sigBytes)
    } finally { $rsa.Dispose() }
    if (-not $signed) { Fail 'the signature does not fit SHA256SUMS.txt and the release key. Something was changed: do not use this download.' }
    $name = Split-Path -Leaf $Zip
    $line = @([Text.Encoding]::UTF8.GetString($sumsBytes) -split "`n" | ForEach-Object { $_.TrimEnd("`r") } | Where-Object { $_ -match '^([0-9a-f]{64}) [ *](.+)$' -and $Matches[2] -ceq $name })
    if ($line.Count -ne 1) { Fail "SHA256SUMS.txt lists no file named $name (rename the zip back to its name from the release)" }
    $want = $line[0].Substring(0, 64)
    $is = (Get-FileHash -LiteralPath $Zip -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($is -ne $want) { Fail "$name is not the released file (its SHA-256 is $is, the release says $want). Download it again." }
    $sha = [Security.Cryptography.SHA256]::Create(); $finger = -join ($sha.ComputeHash([Convert]::FromBase64String($ReleaseKey))[0..7] | ForEach-Object { $_.ToString('X2') }); $sha.Dispose()
    Write-Host "OK: $name is exactly the released file (SHA-256 $is), and SHA256SUMS.txt is signed with the Rykers Mod release key $finger." -ForegroundColor Green
    exit 0
} catch { Fail $_.Exception.Message }
