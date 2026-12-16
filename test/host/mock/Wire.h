#pragma once
#include "Arduino.h"
/* I2C giả: không có thiết bị nào trả lời */
struct MockWire {
  void begin(int, int, uint32_t) {}
  void setTimeOut(int) {}
  void beginTransmission(uint8_t) {}
  uint8_t endTransmission() { return 2; }
};
extern MockWire Wire;
