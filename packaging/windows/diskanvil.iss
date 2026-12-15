; DiskAnvil's Windows installer (setup.exe), built on Linux with Inno Setup's compiler under wine
; (inno.sh drives it). Unlike the old MSI, this has a Components page: the person ticks what to
; install (FFmpeg and the language packs are optional), and re-running setup.exe lets them change
; that later. Everything goes in Program Files\DiskAnvil, with a Start-menu entry, an optional
; desktop shortcut, and an entry in Settings > Apps to remove it. A newer setup replaces an older.
;
; inno.sh passes these with /D:  Version (e.g. 0.5.5), Src (the deployed DiskAnvil folder, a Windows
; path), Out (where setup.exe is written), Icon (diskanvil.ico). AppId never changes: it is how
; Windows knows one version is an upgrade of another.

#ifndef Version
  #define Version "0.0.0"
#endif
#ifndef Src
  #define Src "..\\..\\..\\DiskAnvil"
#endif
#ifndef Out
  #define Out "."
#endif
#ifndef Icon
  #define Icon ""
#endif

[Setup]
AppId={{452a436d-9be2-4287-aa2a-18a6a405cf14}
AppName=DiskAnvil
AppVersion={#Version}
AppVerName=DiskAnvil {#Version}
AppPublisher=Danny S
AppPublisherURL=https://github.com/DannyS124/diskanvil
AppSupportURL=https://github.com/DannyS124/diskanvil/issues
DefaultDirName={autopf}\DiskAnvil
DefaultGroupName=DiskAnvil
UninstallDisplayName=DiskAnvil
UninstallDisplayIcon={app}\diskanvil.exe
; DiskAnvil works with whole drives, so it needs administrator rights, both to install per-machine
; and every time it runs.
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
; Keep the directory page (where it installs) simple but let people change it; always show the
; components page, since choosing what to install is the whole point.
DisableDirPage=auto
DisableProgramGroupPage=yes
OutputDir={#Out}
OutputBaseFilename=diskanvilsetup-{#Version}
#if Icon != ""
SetupIconFile={#Icon}
#endif
LicenseFile={#Src}\LICENSE.txt

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Everything"
Name: "compact"; Description: "Just DiskAnvil (smallest)"
Name: "custom"; Description: "Choose what to install"; Flags: iscustom

[Components]
; core is always installed (fixed): the program and everything it needs to run.
Name: "core"; Description: "DiskAnvil (the program)"; Types: full compact custom; Flags: fixed
Name: "ffmpeg"; Description: "Video re-encoding (FFmpeg) - needed only to save a recovered film at another speed (~35 MB)"; Types: full
Name: "lang"; Description: "Language packs (other languages for the window text; English always works)"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Put a shortcut on the desktop"; GroupDescription: "Shortcuts:"

[Files]
; FFmpeg: its own program and the libraries only it uses. Left out of the core catch-all below so
; unticking it genuinely leaves them out. It stays in the install folder, where DiskAnvil finds it.
Source: "{#Src}\ffmpeg.exe"; DestDir: "{app}"; Components: ffmpeg
Source: "{#Src}\av*.dll"; DestDir: "{app}"; Components: ffmpeg
Source: "{#Src}\sw*.dll"; DestDir: "{app}"; Components: ffmpeg
; Language packs: Qt's translations. Without them DiskAnvil just stays in English.
Source: "{#Src}\translations\*"; DestDir: "{app}\translations"; Components: lang; Flags: recursesubdirs createallsubdirs
; Everything else is the core program. Exclude the optional files above so they aren't double-counted.
Source: "{#Src}\*"; DestDir: "{app}"; Components: core; Excludes: "ffmpeg.exe,av*.dll,sw*.dll,translations\*"; Flags: recursesubdirs createallsubdirs

[Icons]
Name: "{group}\DiskAnvil"; Filename: "{app}\diskanvil.exe"; Comment: "Partitions, health and rescue for your drives"
Name: "{group}\Uninstall DiskAnvil"; Filename: "{uninstallexe}"
Name: "{autodesktop}\DiskAnvil"; Filename: "{app}\diskanvil.exe"; Tasks: desktopicon; Comment: "Partitions, health and rescue for your drives"

[Run]
Filename: "{app}\diskanvil.exe"; Description: "Start DiskAnvil now"; Flags: nowait postinstall skipifsilent
