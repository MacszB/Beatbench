; Beatbench installer (Inno Setup 6). Built by tools/make-installer.ps1, which passes:
;   /DAppVersion=0.1.0  /DSourceDir=<the Release folder>  /DOutDir=<where setup.exe goes>
; Installs for the current user (no administrator rights needed): the program, the LAME DLL
; (unmodified, LGPL), THIRD_PARTY_NOTICES.txt and the licenses folder next to it, a Start-menu
; shortcut to the program and one to the notices, and an uninstaller. Unsigned (docs/DECISIONS.md).

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\win-release\BeatbenchNative_artefacts\Release"
#endif
#ifndef OutDir
  #define OutDir "..\build\installer"
#endif

[Setup]
AppId={{6C1F3B57-8A4E-4F0E-9B8D-3E2A1B7C9D41}
AppName=Beatbench
AppVersion={#AppVersion}
AppVerName=Beatbench {#AppVersion}
AppPublisher=Beatbench
DefaultDirName={autopf}\Beatbench
DefaultGroupName=Beatbench
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutDir}
OutputBaseFilename=Beatbench-{#AppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\Beatbench.exe
InfoBeforeFile=before-install.txt

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\Beatbench.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\libmp3lame.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\onnxruntime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\bb-plugin-scan.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\THIRD_PARTY_NOTICES.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\docs\USER_GUIDE.md"; DestDir: "{app}"; DestName: "Beatbench user guide.txt"; Flags: ignoreversion
Source: "{#SourceDir}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{group}\Beatbench"; Filename: "{app}\Beatbench.exe"
Name: "{group}\Beatbench user guide"; Filename: "{app}\Beatbench user guide.txt"
Name: "{group}\Beatbench third-party notices"; Filename: "{app}\THIRD_PARTY_NOTICES.txt"
Name: "{group}\{cm:UninstallProgram,Beatbench}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Beatbench"; Filename: "{app}\Beatbench.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Beatbench.exe"; Description: "{cm:LaunchProgram,Beatbench}"; Flags: nowait postinstall skipifsilent
