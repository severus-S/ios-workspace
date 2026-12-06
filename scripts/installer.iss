#ifndef PackageDirectory
  #error PackageDirectory is required
#endif
#ifndef PackageVersion
  #error PackageVersion is required
#endif

[Setup]
AppName=Gray-IME
AppVersion={#PackageVersion}
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
CreateAppDir=no
Uninstallable=no
OutputDir=..\release
OutputBaseFilename=Gray-IME-{#PackageVersion}-Setup-x64
Compression=lzma2
SolidCompression=yes
SetupLogging=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Files]
Source: "{#PackageDirectory}\*"; DestDir: "{tmp}\Gray-IME"; Flags: recursesubdirs createallsubdirs deleteafterinstall

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var
  ExitCode: Integer;
  Script: String;
begin
  if CurStep <> ssPostInstall then
    exit;
  Script := ExpandConstant('{tmp}\Gray-IME\install.ps1');
  if not Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
      '-NoProfile -ExecutionPolicy Bypass -File "' + Script + '"',
      ExpandConstant('{tmp}\Gray-IME'), SW_SHOWNORMAL, ewWaitUntilTerminated, ExitCode) then
    RaiseException('Unable to launch Gray-IME installation. Windows error: ' + IntToStr(ExitCode));
  if ExitCode <> 0 then
    RaiseException('Gray-IME installation failed. Exit code: ' + IntToStr(ExitCode));
end;
