@echo off
chcp 65001 >nul
cd /d "%~dp0"
set "VENV_PYTHON=%USERPROFILE%\.me8_output_monitor\.venv\Scripts\python.exe"
if not exist "%VENV_PYTHON%" (
  echo 尚未安裝環境，先執行 install_windows.bat
  pause
  exit /b 1
)
"%VENV_PYTHON%" "%~dp0main.py"
if errorlevel 1 pause
