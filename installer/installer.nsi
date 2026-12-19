; NSIS installer for Legacy iOS Kit - Windows (native C++ build).
; Per-user install. Only the setup script asks for admin rights (Apple drivers).
Unicode true
!include "LogicLib.nsh"
!include "Sections.nsh"
!include "TextFunc.nsh"

!define APPNAME     "Legacy iOS Kit - Windows"
!define SHORTNAME   "LegacyiOSKit"
!define COMPANY     "Real3rr0r303YT"
!define VERSION     "2.2.0"
!define EXENAME     "legacy-ios-win-gui.exe"
!define URL         "https://github.com/Real3rr0r303YT/legacy-ios-win-gui"

Name "${APPNAME}"
OutFile "..\build\legacy-ios-win-gui-setup.exe"
InstallDir "$LOCALAPPDATA\Programs\${SHORTNAME}"
InstallDirRegKey HKCU "Software\${SHORTNAME}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Icon "..\assets\app.ico"
UninstallIcon "..\assets\app.ico"

VIProductVersion "2.2.0.0"
VIAddVersionKey "ProductName" "${APPNAME}"
VIAddVersionKey "CompanyName" "${COMPANY}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "GPL-3.0"
VIAddVersionKey "FileDescription" "${APPNAME} installer"

Page license
Page components
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

LicenseData "..\LICENSE"

; Languages: the same codes as in src/i18n.cpp, the app opens in the chosen one.

