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

Section "Legacy iOS Kit (required)"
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

    ; Working folder of the shortcuts: backups and SHSH blobs are saved there.
    SetOutPath "$DOCUMENTS\${APPNAME}"
    CreateShortcut  "$DESKTOP\${APPNAME}.lnk" "$INSTDIR\${EXENAME}" "" "$INSTDIR\${EXENAME}" 0
    CreateDirectory "$SMPROGRAMS\${APPNAME}"
    CreateShortcut  "$SMPROGRAMS\${APPNAME}\${APPNAME}.lnk" "$INSTDIR\${EXENAME}" "" "$INSTDIR\${EXENAME}" 0
    CreateShortcut  "$SMPROGRAMS\${APPNAME}\Uninstall.lnk" "$INSTDIR\uninstall.exe"

    WriteRegStr HKCU "Software\${SHORTNAME}" "InstallDir" "$INSTDIR"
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

Section "Apple drivers, iTunes, iCloud, AltServer and device tools" SEC_DEPS
SectionEnd

Section "USB bridge for checkm8 (usbipd-win)" SEC_BRIDGE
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
    DetailPrint "Installing Apple drivers and tools, this can take several minutes..."
    ClearErrors
    ExecShellWait "runas" "$SYSDIR\WindowsPowerShell\v1.0\powershell.exe" '-NoProfile -ExecutionPolicy Bypass -File "$INSTDIR\install-deps.ps1" -ToolsDir "$INSTDIR\tools" $0'
    ${If} ${Errors}
        DetailPrint "Setup was not started. Use Set up everything on the start page of the app."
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
        RMDir "$INSTDIR\tools"
    ${EndIf}
    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\screenshots\00-start.png"
    Delete "$INSTDIR\screenshots\01-restore-dfu.png"
    Delete "$INSTDIR\screenshots\02-stikdebug-jit.png"
    Delete "$INSTDIR\screenshots\03-tools-environment.png"
    Delete "$INSTDIR\screenshots\04-checkm8-pongoos.png"
    Delete "$INSTDIR\screenshots\05-altstore-sideload.png"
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
