# Package the built Windows servers into a self-contained, distributable ZIP.
#
# Run after building the beebium-servers target (Release) with the
# <arch>-windows-static-md triplet. It installs the relocatable tree to a staging
# prefix and zips bin/ + share/ with their contents at the archive root, so the
# Scoop manifest's "bin\beebium-server.exe" path resolves and the server finds
# its extensions (bin\extensions) and ROMs/presets (..\share\beebium) relative
# to its own location. bin/ holds the multi-call beebium-server.exe and a small
# beebium-<model>.exe launcher per model beside it (src/server/windows), which
# the install puts there. The import .lib files under lib/ are build-time only
# and are deliberately omitted.
#
# Usage, from a VS Developer PowerShell at the repo root:
#   .\packaging\windows\make-zip.ps1 -BuildDir build-win-static -Version 0.1.0 -Arch x64
param(
  [string]$BuildDir = "build-win-static",
  [string]$Version  = "0.1.0",
  [ValidateSet("x64", "arm64")][string]$Arch = "x64",
  [string]$StageDir = "$env:TEMP\beebium-win-stage",
  [string]$OutDir   = "."
)
$ErrorActionPreference = "Stop"

Remove-Item -Recurse -Force $StageDir -ErrorAction SilentlyContinue
cmake --install $BuildDir --config Release --prefix $StageDir

# The Visual C++ runtime, which the libraries are not linked with, goes beside
# the server, so that nothing has to be installed first. The developer shell
# says where Visual Studio keeps the copies that may be given away.
$runtime = Get-ChildItem (Join-Path $env:VCToolsRedistDir "$Arch\Microsoft.VC*.CRT") -Directory | Select-Object -First 1
if (-not $runtime) { throw "no $Arch Visual C++ runtime under '$env:VCToolsRedistDir': run this from a developer shell" }
Copy-Item (Join-Path $runtime.FullName "*.dll") (Join-Path $StageDir "bin")

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$zip = Join-Path $OutDir "beebium-server-$Version-windows-$Arch.zip"
Remove-Item -Force $zip -ErrorAction SilentlyContinue
Compress-Archive -Path (Join-Path $StageDir "bin"), (Join-Path $StageDir "share") `
                 -DestinationPath $zip -CompressionLevel Optimal

$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
Write-Host "Created $zip"
Write-Host "SHA256 $hash"
