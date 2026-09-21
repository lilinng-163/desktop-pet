; ---------------------------------------------------------------------------
; DesktopPet installer.
;
; Build with:
;   makensis -DPAYLOAD=<dir> -DOUTFILE=<file> installer\DesktopPet.nsi
;
; The payload is the whole deployed bin directory -- the executable, the Qt
; runtime DLLs and the Qt plugin folders -- because the program will not start
; without any of them.  build.sh --package assembles it.
;
; Every prompt is wrapped in ${IfNot} ${Silent}: in silent mode a MessageBox
; still opens and waits, so an unguarded one turns `/S` into a hang.
; ---------------------------------------------------------------------------

Unicode true

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"

!ifndef PAYLOAD
  !define PAYLOAD "..\build\bin"
!endif
!ifndef OUTFILE
  !define OUTFILE "DesktopPet-Setup.exe"
!endif
!ifndef APPICON
  !define APPICON ""
!endif

!define APP_NAME      "桌宠"
!define APP_EXE       "DesktopPet.exe"
!define APP_VERSION   "1.0.0"
!define APP_PUBLISHER "DesktopPet"
!define UNINST_KEY    "Software\Microsoft\Windows\CurrentVersion\Uninstall\DesktopPet"
!define CONFIG_DIR    "$LOCALAPPDATA\DesktopPet"
!define RUN_KEY       "Software\Microsoft\Windows\CurrentVersion\Run"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUTFILE}"
InstallDir "$PROGRAMFILES64\DesktopPet"
InstallDirRegKey HKLM "${UNINST_KEY}" "InstallLocation"

; Per-machine, so it can be installed anywhere and appears for every user.
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!define MUI_ABORTWARNING

; ---------------------------------------------------------------------------
; A substring search, because the tasklist output has to be searched as text
; and NSIS has none built in.  Defined before anything calls it -- a !macro has
; to exist at the point of use.
; ---------------------------------------------------------------------------
!macro StrContainsCall _result _needle _haystack _fn
  Push `${_haystack}`
  Push `${_needle}`
  Call ${_fn}
  Pop `${_result}`
!macroend
!define StrContains "!insertmacro StrContainsCall"

; The uninstaller runs in its own process and gets its own copy of every
; function, under a "un." prefix.  Emitting the body through a macro keeps the
; two copies from drifting apart.
!macro StrContainsBody _name
Function ${_name}
  Exch $R1 ; needle
  Exch
  Exch $R2 ; haystack
  Push $R3
  Push $R4
  Push $R5

  StrLen $R3 $R1
  StrCpy $R4 0
  StrCmp $R3 0 sc_done
  sc_loop:
    StrCpy $R5 $R2 $R3 $R4
    StrCmp $R5 "" sc_done
    StrCmp $R5 $R1 sc_done
    IntOp $R4 $R4 + 1
    Goto sc_loop
  sc_done:
    StrCpy $R1 $R4

  Pop $R5
  Pop $R4
  Pop $R3
  Pop $R2
  Exch $R1
FunctionEnd
!macroend

!insertmacro StrContainsBody StrContains
!insertmacro StrContainsBody un.StrContains

; ---------------------------------------------------------------------------
; A running copy holds the executable open, so installing over it fails with a
; sharing violation.  Ask first when there is someone to ask.
; ---------------------------------------------------------------------------
!macro CloseRunningApp _prompt _fn
  nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq ${APP_EXE}" /NH'
  Pop $0
  Pop $1
  ; StrContains yields the needle's index, or the haystack's length when it is
  ; absent -- so "not found" is length-equal, not emptiness.  LogicLib rather
  ; than raw labels: this macro is expanded twice and hand-written labels would
  ; collide.
  !insertmacro StrContainsCall $2 "${APP_EXE}" "$1" ${_fn}
  StrLen $3 "$1"
  ${If} $2 != $3
    ${IfNot} ${Silent}
      MessageBox MB_OKCANCEL|MB_ICONEXCLAMATION "${_prompt}" IDOK +2
      Abort "操作已取消。"
    ${EndIf}
    nsExec::ExecToStack 'taskkill /F /IM ${APP_EXE}'
    Pop $0
    Pop $1
    Sleep 1200
  ${EndIf}
