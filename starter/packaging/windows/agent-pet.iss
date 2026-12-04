; Agent Pet setup program, compiled by scripts/package_windows.py with Inno Setup 6:
;   iscc /DAppVersion=X.Y.Z /DSourceDir=<staged files> /DOutputDir=<dir> /DOutputBaseFilename=<name> agent-pet.iss
; A per-user installation: no administrator rights, like the Linux package's default.

#ifndef AppVersion
  #error Define AppVersion, SourceDir, OutputDir and OutputBaseFilename
#endif

[Setup]
AppId={{8441EED6-7EE4-4267-AADE-8840188C4202}
AppName=Agent Pet
AppVersion={#AppVersion}
AppVerName=Agent Pet {#AppVersion}
AppPublisher=Agent Pet
AppPublisherURL=https://github.com/WindyWin/vpet-agent-pet
AppSupportURL=https://github.com/WindyWin/vpet-agent-pet/issues
AppUpdatesURL=https://github.com/WindyWin/vpet-agent-pet/releases
VersionInfoVersion={#AppVersion}
; No spaces: Codex starts hooks through cmd.exe, which cannot run a quoted program.
DefaultDirName={autopf}\AgentPet
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Windows 10 1809, the oldest release Qt 6.5 supports.
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
SetupIconFile=agent-pet.ico
UninstallDisplayIcon={app}\agent-pet.exe
UninstallDisplayName=Agent Pet
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
SetupLogging=yes
; A running pet holds its files open: close it to upgrade or remove it.
CloseApplications=force
RestartApplications=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "claude"; Description: "Connect Claude Code (version 2.1.139 or newer)"; GroupDescription: "Agents"; Flags: unchecked
Name: "codex"; Description: "Connect Codex"; GroupDescription: "Agents"; Flags: unchecked
Name: "login"; Description: "Start Agent Pet when I sign in"; GroupDescription: "Startup"; Flags: unchecked
Name: "autostart"; Description: "Start the pet when an agent session starts"; GroupDescription: "Startup"; Flags: unchecked

[Files]
; Artwork packs are named by content. Packs an upgrade no longer lists stay until uninstall (the pet loads
; only those artwork.rcc names), so a failed or cancelled upgrade never leaves the old version without artwork.
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Agent Pet"; Filename: "{app}\agent-pet.exe"
Name: "{autodesktop}\Agent Pet"; Filename: "{app}\agent-pet.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\agent-pet.exe"; Description: "{cm:LaunchProgram,Agent Pet}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
; Only Agent Pet's own hook entries are removed; other hooks are left as they were. The running pet and
; the login value are handled in [Code], limited to this installation.
Filename: "{app}\agent-pet-cli.exe"; Parameters: "integration disable --provider claude"; Flags: runhidden; RunOnceId: "DisableClaude"
Filename: "{app}\agent-pet-cli.exe"; Parameters: "integration disable --provider codex"; Flags: runhidden; RunOnceId: "DisableCodex"
Filename: "{app}\agent-pet-cli.exe"; Parameters: "integration disable --provider opencode"; Flags: runhidden; RunOnceId: "DisableOpenCode"
Filename: "{app}\agent-pet-cli.exe"; Parameters: "integration disable --provider antigravity"; Flags: runhidden; RunOnceId: "DisableAntigravity"

[Code]
const
  UninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\{8441EED6-7EE4-4267-AADE-8840188C4202}_is1';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  NewLine = #13#10;

var
  Repairing: Boolean;
  TaskOutput: String;

procedure CaptureTaskOutput(const Line: String; const Error, FirstLine: Boolean);
begin
  if not Error and (TaskOutput = '') and (Trim(Line) <> '') then
    TaskOutput := Copy(Trim(Line), 1, 500);
end;

// The CLI reports an error as text and successful commands as JSON. Show only error output.
procedure Configure(const Task, Parameters, Success, Failure: String;
                    var Summary: String; var Failed: Boolean);
var
  Message, Details: String;
  ResultCode: Integer;
begin
  if not WizardIsTaskSelected(Task) then Exit;
  TaskOutput := '';
  Details := '';
  try
    if not ExecAndLogOutput(ExpandConstant('{app}\agent-pet-cli.exe'), Parameters, '', SW_SHOWNORMAL,
                            ewWaitUntilTerminated, ResultCode, @CaptureTaskOutput) then
      Details := 'Unable to start the setup command. ' + SysErrorMessage(ResultCode)
    else if ResultCode <> 0 then begin
      Details := TaskOutput;
      if Details = '' then Details := 'Exit code ' + IntToStr(ResultCode) + '.';
    end;
  except
    Details := GetExceptionMessage;
  end;

  Message := Success;
  if Details <> '' then begin
    Message := Failure + ' ' + Details;
    Failed := True;
  end;
  Log('Agent Pet setup task ' + Task + ': ' + Message);
  if Summary <> '' then Summary := Summary + NewLine + NewLine;
  Summary := Summary + Message;
end;

// A stale registry entry can point to a folder reused by another Inno Setup application.
// Require its registered uninstaller and an Agent Pet executable that survived the damage.
function OwnsInstallFolder(const Folder: String): Boolean;
var
  Previous, UninstallCommand, Base: String;
begin
  Base := AddBackslash(Folder);
  Result := RegQueryStringValue(HKCU, UninstallKey, 'Inno Setup: App Path', Previous)
    and (CompareText(RemoveBackslashUnlessRoot(Previous), RemoveBackslashUnlessRoot(Folder)) = 0)
    and RegQueryStringValue(HKCU, UninstallKey, 'UninstallString', UninstallCommand)
    and (CompareText(UninstallCommand, '"' + Base + 'unins000.exe"') = 0)
    and FileExists(Base + 'unins000.exe') and FileExists(Base + 'unins000.dat')
    and (FileExists(Base + 'agent-pet.exe') or FileExists(Base + 'agent-pet-cli.exe')
         or FileExists(Base + 'agent-pet-updater.exe'));
end;

function IsRepair(const Folder: String): Boolean;
var
  Version: String;
begin
  Result := not FileExists(AddBackslash(Folder) + 'agent-pet.exe') or
    (RegQueryStringValue(HKCU, UninstallKey, 'DisplayVersion', Version) and (Version = '{#AppVersion}'));
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectTasks) and OwnsInstallFolder(WizardDirValue) and IsRepair(WizardDirValue);
end;

// Install only into a new/empty folder or a registered Agent Pet installation.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Folder: String;
  Found: TFindRec;
  Empty: Boolean;
begin
  Result := '';
  Repairing := False;
  Folder := ExpandConstant('{app}');
  if not DirExists(Folder) then Exit;
  if OwnsInstallFolder(Folder) then begin
    Repairing := IsRepair(Folder);
    Exit;
  end;
  Empty := True;
  if FindFirst(AddBackslash(Folder) + '*', Found) then
    try
      repeat
        if (Found.Name <> '.') and (Found.Name <> '..') then Empty := False;
      until (not Empty) or (not FindNext(Found));
    finally
      FindClose(Found);
    end;
  if not Empty then
    Result := 'The folder ' + Folder + ' already contains other files. Choose a new or empty folder for Agent Pet.';
end;

// Stops pets started from this installation only; a portable copy elsewhere keeps running.
procedure StopInstalledPet();
var
  Folder: String;
  ResultCode: Integer;
begin
  Folder := ExpandConstant('{app}') + '\';
  StringChangeEx(Folder, '''', '''''', True);
  Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
       '-NoProfile -NonInteractive -Command "Get-Process -Name agent-pet -ErrorAction SilentlyContinue | ' +
       'Where-Object { $_.Path -and $_.Path.StartsWith(''' + Folder + ''', [StringComparison]::OrdinalIgnoreCase) } | ' +
       'Stop-Process -Force"', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
end;

// Removes the login value only when it starts this installation, not another copy's registration.
procedure RemoveInstalledLogin();
var
  Value: String;
begin
  if RegQueryStringValue(HKCU, RunKey, 'Agent Pet', Value)
     and (CompareText(Value, '"' + ExpandConstant('{app}\agent-pet.exe') + '"') = 0) then
    RegDeleteValue(HKCU, RunKey, 'Agent Pet');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then begin
    StopInstalledPet();
    RemoveInstalledLogin();
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Summary: String;
  Failed: Boolean;
begin
  if CurStep <> ssPostInstall then Exit;
  // Repair and automatic updates restore package files without replaying saved setup tasks.
  if Repairing or (ExpandConstant('{param:AGENTPETUPDATE|0}') = '1') then Exit;
  Summary := '';
  Failed := False;
  Configure('claude', 'integration enable --provider claude',
            'Claude Code hooks configured. Restart Claude Code.', 'Could not configure Claude Code hooks.', Summary, Failed);
  Configure('codex', 'integration enable --provider codex',
            'Codex hooks configured. Restart Codex, then review and trust the hooks in /hooks.',
            'Could not configure Codex hooks.', Summary, Failed);
  Configure('login', 'autostart login enable', 'Start at sign-in enabled.',
            'Could not enable start at sign-in.', Summary, Failed);
  Configure('autostart', 'autostart enable', 'Start with agent sessions enabled.',
            'Could not enable start with agent sessions.', Summary, Failed);
  if (Summary = '') or WizardSilent then Exit;
  if Failed then begin
    Summary := Summary + NewLine + NewLine + 'To retry, open Agent Pet Settings. Use Agents for hooks or General > Startup for startup options.';
    SuppressibleMsgBox(Summary, mbError, MB_OK, IDOK);
  end else
    SuppressibleMsgBox(Summary, mbInformation, MB_OK, IDOK);
end;
