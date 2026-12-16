/*
 * Node 2 — Cảm biến cửa phòng KTX (Yolo:Bit / ESP32)
 *
 * - Đọc PIR, gửi broadcast ESP-NOW tới Node 1 mỗi giây và ngay khi có thay đổi (T06).
 * - Cùng gói đó gửi qua BLE (T03): Node 2 là GATT server, notify đặc tính PRESENCE cho Node 1.
 *   BLE không phụ thuộc kênh Wi-Fi, nên vẫn chạy khi ESP-NOW đang lệch kênh hoặc đang dò kênh.
 * - Nhận trạng thái phòng từ Node 1 (ESP-NOW hoặc BLE); khi báo cháy thì kêu buzzer tại cửa.
 * - Không kết nối Wi-Fi, chỉ dò kênh của router để chạy cùng kênh với Node 1.
 * - Task Watchdog: vòng lặp treo quá 5 s -> chip tự khởi động lại.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <esp_task_wdt.h>
#include "config.h"
#include "room_link.h"
#include "secrets.h"
#if BLE_ENABLE
#include "room_ble.h"
#include <NimBLEDevice.h>
#endif

static_assert(ROOM_ID > 0 && ROOM_ID <= 65535, "ROOM_ID trong config.h phải trong 1..65535 (V02)");

static const uint8_t BCAST[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
static volatile uint8_t  room_state = ROOM_NORMAL;
static volatile uint32_t last_node1_ms = 0;     /* gói trạng thái gần nhất, đường nào cũng được */
static volatile uint32_t last_espnow_ms = 0;    /* chỉ ESP-NOW: quyết định có dò lại kênh hay không */
static uint32_t seq = 0, last_tx = 0, last_scan = 0;
static int last_motion = -1;
static bool hang_test = false;
/* Lệnh Serial "link espnow|ble on|off": tắt riêng một đường để demo / đo T03 (BLE gánh khi ESP-NOW mất) */
static bool espnow_tx = true, ble_tx = true;

static int find_channel()
{
  esp_task_wdt_reset();
  /* V12: mặc định 300 ms/kênh x 13 kênh ~ 3,9 s, sát TWDT 5 s và không gửi PIR trong lúc dò.
   * Quét chủ động 120 ms/kênh (~1,6 s), chỉ lấy đúng SSID cần tìm. */
  int n = WiFi.scanNetworks(false, false, false, 120, 0, WIFI_SSID);
  int ch = FALLBACK_CHANNEL;
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) { ch = WiFi.channel(i); break; }
  }
  WiFi.scanDelete();
  esp_task_wdt_reset();
  return ch;
}

static void set_channel(int ch)
{
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  Serial.printf("ESP-NOW chạy trên kênh %d\n", ch);
}

/* Trạng thái phòng từ Node 1, qua ESP-NOW hoặc BLE: cùng một kiểm tra (V02) */
static bool on_room_state(const uint8_t *data, int len)
{
  if (!room_link_for_room(data, len, ROOM_ID)) return false;   /* V02: bỏ gói của phòng khác */
  const room_link_msg_t *m = (const room_link_msg_t *)data;
  if (m->type != LINK_ROOM_STATE || m->node_id != 1) return false;
  room_state = m->room_state;
  last_node1_ms = millis();
  return true;
}

static void on_data(const uint8_t *data, int len)
{
  if (on_room_state(data, len)) last_espnow_ms = millis();
}

/* ---------------- BLE (T03) ---------------- */
#if BLE_ENABLE
static NimBLECharacteristic *ble_presence = nullptr;
static NimBLEServer         *ble_srv = nullptr;

class ServerCB : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *srv) override
  {
    Serial.printf("BLE: thiết bị đã kết nối (%u)\n", (unsigned)srv->getConnectedCount());
    /* Còn chỗ thì quảng bá tiếp: Node 1 và một điện thoại (nRF Connect) cùng kết nối được */
    if (srv->getConnectedCount() < 2) NimBLEDevice::startAdvertising();
  }
  void onDisconnect(NimBLEServer *) override { Serial.println("BLE: một thiết bị đã ngắt kết nối"); }
};

class StateCB : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c) override
  {
    NimBLEAttValue v = c->getValue();
    on_room_state(v.data(), (int)v.length());
  }
};

