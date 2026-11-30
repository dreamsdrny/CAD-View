; Single-file portable launcher. No installation, shortcuts or uninstall entry.
; Payload is prepared by package-native.ps1 using cmake --install and windeployqt.
Unicode true
!include "FileFunc.nsh"
!ifndef INPUT_DIR
    !error "INPUT_DIR must point to the generated portable staging directory."
!endif
!ifndef OUTPUT_FILE
    !error "OUTPUT_FILE must name the single portable executable."
!endif
!ifndef VERSION
    !error "VERSION must be passed by the packaging script."
!endif
!ifndef ICON_FILE
    !error "ICON_FILE must point to the generated application icon."
!endif
!ifndef PAYLOAD_HASH
    !error "PAYLOAD_HASH must identify the complete staged payload."
!endif

Name "CAD ${VERSION}"
OutFile "${OUTPUT_FILE}"
InstallDir "$LOCALAPPDATA\Qiao\CAD-Portable\${VERSION}\${PAYLOAD_HASH}"
RequestExecutionLevel user
SilentInstall silent
AutoCloseWindow true
ShowInstDetails nevershow
Icon "${ICON_FILE}"
SetCompressor /SOLID lzma
SetDatablockOptimize on
VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=1033 "ProductName" "CAD"
VIAddVersionKey /LANG=1033 "CompanyName" "Qiao"
VIAddVersionKey /LANG=1033 "FileDescription" "CAD - Qiao Portable"
VIAddVersionKey /LANG=1033 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=1033 "LegalCopyright" "Qiao CAD"

Var Parameters

Function .onInit
    ${GetParameters} $Parameters
FunctionEnd

Section "CAD Portable"
    SetShellVarContext current
    SetOutPath "$INSTDIR"
    ; Reuse only a complete extraction of the same version. A version marker
    ; prevents a rebuilt installer from launching stale binaries/plugins.
    IfFileExists "$INSTDIR\payload.version" 0 extract
    FileOpen $0 "$INSTDIR\payload.version" r
    FileRead $0 $1
    FileClose $0
    StrCmp $1 "${PAYLOAD_HASH}" launch
extract:
    ClearErrors
    File /r "${INPUT_DIR}\*.*"
    IfErrors extractionFailed
    FileOpen $0 "$INSTDIR\payload.version" w
    IfErrors extractionFailed
    FileWrite $0 "${PAYLOAD_HASH}"
    FileClose $0
launch:
    ; Forward drag-and-drop or command-line file paths to the real application.
    ExecWait '"$INSTDIR\CAD.exe" $Parameters' $0
    SetErrorLevel $0
    Goto done
extractionFailed:
    SetErrorLevel 1
done:
SectionEnd
