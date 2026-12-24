# Write THIRD-PARTY-NOTICES.txt for the published Windows client: which other
# people's software it carries, and the licence and notices of each, word for
# word.
#
# What it carries is read from the publish's Beebium.deps.json, and the texts
# from the NuGet packages it was built from. A package that ships no text has
# one in client-licences/, copied from where the package points and named by its
# id or the start of it (Grpc.txt is for Grpc.Net.Client and the rest). A package
# with neither stops the build.
#
# Usage: .\packaging\windows\make-client-notices.ps1 -PublishDirpath <folder>
param([Parameter(Mandatory)][string]$PublishDirpath)
$ErrorActionPreference = "Stop"

$packageRoots = @(
  ((dotnet nuget locals global-packages --list) -replace '^global-packages:\s*', '')
  (Join-Path (Split-Path (Get-Command dotnet).Source) "packs")
)

function Find-Texts([string]$Id, [string]$Version) {
  foreach ($root in $packageRoots) {
    foreach ($name in $Id, $Id.ToLowerInvariant()) {
      $dirpath = Join-Path $root "$name\$Version"
      if (Test-Path $dirpath) {
        $found = Get-ChildItem $dirpath -File | Where-Object Name -match '^(licen[cs]e|notice|third-party-notices)\.txt$' | Sort-Object Name
        if ($found) { return $found.FullName }
      }
    }
  }
  $parts = $Id.Split('.')
  for ($n = $parts.Count; $n -gt 0; $n--) {
    $filepath = Join-Path $PSScriptRoot "client-licences\$($parts[0..($n - 1)] -join '.').txt"
    if (Test-Path $filepath) { return $filepath }
  }
  throw "$Id $Version has no licence text: add one to packaging\windows\client-licences"
}

$libraries = (Get-Content (Join-Path $PublishDirpath "Beebium.deps.json") -Raw | ConvertFrom-Json -AsHashtable).libraries
$packages = foreach ($key in $libraries.Keys) {
  if ($libraries[$key].type -notin "package", "runtimepack") { continue }
  $id, $version = ($key -replace '^runtimepack\.', '') -split '/'
  [pscustomobject]@{ Id = $id; Version = $version }
  # The Windows App SDK keeps the notices for all its parts in this package,
  # which adds no file of its own to the app.
  if ($id -eq "Microsoft.WindowsAppSDK.Foundation") { [pscustomobject]@{ Id = "Microsoft.WindowsAppSDK.Base"; Version = $version } }
}
if (-not $packages) { throw "Beebium.deps.json names no packages" }

# Packages that share a text are listed together above one copy of it.
$texts = [ordered]@{}
foreach ($package in $packages | Sort-Object Id) {
  foreach ($filepath in Find-Texts $package.Id $package.Version) {
    $hash = (Get-FileHash $filepath).Hash
    if (-not $texts.Contains($hash)) { $texts[$hash] = @{ Filepath = $filepath; Packages = @() } }
    $texts[$hash].Packages += "$($package.Id) $($package.Version)"
  }
}

$rule = "=" * 78
$lines = @(
  "Beebium is free software under the GNU General Public License, version 3 or"
  "later (GPL-3.0-or-later). Its text is in COPYING.txt, beside this file."
  ""
  "This folder also holds software by others, which Beebium runs on. Beebium's"
  "licence covers Beebium alone and claims nothing over that software, which stays"
  "under its own licences. In particular:"
  ""
  "- the .NET runtime is under the MIT licence;"
  "- the Windows App SDK runtime is under Microsoft's licence terms for it."
  ""
  "The licences and notices below are as their owners give them."
)
foreach ($text in $texts.Values) {
  $content = [IO.File]::ReadAllText($text.Filepath)
  # A few of Microsoft's files are in the Windows code page, not in UTF-8.
  if ($content.Contains([char]0xFFFD)) { $content = [IO.File]::ReadAllText($text.Filepath, [Text.Encoding]::Latin1) }
  $lines += "", $rule, "For:"
  $lines += $text.Packages | ForEach-Object { "  $_" }
  $lines += $rule, "", $content.Trim("`r", "`n")
}
$out = Join-Path $PublishDirpath "THIRD-PARTY-NOTICES.txt"
[IO.File]::WriteAllText($out, ((($lines -join "`n") -replace "`r`n?", "`n") -replace "`n", "`r`n") + "`r`n")
Write-Host "Wrote $out ($($packages.Count) packages, $($texts.Count) texts)"
