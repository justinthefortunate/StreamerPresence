#ifndef MyAppVersion
  #error MyAppVersion is required
#endif
[Setup]
AppId={{EA28915E-ED7B-4D04-87DF-5802D43CE4F9}
AppName=Streamer Presence
AppVersion={#MyAppVersion}
AppPublisher=Streamer Presence
DefaultDirName={localappdata}\Programs\Streamer Presence
DefaultGroupName=Streamer Presence
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputBaseFilename=StreamerPresence-Setup-x64
SetupIconFile=..\native\src\pillow.ico
UninstallDisplayIcon={app}\StreamerPresence.exe
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
RestartApplications=no
WizardStyle=modern

[Files]
Source: "..\package\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Streamer Presence"; Filename: "{app}\StreamerPresence.exe"; WorkingDir: "{app}"

[Run]
Filename: "{app}\StreamerPresence.exe"; Description: "Launch Streamer Presence"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CurrentValue, Expected: String;
begin
  if CurUninstallStep = usUninstall then
  begin
    Expected := '"' + ExpandConstant('{app}\StreamerPresence.exe') + '" --startup';
    if RegQueryStringValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'StreamPresence', CurrentValue) then
      if CompareText(CurrentValue, Expected) = 0 then
        RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'StreamPresence');
  end;
end;
