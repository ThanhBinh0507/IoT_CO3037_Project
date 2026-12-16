/* BLE tới Node 2 (T03): Node 1 là GATT client. Xem common/room_ble.h */
#pragma once

/* Tạo luồng "ble" (core 0, ưu tiên thấp nhất như comm). Gọi một lần từ comm_task,
 * sau WiFi.begin(). Không làm gì khi build với BLE_ENABLE = 0 (bản Wokwi). */
void ble_start();
