#include "app.h"
#include "room_link.h"
#include "utf8_util.h"
#include <Wire.h>
#include <stdarg.h>

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Readings   g_read;
Outputs    g_want;
RoomStatus g_status;
RTC_NOINIT_ATTR Persist g_persist;

volatile bool  g_ack_request = false;
volatile bool  g_state_dirty = true;
volatile float g_sim_temp = 0;
volatile int   g_sim_light = 0;

Readings   readings_get() { DATA_LOCK(); Readings r = g_read;  DATA_UNLOCK(); return r; }
Outputs    outputs_get()  { DATA_LOCK(); Outputs o = g_want;   DATA_UNLOCK(); return o; }
RoomStatus status_get()   { DATA_LOCK(); RoomStatus s = g_status; DATA_UNLOCK(); return s; }

int outputs_value(const char *dev)
{
  Outputs o = outputs_get();
  if (!strcmp(dev, "fan"))     return o.fan;
  if (!strcmp(dev, "outlet"))  return o.outlet;
  if (!strcmp(dev, "lamp"))    return o.lamp;
  if (!strcmp(dev, "curtain")) return o.curtain;
  return -1;
}

bool outputs_request(const char *dev, int value, const char *src, String *err)
{
  bool all = !strcmp(dev, "all");
  if (!all && outputs_value(dev) < 0) {
    if (err) *err = "unknown_device";
    return false;
  }
  /* Khóa liên động: khi báo cháy, mọi thiết bị bị khóa ở trạng thái an toàn.
   * "all" (tắt hết) luôn được chấp nhận vì nó cũng là trạng thái an toàn. */
  if (status_get().state == FS_FIRE && !all) {
    if (err) *err = "fire_alarm_lock";
    event_log("Từ chối %s=%d từ %s: đang báo cháy", dev, value, src);
    return false;
  }
  DATA_LOCK();
  if (all)                          { g_want.fan = false; g_want.outlet = false; g_want.lamp = false; }
  else if (!strcmp(dev, "fan"))     g_want.fan = value != 0;
  else if (!strcmp(dev, "outlet"))  g_want.outlet = value != 0;
  else if (!strcmp(dev, "lamp"))    g_want.lamp = value != 0;
  else if (!strcmp(dev, "curtain")) g_want.curtain = (uint8_t)constrain(value, 0, 100);
  DATA_UNLOCK();
  g_state_dirty = true;
  if (all) event_log("%s: tắt toàn bộ thiết bị", src);
  else     event_log("%s: %s = %d", src, dev, value);
  return true;
}

/* ---------------- Nhật ký sự kiện ---------------- */

#define EV_RING 32
static EventRec ev_ring[EV_RING];
static uint32_t ev_count = 0;
static QueueHandle_t ev_queue;

void event_log(const char *fmt, ...)
{
  EventRec e;
  e.ms = millis();
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(e.text, sizeof(e.text), fmt, ap);
  va_end(ap);
  if (n >= (int)sizeof(e.text)) utf8_trim_tail(e.text);   /* V13 */

  Serial.printf("[%8lu] %s\n", (unsigned long)e.ms, e.text);
  DATA_LOCK();
  ev_ring[ev_count % EV_RING] = e;
  ev_count++;
  DATA_UNLOCK();
  if (!ev_queue) return;
  if (xQueueSend(ev_queue, &e, 0) != pdTRUE) {      /* đầy: bỏ bản cũ nhất */
    EventRec drop;
    xQueueReceive(ev_queue, &drop, 0);
    xQueueSend(ev_queue, &e, 0);
  }
}

size_t events_copy(EventRec *out, size_t max)
{
  DATA_LOCK();
  size_t n = min((size_t)ev_count, min(max, (size_t)EV_RING));
  for (size_t i = 0; i < n; i++) out[i] = ev_ring[(ev_count - 1 - i) % EV_RING];
  DATA_UNLOCK();
  return n;
}

bool event_pop_pending(EventRec *out)
{
  return ev_queue && xQueueReceive(ev_queue, out, 0) == pdTRUE;
}

