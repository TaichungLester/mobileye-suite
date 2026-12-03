@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0"
set CJSON=C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON
cl /nologo /std:c11 /utf-8 /W3 /I %CJSON% test_antipinch.c ..\main\event_engine.c %CJSON%\cJSON.c /Fe:test_antipinch.exe
if errorlevel 1 exit /b 1
"%~dp0test_antipinch.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS test_ota_policy.c /Fe:test_ota_policy.exe
if errorlevel 1 exit /b 1
"%~dp0test_ota_policy.exe"
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /utf-8 /W3 /D_CRT_SECURE_NO_WARNINGS test_live_buffer.c /Fe:test_live_buffer.exe
if errorlevel 1 exit /b 1
"%~dp0test_live_buffer.exe"
if errorlevel 1 exit /b 1
echo ALL TESTS PASSED
