/*
 * Test app.cpp THẬT của Node 1 (biên dịch với Arduino/FreeRTOS giả trong host/mock/):
 *   - khóa liên động khi báo cháy (outputs_request)
 *   - thời gian phòng trống (vacant_seconds)
 *   - lưu trạng thái qua reset (persist_*)
 *   - nhật ký sự kiện (event_log, events_copy, hàng đợi gửi CoreIOT)
 */
#include "app.h"
#include "room_link.h"
#include <Wire.h>
#include "check.h"
#include <string>

uint32_t   mock_ms = 0;
int        mock_lock_depth = 0;
MockSerial Serial;
MockWire   Wire;

static void reset_state()
{
  g_want = Outputs();
  g_status = RoomStatus();
  g_read = Readings();
}

static void test_interlock()
{
  SECTION("điều khiển thiết bị và khóa liên động khi báo cháy");
  reset_state();
  String err;
  CHECK(g_want.outlet == true && g_want.fan == false, "mặc định: ổ cắm bật, quạt tắt");
  CHECK(outputs_request("fan", 1, "web", &err) && g_want.fan, "bật quạt khi NORMAL");
  CHECK(!outputs_request("tv", 1, "web", &err) && err == "unknown_device", "thiết bị lạ bị từ chối");
  CHECK(outputs_request("curtain", 150, "web", &err) && g_want.curtain == 100, "cửa sổ kẹp về 100");
  CHECK(outputs_request("curtain", -5, "web", &err) && g_want.curtain == 0, "cửa sổ kẹp về 0");

  g_status.state = FS_PRE_ALARM;
  CHECK(outputs_request("lamp", 1, "web", &err), "PRE_ALARM vẫn cho điều khiển");

  g_status.state = FS_FIRE;
  g_want.fan = false;
  for (const char *dev : {"fan", "outlet", "lamp", "curtain"}) {
    err = "";
    bool ok = outputs_request(dev, 1, "CoreIOT", &err);
    std::string m = std::string("FIRE: từ chối bật ") + dev;
    CHECK(!ok && err == "fire_alarm_lock", m.c_str());
  }
  CHECK(g_want.fan == false, "giá trị mong muốn không đổi khi bị từ chối");
  CHECK(outputs_request("all", 0, "RuleChain", &err), "FIRE: allOff vẫn được chấp nhận");
  CHECK(!g_want.fan && !g_want.outlet && !g_want.lamp, "allOff tắt cả ba thiết bị");
  CHECK(Serial.out.find("đang báo cháy") != std::string::npos, "lệnh bị chặn được ghi nhật ký");
  CHECK(mock_lock_depth == 0, "mọi DATA_LOCK đều được mở");
}

static void test_vacant()
{
  SECTION("thời gian phòng trống");
  Readings r;
  CHECK(vacant_seconds(r, 10000) == -1, "chưa nghe Node 2 -> -1");
  r.node2_seen = true; r.node2_rx_ms = 100000; r.last_motion_ms = 40000;
  CHECK(vacant_seconds(r, 100500) == 60, "trống 60 s");
  r.motion = true;
  CHECK(vacant_seconds(r, 100500) == 0, "đang có chuyển động -> 0");
  r.motion = false;
  CHECK(vacant_seconds(r, 100000 + NODE2_TIMEOUT_MS + 1) == -1, "mất Node 2 quá hạn -> -1");

  /* now được lấy TRƯỚC khi đọc dữ liệu; callback ESP-NOW (core 0) vừa ghi node2_rx_ms = now + 1 */
  r.node2_rx_ms = 200001; r.last_motion_ms = 150000;
  CHECK(vacant_seconds(r, 200000) >= 0,
        "[V14] now cũ hơn node2_rx_ms 1 ms không bị coi là mất Node 2 (hiệu có dấu)");
}

