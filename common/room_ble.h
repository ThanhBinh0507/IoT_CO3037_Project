/*
 * BLE giữa Node 2 (Yolo:Bit, cảm biến cửa) và Node 1 (YoloUNO, bộ điều khiển phòng) — T03.
 *
 * Node 2 là GATT server (peripheral), Node 1 là GATT client (central):
 *   - Node 2 quảng bá dịch vụ ROOM_BLE_SVC_UUID kèm manufacturer data chứa ROOM_ID,
 *     nên Node 1 chỉ kết nối tới Node 2 của đúng phòng mình, không cần biết trước địa chỉ MAC.
 *   - Đặc tính PRESENCE (READ + NOTIFY): Node 2 notify đúng gói room_link_msg_t LINK_PRESENCE
 *     mà nó gửi qua ESP-NOW (cùng seq). Node 1 đưa gói vào cùng hàm xử lý với ESP-NOW,
 *     nên lọc phòng, đếm gói mất, tính thời gian phòng trống giống hệt nhau.
 *   - Đặc tính ROOM_STATE (WRITE không phản hồi): Node 1 ghi gói LINK_ROOM_STATE,
 *     để Node 2 vẫn kêu báo cháy tại cửa khi ESP-NOW mất (ví dụ router vừa đổi kênh Wi-Fi).
 *
 * BLE là đường thứ hai, chạy song song ESP-NOW (T06): BLE không phụ thuộc kênh Wi-Fi.
 * Kết nối KHÔNG ghép cặp, KHÔNG mã hóa (V20, xem docs/security-review.md).
 */
#pragma once
#include <stdint.h>
#include <string.h>
#include "room_link.h"

/* UUID 128 bit riêng của dự án ("6b74785f" = "ktx_") */
#define ROOM_BLE_SVC_UUID      "6b74785f-0001-4b1d-9a5e-5a6d61727401"
#define ROOM_BLE_PRESENCE_UUID "6b74785f-0002-4b1d-9a5e-5a6d61727401"
#define ROOM_BLE_STATE_UUID    "6b74785f-0003-4b1d-9a5e-5a6d61727401"

/* Manufacturer data trong gói quảng bá (7 byte):
 *   [0..1] company id 0xFFFF (dành cho thử nghiệm, theo Bluetooth SIG), little-endian
 *   [2..3] 'K' 'T'
 *   [4..5] ROOM_ID, little-endian
 *   [6]    node_id (2 = cảm biến cửa)
 * Gói quảng bá: flags (3) + UUID 128 bit (18) + manufacturer data (2 + 7) = 30 byte <= 31. */
#define ROOM_BLE_ADV_LEN 7

static inline void room_ble_adv_build(uint8_t out[ROOM_BLE_ADV_LEN], uint16_t room_id, uint8_t node_id)
{
  out[0] = 0xFF; out[1] = 0xFF;
  out[2] = 'K';  out[3] = 'T';
  out[4] = (uint8_t)(room_id & 0xFF);
  out[5] = (uint8_t)(room_id >> 8);
  out[6] = node_id;
}

/* Manufacturer data là của Node 2 thuộc phòng room_id.
 * Trả 1 = đúng phòng, 0 = không phải thiết bị của dự án, -1 = Node 2 của phòng khác. */
static inline int room_ble_adv_match(const uint8_t *data, int len, uint16_t room_id)
{
  if (!data || len != ROOM_BLE_ADV_LEN) return 0;
  if (data[0] != 0xFF || data[1] != 0xFF || data[2] != 'K' || data[3] != 'T' || data[6] != 2) return 0;
  uint16_t r = (uint16_t)(data[4] | (data[5] << 8));
  if (room_id == 0 || r != room_id) return -1;
  return 1;
}

/* Tên thiết bị trong gói scan response, để nhận ra bằng điện thoại (nRF Connect): "KTX-N2-101" */
static inline void room_ble_name(char *out, int n, uint16_t room_id)
{
  static const char pre[] = "KTX-N2-";
  int i = 0;
  for (; pre[i] && i < n - 1; i++) out[i] = pre[i];
  char d[6]; int k = 0;
  do { d[k++] = (char)('0' + room_id % 10); room_id /= 10; } while (room_id && k < 5);
  while (k && i < n - 1) out[i++] = d[--k];
  out[i] = 0;
}
