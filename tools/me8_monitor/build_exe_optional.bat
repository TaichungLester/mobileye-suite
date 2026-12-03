@echo off
chcp 65001 >nul
cd /d "%~dp0"
set "VENV_PYTHON=%USERPROFILE%\.me8_output_monitor\.venv\Scripts\python.exe"
if not exist "%VENV_PYTHON%" (
  echo 尚未安裝環境，先執行 install_windows.bat
  pause
  exit /b 1
)
"%VENV_PYTHON%" -m pip install pyinstaller
if errorlevel 1 goto ERROR
"%VENV_PYTHON%" -m PyInstaller --noconfirm --clean --windowed --name ME8_Output_Monitor --add-data "dbc;dbc" --add-data "samples;samples" --paths .. main.py
if errorlevel 1 goto ERROR
echo EXE 位於 dist\ME8_Output_Monitor\
pause
exit /b 0

:ERROR
echo 建立 EXE 失敗。
pause
exit /b 1
