/*
 * BLE tới Node 2 — T03 "cảm biến dùng kết nối BLE với thiết bị khác".
 *
 * Node 1 (YoloUNO) là GATT client, Node 2 (Yolo:Bit, PIR ở cửa) là GATT server:
 *   1. Quét thụ động, chỉ chọn thiết bị quảng bá đúng manufacturer data của phòng ROOM_ID.
 *   2. Kết nối, đăng ký notify đặc tính PRESENCE: mỗi gói đi vào presence_rx(..., LINK_SRC_BLE),
 *      đúng hàm mà ESP-NOW dùng (lọc phòng V02, đếm gói mất, thời gian phòng trống).
 *   3. Ghi trạng thái phòng vào đặc tính ROOM_STATE mỗi 2 s và ngay khi đổi trạng thái,
 *      để Node 2 kêu báo cháy tại cửa kể cả khi ESP-NOW mất.
 *
 * Chạy trong luồng riêng trên core 0, ưu tiên 1 (thấp nhất, ngang comm): quét và kết nối
 * BLE có thể chặn vài giây nên không đặt trong comm_task (V06) và không chạm lõi an toàn.
 * Mất BLE chỉ làm mất một đường dữ liệu PIR; báo cháy không phụ thuộc BLE.
 */
#include "ble_link.h"
#include "app.h"

#if BLE_ENABLE
#include "room_ble.h"
#include <NimBLEDevice.h>

static NimBLEClient               *client = nullptr;
static NimBLERemoteCharacteristic *state_chr = nullptr;
static NimBLEAddress               target;
static volatile bool               found = false;
static uint32_t                    state_seq = 0;

/* Bỏ qua mọi thiết bị trừ Node 2 của đúng phòng (theo manufacturer data) */
class ScanCB : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *d) override
  {
    if (found || !d->haveManufacturerData()) return;
    std::string md = d->getManufacturerData();
    if (room_ble_adv_match((const uint8_t *)md.data(), (int)md.size(), ROOM_ID) != 1) return;
    target = d->getAddress();
    found = true;
    NimBLEDevice::getScan()->stop();
  }
};

/* Chạy trong luồng của NimBLE: chỉ chép dữ liệu, giống callback ESP-NOW */
static void on_presence(NimBLERemoteCharacteristic *, uint8_t *data, size_t len, bool)
{
  presence_rx(data, (int)len, LINK_SRC_BLE, millis());
}

static bool connect_node2()
{
  if (!client) {
    client = NimBLEDevice::createClient();
    /* Khoảng kết nối 100–200 ms: PIR chỉ 1 gói/s, nhịp thưa nhường sóng cho Wi-Fi + ESP-NOW.
     * Đơn vị: 1,25 ms (interval), 10 ms (timeout 4 s). */
    client->setConnectionParams(80, 160, 0, 400);
    client->setConnectTimeout(5);   /* giây */
  }
  if (!client->connect(target, false)) return false;
  NimBLERemoteService *svc = client->getService(NimBLEUUID(ROOM_BLE_SVC_UUID));
  NimBLERemoteCharacteristic *pres = svc ? svc->getCharacteristic(NimBLEUUID(ROOM_BLE_PRESENCE_UUID)) : nullptr;
  state_chr = svc ? svc->getCharacteristic(NimBLEUUID(ROOM_BLE_STATE_UUID)) : nullptr;
  if (!pres || !pres->canNotify() || !pres->subscribe(true, on_presence)) {
    state_chr = nullptr;
    client->disconnect();
    return false;
  }
  return true;
}

static void send_state(uint8_t state)
{
  if (!state_chr || !state_chr->canWriteNoResponse()) return;
  room_link_msg_t m = {};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = LINK_ROOM_STATE;
  m.node_id = 1; m.room_state = state; m.seq = ++state_seq; m.uptime_ms = millis();
  m.room_id = ROOM_ID;
  state_chr->writeValue((const uint8_t *)&m, sizeof m, false);
}

static void set_connected(bool c)
{
  DATA_LOCK(); g_read.ble_connected = c; DATA_UNLOCK();
  g_state_dirty = true;
}

static void ble_task(void *)
{
  NimBLEDevice::init("KTX-N1");
  NimBLEScan *scan = NimBLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(new ScanCB(), false);
  scan->setActiveScan(false);   /* manufacturer data nằm sẵn trong gói quảng bá */
  scan->setInterval(160);       /* ms: cửa sổ 48/160 ms ~ 30 % thời gian radio khi đang tìm */
  scan->setWindow(48);
  scan->setMaxResults(0);       /* không giữ danh sách kết quả, chỉ dùng callback */

  bool was = false;
  uint32_t retry_at = 0, connected_at = 0, last_state = 0;
  uint8_t last_st = 0xFF;
  for (;;) {
    uint32_t now = millis();
    bool conn = client && client->isConnected();
    if (conn != was) {
      was = conn;
      set_connected(conn);
      if (conn) {
        connected_at = now;
        last_st = 0xFF;   /* gửi ngay trạng thái phòng */
        event_log("BLE: đã kết nối Node 2 %s", target.toString().c_str());
      } else {
        state_chr = nullptr;
        event_log("BLE: mất kết nối Node 2, đang tìm lại");
      }
    }

    if (!conn) {
      if ((int32_t)(now - retry_at) >= 0) {
        found = false;
        scan->start(BLE_SCAN_S, false);   /* chặn tối đa BLE_SCAN_S giây, dừng sớm khi thấy Node 2 */
        scan->clearResults();
        if (!(found && connect_node2())) retry_at = millis() + BLE_RETRY_MS;
      }
    } else {
      /* Kết nối được nhưng không có gói PRESENCE hợp lệ của phòng này (sai phòng, thiết bị lạ
       * giả dạng): ngắt để tìm lại, không giữ một kết nối vô ích. */
      Readings r = readings_get();
      now = millis();
      bool rx_since = r.ble_seen && (int32_t)(r.ble_rx_ms - connected_at) >= 0;
      if (!link_alive(rx_since, r.ble_rx_ms, now) && (int32_t)(now - connected_at) > 2 * NODE2_TIMEOUT_MS) {
        event_log("BLE: Node 2 không gửi dữ liệu hợp lệ, ngắt kết nối");
        client->disconnect();
      } else {
        RoomStatus s = status_get();
        if (s.state != last_st || now - last_state >= BLE_STATE_MS) {
          last_st = s.state;
          last_state = now;
          send_state(s.state);
        }
      }
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void ble_start()
{
  static bool started = false;
  if (started) return;
  started = true;
  xTaskCreatePinnedToCore(ble_task, "ble", 6144, nullptr, 1, nullptr, 0);
}

#else
void ble_start() {}
#endif
