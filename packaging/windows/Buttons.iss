{ Keep real TNewButton controls, including tab order and screen-reader names.
  Only paint their surface. High contrast mode retains all system styling. }
const
  PaintID = 150;
  RoleMain = 1;
  RoleMinor = 2;
  RoleBrowse = 3;
  RoleBack = 4;
  RoleClose = 5;
  RoleTerms = 6;
type
  TPaintData = record
    dc, erase, left, top, right, bottom, restore, update: Integer;
    reserved: array [0..7] of Integer;
  end;
  TMouseTrace = record
    Size, Flags, Window, Millis: Integer;
  end;
function AttachPaint(Window, Proc, ID, Data: Integer): Boolean; external 'SetWindowSubclass@comctl32.dll stdcall';
function DetachPaint(Window, Proc, ID: Integer): Boolean; external 'RemoveWindowSubclass@comctl32.dll stdcall';
function NormalPaint(Window, Msg, W, L: Integer): Integer; external 'DefSubclassProc@comctl32.dll stdcall';
function BeginButton(Window: Integer; var Paint: TPaintData): Integer; external 'BeginPaint@user32.dll stdcall';
function EndButton(Window: Integer; var Paint: TPaintData): Boolean; external 'EndPaint@user32.dll stdcall';
function RedrawButton(Window, Rect, Erase: Integer): Boolean; external 'InvalidateRect@user32.dll stdcall';
function TraceMouse(var Trace: TMouseTrace): Boolean; external 'TrackMouseEvent@user32.dll stdcall';
function ButtonFocus: Integer; external 'GetFocus@user32.dll stdcall';
function ScaleMode(DC, Mode: Integer): Integer; external 'SetStretchBltMode@gdi32.dll stdcall';
function SetBrushOffset(DC, X, Y, Old: Integer): Boolean; external 'SetBrushOrgEx@gdi32.dll stdcall';
function ScaleCopy(DC, X, Y, W, H, SrcDC, SX, SY, SW, SH, Mode: Integer): Boolean; external 'StretchBlt@gdi32.dll stdcall';
function Rounded(DC, X, Y, R, B, W, H: Integer): Boolean; external 'RoundRect@gdi32.dll stdcall';
var
  ButtonCallback, Hover: Integer;
  Styled: array [1..6] of TNewButton;

function Tone(Light, Dark: String): TColor;
begin
  if IsDarkInstallMode then Result := StrToColor(Dark)
  else Result := StrToColor(Light);
end;

procedure PaintButton(Btn: TNewButton; Role, DC: Integer);
var
  Bmp: TBitmap;
  C: TCanvas;
  W, H, R, Inset, X, Y: Integer;
  Surface, Fill, Ink: TColor;
  Hot, Pressed, Focus: Boolean;
  Text: String;
