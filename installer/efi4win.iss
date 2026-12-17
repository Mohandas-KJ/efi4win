
#define AppName "efi4win"
#define AppVersion "1.0.0"
#define AppPublisher "efi4win Contributors"
#define AppExeName "efi4win.exe"

[Setup]
AppId={{C5E8B7D2-41A6-4F93-9B20-6D7A3E1F8054}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\efi4win
PrivilegesRequired=admin
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
ChangesEnvironment=yes
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\{#AppExeName}
OutputDir=..\dist
OutputBaseFilename=efi4win-{#AppVersion}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Files]
Source: "..\build\Release\efi4win.exe"; DestDir: "{app}"; Flags: ignoreversion

[Code]

const
  EnvironmentKey =
    'SYSTEM\CurrentControlSet\Control\Session Manager\Environment';

function NormalizePathEntry(const Value: string): string;
begin
  Result := RemoveBackslashUnlessRoot(Trim(Value));
end;

function SamePath(const A, B: string): Boolean;
begin
  Result :=
    CompareText(NormalizePathEntry(A),
                NormalizePathEntry(B)) = 0;
end;

function PathContains(const PathList, Target: string): Boolean;
var
  Remaining: string;
  Entry: string;
  SeparatorPos: Integer;
begin
  Result := False;
  Remaining := PathList;

  while True do
  begin
    SeparatorPos := Pos(';', Remaining);

    if SeparatorPos > 0 then
    begin
      Entry := Copy(Remaining, 1, SeparatorPos - 1);
      Delete(Remaining, 1, SeparatorPos);
    end
    else
      Entry := Remaining;

    if SamePath(Entry, Target) then
    begin
      Result := True;
      Exit;
    end;

    if SeparatorPos = 0 then
      Break;
  end;
end;

function AddPathEntry(const PathList, Target: string): string;
begin
  if PathContains(PathList, Target) then
    Result := PathList
  else if PathList = '' then
    Result := Target
  else
    Result := PathList + ';' + Target;
end;

function RemovePathEntry(const PathList, Target: string): string;
var
  Remaining: string;
  Entry: string;
  SeparatorPos: Integer;
  FirstEntry: Boolean;
begin
  Result := '';
  Remaining := PathList;
  FirstEntry := True;

  while True do
  begin
    SeparatorPos := Pos(';', Remaining);

    if SeparatorPos > 0 then
    begin
      Entry := Copy(Remaining, 1, SeparatorPos - 1);
      Delete(Remaining, 1, SeparatorPos);
    end
    else
      Entry := Remaining;

    if not SamePath(Entry, Target) then
    begin
      if not FirstEntry then
        Result := Result + ';';

      Result := Result + Entry;
      FirstEntry := False;
    end;

    if SeparatorPos = 0 then
      Break;
  end;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Paths: string;
  NewPaths: string;
  AppPath: string;
begin
  if CurStep = ssPostInstall then
  begin
    AppPath := ExpandConstant('{app}');
    Paths := '';

    RegQueryStringValue(
      HKEY_LOCAL_MACHINE,
      EnvironmentKey,
      'Path',
      Paths
    );

    NewPaths := AddPathEntry(Paths, AppPath);

    if (NewPaths <> Paths) and
       not RegWriteExpandStringValue(
         HKEY_LOCAL_MACHINE,
         EnvironmentKey,
         'Path',
         NewPaths
       ) then
      MsgBox(
        'Could not update the system PATH. ' +
        'You may need to add the installation directory manually.',
        mbError, MB_OK
      );
  end;
end;

procedure CurUninstallStepChanged(
  CurUninstallStep: TUninstallStep
);
var
  Paths: string;
  NewPaths: string;
  AppPath: string;
begin
  if CurUninstallStep = usUninstall then
  begin
    AppPath := ExpandConstant('{app}');

    if RegQueryStringValue(
      HKEY_LOCAL_MACHINE,
      EnvironmentKey,
      'Path',
      Paths
    ) then
    begin
      NewPaths := RemovePathEntry(Paths, AppPath);

      if (NewPaths <> Paths) and
         not RegWriteExpandStringValue(
           HKEY_LOCAL_MACHINE,
           EnvironmentKey,
           'Path',
           NewPaths
         ) then
        MsgBox(
          'Could not remove the efi4win directory from system PATH.',
          mbError, MB_OK
        );
    end;
  end;
end;
