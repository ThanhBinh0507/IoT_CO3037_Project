#include "watchdog.h"
#include <esp_task_wdt.h>

struct TaskSpec {
  const char    *name;
  TaskFunction_t fn;
  uint32_t       stack;
  UBaseType_t    prio;     /* FreeRTOS: số lớn hơn = ưu tiên cao hơn */
  BaseType_t     core;
  bool           core_wdt; /* true: TWDT phần cứng (lỗi -> reset chip) */
  uint32_t       soft_ms;  /* > 0: watchdog mềm (lỗi -> khởi động lại luồng) */
  int            fault_bit;
};

static void fault_task(void *);

/* Lõi an toàn trên core 1, mạng trên core 0 cùng driver Wi-Fi */
static const TaskSpec SPECS[TK_COUNT] = {
  /* TK_CLIMATE */ {"climate", climate_task, 4096, 3, 1, false, SOFT_WDT_CLIMATE_MS, FB_CLIMATE},
  /* TK_LIGHT   */ {"light",   light_task,   3072, 3, 1, false, SOFT_WDT_LIGHT_MS,   FB_LIGHT},
  /* TK_UI      */ {"ui",      ui_task,      4096, 2, 1, false, SOFT_WDT_UI_MS,      FB_UI},
  /* TK_FIRE    */ {"fire",    fire_task,    4096, 5, 1, true,  0, -1},
  /* TK_ACT     */ {"act",     act_task,     4096, 6, 1, true,  0, -1},
  /* TK_FAULT   */ {"fault",   fault_task,   4096, 7, 1, true,  0, -1},
  /* TK_COMM    */ {"comm",    comm_task,   12288, 1, 0, false, 0, -1},
};

static TaskHandle_t      handles[TK_COUNT];
static volatile uint32_t last_beat[TK_COUNT];
static volatile bool     hang_req[TK_COUNT];
static uint8_t           retries[TK_COUNT];
static uint32_t          restarted_at[TK_COUNT], last_hang_at[TK_COUNT];
static bool              isolated[TK_COUNT];

static volatile uint8_t mask_hang = 0, mask_data = 0;

const char *task_name(TaskId id) { return id < TK_COUNT ? SPECS[id].name : "?"; }

int task_by_name(const char *name)
{
  for (int i = 0; i < TK_COUNT; i++)
    if (!strcmp(name, SPECS[i].name)) return i;
  return -1;
}

void wdt_init()
{
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t cfg = {
    .timeout_ms = TWDT_TIMEOUT_S * 1000,
    .idle_core_mask = 0,
    .trigger_panic = true,
  };
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
#else
  esp_task_wdt_init(TWDT_TIMEOUT_S, true);   /* đã khởi tạo thì cấu hình lại */
#endif
}

static void spawn(TaskId id)
{
  const TaskSpec &s = SPECS[id];
  last_beat[id] = millis();
  hang_req[id] = false;
  xTaskCreatePinnedToCore(s.fn, s.name, s.stack, nullptr, s.prio, &handles[id], s.core);
}

void tasks_start()
{
  for (int i = 0; i < TK_COUNT; i++) spawn((TaskId)i);
}

static void hang_point(TaskId id)
{
  if (hang_req[id]) {
    hang_req[id] = false;
    event_log("[test] luồng %s bị treo có chủ đích", task_name(id));
    for (;;) vTaskDelay(portMAX_DELAY);
  }
}

void task_beat(TaskId id)
{
  if (SPECS[id].core_wdt) {
    static bool added[TK_COUNT];
    if (!added[id] && esp_task_wdt_add(nullptr) == ESP_OK) added[id] = true;
    esp_task_wdt_reset();
  }
  last_beat[id] = millis();
  hang_point(id);
}

void task_sleep(TaskId id, uint32_t ms)
{
  while (ms > 0) {
    uint32_t slice = ms > 100 ? 100 : ms;
    task_beat(id);
    vTaskDelay(pdMS_TO_TICKS(slice));
    ms -= slice;
  }
  task_beat(id);
}

void hang_inject(TaskId id) { if (id < TK_COUNT) hang_req[id] = true; }

uint8_t fault_mask() { return mask_hang | mask_data; }

const char *fault_names(uint8_t m, char *buf, size_t n)
{
  static const char *names[] = {"DHT20", "LIGHT", "LCD/IR", "NODE2"};
  buf[0] = 0;
  for (int b = 0; b < 4; b++) {
    if (m & (1 << b)) {
      if (buf[0]) strlcat(buf, ",", n);
      strlcat(buf, names[b], n);
    }
  }
  if (!buf[0]) strlcpy(buf, "-", n);
  return buf;
}

