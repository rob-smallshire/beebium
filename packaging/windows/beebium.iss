; The Windows installer: the client with the server it runs machines in, for
; the current user only, so that no administrator is needed. Compiled by
; make-installer.ps1, which defines AppVersion, Arch, StageDir and OutDir.
; Inno Setup 6.6 or later.

[Setup]
; Never to change: it is how a newer version finds the one it replaces.
AppId={{6E0B2C5D-1D0A-4C57-9B1B-7A3C1E5F4D28}
AppName=Beebium
AppVersion={#AppVersion}
AppVerName=Beebium {#AppVersion}
AppPublisher=The Beebium project
AppPublisherURL=https://github.com/rob-smallshire/beebium
AppSupportURL=https://github.com/rob-smallshire/beebium/issues
VersionInfoVersion={#AppVersion}
PrivilegesRequired=lowest
DefaultDirName={autopf}\Beebium
DisableProgramGroupPage=yes
#if Arch == "arm64"
ArchitecturesAllowed=arm64
ArchitecturesInstallIn64BitMode=arm64
MinVersion=10.0.22000
#else
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
#endif
; What runs is closed by the user, who may have work in it: see [Code].
CloseApplications=no
WizardStyle=modern dynamic
SetupIconFile={#StageDir}\Assets\beebium.ico
UninstallDisplayIcon={app}\Beebium.exe
UninstallDisplayName=Beebium
Compression=lzma2/max
SolidCompression=yes
OutputDir={#OutDir}
OutputBaseFilename=Beebium-{#AppVersion}-windows-{#Arch}-setup

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[InstallDelete]
; An older server's plugins and ROMs would be found among the new one's.
Type: filesandordirs; Name: "{app}\server"

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Beebium"; Filename: "{app}\Beebium.exe"
Name: "{autodesktop}\Beebium"; Filename: "{app}\Beebium.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Beebium.exe"; Parameters: "--register"
Filename: "{app}\Beebium.exe"; Description: "{cm:LaunchProgram,Beebium}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\Beebium.exe"; Parameters: "--unregister"; RunOnceId: "Unregister"

[Code]
// Windows lets nobody write to a program that runs.
function IsRunning(const Filepath: String): Boolean;
var
  Stream: TFileStream;
begin
  Result := False;
  if FileExists(Filepath) then
    try
      Stream := TFileStream.Create(Filepath, fmOpenReadWrite or fmShareExclusive);
      Stream.Free;
    except
      Result := True;
    end;
end;

function IsInUse: Boolean;
begin
  Result := IsRunning(ExpandConstant('{app}\Beebium.exe')) or IsRunning(ExpandConstant('{app}\server\bin\beebium-server.exe'));
end;

const
  InUse = 'Beebium is running, or a machine it started still is. Close its windows, and shut down any machine left running, then try again.';

// Before anything is changed, so that a copy in use is never left half replaced.
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  while (Result = '') and IsInUse do
    if WizardSilent or (MsgBox(InUse, mbError, MB_RETRYCANCEL) = IDCANCEL) then
      Result := InUse;
end;

function InitializeUninstall: Boolean;
begin
  Result := True;
  while Result and IsInUse do
    if UninstallSilent or (MsgBox(InUse, mbError, MB_RETRYCANCEL) = IDCANCEL) then
      Result := False;
end;
