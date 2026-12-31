; Installer for the Rust launcher. It keeps the 0.4.x contract with the in-app
; updater ("/S --updated /D=<folder>"), the same registry keys and shortcuts, and
; replaces an Electron installation in place. Settings and game files stay put.
;   makensis -DVERSION=0.5.0 -DSOURCE=<launcher.exe> -DOUTPUT=<setup.exe> installer.nsi
Unicode true
ManifestDPIAware true
!include MUI2.nsh
!include LogicLib.nsh
!include FileFunc.nsh
!include x64.nsh

!define NAME "NOVA DROP"
!define EXE "NOVA DROP.exe"
!define UNINSTALLER "Uninstall NOVA DROP.exe"
; The id electron-builder derived from the app id, so Windows sees one app.
!define ID "aedcb88b-769c-5e52-a4a2-8ea0c8c787f5"
!define INSTALL_KEY "Software\${ID}"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${ID}"

Name "${NAME}"
OutFile "${OUTPUT}"
BrandingText "${NAME} ${VERSION}"
RequestExecutionLevel user
SetCompressor zlib ; the launcher's bundle is already compressed
VIProductVersion "${VERSION}.0"
VIAddVersionKey ProductName "${NAME}"
VIAddVersionKey ProductVersion "${VERSION}"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey FileDescription "${NAME} installer"
VIAddVersionKey LegalCopyright "UniverseMan12"

!define MUI_ICON "icons\icon.ico"
!define MUI_UNICON "icons\icon.ico"
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Open ${NAME}"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var AllUsers

; Restarts this program with administrator rights when all users are affected.
!macro ELEVATE PARAMETERS
  UserInfo::GetAccountType
  Pop $0
  ${If} $0 != "Admin"
    ClearErrors
    ${If} ${Silent}
      ExecShellWait "runas" "$EXEPATH" "/S ${PARAMETERS}"
    ${Else}
      ExecShellWait "runas" "$EXEPATH" "${PARAMETERS}"
    ${EndIf}
    ${If} ${Errors}
      SetErrorLevel 5
    ${EndIf}
    Quit
  ${EndIf}
!macroend

Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "${NAME} needs 64-bit Windows 10 or 11." /SD IDOK
    SetErrorLevel 2
    Quit
  ${EndIf}
  SetRegView 64
  StrCpy $AllUsers 0
  ReadRegStr $1 HKLM "${INSTALL_KEY}" InstallLocation
  ReadRegStr $2 HKCU "${INSTALL_KEY}" InstallLocation
  ${If} $INSTDIR == ""            ; no /D: continue where it was installed before
    ${If} $2 != ""
      StrCpy $INSTDIR $2
    ${ElseIf} $1 != ""
      StrCpy $INSTDIR $1
    ${Else}
      StrCpy $INSTDIR "$LOCALAPPDATA\Programs\${NAME}"
    ${EndIf}
  ${EndIf}
  ${If} $1 != ""
  ${AndIf} $1 == $INSTDIR
    StrCpy $AllUsers 1
    !insertmacro ELEVATE "/D=$INSTDIR"
    SetShellVarContext all
  ${Else}
    SetShellVarContext current
  ${EndIf}
FunctionEnd

