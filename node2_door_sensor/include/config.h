/*
 * Cấu hình Node 2 — cảm biến cửa (Yolo:Bit, ESP32)
 * !!! KIỂM TRA LẠI SỐ CHÂN theo sơ đồ Yolo:Bit / mạch mở rộng của kit.
 */
#pragma once

#define NODE_ID          2
/* V02: phải trùng ROOM_ID trong node1_room_controller/include/config.h của cùng phòng */
#define ROOM_ID          101
/* Số chân theo variant chính thức của OhStem (ohstem_arduino_board, variants/yolobit/pins_arduino.h) */
#define PIN_PIR          32   /* P0 của Yolo:Bit: cảm biến chuyển động PIR (digital) */
#define PIR_ACTIVE_LEVEL HIGH
#define PIN_BUZZER       25   /* buzzer có sẵn trên Yolo:Bit (BUZZER = 25): kêu báo cháy tại cửa; -1 = tắt */
#define PIN_ALARM_LED    -1   /* LED báo cháy rời tại cửa; -1 = không dùng */

#define TX_PERIOD_MS     1000   /* gửi trạng thái PIR mỗi giây (và ngay khi thay đổi) */
#define NODE1_SILENT_MS  10000  /* không nghe Node 1 quá lâu -> dò lại kênh Wi-Fi */
#define FALLBACK_CHANNEL 1      /* dùng khi không tìm thấy SSID */
#define TWDT_TIMEOUT_S   5

/* BLE tới Node 1 (T03): song song ESP-NOW. Node 2 là GATT server, xem common/room_ble.h */
#ifndef BLE_ENABLE
#define BLE_ENABLE       1
#endif
