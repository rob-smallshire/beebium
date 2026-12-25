# Make the Windows installer from a client ZIP and a server ZIP of one version
# and architecture (make-client-zip.ps1, make-zip.ps1). The server goes in the
# folder "server" beside the client, which looks for it there.
#
# Either architecture's is made on either. The installer is not signed
# (docs/packaging.md, "Code signing").
#
# Usage, with Inno Setup 6.6 or later:
#   .\packaging\windows\make-installer.ps1 -ClientZip Beebium-0.1.0-windows-x64.zip -ServerZip beebium-server-0.1.0-windows-x64.zip -OutDir _artifacts
param(
  [Parameter(Mandatory)][string]$ClientZip,
  [Parameter(Mandatory)][string]$ServerZip,
  [string]$OutDir = "."
)
$ErrorActionPreference = "Stop"

$name = [regex]::Match((Split-Path $ClientZip -Leaf), '^Beebium-(.+)-windows-(x64|arm64)\.zip$')
if (-not $name.Success) { throw "$ClientZip is not named as a client ZIP" }
$version, $arch = $name.Groups[1].Value, $name.Groups[2].Value
if ((Split-Path $ServerZip -Leaf) -ne "beebium-server-$version-windows-$arch.zip") { throw "$ServerZip is not the server of $ClientZip" }

$iscc = (Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source
if (-not $iscc) {
  $iscc = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe" | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $iscc) { throw "Inno Setup 6 was not found: https://jrsoftware.org/isdl.php" }

$stage = Join-Path ([IO.Path]::GetTempPath()) "beebium-installer-stage-$arch"
Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue
Expand-Archive -Path $ClientZip -DestinationPath $stage
Expand-Archive -Path $ServerZip -DestinationPath (Join-Path $stage "server")

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$out = (Resolve-Path $OutDir).Path
& $iscc /Qp "/DAppVersion=$version" "/DArch=$arch" "/DStageDir=$stage" "/DOutDir=$out" (Join-Path $PSScriptRoot "beebium.iss")
if ($LASTEXITCODE -ne 0) { throw "ISCC failed with $LASTEXITCODE" }
Remove-Item -Recurse -Force $stage

$setup = Join-Path $out "Beebium-$version-windows-$arch-setup.exe"
Write-Host "Created $setup ($([math]::Round((Get-Item $setup).Length / 1MB)) MB)"
Write-Host "SHA256 $((Get-FileHash $setup -Algorithm SHA256).Hash.ToLower())"