LoadLanguageFile "${NSISDIR}\Contrib\Language files\English.nlf"
LangString LANG_CODE ${LANG_ENGLISH} `en`
LangString SEC_NAME_APP ${LANG_ENGLISH} `Legacy iOS Kit (required)`
LangString SEC_NAME_DEPS ${LANG_ENGLISH} `Apple drivers, iTunes, iCloud, AltServer and device tools`
LangString SEC_NAME_BRIDGE ${LANG_ENGLISH} `USB bridge for checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_ENGLISH} `Installing Apple drivers and tools, this can take several minutes...`
LangString TXT_NO_SETUP ${LANG_ENGLISH} `Setup was not started. Use "Set up everything" on the start page of the app.`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\German.nlf"
LangString LANG_CODE ${LANG_GERMAN} `de`
LangString SEC_NAME_APP ${LANG_GERMAN} `Legacy iOS Kit (erforderlich)`
LangString SEC_NAME_DEPS ${LANG_GERMAN} `Apple-Treiber, iTunes, iCloud, AltServer und Geräte-Werkzeuge`
LangString SEC_NAME_BRIDGE ${LANG_GERMAN} `USB-Brücke für checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_GERMAN} `Apple-Treiber und Werkzeuge werden installiert, das kann einige Minuten dauern...`
LangString TXT_NO_SETUP ${LANG_GERMAN} `Die Einrichtung wurde nicht gestartet. Nutze „Alles einrichten“ auf der Startseite der App.`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Turkish.nlf"
LangString LANG_CODE ${LANG_TURKISH} `tr`
LangString SEC_NAME_APP ${LANG_TURKISH} `Legacy iOS Kit (gerekli)`
LangString SEC_NAME_DEPS ${LANG_TURKISH} `Apple sürücüleri, iTunes, iCloud, AltServer ve cihaz araçları`
LangString SEC_NAME_BRIDGE ${LANG_TURKISH} `checkm8 için USB köprüsü (usbipd-win)`
LangString TXT_SETUP ${LANG_TURKISH} `Apple sürücüleri ve araçlar yükleniyor, bu birkaç dakika sürebilir...`
LangString TXT_NO_SETUP ${LANG_TURKISH} `Kurulum başlatılmadı. Uygulamanın başlangıç sayfasındaki “Her şeyi kur” düğmesini kullan.`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\French.nlf"
LangString LANG_CODE ${LANG_FRENCH} `fr`
LangString SEC_NAME_APP ${LANG_FRENCH} `Legacy iOS Kit (obligatoire)`
LangString SEC_NAME_DEPS ${LANG_FRENCH} `Pilotes Apple, iTunes, iCloud, AltServer et outils`
LangString SEC_NAME_BRIDGE ${LANG_FRENCH} `Pont USB pour checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_FRENCH} `Installation des pilotes Apple et des outils, cela peut prendre plusieurs minutes...`
LangString TXT_NO_SETUP ${LANG_FRENCH} `L'installation n'a pas été lancée. Legacy iOS Kit > Accueil > Tout installer`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Russian.nlf"
LangString LANG_CODE ${LANG_RUSSIAN} `ru`
LangString SEC_NAME_APP ${LANG_RUSSIAN} `Legacy iOS Kit (обязательно)`
LangString SEC_NAME_DEPS ${LANG_RUSSIAN} `Драйверы Apple, iTunes, iCloud, AltServer и инструменты`
LangString SEC_NAME_BRIDGE ${LANG_RUSSIAN} `USB-мост для checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_RUSSIAN} `Установка драйверов Apple и инструментов, это может занять несколько минут...`
LangString TXT_NO_SETUP ${LANG_RUSSIAN} `Настройка не запущена. Legacy iOS Kit > Главная > Настроить всё`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Spanish.nlf"
LangString LANG_CODE ${LANG_SPANISH} `es`
LangString SEC_NAME_APP ${LANG_SPANISH} `Legacy iOS Kit (obligatorio)`
LangString SEC_NAME_DEPS ${LANG_SPANISH} `Controladores de Apple, iTunes, iCloud, AltServer y herramientas`
LangString SEC_NAME_BRIDGE ${LANG_SPANISH} `Puente USB para checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_SPANISH} `Instalando controladores de Apple y herramientas, puede tardar varios minutos...`
LangString TXT_NO_SETUP ${LANG_SPANISH} `La configuración no se ha iniciado. Legacy iOS Kit > Inicio > Configurar todo`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Italian.nlf"
LangString LANG_CODE ${LANG_ITALIAN} `it`
LangString SEC_NAME_APP ${LANG_ITALIAN} `Legacy iOS Kit (obbligatorio)`
LangString SEC_NAME_DEPS ${LANG_ITALIAN} `Driver Apple, iTunes, iCloud, AltServer e strumenti`
LangString SEC_NAME_BRIDGE ${LANG_ITALIAN} `Ponte USB per checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_ITALIAN} `Installazione dei driver Apple e degli strumenti, può richiedere alcuni minuti...`
LangString TXT_NO_SETUP ${LANG_ITALIAN} `La configurazione non è stata avviata. Legacy iOS Kit > Inizio > Configura tutto`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\PortugueseBR.nlf"
LangString LANG_CODE ${LANG_PORTUGUESEBR} `pt`
LangString SEC_NAME_APP ${LANG_PORTUGUESEBR} `Legacy iOS Kit (obrigatório)`
LangString SEC_NAME_DEPS ${LANG_PORTUGUESEBR} `Drivers da Apple, iTunes, iCloud, AltServer e ferramentas`
LangString SEC_NAME_BRIDGE ${LANG_PORTUGUESEBR} `Ponte USB para checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_PORTUGUESEBR} `Instalando drivers da Apple e ferramentas, isso pode levar alguns minutos...`
LangString TXT_NO_SETUP ${LANG_PORTUGUESEBR} `A configuração não foi iniciada. Legacy iOS Kit > Início > Configurar tudo`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Dutch.nlf"
LangString LANG_CODE ${LANG_DUTCH} `nl`
LangString SEC_NAME_APP ${LANG_DUTCH} `Legacy iOS Kit (verplicht)`
LangString SEC_NAME_DEPS ${LANG_DUTCH} `Apple-drivers, iTunes, iCloud, AltServer en hulpmiddelen`
LangString SEC_NAME_BRIDGE ${LANG_DUTCH} `USB-brug voor checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_DUTCH} `Apple-drivers en hulpmiddelen worden geïnstalleerd, dit kan enkele minuten duren...`
LangString TXT_NO_SETUP ${LANG_DUTCH} `De installatie is niet gestart. Legacy iOS Kit > Start > Alles installeren`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Polish.nlf"
LangString LANG_CODE ${LANG_POLISH} `pl`
LangString SEC_NAME_APP ${LANG_POLISH} `Legacy iOS Kit (wymagane)`
LangString SEC_NAME_DEPS ${LANG_POLISH} `Sterowniki Apple, iTunes, iCloud, AltServer i narzędzia`
LangString SEC_NAME_BRIDGE ${LANG_POLISH} `Mostek USB dla checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_POLISH} `Instalowanie sterowników Apple i narzędzi, może to potrwać kilka minut...`
LangString TXT_NO_SETUP ${LANG_POLISH} `Konfiguracja nie została uruchomiona. Legacy iOS Kit > Start > Skonfiguruj wszystko`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\Ukrainian.nlf"
LangString LANG_CODE ${LANG_UKRAINIAN} `uk`
LangString SEC_NAME_APP ${LANG_UKRAINIAN} `Legacy iOS Kit (обов'язково)`
LangString SEC_NAME_DEPS ${LANG_UKRAINIAN} `Драйвери Apple, iTunes, iCloud, AltServer та інструменти`
LangString SEC_NAME_BRIDGE ${LANG_UKRAINIAN} `USB-міст для checkm8 (usbipd-win)`
LangString TXT_SETUP ${LANG_UKRAINIAN} `Встановлення драйверів Apple та інструментів, це може тривати кілька хвилин...`
LangString TXT_NO_SETUP ${LANG_UKRAINIAN} `Налаштування не запущено. Legacy iOS Kit > Головна > Налаштувати все`

LoadLanguageFile "${NSISDIR}\Contrib\Language files\SimpChinese.nlf"
LangString LANG_CODE ${LANG_SIMPCHINESE} `zh`
LangString SEC_NAME_APP ${LANG_SIMPCHINESE} `Legacy iOS Kit（必需）`
LangString SEC_NAME_DEPS ${LANG_SIMPCHINESE} `Apple 驱动、iTunes、iCloud、AltServer 和设备工具`
LangString SEC_NAME_BRIDGE ${LANG_SIMPCHINESE} `用于 checkm8 的 USB 桥接（usbipd-win）`
LangString TXT_SETUP ${LANG_SIMPCHINESE} `正在安装 Apple 驱动和工具，可能需要几分钟...`
LangString TXT_NO_SETUP ${LANG_SIMPCHINESE} `安装未启动。 Legacy iOS Kit > 开始 > 一键安装全部`

Function .onInit
    ; A silent install takes the language of Windows, or the one chosen before.
    ReadRegStr $0 HKCU "Software\${SHORTNAME}" "InstallerLanguage"
    ${If} $0 != ""
        StrCpy $LANGUAGE $0
    ${EndIf}
    ${If} ${Silent}
        Return
    ${EndIf}
    LangDLL::LangDialog "${APPNAME}" "Language / Sprache / Dil / Langue / Язык" \
        A \
        "English" ${LANG_ENGLISH} \
        "Deutsch" ${LANG_GERMAN} \
        "Türkçe" ${LANG_TURKISH} \
        "Français" ${LANG_FRENCH} \
        "Русский" ${LANG_RUSSIAN} \
        "Español" ${LANG_SPANISH} \
        "Italiano" ${LANG_ITALIAN} \
        "Português" ${LANG_PORTUGUESEBR} \
        "Nederlands" ${LANG_DUTCH} \
        "Polski" ${LANG_POLISH} \
        "Українська" ${LANG_UKRAINIAN} \
        "简体中文" ${LANG_SIMPCHINESE} \
        ""
    Pop $0
    ${If} $0 == "cancel"
        Abort
    ${EndIf}
    StrCpy $LANGUAGE $0
FunctionEnd

Function un.onInit
    ReadRegStr $0 HKCU "Software\${SHORTNAME}" "InstallerLanguage"
    ${If} $0 != ""
        StrCpy $LANGUAGE $0
    ${EndIf}
FunctionEnd

Section "$(SEC_NAME_APP)"
    SectionIn RO
    SetOutPath "$INSTDIR"
    File "..\build\${EXENAME}"
    File "..\LICENSE"
    File "..\README.md"
    File "install-deps.ps1"
    SetOutPath "$INSTDIR\screenshots"
    File "..\assets\screenshots\00-start.png"
    File "..\assets\screenshots\01-restore-dfu.png"
    File "..\assets\screenshots\02-stikdebug-jit.png"
    File "..\assets\screenshots\03-tools-environment.png"
    File "..\assets\screenshots\04-checkm8-pongoos.png"
    File "..\assets\screenshots\05-altstore-sideload.png"
    File "..\assets\screenshots\06-languages.png"

    ; Working folder of the shortcuts: backups and SHSH blobs are saved there.
    SetOutPath "$DOCUMENTS\${APPNAME}"
    CreateShortcut  "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\${EXENAME}" "" "$INSTDIR\${EXENAME}" 0
    CreateDirectory "$SMPROGRAMS\${APPNAME}"
    CreateShortcut  "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\${EXENAME}" "" "$INSTDIR\${EXENAME}" 0
    CreateShortcut  "$SMPROGRAMS\${APPNAME}\Uninstall.lnk" "$INSTDIR\uninstall.exe"

    WriteRegStr HKCU "Software\${SHORTNAME}" "InstallDir" "$INSTDIR"
    WriteRegStr HKCU "Software\${SHORTNAME}" "InstallerLanguage" "$LANGUAGE"
    ${IfNot} ${Silent}  ; a silent update keeps the language chosen in the app
        WriteRegStr HKCU "Software\${SHORTNAME}" "Language" "$(LANG_CODE)"
    ${EndIf}
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "DisplayName" "${APPNAME}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "Publisher" "${COMPANY}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "URLInfoAbout" "${URL}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "DisplayIcon" "$INSTDIR\${EXENAME}"
    WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "UninstallString" "$INSTDIR\uninstall.exe"
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "NoModify" 1
    WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}" "NoRepair" 1

    WriteUninstaller "$INSTDIR\uninstall.exe"
