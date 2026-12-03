#pragma once
#include <stdint.h>
#include <stddef.h>

// SAI-623N UART 封包 (14 bytes):
// [0-1] 55 55 | [2] ERR | [3] 人體檢測 | [4] 人體報警 | [5-10] 00*6 | [11] CRC8 | [12-13] AA AA
// CRC 範圍：去掉 Lead/End Code => bytes[2..10] 共 9 bytes
struct MoisFrame {
  uint8_t err;      // 0=正常 1=異常
  uint8_t person;   // 0=未檢測到 1=檢測到
  uint8_t alarm;    // 0=區域外，0x0A~0x13 = 紅框內 10 級
  uint8_t alarmLevel() const { return (alarm >= 0x0A && alarm <= 0x13) ? alarm - 0x09 : 0; }
};

class MoisParser {
 public:
  static constexpr size_t kLen = 14;
  // 餵一個 byte，組出合法封包時回傳 true
  bool feed(uint8_t b, MoisFrame& out);

  uint32_t okCount = 0;
  uint32_t crcErrors = 0;
  uint32_t framingErrors = 0;
  // PDF 的 CRC 表有誤植 (0x06 出現兩次、缺 0xA6)，這裡同時試三種版本，記錄哪一版吻合
  // 0=原表 1=idx 0x80 改 0xA6 2=idx 0xC2 改 0xA6
  uint32_t crcVariantHits[3] = {0, 0, 0};

  // 偵錯用：最近一次湊滿 14 bytes 的原始資料與判定結果
  uint32_t attempts = 0;
  uint8_t lastRaw[kLen];
  bool lastOk = false;
  int lastVariant = -1;   // -1=CRC 不符

 private:
  uint8_t buf_[kLen];
  size_t n_ = 0;
  void resync();
};
