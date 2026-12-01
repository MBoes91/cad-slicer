; Windows-Setup fuer FormWerk (Inno Setup 6)
; Aufruf: iscc /DAppVersion=0.1.0 /DSourceDir=..\dist /DOutputDir=..\setup packaging\formwerk.iss

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist"
#endif
#ifndef OutputDir
  #define OutputDir "..\setup"
#endif

[Setup]
AppId={{6F3C2A51-8D47-4B9E-A3C2-5E17F0B9D4A8}
AppName=FormWerk
AppVersion={#AppVersion}
AppVerName=FormWerk {#AppVersion}
AppPublisher=FormWerk
DefaultDirName={autopf}\FormWerk
DefaultGroupName=FormWerk
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\formwerk.exe
SetupIconFile=formwerk.ico
OutputDir={#OutputDir}
OutputBaseFilename=FormWerk-Setup-{#AppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes
CloseApplications=yes

[Languages]
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[Tasks]
Name: "desktopicon"; Description: "Verknüpfung auf dem Desktop anlegen"; GroupDescription: "Zusätzliche Verknüpfungen:"
Name: "assoc"; Description: "FormWerk-Dateien (.fwpart, .fwasm) mit FormWerk öffnen"; GroupDescription: "Dateizuordnung:"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\FormWerk"; Filename: "{app}\formwerk.exe"
Name: "{autodesktop}\FormWerk"; Filename: "{app}\formwerk.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.fwpart"; ValueType: string; ValueName: ""; ValueData: "FormWerk.Bauteil"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Bauteil"; ValueType: string; ValueName: ""; ValueData: "FormWerk-Bauteil"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Bauteil\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\formwerk.exe,0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Bauteil\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\formwerk.exe"" ""%1"""; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.fwasm"; ValueType: string; ValueName: ""; ValueData: "FormWerk.Baugruppe"; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Baugruppe"; ValueType: string; ValueName: ""; ValueData: "FormWerk-Baugruppe"; Flags: uninsdeletekey; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Baugruppe\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\formwerk.exe,0"; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\FormWerk.Baugruppe\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\formwerk.exe"" ""%1"""; Tasks: assoc

; Miniaturansicht im Explorer (formwerk_thumbs.dll liest das in der Datei gespeicherte Vorschaubild)
Root: HKA; Subkey: "Software\Classes\CLSID\{{842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}"; ValueType: string; ValueName: ""; ValueData: "FormWerk-Vorschaubild"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\CLSID\{{842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}\InprocServer32"; ValueType: string; ValueName: ""; ValueData: "{app}\formwerk_thumbs.dll"
Root: HKA; Subkey: "Software\Classes\CLSID\{{842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
Root: HKA; Subkey: "Software\Classes\.fwpart\ShellEx\{{e357fccd-a995-4576-b01f-234630154e96}"; ValueType: string; ValueName: ""; ValueData: "{{842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\.fwasm\ShellEx\{{e357fccd-a995-4576-b01f-234630154e96}"; ValueType: string; ValueName: ""; ValueData: "{{842BA5C2-75F8-4DF2-A9DB-0532F7CA0A35}"; Flags: uninsdeletekey

[Run]
Filename: "{app}\formwerk.exe"; Description: "FormWerk jetzt starten"; Flags: nowait postinstall skipifsilent
; Nach einem Update aus FormWerk heraus (stilles Setup) das Programm wieder starten
Filename: "{app}\formwerk.exe"; Flags: nowait runasoriginaluser; Check: WizardSilent
