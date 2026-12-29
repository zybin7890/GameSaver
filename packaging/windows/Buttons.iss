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
  TGraphicsStartup = record
    Version, DebugCallback, NoThread, NoCodecs: Cardinal;
  end;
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
function StartGraphics(var Token: Cardinal; var Options: TGraphicsStartup; Unused: Integer): Integer; external 'GdiplusStartup@gdiplus.dll stdcall';
procedure StopGraphics(Token: Cardinal); external 'GdiplusShutdown@gdiplus.dll stdcall';
function OpenSurface(DC: Integer; var Surface: Integer): Integer; external 'GdipCreateFromHDC@gdiplus.dll stdcall';
function CloseSurface(Surface: Integer): Integer; external 'GdipDeleteGraphics@gdiplus.dll stdcall';
function CopyBitmap(Bitmap, Kind, Width, Height, Flags: Integer): Integer; external 'CopyImage@user32.dll stdcall';
function DeleteBitmap(Bitmap: Integer): Boolean; external 'DeleteObject@gdi32.dll stdcall';
function OpenBitmap(Bitmap, Palette: Integer; var Image: Integer): Integer; external 'GdipCreateBitmapFromHBITMAP@gdiplus.dll stdcall';
function CloseBitmap(Image: Integer): Integer; external 'GdipDisposeImage@gdiplus.dll stdcall';
function Interpolation(Surface, Mode: Integer): Integer; external 'GdipSetInterpolationMode@gdiplus.dll stdcall';
function PixelOffset(Surface, Mode: Integer): Integer; external 'GdipSetPixelOffsetMode@gdiplus.dll stdcall';
function NewAttributes(var Attr: Integer): Integer; external 'GdipCreateImageAttributes@gdiplus.dll stdcall';
function FreeAttributes(Attr: Integer): Integer; external 'GdipDisposeImageAttributes@gdiplus.dll stdcall';
function SetWrap(Attr, Mode, Color, Clamp: Integer): Integer; external 'GdipSetImageAttributesWrapMode@gdiplus.dll stdcall';
function DrawScaled(Surface, Image, X, Y, W, H, SX, SY, SW, SH, Units, Attr, Callback, Data: Integer): Integer; external 'GdipDrawImageRectRectI@gdiplus.dll stdcall';
function ScaleMode(DC, Mode: Integer): Integer; external 'SetStretchBltMode@gdi32.dll stdcall';
function ScaleCopy(DC, X, Y, W, H, SrcDC, SX, SY, SW, SH, Mode: Integer): Boolean; external 'StretchBlt@gdi32.dll stdcall';
function Rounded(DC, X, Y, R, B, W, H: Integer): Boolean; external 'RoundRect@gdi32.dll stdcall';
var
  GraphicsToken: Cardinal;
  ButtonCallback, Hover, EdgeMode: Integer;
  Styled: array [1..6] of TNewButton;

function Tone(Light, Dark: String): TColor;
begin
  if IsDarkInstallMode then Result := StrToColor(Dark)
  else Result := StrToColor(Light);
end;

{ High quality bilinear sampling keeps the edge between the two source
  colours. GDI's HALFTONE filter adds a dark fringe and a bright rim. }
function DrawButtonSurface(DC: Integer; Bmp: TBitmap; Width, Height: Integer): Boolean;
var
  Surface, Image, Snapshot: Integer;
begin
  Result := False;
  if GraphicsToken = 0 then exit;
  if OpenSurface(DC, Surface) <> 0 then exit;
  { GDI+ requires an HBITMAP that has never been selected into a DC. }
  Snapshot := CopyBitmap(Bmp.Handle, 0, 0, 0, $2000);
  try
    if Snapshot = 0 then exit;
    if OpenBitmap(Snapshot, 0, Image) <> 0 then exit;
    try
      if Interpolation(Surface, 6) <> 0 then exit;
      if PixelOffset(Surface, 4) <> 0 then exit;
      Result := DrawScaled(Surface, Image, 0, 0, Width, Height, 0, 0, Bmp.Width, Bmp.Height, 2, EdgeMode, 0, 0) = 0;
    finally
      CloseBitmap(Image);
    end;
  finally
    if Snapshot <> 0 then DeleteBitmap(Snapshot);
    CloseSurface(Surface);
  end;
end;

procedure PaintButton(Btn: TNewButton; Role, DC: Integer);
var
  Bmp: TBitmap;
  C: TCanvas;
  W, H, R, X, Y, CueWidth, CueHeight: Integer;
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
    { One fixed outline for idle, hover, pressed and keyboard focus. }
    C.Pen.Color := Fill;
    C.Brush.Color := Fill;
    Rounded(C.Handle, 3, 3, W-3, H-3, R, R);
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
    { Use a short in-button cue when Windows requests visible keyboard focus. }
    if Focus and Btn.Enabled then begin
      CueWidth := ScaleX(14) * 3;
      CueHeight := ScaleY(1) * 3;
      X := (W - CueWidth) div 2;
      Y := H - ScaleY(6) * 3;
      C.Pen.Color := Ink;
      C.Brush.Color := Ink;
      Rounded(C.Handle, X, Y, X+CueWidth, Y+CueHeight, CueHeight, CueHeight);
    end;
    if DrawButtonSurface(DC, Bmp, Btn.Width, Btn.Height) then exit;
    ScaleMode(DC, 3);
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
var
  Startup: TGraphicsStartup;
begin
  if WizardSilent or HighContrastActive then exit;
  if ButtonCallback = 0 then begin
    Startup.Version := 1;
    Startup.DebugCallback := 0;
    Startup.NoThread := 0;
    Startup.NoCodecs := 0;
    if StartGraphics(GraphicsToken, Startup, 0) <> 0 then GraphicsToken := 0
    else if NewAttributes(EdgeMode) = 0 then
      { Mirror the edge texels instead of blending in an undefined background. }
      SetWrap(EdgeMode, 3, 0, 0);
    ButtonCallback := CreateCallback(@ButtonPaint);
  end;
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
  if EdgeMode <> 0 then FreeAttributes(EdgeMode);
  if GraphicsToken <> 0 then StopGraphics(GraphicsToken);
end;
