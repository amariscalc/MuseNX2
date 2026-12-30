@echo off
rem MuseNX2 - SPDX-License-Identifier: MIT. Windows: puts the bridge in an ESP32-S3. See flash_bridge.py.
setlocal
set "VENV=%LOCALAPPDATA%\musenx2-esptool"
set "PY=py -3"
where py >nul 2>nul || set "PY=python"
"%VENV%\Scripts\python.exe" -c "import esptool, serial" >nul 2>nul && goto run
%PY% -m venv "%VENV%" || (echo Instala Python 3 desde python.org / Install Python 3 from python.org & pause & exit /b 1)
"%VENV%\Scripts\python.exe" -m pip install --quiet esptool==4.8.1 || (pause & exit /b 1)
:run
"%VENV%\Scripts\python.exe" "%~dp0flash_bridge.py" %*
if errorlevel 1 pause
