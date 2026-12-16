/*
 * Node 1 — Bộ điều khiển phòng KTX thông minh (YoloUNO / ESP32-S3)
 * Xem README.md ở thư mục gốc để biết kiến trúc và cách chạy.
 */
#include "watchdog.h"

static void print_status()
{
  Readings r = readings_get();
  RoomStatus s = status_get();
  Outputs o = outputs_get();
  char f[32];
  Serial.printf("state=%s cause=%s ind=0x%lX T=%.1f H=%.0f L=%d motion=%d vacant=%ld\n",
                fire_state_name(s.state), fire_cause_name(s.cause), (unsigned long)s.ind,
                r.temp_c, r.hum, r.light, r.motion, (long)vacant_seconds(r, millis()));
  Serial.printf("fan=%d outlet=%d lamp=%d curtain=%d faults=%s node2 rx=%lu lost=%lu foreign=%lu room=%u\n",
                o.fan, o.outlet, o.lamp, o.curtain, fault_names(fault_mask(), f, sizeof f),
                (unsigned long)r.node2_rx, (unsigned long)r.node2_lost,
                (unsigned long)r.node2_foreign, (unsigned)ROOM_ID);
  uint32_t now = millis();
  Serial.printf("link: espnow=%s ble=%s (connected=%d rx=%lu lost=%lu)\n",
                link_alive(r.espnow_seen, r.espnow_rx_ms, now) ? "on" : "off",
                link_alive(r.ble_seen, r.ble_rx_ms, now) ? "on" : "off", r.ble_connected,
                (unsigned long)r.ble_rx, (unsigned long)r.ble_lost);
}

/* Lệnh Serial.
 * Luôn có:   status | ack   (ack là xác nhận tại chỗ: người cầm cáp USB đang ở trong phòng)
 * Chỉ khi build với -DENABLE_TEST_CMDS (env yolo_uno_test, dùng khi đo Chương 4), V08:
 *   reboot
 *   hang <climate|light|ui|fire|act|fault>   tiêm lỗi treo
 *   sim heat <°C>    cộng thêm vào nhiệt độ đọc được (giả lập cháy, KHÔNG đốt lửa thật trong KTX)
 *   sim light <adc>  cộng thêm vào ánh sáng
 *   sim off
 * Giá trị sim âm bị từ chối: giả lập chỉ được làm hệ thống "thấy cháy", không được che cháy thật. */
static void handle_cmd(String line)
{
  line.trim();
  if (line == "status") print_status();
  else if (line == "ack") { g_ack_request = true; event_log("Serial: xác nhận tại chỗ"); }
#ifdef ENABLE_TEST_CMDS
  else if (line == "reboot") esp_restart();
  else if (line.startsWith("hang ")) {
    int id = task_by_name(line.substring(5).c_str());
    if (id >= 0) hang_inject((TaskId)id); else Serial.println("không có luồng đó");
  } else if (line.startsWith("sim heat ")) {
    float v = line.substring(9).toFloat();
    if (v < 0 || v > 60) { Serial.println("sim heat: chỉ nhận 0..60"); return; }
    g_sim_temp = v;
    event_log("[test] giả lập nhiệt +%.1f C", v);
  } else if (line.startsWith("sim light ")) {
    int v = line.substring(10).toInt();
    if (v < 0 || v > 4095) { Serial.println("sim light: chỉ nhận 0..4095"); return; }
    g_sim_light = v;
    event_log("[test] giả lập ánh sáng +%d", v);
  } else if (line == "sim off") {
    g_sim_temp = 0; g_sim_light = 0;
    event_log("[test] tắt giả lập");
  } else if (line.length()) {
    Serial.println("lệnh: status | ack | reboot | hang <luồng> | sim heat <C> | sim light <n> | sim off");
  }
#else
  else if (line.length()) {
    Serial.println("lệnh: status | ack  (lệnh thử nghiệm chỉ có trong env yolo_uno_test)");
  }
#endif
}

void setup()
{
  Serial.begin(115200);
  delay(300);
  app_init();
  persist_load();
#ifdef ENABLE_TEST_CMDS
  Serial.println("!! BẢN THỬ NGHIỆM: có lệnh sim/hang, KHÔNG dùng cho bản nộp !!");
#endif
  Serial.printf("\n== %s %s, boot #%lu, reset reason %d ==\n", FW_TITLE, FW_VERSION,
                (unsigned long)persist_get().boot_count, (int)esp_reset_reason());
  if (esp_reset_reason() == ESP_RST_TASK_WDT || esp_reset_reason() == ESP_RST_PANIC ||
      esp_reset_reason() == ESP_RST_INT_WDT)
    event_log("Khởi động lại do watchdog/panic (reason %d)", (int)esp_reset_reason());

  i2c_init();
  wdt_init();
  tasks_start();
}

void loop()
{
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { handle_cmd(line); line = ""; }
    else if (line.length() < 64) line += c;
  }
  delay(20);
}
