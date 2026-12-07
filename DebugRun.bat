@echo off
setlocal
rem Optional arguments: extracted game directory, then a time limit in seconds.
set "R=%~dp0"
set "EXE=%R%build\game\diva.exe"
if not exist "%EXE%" (
  echo %EXE% not found. Run Play.bat once to build it.
  pause
  exit /b 1
)
set "GAME=%~1"
if not defined GAME if exist "%R%PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" set "GAME=%R%."
if not defined GAME for /d %%G in ("%R%..\*") do (
  if not defined GAME if exist "%%~fG\PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" set "GAME=%%~fG"
)
if not exist "%GAME%\PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" (
  echo Could not find the extracted Extend game. Pass its directory as the first argument.
  pause
  exit /b 1
)
set "PSPRECOMP_TRACE_IO=1"
set "DIVA_PROFILE=%R%profiles\recommended.ini"
set "DIVA_LANG_DIR=%R%lang"
set "DIVA_NO_DEV=1"
set "DIVA_CAPTURE_DIR=%R%build\logs\frames"
if not exist "%DIVA_CAPTURE_DIR%" mkdir "%DIVA_CAPTURE_DIR%"
"%EXE%" "%GAME%\PSP_GAME\SYSDIR\NPJH50465_EBOOT.BIN" "%GAME%" "%LOCALAPPDATA%\ProjectDivaExtendRecomp\data" "%~2" > "%R%build\logs\run_user.txt" 2>&1
set "STATUS=%ERRORLEVEL%"
echo Exit code %STATUS%. Log at "%R%build\logs\run_user.txt".
if "%~2"=="" pause
exit /b %STATUS%
