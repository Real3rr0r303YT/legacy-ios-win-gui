; NSIS installer for Legacy iOS Kit - Windows (native C++ build).
; Per-user install, no elevation (matches the app's asInvoker manifest).
Unicode true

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
Page directory
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles

LicenseData "..\LICENSE"

Section "Install"
    SetOutPath "$INSTDIR"
    File "..\build\${EXENAME}"
    File "..\LICENSE"
    File "..\README.md"
    SetOutPath "$INSTDIR\screenshots"
    File "..\assets\screenshots\01-restore-dfu.png"
    File "..\assets\screenshots\02-stikdebug-jit.png"
    File "..\assets\screenshots\03-tools-environment.png"
    File "..\assets\screenshots\04-checkm8-pongoos.png"
    File "..\assets\screenshots\05-altstore-sideload.png"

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

Section "Uninstall"
    Delete "$INSTDIR\${EXENAME}"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\README.md"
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
    DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\${SHORTNAME}"
    DeleteRegKey HKCU "Software\${SHORTNAME}"
SectionEnd
