/* Dữ liệu dùng chung giữa các luồng của Node 1 */
#pragma once
#include <Arduino.h>
#include "config.h"
#include "fire_logic.h"

enum TaskId : uint8_t { TK_CLIMATE, TK_LIGHT, TK_UI, TK_FIRE, TK_ACT, TK_FAULT, TK_COMM, TK_COUNT };

/* Bit trong fault mask */
enum FaultBit : uint8_t { FB_CLIMATE = 0, FB_LIGHT = 1, FB_UI = 2, FB_NODE2 = 3 };

struct Readings {
  float    temp_c = NAN, hum = NAN;
  bool     temp_ok = false;
  uint32_t temp_seq = 0;
  int      light = 0;
  bool     light_ok = false;
  bool     motion = false;
  bool     node2_seen = false;   /* đã nhận Node 2 qua ít nhất một đường (ESP-NOW hoặc BLE) */
  uint32_t last_motion_ms = 0;
  uint32_t node2_rx_ms = 0;      /* gói gần nhất từ Node 2, đường nào cũng được */
  /* ESP-NOW (T06) */
  uint32_t node2_seq = 0, node2_rx = 0, node2_lost = 0;
  uint32_t espnow_rx_ms = 0;
  bool     espnow_seen = false;
  /* BLE (T03): cùng gói PRESENCE, cùng seq, nhận qua notify */
  uint32_t ble_seq = 0, ble_rx = 0, ble_lost = 0;
  uint32_t ble_rx_ms = 0;
  bool     ble_seen = false;
  bool     ble_connected = false;
  uint32_t node2_foreign = 0;   /* V02: gói hợp lệ nhưng của phòng khác (đã bỏ qua), cả hai đường */
};

struct Outputs {             /* trạng thái người dùng muốn (web, IR, dashboard) */
  bool    fan = false;
  bool    outlet = true;
  bool    lamp = false;
  uint8_t curtain = 0;       /* % mở: 0 đóng, 100 mở */
};

struct RoomStatus {
  FireState state = FS_WARMUP;
  FireCause cause = FC_BOOT;
  uint32_t  ind = 0;
  uint32_t  since_ms = 0;    /* thời điểm vào trạng thái hiện tại */
};

/* V13: 96 byte đủ cho mọi câu event_log hiện có (dài nhất ~80 byte UTF-8);
 * nếu vẫn dài hơn thì cắt ở ranh giới ký tự UTF-8, không cắt giữa ký tự. */
struct EventRec { uint32_t ms; char text[96]; };


/* Lưu trong RTC RAM: còn nguyên qua reset mềm, watchdog, panic (mất khi rút điện) */
struct Persist {
  uint32_t magic;
  uint8_t  state, cause, ota_pending, pad;
  uint32_t boot_count;
  char     ota_target[16];
  uint32_t check;
};

extern portMUX_TYPE g_mux;
#define DATA_LOCK()   portENTER_CRITICAL(&g_mux)
#define DATA_UNLOCK() portEXIT_CRITICAL(&g_mux)

extern Readings   g_read;
extern Outputs    g_want;
extern RoomStatus g_status;
extern Persist    g_persist;

extern volatile bool  g_ack_request;   /* IR / nút / Serial yêu cầu xác nhận */
extern volatile bool  g_state_dirty;   /* comm gửi telemetry ngay */
extern volatile float g_sim_temp;      /* độ lệch nhiệt giả lập (thử nghiệm) */
extern volatile int   g_sim_light;     /* độ lệch ánh sáng giả lập */

Readings   readings_get();
Outputs    outputs_get();
RoomStatus status_get();

/* Yêu cầu đổi thiết bị: dev = fan|outlet|lamp|curtain|all. Bị từ chối khi đang báo cháy. */
bool outputs_request(const char *dev, int value, const char *src, String *err);
int  outputs_value(const char *dev);   /* -1 nếu không có thiết bị đó */

void app_init();   /* gọi đầu tiên trong setup() */

/* Nhật ký sự kiện: vòng 32 bản ghi + hàng đợi gửi lên CoreIOT */
void   event_log(const char *fmt, ...);
size_t events_copy(EventRec *out, size_t max);   /* mới nhất trước */
bool   event_pop_pending(EventRec *out);

/* Bus I2C dùng chung DHT20 + LCD */
void         i2c_init();
bool         i2c_take(uint32_t timeout_ms);
void         i2c_give();
TaskHandle_t i2c_holder();

/* g_persist bị cả core 1 (fire) và core 0 (comm) ghi: mọi thay đổi đi qua
 * persist_update() để sửa + tính lại checksum trong cùng một vùng khóa. */
void    persist_load();
Persist persist_get();
void    persist_save_locked();   /* chỉ gọi khi đang giữ DATA_LOCK */
template <typename F> void persist_update(F fn)
{
  DATA_LOCK();
  fn(g_persist);
  persist_save_locked();
  DATA_UNLOCK();
}

/* Vị trí cửa sổ khi đang báo cháy, theo FIRE_WINDOW_PCT */
static inline uint8_t fire_window_pct(uint8_t wanted)
{
  return FIRE_WINDOW_PCT < 0 ? wanted : (uint8_t)FIRE_WINDOW_PCT;
}

/* Thời gian phòng trống (s); -1 nếu chưa có dữ liệu Node 2 hoặc Node 2 mất liên lạc */
int32_t vacant_seconds(const Readings &r, uint32_t now);

/* Gói PRESENCE của Node 2, nhận qua ESP-NOW (T06) hoặc BLE (T03). Hai đường dùng chung hàm này:
 * cùng lọc ROOM_ID (V02), cùng cập nhật chuyển động; đếm gói và gói mất tính RIÊNG từng đường.
 * Trả về 1 = đã nhận, 0 = bỏ qua (không phải PRESENCE của Node 2),
 *        -1 = gói của phòng khác, -2 = gói sai định dạng / phiên bản. */
enum LinkSrc : uint8_t { LINK_SRC_ESPNOW = 0, LINK_SRC_BLE = 1 };
int presence_rx(const uint8_t *data, int len, LinkSrc src, uint32_t now);

/* Một đường còn sống: đã nhận gói và gói gần nhất chưa quá NODE2_TIMEOUT_MS (hiệu có dấu, V14) */
static inline bool link_alive(bool seen, uint32_t rx_ms, uint32_t now)
{
  return seen && (int32_t)(now - rx_ms) <= (int32_t)NODE2_TIMEOUT_MS;
}
