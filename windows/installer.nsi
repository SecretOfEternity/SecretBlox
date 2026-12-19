; SecretBlox installer (NSIS, Modern UI 2). Installs for the current user only: no administrator rights needed.
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma

!define APPNAME "SecretBlox"
!define VERSION "1.0"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\SecretBlox"

Name "${APPNAME}"
OutFile "SecretBlox-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\SecretBlox"
InstallDirRegKey HKCU "Software\SecretBlox" "InstallDir"
RequestExecutionLevel user
BrandingText "SecretBlox ${VERSION}"
SetFont "Comic Sans MS" 9

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "SecretBlox"
VIAddVersionKey "FileDescription" "Installazione di SecretBlox"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "SecretBlox"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"

!define MUI_ICON "art\icon.ico"
!define MUI_UNICON "art\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "art\wizard.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "art\wizard.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "art\header.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_ABORTWARNING

!define MUI_WELCOMEPAGE_TITLE "Benvenuto in SecretBlox"
!define MUI_WELCOMEPAGE_TEXT "SecretBlox aggiunge un vero motion blur a Roblox e ottimizza Roblox per il tuo PC.$\r$\n$\r$\n\
- Motion blur lungo la direzione del movimento, con HUD e interfaccia sempre nitidi$\r$\n\
- Ottimizzazione automatica in base alla scheda video$\r$\n\
- Compatibile con Froststrap, Bloxstrap, Fishstrap e Roblox normale$\r$\n\
- Non modifica Roblox e non tocca i suoi file di gioco: nessun rischio di ban$\r$\n$\r$\n\
Premi Avanti per continuare."
!insertmacro MUI_PAGE_WELCOME
!define MUI_COMPONENTSPAGE_NODESC
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "SecretBlox è installato"
!define MUI_FINISHPAGE_TEXT "SecretBlox resta attivo vicino all'orologio e si attiva da solo quando giochi a Roblox.$\r$\n$\r$\n\
Ctrl+Alt+B accende e spegne il motion blur.$\r$\n$\r$\n\
Le impostazioni si aprono con un clic sull'icona di SecretBlox."
!define MUI_FINISHPAGE_RUN "$INSTDIR\SecretBlox.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Avvia SecretBlox"
!define MUI_FINISHPAGE_RUN_PARAMETERS "/settings"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "Italian"

; Asks a running SecretBlox to quit and waits for it (up to 5 s), so its files can be replaced or removed.
!macro CloseSecretBlox
  FindWindow $0 "SecretBloxOverlay"
  ${If} $0 <> 0
    SendMessage $0 ${WM_CLOSE} 0 0 /TIMEOUT=2000
    StrCpy $1 0
    ${Do}
      Sleep 250
      FindWindow $0 "SecretBloxOverlay"
      IntOp $1 $1 + 1
      ${If} $1 >= 20
        ${ExitDo}
      ${EndIf}
    ${LoopUntil} $0 = 0
  ${EndIf}
!macroend

Section "SecretBlox (obbligatorio)" SecMain
  SectionIn RO
  !insertmacro CloseSecretBlox
  SetOutPath "$INSTDIR"
  File "SecretBlox.exe"
  File "art\icon.ico"
  WriteUninstaller "$INSTDIR\Disinstalla SecretBlox.exe"
  CreateDirectory "$SMPROGRAMS\SecretBlox"
  CreateShortcut "$SMPROGRAMS\SecretBlox\SecretBlox.lnk" "$INSTDIR\SecretBlox.exe" "/settings" "$INSTDIR\SecretBlox.exe" 0
  CreateShortcut "$SMPROGRAMS\SecretBlox\Disinstalla SecretBlox.lnk" "$INSTDIR\Disinstalla SecretBlox.exe"
  WriteRegStr HKCU "Software\SecretBlox" "InstallDir" "$INSTDIR"
  ; Impostazioni > App > App installate
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "SecretBlox"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "SecretBlox"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\SecretBlox.exe,0"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Disinstalla SecretBlox.exe"'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" 1400
SectionEnd

Section "Collegamento sul desktop" SecDesktop
  CreateShortcut "$DESKTOP\SecretBlox.lnk" "$INSTDIR\SecretBlox.exe" "/settings" "$INSTDIR\SecretBlox.exe" 0
SectionEnd

Section "Avvia SecretBlox con Windows" SecAutostart
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox" '"$INSTDIR\SecretBlox.exe"'
  WriteINIStr "$INSTDIR\SecretBlox.ini" "blur" "autostart" "1"
SectionEnd

Section "-autostart off" SecAutostartOff
  ${IfNot} ${SectionIsSelected} ${SecAutostart}
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox"
    WriteINIStr "$INSTDIR\SecretBlox.ini" "blur" "autostart" "0"
  ${EndIf}
SectionEnd

Section "Uninstall"
  !insertmacro CloseSecretBlox
  ; Roblox's settings as they were before SecretBlox
  ExecWait '"$INSTDIR\SecretBlox.exe" /restore'
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox"
  Delete "$DESKTOP\SecretBlox.lnk"
  Delete "$SMPROGRAMS\SecretBlox\SecretBlox.lnk"
  Delete "$SMPROGRAMS\SecretBlox\Disinstalla SecretBlox.lnk"
  RMDir "$SMPROGRAMS\SecretBlox"
  Delete "$INSTDIR\SecretBlox.exe"
  Delete "$INSTDIR\icon.ico"
  Delete "$INSTDIR\SecretBlox.ini"
  Delete "$INSTDIR\SecretBlox.log"
  Delete "$INSTDIR\Disinstalla SecretBlox.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTKEY}"
  DeleteRegKey HKCU "Software\SecretBlox"
SectionEnd
