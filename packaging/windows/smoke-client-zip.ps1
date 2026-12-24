# Run the Windows client from its ZIP, on a computer of the ZIP's architecture
# with a desktop session: it opens its home window, tells Windows that it opens
# links and saved machines, and hands a second start's request to the first.
#
# It registers this copy for the current user and removes the registration
# again, so on a computer whose Beebium is in use, start that one afterwards.
#
# Usage:
#   .\packaging\windows\smoke-client-zip.ps1 -Zip Beebium-0.1.0-windows-x64.zip
param([Parameter(Mandatory)][string]$Zip)
$ErrorActionPreference = "Stop"

function Wait-For([string]$What, [scriptblock]$Condition, [int]$Seconds = 60) {
  $limit = (Get-Date).AddSeconds($Seconds)
  while (-not (& $Condition)) {
    if ((Get-Date) -gt $limit) { throw "not within $Seconds s: $What" }
    Start-Sleep -Milliseconds 250
  }
  Write-Host "ok: $What"
}

function Get-Log { (Get-ChildItem (Join-Path $env:BEEBIUM_USER_DIRPATH "clients\gui\logs") -File -ErrorAction SilentlyContinue | ForEach-Object { Get-Content $_.FullName }) -join "`n" }

$work = Join-Path ([IO.Path]::GetTempPath()) "beebium smoke $PID"  # with spaces, as a user's folder may have
$classes = "HKCU:\Software\Classes"
$first = $null
$oldUserDirpath = $env:BEEBIUM_USER_DIRPATH
try {
  Expand-Archive -Path $Zip -DestinationPath "$work\app"
  $exe = "$work\app\Beebium.exe"
  $env:BEEBIUM_USER_DIRPATH = "$work\user"
  $version = [regex]::Match((Split-Path $Zip -Leaf), '^Beebium-(.+)-windows-').Groups[1].Value

  $first = Start-Process $exe -PassThru
  Wait-For "the home window opens" { $first.Refresh(); if ($first.HasExited) { throw "Beebium.exe exited with $($first.ExitCode)" }; $first.MainWindowTitle -eq "Beebium" }
  Wait-For "the log names version $version" { (Get-Log).Contains("Beebium $version") }
  Wait-For "links and saved machines are registered to it" {
    $commands = foreach ($type in "beebium", "Beebium.Machine") { (Get-Item "$classes\$type\shell\open\command" -ErrorAction SilentlyContinue).GetValue("") }
    @($commands | Where-Object { $_ -eq "`"$exe`" `"%1`"" }).Count -eq 2
  }

  $second = Start-Process $exe -ArgumentList "no-such-preset" -PassThru
  Wait-For "a second start ends by itself" { $second.HasExited }
  $first.Refresh()
  if ($first.HasExited) { throw "the first ended with the second" }

  Start-Process $exe -ArgumentList "--unregister" -Wait
  if ((Test-Path "$classes\beebium") -or (Test-Path "$classes\Beebium.Machine") -or (Test-Path "$classes\.beebium-machine")) { throw "--unregister left keys behind" }
  Write-Host "ok: --unregister removes the registration"
  if ((Get-Log) -match "UNHANDLED") { throw "the log has an unhandled error" }
  Write-Host "Windows client smoke OK"
}
catch {
  Write-Host "::error::$_"
  Write-Host "----- the client's log -----"
  Write-Host (Get-Log)
  exit 1
}
finally {
  if ($first -and -not $first.HasExited) { Stop-Process -Id $first.Id; $first.WaitForExit() }
  $env:BEEBIUM_USER_DIRPATH = $oldUserDirpath
  Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}