static void ble_init()
{
  char name[16];
  room_ble_name(name, sizeof name, ROOM_ID);
  NimBLEDevice::init(name);
  NimBLEServer *srv = ble_srv = NimBLEDevice::createServer();
  srv->setCallbacks(new ServerCB());
  NimBLEService *svc = srv->createService(ROOM_BLE_SVC_UUID);
  ble_presence = svc->createCharacteristic(ROOM_BLE_PRESENCE_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  NimBLECharacteristic *st = svc->createCharacteristic(ROOM_BLE_STATE_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  st->setCallbacks(new StateCB());
  svc->start();

  uint8_t md[ROOM_BLE_ADV_LEN];
  room_ble_adv_build(md, ROOM_ID, NODE_ID);
  NimBLEAdvertisementData ad, sr;
  ad.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);
  ad.setCompleteServices(NimBLEUUID(ROOM_BLE_SVC_UUID));
  ad.setManufacturerData(std::string((const char *)md, sizeof md));   /* mã phòng cho Node 1 lọc */
  sr.setName(name);
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  adv->setAdvertisementData(ad);
  adv->setScanResponseData(sr);
  adv->setMinInterval(160);   /* 100–200 ms (đơn vị 0,625 ms) */
  adv->setMaxInterval(320);
  adv->start();
  Serial.printf("BLE: quảng bá %s\n", name);
}

/* Tắt BLE thật sự (ngắt mọi kết nối, ngừng quảng bá) để Node 1 thấy mất đường BLE */
static void ble_enable(bool on)
{
  if (!ble_srv) return;
  ble_srv->advertiseOnDisconnect(on);
  if (on) { NimBLEDevice::startAdvertising(); return; }
  NimBLEDevice::stopAdvertising();
  for (uint16_t h : ble_srv->getPeerDevices()) ble_srv->disconnect(h);
}

static void ble_send(const room_link_msg_t &m)
{
  if (!ble_presence || !ble_tx) return;
  ble_presence->setValue((const uint8_t *)&m, sizeof m);   /* đọc được bằng READ */
  ble_presence->notify();                                  /* bỏ qua nếu chưa ai đăng ký */
}
#endif

#if ESP_IDF_VERSION_MAJOR >= 5
static void rx_cb(const esp_now_recv_info_t *, const uint8_t *d, int n) { on_data(d, n); }
#else
static void rx_cb(const uint8_t *, const uint8_t *d, int n) { on_data(d, n); }
#endif

static void send_presence(bool motion)
{
  room_link_msg_t m = {};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = LINK_PRESENCE;
  m.node_id = NODE_ID; m.motion = motion; m.seq = ++seq; m.uptime_ms = millis();
  m.room_id = ROOM_ID;
  if (espnow_tx) esp_now_send(BCAST, (const uint8_t *)&m, sizeof m);
#if BLE_ENABLE
  ble_send(m);   /* cùng gói, cùng seq: Node 1 đếm gói mất riêng cho từng đường */
#endif
}

static void alarm_output(uint32_t now)
{
  /* V14: callback ESP-NOW / BLE (luồng khác) có thể ghi last_node1_ms sau khi lấy now -> hiệu có dấu */
  bool fire = room_state == ROOM_FIRE && (int32_t)(now - last_node1_ms) < (int32_t)NODE1_SILENT_MS;
  bool on = fire && ((now / 250) & 1);
  if (PIN_ALARM_LED >= 0) digitalWrite(PIN_ALARM_LED, on);
  if (PIN_BUZZER >= 0) {
    static bool was = false;
    if (on && !was) tone(PIN_BUZZER, 2800);
    if (!on && was) noTone(PIN_BUZZER);
    was = on;
  }
}

void setup()
{
  Serial.begin(115200);
  pinMode(PIN_PIR, INPUT);
  if (PIN_ALARM_LED >= 0) pinMode(PIN_ALARM_LED, OUTPUT);

#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t cfg = {.timeout_ms = TWDT_TIMEOUT_S * 1000, .idle_core_mask = 0, .trigger_panic = true};
  if (esp_task_wdt_reconfigure(&cfg) != ESP_OK) esp_task_wdt_init(&cfg);
#else
  esp_task_wdt_init(TWDT_TIMEOUT_S, true);
#endif
  esp_task_wdt_add(nullptr);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  set_channel(find_channel());
  last_scan = millis();

  if (esp_now_init() != ESP_OK) { Serial.println("ESP-NOW init lỗi, khởi động lại"); delay(1000); ESP.restart(); }
  esp_now_register_recv_cb(rx_cb);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, BCAST, 6);
  peer.channel = 0;
  esp_now_add_peer(&peer);
#if BLE_ENABLE
  ble_init();
#endif
  Serial.printf("Node 2 sẵn sàng, phòng %u. Lệnh: hang | link espnow|ble on|off\n", (unsigned)ROOM_ID);
}

void loop()
{
  if (!hang_test) esp_task_wdt_reset();
  uint32_t now = millis();

  int motion = digitalRead(PIN_PIR) == PIR_ACTIVE_LEVEL;
  if (motion != last_motion || now - last_tx >= TX_PERIOD_MS) {
    if (motion != last_motion) Serial.printf("PIR: %s\n", motion ? "có chuyển động" : "yên");
    last_motion = motion;
    last_tx = now;
    send_presence(motion);
  }

  alarm_output(now);

  /* Router đổi kênh hoặc Node 1 khởi động lại trên kênh khác -> dò lại.
   * Chỉ xét ESP-NOW: BLE vẫn nhận được trạng thái không có nghĩa là ESP-NOW đúng kênh. */
  if ((int32_t)(now - last_espnow_ms) > (int32_t)NODE1_SILENT_MS && now - last_scan > NODE1_SILENT_MS) {
    last_scan = now;
    Serial.println("Không nghe thấy Node 1, dò lại kênh...");
    set_channel(find_channel());
  }

  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd == "hang") { Serial.println("[test] vòng lặp treo, chờ watchdog..."); hang_test = true; }
    else if (cmd.startsWith("link ")) {
      bool on = cmd.endsWith(" on");
      if (cmd.startsWith("link espnow ")) espnow_tx = on;
#if BLE_ENABLE
      else if (cmd.startsWith("link ble ")) { ble_tx = on; ble_enable(on); }
#endif
      Serial.printf("[test] link: espnow=%s ble=%s\n", espnow_tx ? "on" : "off", ble_tx ? "on" : "off");
    }
  }
  if (hang_test) for (;;) {}   /* không reset watchdog -> sau 5 s chip khởi động lại */
  delay(20);
}
