; SecretBlox installer (NSIS, Modern UI 2). Installs for the current user only: no administrator rights needed.
Unicode true
ManifestDPIAware true
SetCompressor /SOLID lzma

!define APPNAME "SecretBlox"
!define VERSION "1.11.1 alpha"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\SecretBlox"

Name "${APPNAME}"
OutFile "SecretBlox-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\SecretBlox"
InstallDirRegKey HKCU "Software\SecretBlox" "InstallDir"
RequestExecutionLevel user
BrandingText "SecretBlox ${VERSION}"
SetFont "Comic Sans MS" 9

VIProductVersion "1.11.1.0"
VIAddVersionKey "ProductName" "SecretBlox"
VIAddVersionKey "FileDescription" "SecretBlox Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "SecretBlox"

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "FileFunc.nsh"

; 1 when started by SecretBlox's own updater ("SecretBlox-Setup.exe /update"): no questions, the earlier choices stay,
; and SecretBlox starts again at the end
Var IsUpdate

!define MUI_ICON "art\icon.ico"
!define MUI_UNICON "art\icon.ico"
!define MUI_WELCOMEFINISHPAGE_BITMAP "art\wizard.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "art\wizard.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_BITMAP "art\header.bmp"
!define MUI_HEADERIMAGE_RIGHT
!define MUI_ABORTWARNING

!define MUI_LANGDLL_REGISTRY_ROOT "HKCU"
!define MUI_LANGDLL_REGISTRY_KEY "Software\SecretBlox"
!define MUI_LANGDLL_REGISTRY_VALUENAME "InstallerLanguage"
!define MUI_LANGDLL_ALLLANGUAGES

!define MUI_WELCOMEPAGE_TITLE "$(WelcomeTitle)"
!define MUI_WELCOMEPAGE_TEXT "$(WelcomeText)"
!insertmacro MUI_PAGE_WELCOME
!define MUI_COMPONENTSPAGE_NODESC
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_TITLE "$(FinishTitle)"
!define MUI_FINISHPAGE_TEXT "$(FinishText)"
!define MUI_FINISHPAGE_RUN "$INSTDIR\SecretBlox.exe"
!define MUI_FINISHPAGE_RUN_TEXT "$(RunText)"
!define MUI_FINISHPAGE_RUN_PARAMETERS "/settings"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Italian"
!insertmacro MUI_LANGUAGE "Romanian"
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "SpanishInternational"
!insertmacro MUI_LANGUAGE "Portuguese"
!insertmacro MUI_LANGUAGE "PortugueseBR"
!insertmacro MUI_LANGUAGE "French"
!insertmacro MUI_RESERVEFILE_LANGDLL

