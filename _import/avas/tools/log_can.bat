@echo off
chcp 65001 >nul
cd /d "%~dp0"
"C:\Espressif\python_env\idf5.3_py3.11_env\Scripts\python.exe" log_can.py %*
pause