/* ---------------- I2C ---------------- */
static SemaphoreHandle_t i2c_mtx;

void app_init()
{
  if (!ev_queue) ev_queue = xQueueCreate(16, sizeof(EventRec));
}

void i2c_init()
{
  i2c_mtx = xSemaphoreCreateMutex();
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Wire.setTimeOut(50);   /* bus lỗi thì trả lỗi thay vì treo */
  Serial.print("I2C scan:");
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) Serial.printf(" 0x%02X", a);
  }
  Serial.println();
}

bool i2c_take(uint32_t timeout_ms) { return xSemaphoreTake(i2c_mtx, pdMS_TO_TICKS(timeout_ms)) == pdTRUE; }
void i2c_give()                    { xSemaphoreGive(i2c_mtx); }
TaskHandle_t i2c_holder()          { return xSemaphoreGetMutexHolder(i2c_mtx); }

/* ---------------- Persist ---------------- */
#define PERSIST_MAGIC 0x524F4F4Du  /* "ROOM" */

static uint32_t persist_check(const Persist &p)
{
  const uint8_t *b = (const uint8_t *)&p;
  uint32_t h = 2166136261u;                         /* FNV-1a */
  for (size_t i = 0; i < offsetof(Persist, check); i++) h = (h ^ b[i]) * 16777619u;
  return h;
}

void persist_load()
{
  persist_update([](Persist &p) {
    if (p.magic != PERSIST_MAGIC || p.check != persist_check(p)) {
      memset(&p, 0, sizeof(p));
      p.magic = PERSIST_MAGIC;
      p.state = FS_WARMUP;
    }
    p.boot_count++;
  });
}

Persist persist_get()
{
  DATA_LOCK();
  Persist p = g_persist;
  DATA_UNLOCK();
  return p;
}

void persist_save_locked()
{
  g_persist.check = persist_check(g_persist);
}

/* V14: hiệu thời gian tính có dấu. Nếu callback ESP-NOW ghi node2_rx_ms sau khi
 * người gọi đã lấy `now`, hiệu âm thay vì tràn thành số rất lớn (báo mất Node 2 giả). */
int32_t vacant_seconds(const Readings &r, uint32_t now)
{
  if (!r.node2_seen || (int32_t)(now - r.node2_rx_ms) > (int32_t)NODE2_TIMEOUT_MS) return -1;
  if (r.motion) return 0;
  int32_t since = (int32_t)(now - r.last_motion_ms);
  return since > 0 ? since / 1000 : 0;
}

int presence_rx(const uint8_t *data, int len, LinkSrc src, uint32_t now)
{
  if (!room_link_valid(data, len)) return -2;
  if (!room_link_for_room(data, len, ROOM_ID)) {   /* V02: gói của phòng khác */
    DATA_LOCK(); g_read.node2_foreign++; DATA_UNLOCK();
    return -1;
  }
  const room_link_msg_t *m = (const room_link_msg_t *)data;
  if (m->type != LINK_PRESENCE || m->node_id != 2) return 0;
  DATA_LOCK();
  Readings &r = g_read;
  if (src == LINK_SRC_BLE) {
    if (r.ble_seen && m->seq > r.ble_seq + 1) r.ble_lost += m->seq - r.ble_seq - 1;
    r.ble_seq = m->seq;          /* seq nhỏ hơn = Node 2 vừa khởi động lại */
    r.ble_seen = true;
    r.ble_rx_ms = now;
    r.ble_rx++;
  } else {
    if (r.espnow_seen && m->seq > r.node2_seq + 1) r.node2_lost += m->seq - r.node2_seq - 1;
    r.node2_seq = m->seq;
    r.espnow_seen = true;
    r.espnow_rx_ms = now;
    r.node2_rx++;
  }
  /* Cùng một gói có thể tới qua cả hai đường: ghi lại chuyển động là thao tác lặp lại vô hại */
  r.node2_seen = true;
  r.node2_rx_ms = now;
  r.motion = m->motion;
  if (m->motion) r.last_motion_ms = now;
  DATA_UNLOCK();
  return 1;
}
