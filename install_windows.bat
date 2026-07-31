@echo off
chcp 65001 >nul
cd /d "%~dp0"

set "PYTHON_CMD="
set "VENV_DIR=%USERPROFILE%\.me8_output_monitor\.venv"
where py >nul 2>nul
if not errorlevel 1 set "PYTHON_CMD=py -3"
if not defined PYTHON_CMD (
  where python >nul 2>nul
  if not errorlevel 1 set "PYTHON_CMD=python"
)
if not defined PYTHON_CMD goto ERROR

echo [1/3] 建立 Python 虛擬環境...
if not exist "%VENV_DIR%\Scripts\python.exe" %PYTHON_CMD% -m venv "%VENV_DIR%"
if errorlevel 1 goto ERROR

echo [2/3] 更新 pip...
"%VENV_DIR%\Scripts\python.exe" -m pip install --upgrade pip
if errorlevel 1 goto ERROR

echo [3/3] 安裝套件...
"%VENV_DIR%\Scripts\python.exe" -m pip install -r requirements.txt
if errorlevel 1 goto ERROR

echo.
echo 安裝完成。請執行 run_windows.bat
pause
exit /b 0

:ERROR
echo.
echo 安裝失敗，請確認已安裝 Python 3.11 或 3.12，且可從命令列執行 py 或 python。
pause
exit /b 1
