; NamChain installer (Inno Setup). Built automatically by GitHub Actions.
[Setup]
AppName=NamChain
AppVersion=9.0
AppPublisher=NamChain
DefaultDirName={autopf}\NamChain
DefaultGroupName=NamChain
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=installer_out
OutputBaseFilename=NamChain-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\NamChain.exe
DisableProgramGroupPage=yes

[Types]
Name: "full"; Description: "Standalone app + VST3 plugin"
Name: "custom"; Description: "Custom"; Flags: iscustom

[Components]
Name: "standalone"; Description: "NamChain Standalone (C:\Program Files\NamChain)"; Types: full custom
Name: "vst3"; Description: "NamChain VST3 plugin (C:\Program Files\Common Files\VST3)"; Types: full custom

[Files]
Source: "out\NamChainScanner.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "out\NamChain.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
Source: "NamChain-Manual.pdf"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion skipifsourcedoesntexist
Source: "out\NamChain.vst3\*"; DestDir: "{commoncf64}\VST3\NamChain.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\NamChain"; Filename: "{app}\NamChain.exe"; Components: standalone
Name: "{autoprograms}\NamChain Manual"; Filename: "{app}\NamChain-Manual.pdf"; Components: standalone
Name: "{autodesktop}\NamChain"; Filename: "{app}\NamChain.exe"; Components: standalone; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Components: standalone

[Run]
Filename: "{app}\NamChain.exe"; Description: "Launch NamChain"; Flags: nowait postinstall skipifsilent; Components: standalone