static void test_persist()
{
  SECTION("RTC RAM: khôi phục FIRE qua reset, phát hiện dữ liệu hỏng");
  memset(&g_persist, 0xAB, sizeof g_persist);       /* RAM rác sau khi cắm điện */
  persist_load();
  Persist p = persist_get();
  CHECK(p.state == FS_WARMUP && p.boot_count == 1, "RAM rác -> khởi tạo lại, boot #1");

  persist_update([](Persist &q) { q.state = FS_FIRE; q.cause = FC_HEAT_ABS; });
  persist_load();                                    /* reset do watchdog */
  p = persist_get();
  CHECK(p.state == FS_FIRE && p.cause == FC_HEAT_ABS && p.boot_count == 2, "FIRE còn nguyên sau reset, boot #2");

  ((uint8_t *)&g_persist)[offsetof(Persist, boot_count)] ^= 0x01;   /* một bit bị lật */
  persist_load();
  p = persist_get();
  CHECK(p.state == FS_WARMUP && p.boot_count == 1, "checksum sai -> không tin dữ liệu cũ");
  CHECK(mock_lock_depth == 0, "khóa cân bằng");
}

static bool utf8_valid(const char *s)
{
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int n = *p < 0x80 ? 0 : (*p >> 5) == 6 ? 1 : (*p >> 4) == 14 ? 2 : (*p >> 3) == 30 ? 3 : -1;
    if (n < 0) return false;
    p++;
    while (n--) { if ((*p & 0xC0) != 0x80) return false; p++; }
  }
  return true;
}

static void test_events()
{
  SECTION("nhật ký sự kiện: vòng 32 bản ghi, hàng đợi 16, mới nhất trước");
  app_init();
  EventRec drain;
  while (event_pop_pending(&drain)) {}
  for (int i = 0; i < 40; i++) { mock_ms = 1000 + i; event_log("e%d", i); }
  EventRec ev[40];
  size_t n = events_copy(ev, 40);
  CHECK(n == 32, "giữ 32 bản ghi gần nhất");
  CHECK(!strcmp(ev[0].text, "e39") && !strcmp(ev[31].text, "e8"), "mới nhất trước");
  CHECK(event_pop_pending(&drain) && !strcmp(drain.text, "e24"), "hàng đầy thì bỏ bản cũ nhất (còn 16 bản mới nhất)");
  int left = 1;
  while (event_pop_pending(&drain)) left++;
  CHECK(left == 16, "hàng đợi gửi CoreIOT có 16 bản");

  SECTION("[V13] tin nhắn thật dài: không cắt giữa ký tự tiếng Việt, không mất đuôi");
  /* đúng nội dung firmware tạo ra (comm.cpp, watchdog.cpp, app.cpp, fire_task.cpp, actuators.cpp) */
  const char *msgs[] = {
    "WATCHDOG: climate treo khi giữ bus I2C -> khởi động lại chip",
    "WATCHDOG: light treo khi giữ bus I2C -> khởi động lại chip",   /* cắt đúng giữa chữ "ạ" */
    "WATCHDOG: climate vượt 3 lần khởi động lại, cô lập",
    "Từ chối curtain=100 từ remote IR: đang báo cháy",
    "Khôi phục BÁO CHÁY sau khi khởi động lại (boot #12)",
    "Đã ngắt ổ cắm, tắt quạt, cửa sổ 100%: 37 ms sau phát hiện",
    "OTA: checksum CRC32 không hỗ trợ, hãy tạo package với SHA-256",
    "OTA (otaUrl): yêu cầu phiên bản 1.0.1, KHÔNG kiểm tra checksum",
  };
  int bad = 0, cut = 0;
  for (const char *m : msgs) {
    event_log("%s", m);
    EventRec e; events_copy(&e, 1);
    if (strlen(e.text) >= sizeof(e.text) - 1) cut++;
    if (!utf8_valid(e.text)) { bad++; printf("    cắt hỏng: \"%s\"\n", e.text); }
  }
  printf("    %d/%d tin bị cắt (mất phần đuôi)\n", cut, (int)(sizeof msgs / sizeof msgs[0]));
  CHECK(bad == 0, "[V13] event_log không cắt chuỗi giữa ký tự UTF-8");
  CHECK(cut == 0, "[V13] các câu nhật ký đã biết không bị mất đuôi");
  char longmsg[300];
  memset(longmsg, 0, sizeof longmsg);
  for (int i = 0; i < 90; i++) strcat(longmsg, "ạ");        /* 270 byte, chắc chắn bị cắt */
  event_log("%s", longmsg);
  EventRec e; events_copy(&e, 1);
  CHECK(utf8_valid(e.text) && strlen(e.text) > 0, "[V13] chuỗi quá dài vẫn được cắt về UTF-8 hợp lệ");
}