SectionEnd

Section "$(SEC_NAME_DEPS)" SEC_DEPS
SectionEnd

Section "$(SEC_NAME_BRIDGE)" SEC_BRIDGE
SectionEnd

; One script run, so there is only one admin prompt.
Section "-Setup"
    StrCpy $0 ""
    ${If} ${SectionIsSelected} ${SEC_BRIDGE}
        StrCpy $0 "-UsbBridge"
    ${EndIf}
    ${IfNot} ${SectionIsSelected} ${SEC_DEPS}
        ${If} $0 == ""
            Return
        ${EndIf}
        StrCpy $0 "$0 -BridgeOnly"
    ${EndIf}
    ${If} ${Silent}
        StrCpy $0 "$0 -NoPause"
    ${EndIf}
    DetailPrint "$(TXT_SETUP)"
    ClearErrors
    ExecShellWait "runas" "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" '-NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\install-deps.ps1" -ToolsDir "$INSTDIR\tools" $0'
    ${If} ${Errors}
        DetailPrint "$(TXT_NO_SETUP)"
    ${EndIf}
SectionEnd

Section "Uninstall"
    Delete "$INSTDIR\${EXENAME}"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\install-deps.ps1"
    Delete "$DESKTOP\${APPNAME}.lnk"
    ; Remove only the tools the setup script installed, never the user's own files.
    ClearErrors
    FileOpen $0 "$INSTDIR\tools\installed-files.txt" r
    ${IfNot} ${Errors}
        ${Do}
            FileRead $0 $1
            ${If} ${Errors}
                ${Break}
            ${EndIf}
            ${TrimNewLines} $1 $1
            ${If} $1 != ""
                Delete "$INSTDIR\tools\$1"
            ${EndIf}
        ${Loop}
        FileClose $0
        Delete "$INSTDIR\tools\installed-files.txt"
        RMDir /r "$INSTDIR\tools\ddi"  ; only written by the setup script
        RMDir "$INSTDIR\tools"
    ${EndIf}
    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\screenshots\00-start.png"
    Delete "$INSTDIR\screenshots\01-restore-dfu.png"
    Delete "$INSTDIR\screenshots\02-stikdebug-jit.png"
    Delete "$INSTDIR\screenshots\03-tools-environment.png"
    Delete "$INSTDIR\screenshots\04-checkm8-pongoos.png"
    Delete "$INSTDIR\screenshots\05-altstore-sideload.png"
    Delete "$INSTDIR\screenshots\06-languages.png"
    RMDir  "$INSTDIR\screenshots"
    Delete "$INSTDIR\uninstall.exe"
    RMDir  "$INSTDIR"
    Delete "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk"
    Delete "$SMPROGRAMS\${APPNAME}\Uninstall.lnk"
    RMDir  "$SMPROGRAMS\${APPNAME}"
    RMDir  "$DOCUMENTS\${APPNAME}"  ; only if empty, backups stay
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}"
    DeleteRegKey HKCU "Software\${SHORTNAME}"
SectionEnd
