/*
 * Cấu hình Node 1 — bộ điều khiển phòng (YoloUNO, ESP32-S3)
 *
 * !!! KIỂM TRA LẠI SỐ CHÂN theo sơ đồ chân YoloUNO và mạch mở rộng trong tài
 * liệu môn học trước khi nạp. Số GPIO bên dưới là giá trị đề xuất.
 */
#pragma once

#define FW_TITLE   "smartroom-node1"
#define FW_VERSION "1.0.2"   /* tăng mỗi lần build firmware mới để thử OTA */

/* V02: mã phòng cho ESP-NOW. Node 1 và Node 2 CÙNG PHÒNG phải đặt giống nhau
 * (node2_door_sensor/include/config.h); mỗi phòng một số khác nhau, ví dụ A101 -> 101.
 * test/static_checks.py (S36) báo lỗi nếu hai file lệch nhau. */
#define ROOM_ID          101

/* ---------- Chân (GPIO của ESP32-S3) ---------- */
#define PIN_I2C_SDA     11   /* DHT20 + LCD 16x2 dùng chung bus I2C */
#define PIN_I2C_SCL     12
#define PIN_LIGHT        1   /* cổng A1-A0 (dây vàng = A0): cảm biến ánh sáng (analog) */
#define PIN_IR_RX        3   /* cổng A3-A2 (A2): mắt đọc hồng ngoại */
#define PIN_FAN          6   /* cổng D4-D3 (D3): quạt mini qua USB đóng ngắt kênh 1 */
#define PIN_OUTLET       8   /* cổng D6-D5 (D5): relay mô phỏng ổ cắm điện trong phòng */
#define PIN_SERVO       38   /* hàng G-V-S của D11: servo MG90 kéo cửa sổ / rèm */
#define PIN_RGB_LEDS    18   /* cổng D10-D9 (D9): dải 4 LED RGB */
#define PIN_ACK_BUTTON   0   /* nút BOOT trên board: giữ 1.5 s để xác nhận báo cháy */

#define NEOPIXEL_COUNT   4
#define FAN_ON_LEVEL     HIGH
#define OUTLET_ON_LEVEL  HIGH
#ifndef LIGHT_INVERT
#define LIGHT_INVERT     0   /* 1 nếu cảm biến cho giá trị nhỏ khi trời sáng */
#endif
#define LCD_I2C_ADDR     0x21 /* LCD của kit thường là 0x21 hoặc 0x27; xem log quét I2C lúc khởi động */

/* ---------- Mã phím remote IR (NEC) ----------
 * Khởi động, bấm từng phím, đọc "IR code: 0x..." trên Serial rồi điền vào đây. */
#define IR_KEY_ACK      0xFF02FDULL  /* OK: xác nhận báo cháy / cảnh báo */
#define IR_KEY_FAN      0xFF30CFULL  /* 1 */
#define IR_KEY_OUTLET   0xFF18E7ULL  /* 2 */
#define IR_KEY_LAMP     0xFF7A85ULL  /* 3 */
#define IR_KEY_CURTAIN  0xFF10EFULL  /* 4 */

/* ---------- Phản ứng khi cháy ---------- */
/* Cửa sổ khi báo cháy: 100 = mở hẳn, 0 = đóng, -1 = giữ nguyên.
 * [CẦN NHÓM QUYẾT] Mở cửa sổ giúp thoát khói nhưng cấp thêm oxy cho đám cháy;
 * khuyến cáo PCCC thường là đóng cửa để làm chậm cháy lan. Giữ 100 cho tới khi
 * nhóm chọn, và báo cáo phải có lập luận kèm trích dẫn cho lựa chọn cuối cùng. */
#define FIRE_WINDOW_PCT  100

/* ---------- Ngưỡng ---------- */
#define TEMP_PLAUSIBLE_MIN  -10.0f
#define TEMP_PLAUSIBLE_MAX  125.0f   /* V10: DHT20 đọc thành công > 85 °C là nhiệt nguy hiểm thật, không phải lỗi */
#define NODE2_TIMEOUT_MS     5000    /* mất gói ESP-NOW quá lâu -> lỗi liên kết Node 2 */

/* ---------- Watchdog ---------- */
#define TWDT_TIMEOUT_S       5       /* luồng lõi treo quá 5 s -> khởi động lại chip */
#define SOFT_WDT_CLIMATE_MS  4000    /* luồng DHT20 */
#define SOFT_WDT_LIGHT_MS    1000    /* luồng cảm biến ánh sáng */
#define SOFT_WDT_UI_MS       3000    /* luồng LCD + IR */
#define RESTART_MAX          3       /* số lần khởi động lại một luồng trước khi cô lập hẳn */
#define RESTART_STABLE_MS    60000   /* chạy ổn định 60 s thì đặt lại bộ đếm */

/* ---------- BLE tới Node 2 (T03) ---------- */
#ifndef BLE_ENABLE
#ifdef WOKWI_SIM
#define BLE_ENABLE       0       /* Wokwi không mô phỏng BLE giữa hai board */
#else
#define BLE_ENABLE       1
#endif
#endif
#define BLE_SCAN_S           3       /* mỗi lượt quét tìm Node 2 (giây) */
#define BLE_RETRY_MS         5000    /* nghỉ giữa hai lượt quét khi chưa thấy, nhường sóng cho Wi-Fi */
#define BLE_STATE_MS         2000    /* nhịp ghi trạng thái phòng sang Node 2 qua BLE */

/* ---------- Telemetry ---------- */
#define TELEMETRY_NORMAL_MS  5000
#define TELEMETRY_ALERT_MS   1000    /* PRE_ALARM / FIRE: gửi dày hơn */
#define MDNS_NAME            "smartroom"  /* web: http://smartroom.local */
