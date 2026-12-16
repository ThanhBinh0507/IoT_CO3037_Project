/* TwoWire giả: chuyển giao dịch I2C sang callback của custom chip (wokwi-api giả) */
#pragma once
#include "Arduino.h"
class TwoWire {
public:
  void beginTransmission(uint8_t addr);
  uint8_t endTransmission(bool stop = true);
  size_t write(uint8_t b);
  uint8_t requestFrom(uint8_t addr, uint8_t n);
  int read();
  int available();
private:
  uint8_t addr_ = 0, tx_[32], txn_ = 0, rx_[32], rxn_ = 0, rxp_ = 0;
};
extern TwoWire Wire;
