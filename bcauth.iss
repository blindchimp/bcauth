; bcauth.iss
; Copyright (c) 2026-present, Dwyco, Inc.
;
; Inno Setup 6.2 installer script for bcauth (Windows x64).
;
; Normally compiled by build_installer.ps1, which passes:
;   /DStageDir=<dir>           staged app tree (bcauth.exe + Qt runtime)
;   /DOutputDir=<dir>          directory for the installer .exe
;   /DAppVersion=<x.y.z>       numeric version (e.g. 1.34.0)
;   /DAppVersionLabel=<label>  display version (e.g. 1+34-e48fb80)
;   /DVersionInfoVersion=<x.y.z.w>
;
; Can also be compiled manually from the Inno Setup IDE after setting the
; #define fallbacks below.

#ifndef StageDir
  #define StageDir "..\bcauth-stage"
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef AppVersionLabel
  #define AppVersionLabel "0.0.0"
#endif
#ifndef VersionInfoVersion
  #define VersionInfoVersion "0.0.0.0"
#endif

#define AppName "bcauth"
#define AppExeName "bcauth.exe"
#define AppPublisher "Dwyco"

[Setup]
; Keep AppId stable across releases so upgrades replace the previous install.
AppId={{AE34CD4A-A35D-4D86-BDB4-0EFA2362A356}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersionLabel}
AppPublisher={#AppPublisher}
AppCopyright=Copyright (c) 2026 Dwyco
DefaultDirName={userdocs}\Dwyco\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64
; Per-user install under Documents\Dwyco\Programs: no elevation / UAC prompt.
PrivilegesRequired=lowest
OutputDir={#OutputDir}
OutputBaseFilename={#AppName}-{#AppVersionLabel}-win64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupIconFile=bcauth.ico
UninstallDisplayName={#AppName}
UninstallDisplayIcon={app}\{#AppExeName}
VersionInfoVersion={#VersionInfoVersion}
VersionInfoCompany={#AppPublisher}
VersionInfoDescription={#AppName} Setup
VersionInfoProductName={#AppName}
VersionInfoProductVersion={#AppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "vcredist"; Description: "Install Microsoft Visual C++ Runtime (requires administrator approval)"; GroupDescription: "Dependencies:"; Check: NeedsVCRedist

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"; Tasks: desktopicon

[UninstallDelete]
Type: files; Name: "{userappdata}\bcauth\bcauth\settings.ini"
Type: dirifempty; Name: "{userappdata}\bcauth\bcauth"
Type: dirifempty; Name: "{userappdata}\bcauth"

[Run]
; vc_redist.x64.exe needs elevation; it is only offered as a task when the
; VC++ x64 runtime is not already installed. shell exec triggers the UAC prompt
; only if the user leaves that task selected.
Filename: "{app}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing Microsoft Visual C++ Runtime..."; Flags: shellexec waituntilterminated runhidden; Check: ShouldInstallVCRedist
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Messages]
ConfirmUninstall=Are you sure you want to completely remove %1 and all of its components?%n%nYour vaults will NOT be removed when you uninstall the program.

[Code]
function IsVCRedistInstalled: Boolean;
var
  Installed: Cardinal;
begin
  Result :=
    (RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) and (Installed = 1)) or
    (RegQueryDWordValue(HKLM32, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) and (Installed = 1));
end;

function NeedsVCRedist: Boolean;
begin
  Result := not IsVCRedistInstalled;
end;

function ShouldInstallVCRedist: Boolean;
begin
  Result := NeedsVCRedist and WizardIsTaskSelected('vcredist');
end;