begin
  if (DC = 0) or (Btn.Width < 1) or (Btn.Height < 1) then exit;
  Hot := Hover = Btn.Handle;
  Pressed := (SendMessage(Btn.Handle, $F2, 0, 0) and 4) <> 0;
  Focus := (ButtonFocus = Btn.Handle) and ((SendMessage(Btn.Handle, $129, 0, 0) and 1) = 0);
  Surface := Tone('#F7F8FA', '#202020');
  Fill := Tone('#E8EBEF', '#353535');
  Ink := Tone('#1F2937', '#F5F6F7');
  if not Btn.Enabled then begin
    Fill := Tone('#E9EBEE', '#2F2F2F');
    Ink := Tone('#838891', '#929292');
  end else if Role = RoleMain then begin
    Ink := Tone('#FFFFFF', '#062546');
    Fill := Tone('#0566CA', '#70C4FF');
    if Hot then Fill := Tone('#0759B0', '#93D3FF');
    if Pressed then Fill := Tone('#09498D', '#49ADEE');
  end else begin
    if (Role = RoleMinor) or (Role = RoleBack) then Fill := Surface;
    if Role = RoleTerms then begin
      Fill := Surface;
      Ink := Tone('#0058B0', '#76C7FF');
    end;
    if Hot then Fill := Tone('#DDE2E9', '#414141');
    if Pressed then Fill := Tone('#D1D6DB', '#303030');
  end;
  Bmp := TBitmap.Create;
  try
    { Supersample the small surface to avoid coloured type fringes and jagged corners. }
    W := Btn.Width * 3;
    H := Btn.Height * 3;
    Bmp.Width := W;
    Bmp.Height := H;
    C := Bmp.Canvas;
    C.Brush.Color := Surface;
    C.Pen.Color := Surface;
    C.Rectangle(0, 0, W, H);
    R := ScaleY(8) * 6;
    Inset := 3;
    if Focus and Btn.Enabled then begin
      C.Pen.Color := Ink;
      C.Brush.Color := Tone('#163E65', '#C2E4FF');
      Rounded(C.Handle, 0, 0, W, H, R, R);
      C.Pen.Color := Surface;
      C.Brush.Color := Surface;
      Rounded(C.Handle, 5, 5, W-5, H-5, R-4, R-4);
      Inset := 10;
    end;
    C.Pen.Color := Fill;
    C.Brush.Color := Fill;
    Rounded(C.Handle, Inset, Inset, W-Inset, H-Inset, R, R);
    C.Font.Name := WizardForm.Font.Name;
    C.Font.Height := -ScaleY(12) * 3;
    if Role = RoleTerms then C.Font.Height := WizardForm.Font.Height * 3;
    C.Font.Color := Ink;
    if Role = RoleMain then C.Font.Style := [fsBold];
    Text := Btn.Caption;
    StringChangeEx(Text, '&', '', True);
    X := (W - C.TextWidth(Text)) div 2;
    Y := (H - C.TextHeight(Text)) div 2;
    C.TextOut(X,Y,Text);
    ScaleMode(DC, 4);
    SetBrushOffset(DC,0,0,0);
    ScaleCopy(DC,0,0,Btn.Width,Btn.Height,C.Handle,0,0,W,H,$CC0020);
  finally
    Bmp.Free();
  end;
end;

function ButtonPaint(Window, Msg, W, L, ID, Role: Integer): Integer;
var
  Paint: TPaintData;
  Trace: TMouseTrace;
  DC: Integer;
begin
  Result := 0;
  if Msg = $82 then begin
    DetachPaint(Window, ButtonCallback, ID);
    Styled[Role] := nil;
  end else if Msg = $F then begin
    DC := BeginButton(Window, Paint);
    try
      PaintButton(Styled[Role], Role, DC);
    finally
      EndButton(Window, Paint);
    end;
    exit;
  end else if (Msg = $318) or (Msg = $317) then begin
    PaintButton(Styled[Role], Role, W);
    exit;
  end else if Msg = $14 then begin
    Result := 1;
    exit;
  end else if (Msg = $200) and (Hover <> Window) then begin
    Hover := Window;
    Trace.Size := 16; Trace.Flags := 2; Trace.Window := Window; Trace.Millis := 0;
    TraceMouse(Trace);
    RedrawButton(Window,0,0);
  end else if Msg = $2A3 then begin
    if Hover = Window then Hover := 0;
    RedrawButton(Window,0,0);
  end;
  Result := NormalPaint(Window, Msg, W, L);
  if (Msg = 7) or (Msg = 8) or (Msg = 10) or (Msg = 12) or (Msg = $F3) or (Msg = $128) then
    RedrawButton(Window,0,0);
end;

procedure StyleButton(Btn: TNewButton; Role: Integer);
begin
  if WizardSilent or HighContrastActive then exit;
  if ButtonCallback = 0 then ButtonCallback := CreateCallback(@ButtonPaint);
  Styled[Role] := Btn;
  AttachPaint(Btn.Handle, ButtonCallback, PaintID, Role);
end;

procedure UnstyleButtons;
var I: Integer;
begin
  for I := RoleMain to RoleTerms do
    if Styled[I] <> nil then begin
      DetachPaint(Styled[I].Handle, ButtonCallback, PaintID);
      Styled[I] := nil;
    end;
end;