Section
  SetRegView 64
  SetOutPath "$INSTDIR"
  ; A running launcher keeps its EXE locked. Ask instead of closing a game.
  ${If} ${FileExists} "$INSTDIR\${EXE}"
    retry:
    ClearErrors
    FileOpen $0 "$INSTDIR\${EXE}" a
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "Close ${NAME}, then choose Retry." /SD IDCANCEL IDRETRY retry
      SetErrorLevel 3
      Quit
    ${EndIf}
    FileClose $0
  ${EndIf}

  ; Files of the Electron editions (0.4.5 and older), by name only.
  ${If} ${FileExists} "$INSTDIR\resources\app.asar"
    RMDir /r "$INSTDIR\resources"
    RMDir /r "$INSTDIR\locales"
    Delete "$INSTDIR\chrome_100_percent.pak"
    Delete "$INSTDIR\chrome_200_percent.pak"
    Delete "$INSTDIR\d3dcompiler_47.dll"
    Delete "$INSTDIR\dxcompiler.dll"
    Delete "$INSTDIR\dxil.dll"
    Delete "$INSTDIR\electron_wer.dll"
    Delete "$INSTDIR\ffmpeg.dll"
    Delete "$INSTDIR\icudtl.dat"
    Delete "$INSTDIR\libEGL.dll"
    Delete "$INSTDIR\libGLESv2.dll"
    Delete "$INSTDIR\LICENSE.electron.txt"
    Delete "$INSTDIR\LICENSES.chromium.html"
    Delete "$INSTDIR\resources.pak"
    Delete "$INSTDIR\snapshot_blob.bin"
    Delete "$INSTDIR\v8_context_snapshot.bin"
    Delete "$INSTDIR\vk_swiftshader.dll"
    Delete "$INSTDIR\vk_swiftshader_icd.json"
    Delete "$INSTDIR\vulkan-1.dll"
    Delete "$INSTDIR\uninstallerIcon.ico"
  ${EndIf}

  ClearErrors
  File "/oname=${EXE}" "${SOURCE}"
  WriteUninstaller "$INSTDIR\${UNINSTALLER}"
  ${If} ${Errors}
    MessageBox MB_ICONSTOP "${NAME} could not be written to this folder." /SD IDOK
    SetErrorLevel 4
    Quit
  ${EndIf}

  WriteRegStr SHCTX "${INSTALL_KEY}" InstallLocation "$INSTDIR"
  WriteRegStr SHCTX "${INSTALL_KEY}" ShortcutName "${NAME}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" DisplayName "${NAME} ${VERSION}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" DisplayVersion "${VERSION}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" DisplayIcon "$INSTDIR\${EXE},0"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" Publisher "UniverseMan12"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" InstallLocation "$INSTDIR"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" UninstallString '"$INSTDIR\${UNINSTALLER}"'
  WriteRegStr SHCTX "${UNINSTALL_KEY}" QuietUninstallString '"$INSTDIR\${UNINSTALLER}" /S'
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" NoModify 1
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" NoRepair 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" EstimatedSize "$0"

  ; An update keeps the shortcuts as the person left them.
  ${GetParameters} $0
  ClearErrors
  ${GetOptions} $0 "--updated" $1
  ${If} ${Errors}
    CreateShortCut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\${EXE}"
    CreateShortCut "$DESKTOP\${NAME}.lnk" "$INSTDIR\${EXE}"
  ${EndIf}
  SetErrorLevel 0
SectionEnd

Function un.onInit
  SetRegView 64
  SetShellVarContext current
  ReadRegStr $1 HKLM "${INSTALL_KEY}" InstallLocation
  ${If} $1 != ""
  ${AndIf} $1 == $INSTDIR
    !insertmacro ELEVATE "_?=$INSTDIR"
    SetShellVarContext all
  ${EndIf}
FunctionEnd

Section Uninstall
  SetRegView 64
  ClearErrors
  Delete "$INSTDIR\${EXE}"
  ${If} ${Errors}
    MessageBox MB_ICONEXCLAMATION "Close ${NAME} and run the uninstaller again." /SD IDOK
    SetErrorLevel 3
    Quit
  ${EndIf}
  Delete "$INSTDIR\${UNINSTALLER}"
  RMDir "$INSTDIR" ; only when empty: other files are not ours
  Delete "$SMPROGRAMS\${NAME}.lnk"
  Delete "$DESKTOP\${NAME}.lnk"
  DeleteRegKey SHCTX "${UNINSTALL_KEY}"
  DeleteRegKey SHCTX "${INSTALL_KEY}"
  ; Settings, locker and logs are kept. These two are rebuilt on demand.
  SetShellVarContext current
  RMDir /r "$APPDATA\FortniteLauncher\runtime"
  RMDir /r "$APPDATA\FortniteLauncher\webview"
SectionEnd
