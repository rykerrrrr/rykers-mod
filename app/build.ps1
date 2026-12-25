# Builds the app with the C# compiler that is part of Windows. Nothing is downloaded or installed.
#   build.ps1 [-Edition public|friends]     out\<edition>\Rykers Mod.exe
param([ValidateSet('public')][string]$Edition = 'public', [string]$Version = '1.0.1',
    [string]$KeyFile = (Join-Path $PSScriptRoot 'update-key.txt'),  # the PUBLIC half of the owner's key, as in every pack. The private one is never needed here
    [string]$Icon = (Join-Path $PSScriptRoot 'rykers.ico'))
$ErrorActionPreference = 'Stop'
$net = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319'; $wpf = Join-Path $net 'WPF'
$name = $Edition; $out = Join-Path $PSScriptRoot "out\$name"; $obj = Join-Path $PSScriptRoot "obj\$name"
$null = New-Item -ItemType Directory -Force $out, $obj
$key = ''
if ([IO.File]::ReadAllText($KeyFile) -match ' ([A-Za-z0-9+/]{512})\s*\z') { $key = $Matches[1] } else { throw "There is no public key in $KeyFile" }
$address = "$(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'update-address.txt') -TotalCount 1)".Trim()  # the one setting. Empty: updates come from the download page
if ($address -and $address -notmatch '\Ahttps://[\w.-]+(:\d+)?(/[\w./-]*)?\z') { throw 'update-address.txt: an https address, or nothing' }
# pages.txt: what the buttons Open download page and Open bug page open. Empty: no such button
$pages = @{ download = ''; bugs = '' }; foreach ($l in Get-Content -LiteralPath (Join-Path $PSScriptRoot 'pages.txt')) { if ($l -match '\A(download|bugs)=(.*)\z') { $pages[$Matches[1]] = $Matches[2].Trim() } }
foreach ($x in $pages.Values) { if ($x -and $x -notmatch '\Ahttps://[\w.-]+(/[\w./?=&%-]*)?\z') { throw 'pages.txt: https addresses, or nothing' } }
[IO.File]::WriteAllText("$obj\Built.cs", "// made by build.ps1`r`nstatic class Built { public const string Version = `"$Version`", UpdateAddress = `"$($address)`", Page = `"$($pages.download)`", Bugs = `"$($pages.bugs)`", Key = `"$key`"; }`r`n")
$src = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'src') -Filter *.cs | ForEach-Object FullName) + @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot "src\$Edition") -Filter *.cs | ForEach-Object FullName) + "$obj\Built.cs"
$with = @('/nologo', '/optimize+', '/platform:anycpu', '/warn:4', '/warnaserror+', '/utf8output', "/win32icon:$Icon", "/win32manifest:$(Join-Path $PSScriptRoot 'src\app.manifest')", "/resource:$Icon,rykers.ico") +
    @('System.dll', 'System.Core.dll', 'System.Xaml.dll', 'System.IO.Compression.dll' | ForEach-Object { "/r:$net\$_" }) + @('WindowsBase.dll', 'PresentationCore.dll', 'PresentationFramework.dll' | ForEach-Object { "/r:$wpf\$_" })
function Build([string]$exe, $more) { & "$net\csc.exe" @with "/out:$exe" @more; if ($LASTEXITCODE) { throw "$(Split-Path -Leaf $exe) doesn't build" } }
Build "$out\Rykers Mod.exe" (@('/target:winexe') + $src)
Get-ChildItem -LiteralPath $out -Filter *.exe | ForEach-Object { '{0}  {1:n0} bytes  SHA-256 {2}' -f $_.FullName.Substring($PSScriptRoot.Length + 1), $_.Length, (Get-FileHash -LiteralPath $_.FullName).Hash }
