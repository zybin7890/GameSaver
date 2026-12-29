#define AppVersion "1.5.2"
[Setup]
AppId={{1A20E39B-B73C-45C1-800C-58B1D9B49151}
AppName=Game Saver
AppVersion={#AppVersion}
AppPublisher=zybin7890
AppPublisherURL=https://gamesaver.zybin.live/
AppSupportURL=https://github.com/zybin7890/GameSaver/issues
DefaultDirName={localappdata}\Programs\GameSaver
DefaultGroupName=GameSaver
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern dynamic windows11 hidebevels
WizardBackColor=#F7F8FA
WizardBackColorDynamicDark=#202020
DisableReadyPage=yes
WizardSizePercent=105,100
WizardImageFileDynamicDark=emblem.png
WizardSmallImageFileDynamicDark=emblem.png
WizardImageFile=emblem.png
WizardSmallImageFile=emblem.png
WizardImageStretch=yes
DisableWelcomePage=yes
DisableDirPage=no
ShowLanguageDialog=no
LicenseFile=payload\LICENSE
SetupIconFile=wizard.ico
UninstallDisplayIcon={app}\GameSaver.exe
OutputDir=.
OutputBaseFilename=GameSaver-v{#AppVersion}-win64-setup
Compression=lzma2/fast
SolidCompression=yes
VersionInfoVersion={#AppVersion}.0
AllowNoIcons=yes
DisableProgramGroupPage=yes
CloseApplications=force
CloseApplicationsFilter=GameSaver.exe,gs.exe,rclone.exe
RestartApplications=no
[Languages]
Name: "chinesesimp"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"
[Messages]
chinesesimp.SetupWindowTitle=安装 Game Saver
chinesesimp.ButtonBack=上一步
chinesesimp.ButtonNext=安装
chinesesimp.ButtonInstall=安装
chinesesimp.ButtonFinish=完成
chinesesimp.ButtonWizardBrowse=更改
chinesesimp.ButtonBrowse=更改
chinesesimp.WizardSelectDir=Game Saver
chinesesimp.SelectDirDesc=Windows 64 位  ·  v{#AppVersion}
chinesesimp.DiskSpaceMBLabel=需要 [mb] MB 可用空间
chinesesimp.DiskSpaceGBLabel=需要 [gb] GB 可用空间
chinesesimp.WizardInstalling=正在安装 Game Saver
chinesesimp.InstallingLabel=Windows 64 位  ·  v{#AppVersion}
chinesesimp.FinishedHeadingLabel=Game Saver 已安装
chinesesimp.FinishedLabel=在游戏库中选择游戏，即可备份存档。
chinesesimp.FinishedLabelNoIcons=打开 GameSaver.exe 即可备份存档。
english.SetupWindowTitle=Install Game Saver
english.ButtonBack=Back
english.ButtonNext=Install
english.ButtonInstall=Install
english.ButtonFinish=Done
english.ButtonWizardBrowse=Browse
english.ButtonBrowse=Browse
english.WizardSelectDir=Game Saver
english.SelectDirDesc=Windows 64-bit  ·  v{#AppVersion}
english.DiskSpaceMBLabel=[mb] MB required
english.DiskSpaceGBLabel=[gb] GB required
english.WizardInstalling=Installing Game Saver
english.InstallingLabel=Windows 64-bit  ·  v{#AppVersion}
english.FinishedHeadingLabel=Game Saver is ready
english.FinishedLabel=Choose a game in your library to back up its saves.
[CustomMessages]
chinesesimp.Shortcut=创建桌面快捷方式
chinesesimp.StartApp=打开 Game Saver
chinesesimp.InUse=程序仍在运行
chinesesimp.InUseNote=请等备份和同步完成。
chinesesimp.ClientName=桌面客户端
chinesesimp.AgentName=后台服务
chinesesimp.AutoClose=自动关闭，超时强制结束
chinesesimp.ContinueInstall=继续安装
chinesesimp.PathTitle=安装位置
chinesesimp.PathNote=现有存档和备份会留在原处。
chinesesimp.Accept=点击“安装”即同意
chinesesimp.Terms=许可协议
chinesesimp.Close=关闭
english.Shortcut=Create a desktop shortcut
english.StartApp=Open Game Saver
english.InUse=Apps are running
english.InUseNote=Let backups and sync finish before you continue.
english.ClientName=Desktop app
english.AgentName=Background service
english.AutoClose=Close apps automatically and force quit if needed
english.ContinueInstall=Continue
english.PathTitle=Installation folder
english.PathNote=Your saves and backups stay where they are.
english.Accept=By installing, you accept the
english.Terms=License
english.Close=Close
[Tasks]
Name: "desktopicon"; Description: "{cm:Shortcut}"; Flags: checkedonce
[Files]
Source: "payload\GameSaver.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\gs.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\rclone.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\NOTICE"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\THIRD-PARTY.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\CHANGELOG.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "payload\data\games_db.svdb"; DestDir: "{app}\data"; Flags: ignoreversion
[Icons]
Name: "{userprograms}\GameSaver"; Filename: "{app}\GameSaver.exe"; WorkingDir: "{app}"; Check: not WizardNoIcons
Name: "{userdesktop}\GameSaver"; Filename: "{app}\GameSaver.exe"; WorkingDir: "{app}"; Check: CreateDesktopShortcut
[Run]
Filename: "{app}\GameSaver.exe"; Description: "{cm:StartApp}"; Flags: nowait postinstall skipifsilent
[Code]
#include "Buttons.iss"
const
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';

function OwnAgent(Value, Agent: String): Boolean;
var
  Path: String;
begin
  Path := ExpandConstant('{app}\') + Agent;
  Result := (CompareText(Value, Path) = 0) or (CompareText(Value, '"' + Path + '"') = 0);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  CurrentValue, LegacyValue: String;
  LegacyOwned, CurrentOld: Boolean;
begin
  if CurStep <> ssPostInstall then exit;
  CurrentValue := '';
  RegQueryStringValue(HKCU, RunKey, 'GameSaver', CurrentValue);
  CurrentOld := OwnAgent(CurrentValue, 'gamesaver_agent.exe');
  LegacyOwned := RegQueryStringValue(HKCU, RunKey, 'GameSaverAgent', LegacyValue) and
    OwnAgent(LegacyValue, 'gamesaver_agent.exe');
  if CurrentOld or (LegacyOwned and (CurrentValue = '')) then begin
    if not RegWriteStringValue(HKCU, RunKey, 'GameSaver', '"' + ExpandConstant('{app}\gs.exe') + '"') then begin
      Log('Unable to move the startup entry. Keeping the previous agent.');
      exit;
    end;
  end;
  if LegacyOwned then
    RegDeleteValue(HKCU, RunKey, 'GameSaverAgent');
  if FileExists(ExpandConstant('{app}\gamesaver_agent.exe')) then
    if not DeleteFile(ExpandConstant('{app}\gamesaver_agent.exe')) then
      Log('The older agent is still in use. Close it before starting gs.');
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Value: String;
begin
  if CurUninstallStep <> usUninstall then exit;
  if RegQueryStringValue(HKCU, RunKey, 'GameSaver', Value) and
      (OwnAgent(Value, 'gs.exe') or OwnAgent(Value, 'gamesaver_agent.exe')) then
    RegDeleteValue(HKCU, RunKey, 'GameSaver');
  if RegQueryStringValue(HKCU, RunKey, 'GameSaverAgent', Value) and OwnAgent(Value, 'gamesaver_agent.exe') then
    RegDeleteValue(HKCU, RunKey, 'GameSaverAgent');
end;

var
  DesktopOption, CloseOption: TNewCheckBox;
  AppNames, AppFiles: array[0..1] of TNewStaticText;
  AppHints: TArrayOfString;
  AppListCallback: Integer;
  Agreement: TNewButton;
  AcceptNote: TNewStaticText;
  FolderFrame, Track: TBitmapImage;
  Percent: TNewStaticText;
  LastPercent: Integer;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
var
  P, W, H, X: Integer;
  C: TCanvas;
begin
  if WizardSilent or (MaxProgress <= 0) or (Track = nil) then exit;
  P := Trunc(100.0 * CurProgress / MaxProgress);
  if P = LastPercent then exit;
  LastPercent := P;
  Percent.Caption := IntToStr(P) + '%';
  W := Track.Width * 3; H := Track.Height * 3;
  Track.Bitmap.Width := W;
  Track.Bitmap.Height := H;
  C := Track.Bitmap.Canvas;
  C.Brush.Color := Tone('#F7F8FA', '#202020');
  C.Pen.Color := C.Brush.Color;
  C.Rectangle(0, 0, W, H);
  C.Brush.Color := Tone('#E1E5EB', '#3E3E3E');
  C.Pen.Color := C.Brush.Color;
  Rounded(C.Handle, 0, 0, W, H, H, H);
  X := P * W div 100;
  if X > 0 then begin
    C.Brush.Color := Tone('#0566CA', '#70C4FF');
    C.Pen.Color := C.Brush.Color;
    Rounded(C.Handle, 0, 0, X, H, H, H);
  end;
  Track.Invalidate;
end;

procedure DrawFolderFrame(Sender: TObject);
var
  W, H, R: Integer;
  Canvas: TCanvas;
  Edge: TColor;
begin
  W := FolderFrame.Width * 3;
  H := FolderFrame.Height * 3;
  R := ScaleY(8) * 6;
  FolderFrame.Bitmap.Width := W;
  FolderFrame.Bitmap.Height := H;
  Canvas := FolderFrame.Bitmap.Canvas;
  Canvas.Brush.Color := Tone('#F7F8FA', '#202020');
  Canvas.Pen.Color := Canvas.Brush.Color;
  Canvas.Rectangle(0, 0, W, H);
  Edge := Tone('#D9DEE6', '#494949');
  if WizardForm.DirEdit.Focused then Edge := Tone('#0566CA', '#70C4FF');
  Canvas.Pen.Color := Edge;
  Canvas.Brush.Color := Edge;
  Rounded(Canvas.Handle, 3, 3, W-3, H-3, R, R);
  Canvas.Pen.Color := WizardForm.DirEdit.Color;
  Canvas.Brush.Color := Canvas.Pen.Color;
  Rounded(Canvas.Handle, 6, 6, W-6, H-6, R-5, R-5);
  FolderFrame.Invalidate;
end;

procedure FocusFolder(Sender: TObject);
begin
  WizardForm.ActiveControl := WizardForm.DirEdit;
end;

procedure QuietLabel(LabelCtrl: TNewStaticText);
begin
  if not HighContrastActive then begin
    LabelCtrl.StyleElements := LabelCtrl.StyleElements - [seFont];
    LabelCtrl.Font.Color := Tone('#536172', '#B9BDC4');
  end;
end;

procedure PlaceButton(Btn: TNewButton; X, Y, W, H: Integer);
begin
  Btn.SetBounds(X, Y, W, H);
end;

procedure ShowLicense(Sender: TObject);
var
  View: TSetupForm;
  Copy: TNewMemo;
  Close: TNewButton;
begin
  View := CreateCustomForm(500, 320, False, True);
  try
    View.ClientWidth := WizardForm.ClientWidth;
    View.ClientHeight := WizardForm.ClientHeight;
    View.Caption := CustomMessage('Terms');
    Copy := TNewMemo.Create(View);
    Copy.Parent := View;
    Copy.SetBounds(ScaleX(18), ScaleY(16), View.ClientWidth-ScaleX(36), View.ClientHeight-ScaleY(80));
    Copy.ReadOnly := True;
    Copy.WordWrap := True;
    Copy.ScrollBars := ssVertical;
    Copy.Lines.Assign(WizardForm.LicenseMemo.Lines);
    Copy.SelStart := 0;
    Close := TNewButton.Create(View);
    Close.Parent := View;
    Close.Caption := CustomMessage('Close');
    Close.ModalResult := mrOK;
    Close.Default := True;
    Close.Cancel := True;
    PlaceButton(Close, View.ClientWidth-ScaleX(108), View.ClientHeight-ScaleY(49), ScaleX(90), ScaleY(33));
    StyleButton(Close, RoleClose);
    View.ActiveControl := Close;
    View.FlipAndCenterIfNeeded(True, WizardForm, False);
    View.ShowModal();
  finally
    View.Free();
  end;
end;

procedure ArrangeFooter;
var
  Y, H, Margin: Integer;
begin
  Margin := ScaleX(28);
  H := ScaleY(35);
  Y := WizardForm.ClientHeight - ScaleY(19) - H;
  PlaceButton(WizardForm.NextButton, WizardForm.ClientWidth - Margin - ScaleX(110), Y, ScaleX(110), H);
  PlaceButton(WizardForm.CancelButton, WizardForm.NextButton.Left - ScaleX(92), Y, ScaleX(80), H);
  PlaceButton(WizardForm.BackButton, Margin, Y, ScaleX(85), H);
  AcceptNote.Left := Margin;
  AcceptNote.Top := Y + (H - AcceptNote.Height) div 2;
  PlaceButton(Agreement, Margin+AcceptNote.Width+ScaleX(2), Y, ScaleX(58), H);
end;

procedure InitializeWizard;
var
  L, W, Y, H, D: Integer;
  Hint: TNewStaticText;
begin
  WizardForm.ClientHeight := ScaleY(326);
  WizardForm.DirEdit.Font.Size := 10;
  if not HighContrastActive then begin
    WizardForm.DirEdit.StyleElements := WizardForm.DirEdit.StyleElements - [seBorder, seFont, seClient];
    WizardForm.DirEdit.BorderStyle := bsNone;
    WizardForm.DirEdit.Color := Tone('#FFFFFF', '#303030');
    WizardForm.DirEdit.Font.Color := Tone('#131C27', '#FFFFFF');
  end;
  L := ScaleX(28);
  W := WizardForm.ClientWidth - 2*L;
  H := ScaleY(102);
  D := ScaleY(56);
  WizardForm.OuterNotebook.Height := WizardForm.ClientHeight - ScaleY(68);
  WizardForm.MainPanel.Height := H;
  WizardForm.WizardSmallBitmapImage.BackColor := Tone('#F7F8FA', '#202020');
  WizardForm.WizardBitmapImage2.BackColor := Tone('#F7F8FA', '#202020');
  WizardForm.WizardSmallBitmapImage.SetBounds(L, ScaleY(23), D, D);
  WizardForm.PageNameLabel.SetBounds(L + D + ScaleX(16), ScaleY(25), W-D-ScaleX(18), ScaleY(32));
  WizardForm.PageNameLabel.Font.Size := 17;
  WizardForm.PageNameLabel.Font.Style := [fsBold];
  WizardForm.PageDescriptionLabel.SetBounds(WizardForm.PageNameLabel.Left, ScaleY(58), W-D-ScaleX(18), ScaleY(34));
  QuietLabel(WizardForm.PageDescriptionLabel);

  WizardForm.InnerNotebook.SetBounds(L, H, W, WizardForm.ClientHeight - H - ScaleY(74));
  WizardForm.SelectDirBitmapImage.Visible := False;
  WizardForm.SelectDirBrowseLabel.Visible := False;
  WizardForm.SelectDirLabel.SetBounds(0, ScaleY(12), W div 2 - ScaleX(3), ScaleY(23));
  WizardForm.SelectDirLabel.Caption := CustomMessage('PathTitle');
  WizardForm.SelectDirLabel.Font.Style := [fsBold];
  WizardForm.DiskSpaceLabel.AutoSize := False;
  WizardForm.DiskSpaceLabel.Alignment := taRightJustify;
  WizardForm.DiskSpaceLabel.SetBounds(W div 2, ScaleY(12), W div 2, ScaleY(24));
  QuietLabel(WizardForm.DiskSpaceLabel);

  Y := ScaleY(39);
  PlaceButton(WizardForm.DirBrowseButton, W-ScaleX(83), Y, ScaleX(83), ScaleY(31));
  if not HighContrastActive then begin
    FolderFrame := TBitmapImage.Create(WizardForm);
    FolderFrame.Parent := WizardForm.SelectDirPage;
    FolderFrame.AutoSize := False;
    FolderFrame.Stretch := True;
    FolderFrame.SetBounds(0, Y, W - ScaleX(95), WizardForm.DirBrowseButton.Height);
    FolderFrame.OnClick := @FocusFolder;
    WizardForm.DirEdit.Width := FolderFrame.Width - ScaleX(22);
    WizardForm.DirEdit.Left := ScaleX(11);
    WizardForm.DirEdit.OnEnter := @DrawFolderFrame;
    WizardForm.DirEdit.OnExit := @DrawFolderFrame;
    DrawFolderFrame(nil);
  end else begin
    WizardForm.DirEdit.Width := W - ScaleX(95);
    WizardForm.DirEdit.Left := 0;
  end;
  WizardForm.DirEdit.Top := Y + (WizardForm.DirBrowseButton.Height - WizardForm.DirEdit.Height) div 2;
  Hint := TNewStaticText.Create(WizardForm);
  Hint.Parent := WizardForm.SelectDirPage;
  Hint.AutoSize := False;
  Hint.WordWrap := True;
  Hint.SetBounds(0, ScaleY(77), W, ScaleY(36));
  Hint.Caption := CustomMessage('PathNote');
  QuietLabel(Hint);
  DesktopOption := TNewCheckBox.Create(WizardForm);
  DesktopOption.Parent := WizardForm.SelectDirPage;
  DesktopOption.SetBounds(0, ScaleY(116), W, ScaleY(24));
  DesktopOption.Caption := CustomMessage('Shortcut');
  DesktopOption.Checked := (GetPreviousData('Shortcut', '1') = '1') and not WizardNoIcons;
  if ExpandConstant('{param:TASKS|auto}') <> 'auto' then
    DesktopOption.Checked := Lowercase(ExpandConstant('{param:TASKS|}')) = 'desktopicon';
  AcceptNote := TNewStaticText.Create(WizardForm);
  AcceptNote.Parent := WizardForm;
  AcceptNote.AutoSize := True;
  AcceptNote.Caption := CustomMessage('Accept');
  QuietLabel(AcceptNote);
  Agreement := TNewButton.Create(WizardForm);
  Agreement.Parent := WizardForm;
  Agreement.Cursor := crHand;
  Agreement.Caption := CustomMessage('Terms');
  Agreement.OnClick := @ShowLicense;
  StyleButton(Agreement, RoleTerms);
  Agreement.Visible := False;

  WizardForm.StatusLabel.SetBounds(0, ScaleY(25), W-ScaleX(69), ScaleY(24));
  WizardForm.FilenameLabel.SetBounds(0, ScaleY(81), W, ScaleY(48));
  QuietLabel(WizardForm.FilenameLabel);
  if not (HighContrastActive or WizardSilent) then begin
    WizardForm.ProgressGauge.Visible := False;
    LastPercent := -1;
    Track := TBitmapImage.Create(WizardForm);
    Track.Parent := WizardForm.InstallingPage;
    Track.AutoSize := False;
    Track.Stretch := True;
    Track.SetBounds(0, ScaleY(58), W, ScaleY(7));
    Percent := TNewStaticText.Create(WizardForm);
    Percent.Parent := WizardForm.InstallingPage;
    Percent.AutoSize := False;
    Percent.Alignment := taRightJustify;
    Percent.SetBounds(W-ScaleX(64), ScaleY(25), ScaleX(64), ScaleY(24));
    CurInstallProgressChanged(0, 100);
  end else
    WizardForm.ProgressGauge.SetBounds(0, ScaleY(58), W, ScaleY(10));
  WizardForm.WizardBitmapImage2.SetBounds(L, ScaleY(23), D, D);
  WizardForm.FinishedHeadingLabel.SetBounds(WizardForm.PageNameLabel.Left, ScaleY(25), W-D-ScaleX(16), ScaleY(33));
  WizardForm.FinishedHeadingLabel.Font.Size := 17;
  WizardForm.FinishedLabel.SetBounds(WizardForm.PageNameLabel.Left, ScaleY(58), W-D-ScaleX(16), ScaleY(41));
  QuietLabel(WizardForm.FinishedLabel);
  ArrangeFooter;
  StyleButton(WizardForm.NextButton, RoleMain);
  StyleButton(WizardForm.CancelButton, RoleMinor);
  StyleButton(WizardForm.BackButton, RoleBack);
  StyleButton(WizardForm.DirBrowseButton, RoleBrowse);
end;

{ Keep Restart Manager's decision and file detection. Only replace its compact
  conflict view, never the error or restart prompts that share this page. }
procedure ChooseCloseMode(Sender: TObject);
begin
  if CloseOption.Checked then WizardForm.PreparingYesRadio.Checked := True
  else WizardForm.PreparingNoRadio.Checked := True;
end;

procedure ClearRunningApps;
var
  I: Integer;
begin
  if CloseOption = nil then exit;
  CloseOption.Visible := False;
  for I := 0 to 1 do begin
    AppNames[I].Visible := False;
    AppFiles[I].Visible := False;
  end;
end;

{ Keep one row per Restart Manager entry. Show the full name on hover. }
function AppListProc(Window, Msg, W, L, ID, Data: Integer): Integer;
var
  Row: Integer;
begin
  if Msg = $0200 then begin
    Row := (SendMessage(Window, $00D7, 0, L) shr 16) and $FFFF;
    if Row < GetArrayLength(AppHints) then
      WizardForm.PreparingMemo.Hint := AppHints[Row];
  end else if Msg = $0082 then
    DetachPaint(Window, AppListCallback, ID);
  Result := NormalPaint(Window, Msg, W, L);
end;

procedure CompactProcessList(List: TNewMemo);
var
  I, Limit: Integer;
  Name, Short: String;
  Measure: TBitmap;
begin
  List.WordWrap := False;
  List.ScrollBars := ssNone;
  List.ShowHint := True;
  List.Hint := '';
  SetArrayLength(AppHints, List.Lines.Count);
  Measure := TBitmap.Create;
  try
    Measure.Canvas.Font.Assign(List.Font);
    Limit := List.Width - ScaleX(30);
    for I := 0 to List.Lines.Count-1 do begin
      Name := Trim(List.Lines[I]);
      Short := Name;
      if Name = 'Game Saver - 游戏存档云端管家' then Short := 'GameSaver.exe'
      else if Name = 'GameSaver Background Service (gs)' then Short := 'gs.exe'
      else if (Length(Name) > 40) or (Measure.Canvas.TextWidth(Name) > Limit) then begin
        Short := Copy(Name, 1, 39);
        while (Length(Short) > 1) and (Measure.Canvas.TextWidth(Short + '…') > Limit) do
          Delete(Short, Length(Short), 1);
        Short := Trim(Short) + '…';
      end;
      if Short <> Name then AppHints[I] := Name else AppHints[I] := '';
      List.Lines[I] := Short;
    end;
  finally
    Measure.Free;
  end;
end;

procedure ShowRunningApps;
var
  I, W, Y, LineHeight, Rows: Integer;
  Icon: TComponent;
  List: TNewMemo;
  Known: Boolean;
  Name: String;
begin
  List := WizardForm.PreparingMemo;
  if WizardSilent or not List.Visible or not WizardForm.PreparingYesRadio.Visible then exit;
  W := WizardForm.InnerNotebook.Width;
  WizardForm.PageNameLabel.Caption := CustomMessage('InUse');
  WizardForm.PageDescriptionLabel.Caption := CustomMessage('InUseNote');
  WizardForm.NextButton.Caption := CustomMessage('ContinueInstall');
  Icon := WizardForm.FindComponent('FPreparingErrorBitmapImage');
  if Icon <> nil then TBitmapImage(Icon).Visible := False;
  WizardForm.PreparingLabel.Visible := False;

  if CloseOption = nil then begin
    for I := 0 to 1 do begin
      AppNames[I] := TNewStaticText.Create(WizardForm);
      AppNames[I].Parent := List.Parent;
      AppNames[I].AutoSize := False;
      AppNames[I].Font.Style := [fsBold];
      AppFiles[I] := TNewStaticText.Create(WizardForm);
      AppFiles[I].Parent := List.Parent;
      AppFiles[I].AutoSize := False;
      AppFiles[I].Alignment := taRightJustify;
      QuietLabel(AppFiles[I]);
    end;
    CloseOption := TNewCheckBox.Create(WizardForm);
    CloseOption.Parent := List.Parent;
    CloseOption.Caption := CustomMessage('AutoClose');
    CloseOption.OnClick := @ChooseCloseMode;
    ClearRunningApps;
  end;

  Known := (List.Lines.Count >= 1) and (List.Lines.Count <= 2);
  if Known then
    for I := 0 to List.Lines.Count-1 do begin
      Name := Trim(List.Lines[I]);
      if Name = 'Game Saver - 游戏存档云端管家' then begin
        AppNames[I].Caption := CustomMessage('ClientName');
        AppFiles[I].Caption := 'GameSaver.exe';
      end else if Name = 'GameSaver Background Service (gs)' then begin
        AppNames[I].Caption := CustomMessage('AgentName');
        AppFiles[I].Caption := 'gs.exe';
      end else Known := False;
    end;
  if Known then begin
    List.Visible := False;
    for I := 0 to List.Lines.Count-1 do begin
      Y := ScaleY(13 + I*38);
      AppNames[I].SetBounds(0, Y, W - ScaleX(130), ScaleY(24));
      AppFiles[I].SetBounds(W - ScaleX(126), Y, ScaleX(126), ScaleY(24));
      AppNames[I].Visible := True;
      AppFiles[I].Visible := True;
    end;
  end else begin
    { Other applications can also hold files open. }
    List.BorderStyle := bsNone;
    if not HighContrastActive then begin
      List.StyleElements := List.StyleElements - [seClient, seFont];
      List.Color := Tone('#F7F8FA', '#202020');
      List.Font.Color := Tone('#131C27', '#FFFFFF');
    end;
    List.SetBounds(0, ScaleY(10), W, ScaleY(94));
    CompactProcessList(List);
    { Measure a full row in the actual font
      using EM_LINEINDEX and EM_POSFROMCHAR before deciding on a scrollbar. }
    Rows := SendMessage(List.Handle, $00BA, 0, 0);
    if Rows > 1 then begin
      I := SendMessage(List.Handle, $00BB, 1, 0);
      LineHeight := (SendMessage(List.Handle, $00D6, I, 0) shr 16) -
                    (SendMessage(List.Handle, $00D6, 0, 0) shr 16);
      if LineHeight <= 0 then LineHeight := ScaleY(19);
      if Rows > (List.Height - 2) div LineHeight then begin
        List.Height := ((List.Height - 2) div LineHeight) * LineHeight + 2;
        List.ScrollBars := ssVertical;
      end;
    end;
    if AppListCallback = 0 then AppListCallback := CreateCallback(@AppListProc);
    AttachPaint(List.Handle, AppListCallback, PaintID, 0);
  end;
  CloseOption.SetBounds(0, ScaleY(116), W, ScaleY(24));
  CloseOption.Checked := WizardForm.PreparingYesRadio.Checked;
  CloseOption.Visible := True;
  WizardForm.PreparingYesRadio.Visible := False;
  WizardForm.PreparingNoRadio.Visible := False;
  WizardForm.ActiveControl := WizardForm.NextButton;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  ClearRunningApps;
  if CurPageID = wpPreparing then ShowRunningApps;
  Agreement.Visible := CurPageID = wpSelectDir;
  AcceptNote.Visible := Agreement.Visible;
  if CurPageID = wpSelectDir then begin
    WizardForm.SelectDirLabel.Caption := CustomMessage('PathTitle');
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
    if not WizardSilent then WizardForm.ActiveControl := WizardForm.NextButton;
  end;
  ArrangeFooter;
  if CurPageID = wpInstalling then begin
    WizardForm.CancelButton.Left := WizardForm.ClientWidth - ScaleX(28) - WizardForm.CancelButton.Width;
    if Track <> nil then WizardForm.ProgressGauge.Visible := False;
  end;
  if CurPageID = wpFinished then begin
    WizardForm.FinishedLabel.Caption := SetupMessage(msgFinishedLabel);
    WizardForm.RunList.SetBounds(ScaleX(28), ScaleY(119), WizardForm.ClientWidth-ScaleX(56), ScaleY(116));
  end;
end;

function CreateDesktopShortcut: Boolean; forward;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  { A companion Linux package can stay beside setup without being installed. }
  if FileExists(ExpandConstant('{src}\GameSaver-Server.run')) then
    SetPreviousData(PreviousDataKey, 'ServerSource', ExpandConstant('{src}'));
  if CreateDesktopShortcut then SetPreviousData(PreviousDataKey, 'Shortcut', '1')
  else SetPreviousData(PreviousDataKey, 'Shortcut', '0');
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  if (CurPageID = wpSelectDir) and not WizardSilent then begin
    if DesktopOption.Checked then WizardSelectTasks('desktopicon')
    else WizardSelectTasks('!desktopicon');
  end;
  Result := True;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = wpSelectTasks) or (PageID = wpLicense);
end;

function CreateDesktopShortcut: Boolean;
begin
  if WizardSilent then Result := WizardIsTaskSelected('desktopicon') and not WizardNoIcons
  else Result := DesktopOption.Checked;
end;

procedure DeinitializeSetup;
begin
  if AppListCallback <> 0 then
    DetachPaint(WizardForm.PreparingMemo.Handle, AppListCallback, PaintID);
  UnstyleButtons;
end;
