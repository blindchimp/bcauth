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
DefaultDirName={userdocs}\Programs\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64
; Per-user install under Documents\Programs: no elevation / UAC prompt.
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

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{userprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"
Name: "{userdesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; IconFilename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Run]
; Note: vc_redist.x64.exe is included in {app} for manual use if the VC++
; runtime is missing, but it is not run here because it requires elevation.
Filename: "{app}\{#AppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(AppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Messages]
ConfirmUninstall=Are you sure you want to completely remove %1 and all of its components?%n%nYour vaults will NOT be removed when you uninstall the program.