!macroend

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName"     "${APP_NAME}"
VIAddVersionKey "FileDescription" "${APP_NAME} 安装程序"
VIAddVersionKey "FileVersion"     "${APP_VERSION}"
VIAddVersionKey "ProductVersion"  "${APP_VERSION}"
VIAddVersionKey "CompanyName"     "${APP_PUBLISHER}"
VIAddVersionKey "LegalCopyright"  "MIT"

!if "${APPICON}" != ""
  !define MUI_ICON   "${APPICON}"
  !define MUI_UNICON "${APPICON}"
!endif

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------

Section "主程序" SecMain
  SetShellVarContext all
  !insertmacro CloseRunningApp "检测到${APP_NAME}正在运行。$\n$\n安装需要先关闭它，是否现在关闭？" StrContains

  SetOutPath "$INSTDIR"
  ; /r keeps the Qt plugin sub-folders (platforms, styles, imageformats, ...);
  ; without them the program starts and immediately dies.
  File /r "${PAYLOAD}\*.*"

  WriteUninstaller "$INSTDIR\Uninstall.exe"

  CreateDirectory "$SMPROGRAMS\${APP_NAME}"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\卸载 ${APP_NAME}.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortCut "$DESKTOP\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}" "" "$INSTDIR\${APP_EXE}" 0

  WriteRegStr   HKLM "${UNINST_KEY}" "DisplayName"     "${APP_NAME}"
  WriteRegStr   HKLM "${UNINST_KEY}" "DisplayVersion"  "${APP_VERSION}"
  WriteRegStr   HKLM "${UNINST_KEY}" "Publisher"       "${APP_PUBLISHER}"
  WriteRegStr   HKLM "${UNINST_KEY}" "DisplayIcon"     "$INSTDIR\${APP_EXE}"
  WriteRegStr   HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr   HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr   HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1

  ; Gives the entry a size instead of a blank column.
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"

  ; Let the user opt into starting with Windows, off by default and only
  ; written when they say yes.
  ${IfNot} ${Silent}
    MessageBox MB_YESNO|MB_ICONQUESTION \
      "是否让${APP_NAME}开机自动启动？$\n$\n（以后可以在托盘菜单里关掉它，或随时删除这个启动项）" \
      IDNO noAutostart
      WriteRegStr HKCU "${RUN_KEY}" "DesktopPet" '"$INSTDIR\${APP_EXE}"'
    noAutostart:
  ${EndIf}
SectionEnd

Section "Uninstall"
  SetShellVarContext all
  !insertmacro CloseRunningApp "检测到${APP_NAME}正在运行。$\n$\n卸载需要先关闭它，是否现在关闭？" un.StrContains

  ; The rules and the window position live in the user's profile rather than in
  ; the install directory, so removing them is a separate decision.  In silent
  ; mode there is nobody to ask, so they are kept.
  ${IfNot} ${Silent}
    MessageBox MB_YESNO|MB_ICONQUESTION \
      "是否同时删除你的映射规则和窗口设置？$\n$\n位于：${CONFIG_DIR}$\n$\n选「否」则保留，方便以后重装。" \
      IDNO keepConfig
      RMDir /r "${CONFIG_DIR}"
    keepConfig:
  ${EndIf}

  Delete "$INSTDIR\${APP_EXE}"
  Delete "$INSTDIR\Uninstall.exe"
  ; The Qt plugin folders, then whatever DLLs are left.
  RMDir /r "$INSTDIR\platforms"
  RMDir /r "$INSTDIR\styles"
  RMDir /r "$INSTDIR\imageformats"
  RMDir /r "$INSTDIR\iconengines"
  RMDir /r "$INSTDIR\generic"
  RMDir /r "$INSTDIR\networkinformation"
  RMDir /r "$INSTDIR\tls"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\*.ico"
  RMDir "$INSTDIR"

  Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
  Delete "$SMPROGRAMS\${APP_NAME}\卸载 ${APP_NAME}.lnk"
  RMDir "$SMPROGRAMS\${APP_NAME}"
  Delete "$DESKTOP\${APP_NAME}.lnk"

  DeleteRegValue HKCU "${RUN_KEY}" "DesktopPet"
  DeleteRegKey HKLM "${UNINST_KEY}"
SectionEnd
