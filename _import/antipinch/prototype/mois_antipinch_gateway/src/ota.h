#pragma once
#include <Arduino.h>
#include <functional>

// 開機時呼叫：檢查目前這版是不是剛 OTA 完、還在等確認
void otaBootCheck();
bool otaPendingVerify();
// 新韌體確認可用 (MQTT 連上) => 取消回滾
void otaConfirm();
// 等確認超時 => 標記失敗並重開機回到舊版
void otaRollbackIfTimeout();
const char* otaRunningPartition();

// 下載並寫入另一個程式分區，成功回傳空字串，失敗回傳原因
// progress(百分比) 每 10% 呼叫一次
String otaRun(const String& url, const String& sha256hex, std::function<void(int)> progress);