static void set_bit(volatile uint8_t *mask, int b, bool on)
{
  DATA_LOCK();
  if (on) *mask |= (1 << b); else *mask &= ~(1 << b);
  DATA_UNLOCK();
}

void fault_report(FaultBit b, bool active, const char *why)
{
  bool was = mask_data & (1 << b);
  if (was == active) return;
  set_bit(&mask_data, b, active);
  char buf[32];
  event_log(active ? "LỖI cảm biến %s: %s" : "Cảm biến %s hoạt động lại%s",
            fault_names(1 << b, buf, sizeof buf), active ? why : "");
  g_state_dirty = true;
}

static void handle_hang(TaskId id, uint32_t now)
{
  const TaskSpec &s = SPECS[id];
  event_log("WATCHDOG: luồng %s không phản hồi %lu ms", s.name, (unsigned long)(now - last_beat[id]));

  if (handles[id] && i2c_holder() == handles[id]) {
    event_log("WATCHDOG: %s treo khi giữ bus I2C -> khởi động lại chip", s.name);
    vTaskDelay(pdMS_TO_TICKS(100));   /* cho log kịp ra Serial */
    esp_restart();
  }
  if (handles[id]) {
    vTaskDelete(handles[id]);
    handles[id] = nullptr;
  }
  set_bit(&mask_hang, s.fault_bit, true);
  g_state_dirty = true;
  last_hang_at[id] = now;

  if (retries[id] >= RESTART_MAX) {
    isolated[id] = true;
    event_log("WATCHDOG: %s vượt %d lần khởi động lại, cô lập", s.name, RESTART_MAX);
    return;
  }
  retries[id]++;
  event_log("WATCHDOG: khởi động lại %s (%u/%d)", s.name, retries[id], RESTART_MAX);
  spawn(id);
  restarted_at[id] = now;
}

static void check_node2(uint32_t)
{
  /* V14: đọc dữ liệu TRƯỚC rồi mới lấy thời gian, và so sánh có dấu */
  Readings r = readings_get();
  uint32_t now = millis();
  /* Node 2 chỉ coi là mất khi CẢ HAI đường ESP-NOW (T06) và BLE (T03) cùng im lặng */
  bool lost = r.node2_seen ? ((int32_t)(now - r.node2_rx_ms) > (int32_t)NODE2_TIMEOUT_MS) : (now > 15000);
  bool was = mask_data & (1 << FB_NODE2);
  if (lost != was) {
    set_bit(&mask_data, FB_NODE2, lost);
    event_log(lost ? "Mất liên lạc với Node 2 (cả ESP-NOW và BLE)" : "Node 2 kết nối lại");
    g_state_dirty = true;
  }
  /* Từng đường riêng: chỉ ghi nhật ký, không phải lỗi khi đường kia vẫn còn */
  static bool espnow_was = false;
  bool en = link_alive(r.espnow_seen, r.espnow_rx_ms, now);
  if (r.espnow_seen && en != espnow_was) {
    espnow_was = en;
    event_log(en ? "ESP-NOW: nhận lại gói của Node 2" : "ESP-NOW: không nhận được gói của Node 2");
    g_state_dirty = true;
  }
}

static void fault_task(void *)
{
  for (;;) {
    task_beat(TK_FAULT);
    uint32_t now = millis();

    for (int i = 0; i < TK_COUNT; i++) {
      const TaskSpec &s = SPECS[i];
      if (!s.soft_ms || isolated[i]) continue;
      if (handles[i] && now - last_beat[i] > s.soft_ms) {
        handle_hang((TaskId)i, now);
        continue;
      }
      /* Luồng vừa khởi động lại chạy ổn 2 s -> gỡ cô lập */
      if (restarted_at[i] && now - restarted_at[i] > 2000 && now - last_beat[i] < s.soft_ms) {
        restarted_at[i] = 0;
        set_bit(&mask_hang, s.fault_bit, false);
        event_log("WATCHDOG: %s đã phục hồi", s.name);
        g_state_dirty = true;
      }
      if (retries[i] && now - last_hang_at[i] > RESTART_STABLE_MS) retries[i] = 0;
    }
    check_node2(now);
    vTaskDelay(pdMS_TO_TICKS(250));
  }
}
