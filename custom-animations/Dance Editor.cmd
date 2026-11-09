@echo off
rem NFL 2K5 Dance Editor: opens in your web browser. Keep this window open while you use it.
title NFL 2K5 Dance Editor
cd /d "%~dp0"
where python >nul 2>nul
if errorlevel 1 (
  echo Python 3 is needed: https://www.python.org/downloads/
  pause
  exit /b 1
)
python "%~dp0tool\dance_editor\server.py" %*
if errorlevel 1 pause
