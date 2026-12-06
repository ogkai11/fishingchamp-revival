@echo off
rem FishingChamp rewrite: start the game normally (windowed, keyboard reeling as the original).
rem Build it first (README.md "How to play"). Extra arguments are passed on, e.g.
rem   play.bat --reel mouse            (reel the fight with mouse circles)
rem   play.bat --game-dir "D:\Games\FishingChamp"
setlocal
set "EXE=%~dp0build\win64\bin\Release\FishingChamp.exe"
if not exist "%EXE%" (
  echo FishingChamp.exe is not built yet. In Git Bash, from this folder:
  echo   cmake --preset win64
  echo   cmake --build --preset win64-release
  pause
  exit /b 1
)
start "" "%EXE%" %*
