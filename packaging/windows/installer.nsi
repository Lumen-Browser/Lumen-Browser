!define APP_NAME "Kestrel Browser"
!define EXE_NAME "kestrel.exe"
Name "${APP_NAME}"
OutFile "KestrelSetup-@VERSION@.exe"
InstallDir "$LOCALAPPDATA\Kestrel"
RequestExecutionLevel user

Section "Install"
  SetOutPath "$INSTDIR"
  File "kestrel.exe"
  File "kestrel_chromium.dll"
  File "icudtl.dat"
  File "resources.pak"
  File "chrome_100_percent.pak"
  File "v8_context_snapshot.bin"
  CreateShortCut "$SMPROGRAMS\Kestrel Browser.lnk" "$INSTDIR\${EXE_NAME}"
  WriteUninstaller "$INSTDIR\uninstall.exe"
SectionEnd

Section "Uninstall"
  Delete "$SMPROGRAMS\Kestrel Browser.lnk"
  RMDir /r "$INSTDIR"
SectionEnd
