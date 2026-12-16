/*
 * Test phần BLE dùng chung của Node 1 và Node 2 (common/room_ble.h), T03:
 *   - manufacturer data mang ROOM_ID: Node 1 chỉ kết nối Node 2 đúng phòng
 *   - gói quảng bá vừa 31 byte, gói PRESENCE vừa một notify với MTU mặc định (23 -> 20 byte dữ liệu)
 *   - UUID đúng định dạng, tên thiết bị "KTX-N2-<phòng>"
 * Chạy: test/run_all.sh
 */
#include <cstring>
#include <cctype>
#include <random>
#include <string>
#include "room_ble.h"
#include "check.h"

static bool uuid_ok(const char *u)
{
  if (strlen(u) != 36) return false;
  for (int i = 0; i < 36; i++) {
    bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? u[i] != '-' : !isxdigit((unsigned char)u[i]) || isupper((unsigned char)u[i])) return false;
  }
  return true;
}

int main()
{
  SECTION("manufacturer data trong gói quảng bá");
  uint8_t md[ROOM_BLE_ADV_LEN];
  room_ble_adv_build(md, 101, 2);
  CHECK(room_ble_adv_match(md, sizeof md, 101) == 1, "Node 2 phòng 101 khớp phòng 101");
  CHECK(room_ble_adv_match(md, sizeof md, 102) == -1, "Node 2 phòng 101 bị Node 1 phòng 102 bỏ qua");
  CHECK(room_ble_adv_match(md, sizeof md, 0) == -1, "ROOM_ID 0 không hợp lệ");
  CHECK(room_ble_adv_match(md, sizeof md - 1, 101) == 0 && room_ble_adv_match(nullptr, 7, 101) == 0,
        "sai độ dài / rỗng -> không phải thiết bị của dự án");
  uint8_t x[ROOM_BLE_ADV_LEN];
  memcpy(x, md, sizeof x); x[0] = 0x4C; x[1] = 0x00;    /* company id của hãng khác */
  CHECK(room_ble_adv_match(x, sizeof x, 101) == 0, "company id khác -> bỏ qua");
  memcpy(x, md, sizeof x); x[6] = 1;                     /* Node 1 cũng quảng bá? không được nhận làm Node 2 */
  CHECK(room_ble_adv_match(x, sizeof x, 101) == 0, "node_id khác 2 -> bỏ qua");
  room_ble_adv_build(md, 65535, 2);
  CHECK(room_ble_adv_match(md, sizeof md, 65535) == 1, "ROOM_ID 65535 (hai byte, little-endian)");
  room_ble_adv_build(md, 0x0165, 2);
  CHECK(md[4] == 0x65 && md[5] == 0x01, "thứ tự byte little-endian");

  SECTION("kích thước gói");
  /* flags: 1 len + 1 type + 1 data; UUID 128 bit: 1 + 1 + 16; manufacturer: 1 + 1 + 7 */
  int adv = 3 + (2 + 16) + (2 + ROOM_BLE_ADV_LEN);
  CHECK(adv <= 31, "gói quảng bá (flags + UUID + mã phòng) vừa 31 byte");
  CHECK(sizeof(room_link_msg_t) <= 20, "gói PRESENCE (18 byte) vừa một notify khi chưa đổi MTU (23 - 3 = 20 byte)");

  SECTION("UUID và tên thiết bị");
  CHECK(uuid_ok(ROOM_BLE_SVC_UUID) && uuid_ok(ROOM_BLE_PRESENCE_UUID) && uuid_ok(ROOM_BLE_STATE_UUID),
        "3 UUID đúng định dạng 8-4-4-4-12, chữ thường");
  CHECK(strcmp(ROOM_BLE_SVC_UUID, ROOM_BLE_PRESENCE_UUID) && strcmp(ROOM_BLE_PRESENCE_UUID, ROOM_BLE_STATE_UUID) &&
        strcmp(ROOM_BLE_SVC_UUID, ROOM_BLE_STATE_UUID), "3 UUID khác nhau");
  char name[16];
  room_ble_name(name, sizeof name, 101);
  CHECK(std::string(name) == "KTX-N2-101", "tên KTX-N2-101");
  room_ble_name(name, sizeof name, 65535);
  CHECK(std::string(name) == "KTX-N2-65535", "tên với ROOM_ID 5 chữ số");
  char small[6];
  room_ble_name(small, sizeof small, 101);
  CHECK(strlen(small) == 5, "bộ đệm nhỏ: cắt, không tràn");

  SECTION("fuzz 500 000 manufacturer data ngẫu nhiên");
  std::mt19937 rng(3);
  int wrong = 0;
  room_ble_adv_build(md, 101, 2);
  for (int i = 0; i < 500000; i++) {
    uint8_t b[ROOM_BLE_ADV_LEN];
    for (auto &c : b) c = (uint8_t)rng();
    if (i % 3 == 0) memcpy(b, md, 4);                    /* 1/3 số mẫu có đầu đúng */
    if (i % 3 == 0 && i % 2 == 0) b[6] = 2;
    bool exact = !memcmp(b, md, sizeof b);
    if ((room_ble_adv_match(b, sizeof b, 101) == 1) != exact) wrong++;
  }
  CHECK(wrong == 0, "chỉ đúng manufacturer data của Node 2 phòng 101 mới được chọn");

  return check_summary("room_ble");
}
