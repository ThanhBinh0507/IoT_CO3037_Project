/*
 * Test custom chip DHT20 của Wokwi (wokwi/chips/dht20/dht20.chip.c) với thư viện
 * robtillaart/DHT20 THẬT mà firmware dùng, chạy trên máy tính:
 *   wokwi-api giả (thuộc tính, timer, I2C) + Wire giả nối thẳng vào callback của chip.
 * Chạy bằng test/run_all.sh (cần thư mục thư viện DHT20, xem biến DHT20_DIR).
 */
#include <cstdio>
#include "Wire.h"
#include "DHT20.h"
#include "check.h"
extern "C" {
void chip_init(void);
void bridge_set_attr(int i, float v);
uint32_t bridge_now_us(void);
void bridge_advance(uint32_t us);
uint32_t bridge_addr(void);
int bridge_connect(uint32_t a, int read);
uint8_t bridge_read(void);
int bridge_write(uint8_t b);
void bridge_disconnect(void);
}

/* ---------- đồng hồ cho Arduino giả ---------- */
uint32_t g_now_us = 0;
void sim_advance_us(uint32_t us) { bridge_advance(us); g_now_us = bridge_now_us(); }

/* ---------- Wire giả nối vào callback I2C của chip ---------- */
TwoWire Wire;
void TwoWire::beginTransmission(uint8_t a) { addr_ = a; txn_ = 0; }
size_t TwoWire::write(uint8_t b) { if (txn_ < sizeof tx_) tx_[txn_++] = b; return 1; }
uint8_t TwoWire::endTransmission(bool)
{
  if (addr_ != bridge_addr() || !bridge_connect(addr_, 0)) return 2;   /* NACK địa chỉ */
  for (uint8_t i = 0; i < txn_; i++) if (!bridge_write(tx_[i])) { bridge_disconnect(); return 3; }
  bridge_disconnect();
  return 0;
}
uint8_t TwoWire::requestFrom(uint8_t a, uint8_t n)
{
  rxn_ = rxp_ = 0;
  if (a != bridge_addr() || !bridge_connect(a, 1)) return 0;
  for (uint8_t i = 0; i < n && i < sizeof rx_; i++) rx_[rxn_++] = bridge_read();
  bridge_disconnect();
  return rxn_;
}
int TwoWire::read() { return rxp_ < rxn_ ? rx_[rxp_++] : -1; }
int TwoWire::available() { return rxn_ - rxp_; }

/* thuộc tính theo thứ tự chip_init(): 0 temperature, 1 humidity, 2 fault */
static int read_at(DHT20 &d, float t, float h)
{
  bridge_set_attr(0, t); bridge_set_attr(1, h);
  sim_advance_us(1100 * 1000);   /* thư viện bắt buộc >= 1 s giữa hai lần đọc */
  return d.read();
}

int main()
{
  chip_init();
  DHT20 d(&Wire);

  SECTION("kết nối, trạng thái đã hiệu chuẩn");
  CHECK(d.begin() && d.isConnected(), "DHT20 trả lời ở địa chỉ 0x38");
  CHECK(d.isCalibrated(), "bit hiệu chuẩn (0x08) bật");

  SECTION("đọc nhiệt độ / độ ẩm qua thư viện thật, gồm CRC");
  struct { float t, h; } cases[] = {{29.0f, 65.0f}, {-10.0f, 0.0f}, {50.0f, 100.0f}, {85.5f, 20.0f}, {120.0f, 5.0f}, {24.3f, 47.5f}};
  for (auto c : cases) {
    int rc = read_at(d, c.t, c.h);
    char m[96];
    snprintf(m, sizeof m, "T=%.1f H=%.1f -> rc=%d đọc %.2f / %.2f", c.t, c.h, rc, d.getTemperature(), d.getHumidity());
    CHECK(rc == DHT20_OK && std::fabs(d.getTemperature() - c.t) < 0.05f && std::fabs(d.getHumidity() - c.h) < 0.05f, m);
  }

  SECTION("đang đo (bit 7) trong 80 ms rồi mới có số liệu");
  bridge_set_attr(0, 33.0f);
  sim_advance_us(1100 * 1000);
  CHECK(d.requestData() == 0, "lệnh đo 0xAC 0x33 0x00 được ACK");
  CHECK(d.isMeasuring(), "ngay sau lệnh đo: bit busy bật");
  sim_advance_us(85 * 1000);
  CHECK(!d.isMeasuring(), "sau 80 ms: hết busy");

  SECTION("thanh trượt fault = 1: cảm biến không trả lời I2C -> firmware nhận lỗi");
  bridge_set_attr(2, 1);
  int rc = read_at(d, 30.0f, 60.0f);
  CHECK(rc != DHT20_OK, "đọc lỗi khi fault = 1");
  CHECK(!d.isConnected(), "isConnected() = false");
  bridge_set_attr(2, 0);
  rc = read_at(d, 30.0f, 60.0f);
  CHECK(rc == DHT20_OK && std::fabs(d.getTemperature() - 30.0f) < 0.05f, "fault = 0: đọc lại bình thường");

  return check_summary("wokwi_dht20");
}
