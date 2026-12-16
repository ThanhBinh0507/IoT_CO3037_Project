/*
 * Custom chip DHT20 (AHT20) cho Wokwi: cảm biến nhiệt độ / độ ẩm I2C ở địa chỉ 0x38.
 *
 * Mô phỏng đủ giao thức mà thư viện robtillaart/DHT20 dùng:
 *   - đọc 1 byte trạng thái: bit 3, 4 = đã hiệu chuẩn; bit 7 = đang đo
 *   - ghi 0xAC 0x33 0x00 -> đo trong 80 ms (bit 7 = 1), xong thì chốt số liệu
 *   - đọc 7 byte: trạng thái, 20 bit độ ẩm, 20 bit nhiệt độ, CRC-8 (đa thức 0x31, khởi tạo 0xFF)
 *   - ghi 0x1B / 0x1C / 0x1E (lệnh reset thanh ghi): chỉ ACK
 * Thanh trượt trong Wokwi: temperature (-40..120 °C), humidity (0..100 %), fault (1 = không trả lời I2C).
 */
#include "wokwi-api.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define DHT20_ADDR 0x38
#define MEASURE_US 80000

typedef struct {
  uint32_t attr_temp, attr_hum, attr_fault;
  timer_t  timer;
  uint8_t  status;      /* 0x18 = đã hiệu chuẩn, | 0x80 khi đang đo */
  uint8_t  data[7];     /* gói trả về khi đọc */
  uint8_t  rd_pos;      /* vị trí đọc trong gói */
  uint8_t  wr_buf[4];
  uint8_t  wr_len;
  int      have_data;
} chip_t;

static uint8_t crc8(const uint8_t *p, int n)
{
  uint8_t crc = 0xFF;
  while (n--) {
    crc ^= *p++;
    for (int i = 0; i < 8; i++) crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
  }
  return crc;
}

/* Chốt số đo hiện tại của thanh trượt vào gói 7 byte */
static void latch(chip_t *c)
{
  float t = attr_read_float(c->attr_temp);
  float h = attr_read_float(c->attr_hum);
  if (h < 0) h = 0;
  if (h > 100) h = 100;
  if (t < -50) t = -50;
  if (t > 149) t = 149;
  uint32_t hr = (uint32_t)(h / 100.0f * 1048576.0f + 0.5f);
  uint32_t tr = (uint32_t)((t + 50.0f) / 200.0f * 1048576.0f + 0.5f);
  if (hr > 0xFFFFF) hr = 0xFFFFF;
  if (tr > 0xFFFFF) tr = 0xFFFFF;
  c->data[0] = c->status;
  c->data[1] = (uint8_t)(hr >> 12);
  c->data[2] = (uint8_t)(hr >> 4);
  c->data[3] = (uint8_t)(((hr & 0x0F) << 4) | (tr >> 16));
  c->data[4] = (uint8_t)(tr >> 8);
  c->data[5] = (uint8_t)tr;
  c->data[6] = crc8(c->data, 6);
  c->have_data = 1;
}

static void measure_done(void *user)
{
  chip_t *c = (chip_t *)user;
  c->status &= (uint8_t)~0x80;
  latch(c);
}

static bool on_connect(void *user, uint32_t address, bool read)
{
  chip_t *c = (chip_t *)user;
  (void)address;
  if (attr_read(c->attr_fault)) return false;        /* giả lập cảm biến hỏng / tuột dây: NACK */
  if (read) c->rd_pos = 0;
  else c->wr_len = 0;
  return true;
}

static uint8_t on_read(void *user)
{
  chip_t *c = (chip_t *)user;
  uint8_t pos = c->rd_pos++;
  if (pos == 0) return c->status;                     /* byte đầu luôn là trạng thái hiện tại */
  if (c->have_data && pos < 7) return c->data[pos];
  return 0xFF;
}

static bool on_write(void *user, uint8_t b)
{
  chip_t *c = (chip_t *)user;
  if (c->wr_len < sizeof c->wr_buf) c->wr_buf[c->wr_len++] = b;
  if (c->wr_len == 3 && c->wr_buf[0] == 0xAC && c->wr_buf[1] == 0x33) {
    c->status |= 0x80;                                /* đang đo */
    timer_start(c->timer, MEASURE_US, false);
  }
  return true;
}

static void on_disconnect(void *user) { (void)user; }

void chip_init(void)
{
  chip_t *c = (chip_t *)calloc(1, sizeof(chip_t));
  c->attr_temp = attr_init_float("temperature", 29.0f);
  c->attr_hum = attr_init_float("humidity", 65.0f);
  c->attr_fault = attr_init("fault", 0);
  c->status = 0x18;

  const timer_config_t tc = {.user_data = c, .callback = measure_done};
  c->timer = timer_init(&tc);

  const i2c_config_t ic = {
    .user_data = c,
    .address = DHT20_ADDR,
    .scl = pin_init("SCL", INPUT),
    .sda = pin_init("SDA", INPUT),
    .connect = on_connect,
    .read = on_read,
    .write = on_write,
    .disconnect = on_disconnect,
  };
  i2c_init(&ic);
}
