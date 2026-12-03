@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cd /d "%~dp0"
cl /nologo /std:c11 /W3 test_driving_engine.c ..\main\driving_engine.c /Fe:test_driving_engine.exe
if errorlevel 1 exit /b 1
test_driving_engine.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I stubs /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_driving_settings.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_driving_settings.exe
if errorlevel 1 exit /b 1
test_driving_settings.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 test_admin_policy.c /Fe:test_admin_policy.exe
if errorlevel 1 exit /b 1
test_admin_policy.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /utf-8 /W3 /I admin_stubs /I ota_stubs /I stubs test_admin_auth.c /Fe:test_admin_auth.exe
if errorlevel 1 exit /b 1
test_admin_auth.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_remote_ota_policy.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_remote_ota_policy.exe
if errorlevel 1 exit /b 1
test_remote_ota_policy.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I remote_stubs /I ota_stubs /I stubs /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_remote_ota.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_remote_ota.exe
if errorlevel 1 exit /b 1
test_remote_ota.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 test_ota_policy.c /Fe:test_ota_policy.exe
if errorlevel 1 exit /b 1
test_ota_policy.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 /I ota_stubs /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_web_ota.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_web_ota.exe
if errorlevel 1 exit /b 1
test_web_ota.exe
if errorlevel 1 exit /b 1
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
cl /nologo /std:c11 /W4 test_ap_access.c /Fe:test_ap_access.exe
if errorlevel 1 exit /b 1
test_ap_access.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W4 /I stubs test_led.c /Fe:test_led.exe
if errorlevel 1 exit /b 1
test_led.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W4 /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_metrics.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_metrics.exe
if errorlevel 1 exit /b 1
test_metrics.exe
if errorlevel 1 exit /b 1
cl /nologo /std:c11 /W3 test_gyro_diag_core.c /Fe:test_gyro_diag_core.exe
if errorlevel 1 exit /b 1
test_gyro_diag_core.exe
if errorlevel 1 exit /b 1
