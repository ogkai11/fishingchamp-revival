@echo off
rem Play the ORIGINAL FishingChamp client on the rewrite's world server (phase O1).
rem Starts fc_worldd (persistent profile in oracle\user_profile) in its own console window,
rem then the patched original client with the game folder as its working directory - exactly
rem as the oracle harness does, but with no automation. Close the game normally (F4 / Exit),
rem then close the "fc_worldd" console window (or press Ctrl+C in it). See docs/oracle.md.
setlocal

rem --- paths (set FC_WORLDD to use another fc_worldd.exe) ---
rem All relative to this file: REPO = the checkout (two folders up), RE = the folder above it.
rem Default: this checkout's Release build; the phase/o1 worktree build only when it has none.
for %%I in ("%~dp0..\..") do set "REPO=%%~fI"
for %%I in ("%REPO%\..") do set "RE=%%~fI"
set "MAIN_WORLDD=%REPO%\build\win64\bin\Release\fc_worldd.exe"
set "O1_WORLDD=%RE%\rewrite-wt\o1\build\win64\bin\Release\fc_worldd.exe"
if not defined FC_WORLDD if exist "%MAIN_WORLDD%" set "FC_WORLDD=%MAIN_WORLDD%"
if not defined FC_WORLDD set "FC_WORLDD=%O1_WORLDD%"
set "CLIENT=%RE%\FishingChamp_local.exe"
set "GAME=C:\Program Files (x86)\Gamescampus\FishingChamp"
set "PROFILE=%RE%\oracle\user_profile"

if not exist "%FC_WORLDD%" (
  echo fc_worldd.exe not found: %FC_WORLDD%
  echo Build it first: cmake --build --preset win64-release --target fc_worldd
  pause
  exit /b 1
)
if not exist "%CLIENT%" (
  echo Original client not found: %CLIENT%
  pause
  exit /b 1
)
tasklist /FI "IMAGENAME eq FishingChamp_local.exe" | "%SystemRoot%\System32\find.exe" /I "FishingChamp_local.exe" >nul
if not errorlevel 1 (
  echo The original client is already running. Close it first.
  pause
  exit /b 1
)
tasklist /FI "IMAGENAME eq fc_worldd.exe" | "%SystemRoot%\System32\find.exe" /I "fc_worldd.exe" >nul
if not errorlevel 1 (
  echo fc_worldd.exe is already running ^(ports 4000/4100+ are taken^). Close it first.
  pause
  exit /b 1
)

if not exist "%PROFILE%" mkdir "%PROFILE%"

rem --no-level-gate: every map is open at level 1 (A-O1-03). --profile-dir is ALWAYS passed so
rem characters persist in %PROFILE%. No --compat: the world needs no workaround (A-W2-18).
echo fc_worldd: %FC_WORLDD%
echo profile  : %PROFILE%
start "fc_worldd" "%FC_WORLDD%" --profile-dir "%PROFILE%" --no-level-gate

rem give the server a moment to bind 127.0.0.1:4000
"%SystemRoot%\System32\ping.exe" -n 4 127.0.0.1 >nul

rem The client loads its DLLs from its own folder and its data from the working directory.
rem Note: the original quits at once if any window titled "FishingChamp" already exists
rem (our rewrite's window has that title too) - close it first.
start "" /D "%GAME%" "%CLIENT%"
endlocal
