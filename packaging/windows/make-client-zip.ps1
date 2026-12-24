# Package the Windows client into a self-contained, distributable ZIP.
#
# Publishes clients/windows for one architecture with the .NET and Windows App
# runtimes inside, and zips the result with its contents at the archive root,
# as the server's ZIP has them, so the Scoop manifest's "Beebium.exe" resolves.
# Either architecture is packaged on either. The executables are not signed
# (docs/packaging.md, "Code signing").
#
# Usage, with the .NET SDK 10 or later, from any folder:
#   .\packaging\windows\make-client-zip.ps1 -Arch x64 -OutDir _artifacts
param(
  [ValidateSet("x64", "arm64")][string]$Arch = "x64",
  [string]$OutDir = "."
)
$ErrorActionPreference = "Stop"

$root = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$client = Join-Path $root "clients\windows"
$version = ([xml](Get-Content (Join-Path $client "Directory.Build.props"))).Project.PropertyGroup.Version
$stage = Join-Path ([IO.Path]::GetTempPath()) "beebium-client-stage-$Arch"
Remove-Item -Recurse -Force $stage -ErrorAction SilentlyContinue

$platform = if ($Arch -eq "arm64") { "ARM64" } else { "x64" }
dotnet publish (Join-Path $client "Beebium") -c Release -r "win-$Arch" "-p:Platform=$platform" -p:DebugType=none -o $stage
if ($LASTEXITCODE -ne 0) { throw "dotnet publish failed with $LASTEXITCODE" }
Copy-Item (Join-Path $root "COPYING.txt") $stage
& (Join-Path $PSScriptRoot "make-client-notices.ps1") -PublishDirpath $stage

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$zip = Join-Path (Resolve-Path $OutDir) "Beebium-$version-windows-$Arch.zip"
Remove-Item -Force $zip -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $zip -CompressionLevel Optimal
Remove-Item -Recurse -Force $stage

$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
Write-Host "Created $zip ($([math]::Round((Get-Item $zip).Length / 1MB)) MB)"
Write-Host "SHA256 $hash"
