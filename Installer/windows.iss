; Inno Setup script. Called by the GitHub workflow: ISCC /DVersion=1.0.0 Installer\windows.iss
#ifndef Version
  #define Version "1.0.0"
#endif
#define Built "..\build\ONDES_artefacts\Release"

[Setup]
AppId={{7B1C6E2A-52C5-4B0E-9A3B-0D2E5F4A61C8}
AppName=ONDES
AppVersion={#Version}
AppPublisher=Ondes Audio
DefaultDirName={autopf}\ONDES
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=ONDES-{#Version}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Components]
Name: "vst3"; Description: "VST3 plug-in"; Types: full compact custom; Flags: fixed
Name: "app"; Description: "Standalone application"; Types: full

[Files]
Source: "{#Built}\VST3\ONDES.vst3\*"; DestDir: "{commoncf64}\VST3\ONDES.vst3"; Components: vst3; Flags: recursesubdirs ignoreversion
Source: "{#Built}\Standalone\ONDES.exe"; DestDir: "{app}"; Components: app; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\ONDES"; Filename: "{app}\ONDES.exe"; Components: app
