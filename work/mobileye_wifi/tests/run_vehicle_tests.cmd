@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0"
cl /nologo /std:c11 /W3 /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_compact_json.c ..\main\event_engine.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_compact_json.exe
if errorlevel 1 exit /b 1
test_compact_json.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 test_live_buffer.c /Fe:test_live_buffer.exe
if errorlevel 1 exit /b 1
test_live_buffer.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I stubs /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_config.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_config.exe
if errorlevel 1 exit /b 1
test_config.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I stubs test_store.c /Fe:test_store.exe
if errorlevel 1 exit /b 1
test_store.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 test_engine.c ..\main\event_engine.c /Fe:test_engine.exe
if errorlevel 1 exit /b 1
test_engine.exe
if errorlevel 1 exit /b 1
