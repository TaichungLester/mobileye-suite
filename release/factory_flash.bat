@echo off
rem Double-click: flash + configure + verify one module (default RAC-700).
rem Other vehicle:  factory_flash.bat -Profile rac750   /   only configure+verify:  factory_flash.bat -NoFlash
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0factory_flash.ps1" %*
pause