LangString WelcomeTitle ${LANG_ENGLISH} "Welcome to SecretBlox"
LangString WelcomeTitle ${LANG_ITALIAN} "Benvenuto in SecretBlox"
LangString WelcomeText ${LANG_ENGLISH} "SecretBlox adds real motion blur to Roblox and optimizes Roblox for your PC.$\r$\n$\r$\n\
- Motion blur along the direction of movement, with the HUD and interface always sharp$\r$\n\
- Automatic optimization based on your graphics card$\r$\n\
- Works with Froststrap, Bloxstrap, Fishstrap and plain Roblox$\r$\n\
- Does not modify Roblox or its game files: no ban risk$\r$\n$\r$\n\
Click Next to continue."
LangString WelcomeText ${LANG_ITALIAN} "SecretBlox aggiunge un vero motion blur a Roblox e ottimizza Roblox per il tuo PC.$\r$\n$\r$\n\
- Motion blur lungo la direzione del movimento, con HUD e interfaccia sempre nitidi$\r$\n\
- Ottimizzazione automatica in base alla scheda video$\r$\n\
- Compatibile con Froststrap, Bloxstrap, Fishstrap e Roblox normale$\r$\n\
- Non modifica Roblox e non tocca i suoi file di gioco: nessun rischio di ban$\r$\n$\r$\n\
Premi Avanti per continuare."
LangString FinishTitle ${LANG_ENGLISH} "SecretBlox is installed"
LangString FinishTitle ${LANG_ITALIAN} "SecretBlox è installato"
LangString FinishText ${LANG_ENGLISH} "SecretBlox stays active next to the clock and turns on by itself when you play Roblox.$\r$\n$\r$\n\
Ctrl+Alt+B turns the motion blur on and off.$\r$\n$\r$\n\
Click the SecretBlox icon to open the settings and your last games."
LangString FinishText ${LANG_ITALIAN} "SecretBlox resta attivo vicino all'orologio e si attiva da solo quando giochi a Roblox.$\r$\n$\r$\n\
Ctrl+Alt+B accende e spegne il motion blur.$\r$\n$\r$\n\
Le impostazioni e i tuoi ultimi giochi si aprono con un clic sull'icona di SecretBlox."
LangString RunText ${LANG_ENGLISH} "Start SecretBlox"
LangString RunText ${LANG_ITALIAN} "Avvia SecretBlox"
LangString SecMainName ${LANG_ENGLISH} "SecretBlox (required)"
LangString SecMainName ${LANG_ITALIAN} "SecretBlox (obbligatorio)"
LangString SecDesktopName ${LANG_ENGLISH} "Desktop shortcut"
LangString SecDesktopName ${LANG_ITALIAN} "Collegamento sul desktop"
LangString SecAutostartName ${LANG_ENGLISH} "Start SecretBlox with Windows"
LangString SecAutostartName ${LANG_ITALIAN} "Avvia SecretBlox con Windows"
LangString UninstallLink ${LANG_ENGLISH} "Uninstall SecretBlox"
LangString UninstallLink ${LANG_ITALIAN} "Disinstalla SecretBlox"
; the other languages (written by i18n/make.py from i18n/strings.txt)
!include "lang.nsh"


Function un.onInit
  !insertmacro MUI_UNGETLANGUAGE
FunctionEnd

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

Section "$(SecMainName)" SecMain
  SectionIn RO
  !insertmacro CloseSecretBlox
  SetOutPath "$INSTDIR"
  File "SecretBlox.exe"
  File "art\icon.ico"
  ; version 1.0 had an Italian-only uninstaller name
  Delete "$INSTDIR\Uninstall SecretBlox.exe"
  Delete "$INSTDIR\Disinstalla SecretBlox.exe"
  Delete "$SMPROGRAMS\SecretBlox\*.lnk"
  WriteUninstaller "$INSTDIR\Uninstall SecretBlox.exe"
  CreateDirectory "$SMPROGRAMS\SecretBlox"
  CreateShortcut "$SMPROGRAMS\SecretBlox\SecretBlox.lnk" "$INSTDIR\SecretBlox.exe" "/settings" "$INSTDIR\SecretBlox.exe" 0
  CreateShortcut "$SMPROGRAMS\SecretBlox\$(UninstallLink).lnk" "$INSTDIR\Uninstall SecretBlox.exe"
  WriteRegStr HKCU "Software\SecretBlox" "InstallDir" "$INSTDIR"
  ; the program speaks the language chosen here (it can be changed in its settings; an update keeps it)
  ; (1 Italian, 2 English, 3 Romanian, 4 Spanish, 5 Spanish of Mexico / Latin America, 6 Portuguese, 7 Portuguese of
  ; Brazil, 8 French, 9 French of Canada)
  ${If} $IsUpdate != 1
    StrCpy $R0 "2"
    ${If} $LANGUAGE == ${LANG_ITALIAN}
      StrCpy $R0 "1"
    ${ElseIf} $LANGUAGE == ${LANG_ROMANIAN}
      StrCpy $R0 "3"
    ${ElseIf} $LANGUAGE == ${LANG_SPANISH}
      StrCpy $R0 "4"
    ${ElseIf} $LANGUAGE == ${LANG_SPANISHINTERNATIONAL}
      StrCpy $R0 "5"
    ${ElseIf} $LANGUAGE == ${LANG_PORTUGUESE}
      StrCpy $R0 "6"
    ${ElseIf} $LANGUAGE == ${LANG_PORTUGUESEBR}
      StrCpy $R0 "7"
    ${ElseIf} $LANGUAGE == ${LANG_FRENCH}
      StrCpy $R0 "8"
      System::Call 'kernel32::GetUserDefaultUILanguage() i .r1'
      ${If} $1 == 3084   ; fr-CA
        StrCpy $R0 "9"
      ${EndIf}
    ${EndIf}
    WriteINIStr "$INSTDIR\SecretBlox.ini" "blur" "language" "$R0"
  ${EndIf}
  ; Settings > Apps > Installed apps
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "SecretBlox"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "SecretBlox"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\SecretBlox.exe,0"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall SecretBlox.exe"'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" 1400
SectionEnd

