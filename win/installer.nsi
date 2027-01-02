; Cilpa for Windows: the installer. Built by build.sh with NSIS.
Unicode true
!include MUI2.nsh
!include LogicLib.nsh
!include x64.nsh
!include WinVer.nsh
Name "Cilpa"
OutFile "${OUT}"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
BrandingText "Cilpa ${VER}"
VIProductVersion "${VER}.0"
VIAddVersionKey "ProductName" "Cilpa"
VIAddVersionKey "FileDescription" "Cilpa installer"
VIAddVersionKey "FileVersion" "${VER}"
VIAddVersionKey "ProductVersion" "${VER}"
VIAddVersionKey "CompanyName" "internetadraugi"
VIAddVersionKey "LegalCopyright" ""
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Cilpa"
!define WV "Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}"
Var Target
Var Failed

!define MUI_ICON "cilpa.ico"
!define MUI_UNICON "cilpa.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "side.bmp"
!define MUI_WELCOMEFINISHPAGE_BITMAP_STRETCH AspectFitHeight
!define MUI_WELCOMEPAGE_TITLE "Cilpa ${VER}"
!define MUI_WELCOMEPAGE_TEXT "A granular loop synthesizer, as a 64-bit VST3 instrument.$\r$\n$\r$\nClose your music app before you continue. If an earlier version is installed, this one replaces it, and songs made with it still open.$\r$\n$\r$\nIt goes into the folder where music apps look for VST3 plug-ins:$\r$\nC:\Program Files\Common Files\VST3"
!define MUI_FINISHPAGE_TITLE "Cilpa is installed"
!define MUI_FINISHPAGE_TEXT "Open your music app and look for Cilpa among the VST3 instruments. If it is not there, rescan plug-ins in the app's settings."
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

!macro FindTarget
  SetShellVarContext all
  SetRegView 64
  StrCpy $Target "$COMMONFILES64\VST3\Cilpa.vst3"
!macroend

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "Cilpa needs 64-bit Windows." /SD IDOK
    Abort
  ${EndIf}
  ${IfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "Cilpa needs Windows 10 or 11." /SD IDOK
    Abort
  ${EndIf}
  !insertmacro FindTarget
FunctionEnd
Function un.onInit
  !insertmacro FindTarget
FunctionEnd

; A plug-in that is loaded cannot be renamed, so this finds out before anything is changed.
!macro MoveAside un
Function ${un}MoveAside
  StrCpy $Failed 0
  again:
  ${If} ${FileExists} "$Target\Contents\x86_64-win\Cilpa.vst3"
    ClearErrors
    Delete "$Target\Contents\x86_64-win\Cilpa.vst3"
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Cilpa is in use. Close your music app, then try again." /SD IDCANCEL IDRETRY again
      StrCpy $Failed 1
      Return
    ${EndIf}
  ${EndIf}
  RMDir /r "$Target\Contents"
  RMDir "$Target"
FunctionEnd
!macroend
!insertmacro MoveAside ""
!insertmacro MoveAside "un."

Section
  Call MoveAside
  ${If} $Failed == 1
    SetErrorLevel 2
    Abort "Nothing was changed."
  ${EndIf}
  ClearErrors
  SetOutPath "$Target"
  File /r "${BUNDLE}/Contents"
  SetOutPath "$PROGRAMFILES64\Cilpa"
  File "cilpa.ico"
  WriteUninstaller "$PROGRAMFILES64\Cilpa\Uninstall Cilpa.exe"
  ${If} ${Errors}
    SetErrorLevel 2
    MessageBox MB_ICONSTOP "Some files could not be written. Cilpa may not be complete, so please run this installer again." /SD IDOK
    Abort "Some files could not be written."
  ${EndIf}
  WriteRegStr HKLM "${KEY}" "DisplayName" "Cilpa"
  WriteRegStr HKLM "${KEY}" "Publisher" "internetadraugi"
  WriteRegStr HKLM "${KEY}" "DisplayVersion" "${VER}"
  WriteRegStr HKLM "${KEY}" "DisplayIcon" "$PROGRAMFILES64\Cilpa\cilpa.ico"
  WriteRegStr HKLM "${KEY}" "UninstallString" '"$PROGRAMFILES64\Cilpa\Uninstall Cilpa.exe"'
  WriteRegDWORD HKLM "${KEY}" "EstimatedSize" 1600
  WriteRegDWORD HKLM "${KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${KEY}" "NoRepair" 1

  ; Copies elsewhere, such as in a user's own VST3 folder, would show up next to the new one. This removes Cilpa only.
  InitPluginsDir
  File "/oname=$PLUGINSDIR\oldcopies.exe" "${OLDCOPIES}"
  nsExec::ExecToLog '"$PLUGINSDIR\oldcopies.exe" "$Target"'
  Pop $0
  ${If} $0 != 0
    MessageBox MB_ICONEXCLAMATION "The new Cilpa is installed, but an old copy in another folder could not be removed. Close your music app and run this installer again." /SD IDOK
  ${EndIf}

  ; The window needs WebView2. Windows 11 has it, and nearly every Windows 10.
  SetRegView 32
  ReadRegStr $0 HKLM "${WV}" "pv"
  ReadRegStr $1 HKCU "${WV}" "pv"
  SetRegView 64
  ${If} "$0$1" == ""
  ${OrIf} "$0$1" == "0.0.0.0"
    MessageBox MB_YESNO|MB_ICONINFORMATION "Cilpa is installed, but its window needs Microsoft Edge WebView2, which this PC does not have.$\r$\n$\r$\nOpen Microsoft's download page? Choose the Evergreen Bootstrapper there." /SD IDNO IDNO skip
    ExecShell "open" "https://developer.microsoft.com/microsoft-edge/webview2/#download-section"
    skip:
  ${EndIf}
SectionEnd

Section "Uninstall"
  Call un.MoveAside
  ${If} $Failed == 1
    SetErrorLevel 2
    Abort "Nothing was removed."
  ${EndIf}
  SetOutPath "$TEMP"
  Delete "$PROGRAMFILES64\Cilpa\cilpa.ico"
  Delete "$PROGRAMFILES64\Cilpa\Uninstall Cilpa.exe"
  RMDir "$PROGRAMFILES64\Cilpa"
  DeleteRegKey HKLM "${KEY}"
SectionEnd