static room_link_msg_t pkt(uint32_t seq, bool motion, uint16_t room = ROOM_ID,
                           uint8_t type = LINK_PRESENCE, uint8_t node = 2)
{
  room_link_msg_t m{};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = type;
  m.node_id = node; m.motion = motion; m.seq = seq; m.uptime_ms = seq * 1000; m.room_id = room;
  return m;
}

static int rx(const room_link_msg_t &m, LinkSrc src, uint32_t now)
{
  return presence_rx((const uint8_t *)&m, sizeof m, src, now);
}

static void test_presence_two_links()
{
  SECTION("[T03] Node 2 gửi qua ESP-NOW và BLE: cùng bộ lọc phòng, đếm riêng từng đường");
  g_read = Readings();
  CHECK(rx(pkt(1, false), LINK_SRC_ESPNOW, 1000) == 1 && rx(pkt(1, false), LINK_SRC_BLE, 1005) == 1,
        "cùng một gói tới qua hai đường: cả hai được nhận");
  Readings r = readings_get();
  CHECK(r.node2_rx == 1 && r.ble_rx == 1 && r.node2_lost == 0 && r.ble_lost == 0,
        "đếm riêng từng đường, gói trùng không bị tính là mất");

  for (uint32_t s = 2; s <= 5; s++) rx(pkt(s, false), LINK_SRC_BLE, 1000 + s * 1000);
  rx(pkt(5, false), LINK_SRC_ESPNOW, 5000);          /* ESP-NOW lỡ seq 2..4 */
  r = readings_get();
  CHECK(r.node2_lost == 3 && r.ble_lost == 0, "gói mất tính theo từng đường (ESP-NOW mất 3, BLE đủ)");

  for (uint32_t s = 6; s <= 12; s++) rx(pkt(s, false), LINK_SRC_BLE, 5000 + (s - 5) * 1000);
  uint32_t now = 12000;
  r = readings_get();
  CHECK(!link_alive(r.espnow_seen, r.espnow_rx_ms, now) && link_alive(r.ble_seen, r.ble_rx_ms, now),
        "ESP-NOW im lặng 7 s, BLE vẫn nhận");
  CHECK(vacant_seconds(r, now) >= 0, "chỉ còn BLE: Node 2 vẫn online, vẫn tính được thời gian phòng trống");

  rx(pkt(13, true), LINK_SRC_BLE, now);
  r = readings_get();
  CHECK(r.motion && vacant_seconds(r, now) == 0, "chuyển động báo qua BLE được dùng ngay");

  uint32_t f0 = r.node2_foreign;
  CHECK(rx(pkt(14, false, ROOM_ID + 1), LINK_SRC_BLE, now) == -1, "BLE: gói PRESENCE của phòng khác bị từ chối (V02)");
  r = readings_get();
  CHECK(r.node2_foreign == f0 + 1 && r.motion && r.ble_rx == 13, "gói phòng khác không đổi chuyển động, không tính vào ble_rx");
  CHECK(rx(pkt(15, false, ROOM_ID, LINK_ROOM_STATE, 1), LINK_SRC_BLE, now) == 0, "gói ROOM_STATE của Node 1 -> bỏ qua");
  uint8_t junk[10] = {0};
  CHECK(presence_rx(junk, sizeof junk, LINK_SRC_BLE, now) == -2, "gói sai độ dài -> bỏ qua");
  rx(pkt(1, false), LINK_SRC_BLE, now + 1000);
  r = readings_get();
  CHECK(r.ble_lost == 0 && r.ble_seq == 1, "Node 2 khởi động lại (seq về 1) không bị tính thành mất gói");
  CHECK(link_alive(true, now + 1, now), "V14: gói ghi sau khi lấy now (hiệu âm) vẫn là còn sống");
  CHECK(mock_lock_depth == 0, "mọi DATA_LOCK đều được mở");
}

int main()
{
  test_interlock();
  test_vacant();
  test_presence_two_links();
  test_persist();
  test_events();
  return check_summary("app_logic");
}