Section "$(SecDesktopName)" SecDesktop
  CreateShortcut "$DESKTOP\SecretBlox.lnk" "$INSTDIR\SecretBlox.exe" "/settings" "$INSTDIR\SecretBlox.exe" 0
SectionEnd

Section "$(SecAutostartName)" SecAutostart
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox" '"$INSTDIR\SecretBlox.exe"'
  WriteINIStr "$INSTDIR\SecretBlox.ini" "blur" "autostart" "1"
SectionEnd

Section "-autostart off" SecAutostartOff
  ${IfNot} ${SectionIsSelected} ${SecAutostart}
    DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox"
    WriteINIStr "$INSTDIR\SecretBlox.ini" "blur" "autostart" "0"
  ${EndIf}
SectionEnd

Section "-start again after an update" SecRestart
  ${If} $IsUpdate == 1
    Exec '"$INSTDIR\SecretBlox.exe"'
  ${EndIf}
SectionEnd

Function .onInit
  ${GetParameters} $R0
  ClearErrors
  ${GetOptions} $R0 "/update" $R1
  ${IfNot} ${Errors}
    StrCpy $IsUpdate 1
    SetSilent silent
    ; the choices of the first installation: start with Windows, desktop shortcut, language
    ReadINIStr $R2 "$INSTDIR\SecretBlox.ini" "blur" "autostart"
    ${If} $R2 == "0"
      !insertmacro UnselectSection ${SecAutostart}
    ${EndIf}
    ${IfNot} ${FileExists} "$DESKTOP\SecretBlox.lnk"
      !insertmacro UnselectSection ${SecDesktop}
    ${EndIf}
    ReadINIStr $R2 "$INSTDIR\SecretBlox.ini" "blur" "language"
    StrCpy $LANGUAGE ${LANG_ENGLISH}
    ${If} $R2 == "1"
      StrCpy $LANGUAGE ${LANG_ITALIAN}
    ${ElseIf} $R2 == "3"
      StrCpy $LANGUAGE ${LANG_ROMANIAN}
    ${ElseIf} $R2 == "4"
      StrCpy $LANGUAGE ${LANG_SPANISH}
    ${ElseIf} $R2 == "5"
      StrCpy $LANGUAGE ${LANG_SPANISHINTERNATIONAL}
    ${ElseIf} $R2 == "6"
      StrCpy $LANGUAGE ${LANG_PORTUGUESE}
    ${ElseIf} $R2 == "7"
      StrCpy $LANGUAGE ${LANG_PORTUGUESEBR}
    ${ElseIf} $R2 == "8"
    ${OrIf} $R2 == "9"
      StrCpy $LANGUAGE ${LANG_FRENCH}
    ${EndIf}
    Return
  ${EndIf}
  !insertmacro MUI_LANGDLL_DISPLAY
FunctionEnd

Section "Uninstall"
  !insertmacro CloseSecretBlox
  ; Roblox's settings as they were before SecretBlox
  ExecWait '"$INSTDIR\SecretBlox.exe" /restore'
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "SecretBlox"
  Delete "$DESKTOP\SecretBlox.lnk"
  Delete "$SMPROGRAMS\SecretBlox\*.lnk"
  RMDir "$SMPROGRAMS\SecretBlox"
  Delete "$INSTDIR\SecretBlox.exe"
  Delete "$INSTDIR\icon.ico"
  Delete "$INSTDIR\SecretBlox.ini"
  Delete "$INSTDIR\SecretBlox.log"
  Delete "$INSTDIR\recent.txt"
  Delete "$INSTDIR\icone\*.png"
  RMDir "$INSTDIR\icone"
  Delete "$INSTDIR\Uninstall SecretBlox.exe"
  Delete "$INSTDIR\Disinstalla SecretBlox.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTKEY}"
  DeleteRegKey HKCU "Software\SecretBlox"
SectionEnd
