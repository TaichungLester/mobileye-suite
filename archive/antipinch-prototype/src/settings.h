#pragma once
#include <Arduino.h>

// 保存在 NVS 的現場設定 (OTA 不會覆蓋)
struct Settings {
  String wifiSsid, wifiPass;
  String mqttHost;
  uint16_t mqttPort;
  String mqttUser, mqttPass;
  String deviceId;
};
extern Settings cfg;

String macSuffix();          // MAC 後六碼，例如 568AEC
void settingsLoad();         // 讀 NVS，沒有的欄位用 config.h 預設值
bool settingsSaved();        // NVS 裡是否已有保存的設定

// 設定熱點：正常運作中按住 BOOT 3 秒啟動
void portalPollButton();
bool portalActive();
void portalLoop();
