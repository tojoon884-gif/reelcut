; ReelCut installer.
;
; Don't compile this file directly: run make-installer.ps1, which fills the stage\ folder first.
;
; Installed layout (as made by "cmake --install"):
;   {app}\bin\reelcut.exe, reelcut_cli.exe, Qt DLLs, qt.conf
;   {app}\plugins\..., {app}\translations\...
;   {app}\licenses\LICENSE.txt, THIRD-PARTY-NOTICES.txt
;
; ffmpeg.exe and ffprobe.exe are not bundled (see THIRD-PARTY-NOTICES.txt). ReelCut finds them on
; the PATH or next to reelcut.exe; setup says how to get them if they are missing.

#define AppName "ReelCut"
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#define Stage "stage"

[Setup]
AppId={{8D381DAD-64A5-445D-96A3-8A3F27B44965}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=tojoon884-gif
AppPublisherURL=https://github.com/tojoon884-gif/reelcut
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
; "setup.exe /CURRENTUSER" installs for the current user only, without admin rights (no VC++ runtime step).
PrivilegesRequiredOverridesAllowed=commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=Output
OutputBaseFilename=ReelCut-Setup-{#AppVersion}
SetupIconFile=..\icons\reelcut.ico
UninstallDisplayIcon={app}\bin\reelcut.exe
Compression=lzma2/max
SolidCompression=yes
LZMANumBlockThreads=4
WizardStyle=modern
; ReelCut's own license on the agreement page, then the third-party notices.
LicenseFile={#Stage}\licenses\LICENSE.txt
InfoBeforeFile={#Stage}\licenses\THIRD-PARTY-NOTICES.txt
CloseApplications=yes

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#Stage}\app\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#Stage}\licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion
; Visual C++ runtime, needed by Qt and ReelCut
Source: "{#Stage}\vc_redist.x64.exe"; DestDir: "{tmp}"; Flags: deleteafterinstall

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\bin\reelcut.exe"; WorkingDir: "{app}\bin"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\bin\reelcut.exe"; WorkingDir: "{app}\bin"; Tasks: desktopicon

[Run]
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing the Visual C++ runtime..."; Flags: waituntilterminated; Check: IsAdminInstallMode
Filename: "{app}\bin\reelcut.exe"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent

[Code]
// ReelCut exports with ffmpeg, which is not bundled. Say how to get it if it isn't on the PATH.
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if (CurStep = ssPostInstall) and (not WizardSilent) then
    if (FileSearch('ffmpeg.exe', GetEnv('PATH')) = '') or (FileSearch('ffprobe.exe', GetEnv('PATH')) = '') then
      MsgBox('ReelCut needs ffmpeg and ffprobe to read and export videos, and they were not found on this PC.' + #13#10#13#10 +
             'Install them, for example by running this in a terminal:' + #13#10 +
             '    winget install Gyan.FFmpeg.Essentials' + #13#10#13#10 +
             'or put ffmpeg.exe and ffprobe.exe in ' + ExpandConstant('{app}\bin') + '.',
             mbInformation, MB_OK);
end;
