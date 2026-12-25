# Install Beebium from its installer, run a machine with it, and uninstall it,
# on a computer of the installer's architecture with a desktop session.
#
# It refuses where Beebium has been installed by its installer already. The
# registration for links and saved machines is removed at the end, so on a
# computer with another copy of Beebium, start that one afterwards.
#
# Usage:
#   .\packaging\windows\smoke-installer.ps1 -Setup Beebium-0.1.0-windows-x64-setup.exe
param([Parameter(Mandatory)][string]$Setup)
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
function Get-Ours { Get-Process Beebium, beebium-* -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$app\*" } }
function Stop-Ours { Get-Ours | Stop-Process -Force; Wait-For "nothing runs from the installation" { -not (Get-Ours) } }
function Install { (Start-Process $Setup -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/DIR=`"$app`"", "/LOG=`"$work\setup.log`"" -Wait -PassThru).ExitCode }
function Uninstall { (Start-Process "$app\unins000.exe" -ArgumentList "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART" -Wait -PassThru).ExitCode }

$work = Join-Path ([IO.Path]::GetTempPath()) "beebium setup smoke $PID"  # with spaces, as a user's folder may have
$app = "$work\app"
$entry = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{6E0B2C5D-1D0A-4C57-9B1B-7A3C1E5F4D28}_is1"
$shortcut = Join-Path ([Environment]::GetFolderPath("Programs")) "Beebium.lnk"
$oldUserDirpath, $oldPath = $env:BEEBIUM_USER_DIRPATH, $env:PATH
if (Test-Path $entry) { Write-Host "::error::Beebium is installed here already"; exit 1 }
try {
  New-Item -ItemType Directory $work | Out-Null
  $Setup = (Resolve-Path $Setup).Path
  $env:BEEBIUM_USER_DIRPATH = "$work\user"
  $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"  # no other server, no other runtime
  $version = [regex]::Match((Split-Path $Setup -Leaf), '^Beebium-(.+)-windows-').Groups[1].Value

  if (($code = Install) -ne 0) { throw "setup ended with $code" }
  if ((Get-ItemProperty $entry).DisplayVersion -ne $version) { throw "Windows does not list Beebium $version as installed" }
  if (-not (Test-Path $shortcut)) { throw "there is no Start menu shortcut" }
  if ((Get-Item "HKCU:\Software\Classes\beebium\shell\open\command").GetValue("") -ne "`"$app\Beebium.exe`" `"%1`"") { throw "links are not registered to it" }
  foreach ($runtime in "msvcp140.dll", "vcruntime140.dll") { if (-not (Test-Path "$app\server\bin\$runtime")) { throw "the server has no $runtime" } }
  Write-Host "ok: Beebium $version is installed"

  Start-Process "$app\Beebium.exe" -ArgumentList "model-b"
  Wait-For "a machine starts, in the server installed with the client" { Get-Ours | Where-Object { $_.Path -eq "$app\server\bin\beebium-server.exe" } }
  Wait-For "it has a window" { Get-Ours | Where-Object { $_.Name -eq "Beebium" -and $_.MainWindowTitle -like "Model B*" } }
  if (-not (Get-Log).Contains("servers: $app\server\bin, from Bundled")) { throw "the client does not say it uses that server" }

  if ((Install) -eq 0) { throw "setup replaced a copy that was running" }
  if ((Uninstall) -eq 0 -and -not (Test-Path "$app\Beebium.exe")) { throw "the uninstaller removed a copy that was running" }
  if (-not (Test-Path "$app\server\share\beebium\presets")) { throw "a refused setup removed files" }
  Write-Host "ok: a copy that runs is neither replaced nor removed"
  Stop-Ours

  Set-Content "$app\server\bin\left-over.txt" "from an older version"
  if (($code = Install) -ne 0) { throw "setup over an older copy ended with $code" }
  if (Test-Path "$app\server\bin\left-over.txt") { throw "an older server's files are still there" }
  Write-Host "ok: it replaces an older copy"

  $null = Uninstall
  Wait-For "the uninstaller removes it all" { -not (Test-Path $app) -and -not (Test-Path $entry) -and -not (Test-Path $shortcut) }
  if (Test-Path "HKCU:\Software\Classes\beebium") { throw "the uninstaller left the registration" }
  if (-not (Test-Path "$work\user\clients\gui")) { throw "the uninstaller removed the user's own files" }
  if ((Get-Log) -match "UNHANDLED") { throw "the log has an unhandled error" }
  Write-Host "Windows installer smoke OK"
}
catch {
  Write-Host "::error::$_"
  Write-Host "----- the setup's log -----"
  Get-Content "$work\setup.log" -Tail 40 -ErrorAction SilentlyContinue | Write-Host
  Write-Host "----- the client's log -----"
  Write-Host (Get-Log)
  exit 1
}
finally {
  Get-Ours | Stop-Process -Force -ErrorAction SilentlyContinue
  if (Test-Path "$app\unins000.exe") { Start-Sleep 1; $null = Uninstall; Start-Sleep 5 }
  $env:BEEBIUM_USER_DIRPATH, $env:PATH = $oldUserDirpath, $oldPath
  Remove-Item -Recurse -Force $work -ErrorAction SilentlyContinue
}
