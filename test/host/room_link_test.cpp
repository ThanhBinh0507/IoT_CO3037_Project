/*
 * Test gói tin ESP-NOW dùng chung (common/room_link.h):
 *   - bố cục nhị phân cố định (Node 1 ESP32-S3 và Node 2 ESP32 phải hiểu như nhau)
 *   - room_link_valid() từ chối gói sai độ dài / magic / version, không đọc tràn
 *   - fuzz 1 triệu gói ngẫu nhiên
 *   - [V02] gói mang mã phòng: hai phòng cạnh nhau không nghe lẫn của nhau
 */
#include <cstring>
#include <cstddef>
#include <random>
#include <vector>
#include "room_link.h"
#include "check.h"

static room_link_msg_t good(uint8_t type)
{
  room_link_msg_t m{};
  m.magic = ROOM_LINK_MAGIC; m.version = ROOM_LINK_VERSION; m.type = type;
  m.node_id = 2; m.seq = 7; m.uptime_ms = 1234; m.room_id = 101;
  return m;
}

int main()
{
  SECTION("bố cục gói tin");
  CHECK(sizeof(room_link_msg_t) == 18, "18 byte, không đệm (phiên bản 2 thêm room_id)");
  CHECK(offsetof(room_link_msg_t, seq) == 8 && offsetof(room_link_msg_t, uptime_ms) == 12, "vị trí seq, uptime_ms giữ nguyên");
  CHECK(offsetof(room_link_msg_t, room_id) == 16, "room_id ở cuối gói");
  CHECK(ROOM_LINK_VERSION == 2, "[V02] ROOM_LINK_VERSION = 2");
  CHECK(sizeof(room_link_msg_t) <= 250, "vừa một khung ESP-NOW (≤ 250 byte)");

  SECTION("kiểm tra hợp lệ");
  room_link_msg_t m = good(LINK_PRESENCE);
  const uint8_t *b = (const uint8_t *)&m;
  CHECK(room_link_valid(b, sizeof m), "gói đúng được nhận");
  CHECK(!room_link_valid(b, sizeof m - 1) && !room_link_valid(b, sizeof m + 1) && !room_link_valid(b, 0),
        "sai độ dài bị loại");
  room_link_msg_t x = m; x.magic ^= 1;
  CHECK(!room_link_valid((uint8_t *)&x, sizeof x), "sai magic bị loại");
  x = m; x.version++;
  CHECK(!room_link_valid((uint8_t *)&x, sizeof x), "sai version bị loại");

  SECTION("fuzz 1 000 000 gói ngẫu nhiên (đúng độ dài)");
  std::mt19937 rng(42);
  int accepted = 0;
  for (int i = 0; i < 1000000; i++) {
    uint8_t buf[sizeof(room_link_msg_t)];
    for (auto &c : buf) c = (uint8_t)rng();
    if (i % 4 == 0) { memcpy(buf, &m, 4); }            /* 1/4 số gói có header đúng */
    if (room_link_valid(buf, sizeof buf)) accepted++;
  }
  CHECK(accepted > 0 && accepted <= 250000, "chỉ gói có magic + version đúng mới qua");

  SECTION("[V02] lọc theo mã phòng");
  room_link_msg_t mine = good(LINK_PRESENCE);
  CHECK(room_link_for_room((uint8_t *)&mine, sizeof mine, 101), "[V02] gói cùng phòng được nhận");
  room_link_msg_t other_room = good(LINK_PRESENCE);
  other_room.room_id = 102;        /* Node 2 của phòng bên cạnh: cùng node_id, cùng magic */
  CHECK(room_link_valid((uint8_t *)&other_room, sizeof other_room), "gói phòng khác vẫn đúng định dạng");
  CHECK(!room_link_for_room((uint8_t *)&other_room, sizeof other_room, 101),
        "[V02] Node 1 phòng 101 từ chối PIR của Node 2 phòng 102");
  room_link_msg_t fire_b = good(LINK_ROOM_STATE);
  fire_b.node_id = 1; fire_b.room_state = ROOM_FIRE; fire_b.room_id = 102;
  CHECK(!room_link_for_room((uint8_t *)&fire_b, sizeof fire_b, 101),
        "[V02] Node 2 phòng 101 không kêu theo FIRE của phòng 102");
  CHECK(!room_link_for_room((uint8_t *)&mine, sizeof mine, 0), "room_id 0 không hợp lệ");
  room_link_msg_t zero = good(LINK_PRESENCE); zero.room_id = 0;
  CHECK(!room_link_for_room((uint8_t *)&zero, sizeof zero, 101), "gói room_id 0 bị loại");

  SECTION("[V02] gói phiên bản 1 (firmware cũ, 16 byte, không có room_id) bị từ chối");
  uint8_t v1[16];
  memcpy(v1, &mine, 16);
  v1[2] = 1;                       /* version = 1 */
  CHECK(!room_link_valid(v1, sizeof v1) && !room_link_for_room(v1, sizeof v1, 101), "[V02] gói 16 byte phiên bản 1 bị loại");
  room_link_msg_t old = mine; old.version = 1;
  CHECK(!room_link_for_room((uint8_t *)&old, sizeof old, 101), "[V02] gói 18 byte nhưng version 1 bị loại");

  SECTION("[V02] fuzz 200 000 gói đúng định dạng, room_id ngẫu nhiên: chỉ đúng phòng mới qua");
  int wrong = 0;
  for (int i = 0; i < 200000; i++) {
    room_link_msg_t f = good((uint8_t)(rng() & 3));
    f.room_id = (uint16_t)rng();
    bool ok = room_link_for_room((uint8_t *)&f, sizeof f, 101);
    if (ok != (f.room_id == 101)) wrong++;
  }
  CHECK(wrong == 0, "[V02] room_link_for_room chỉ nhận đúng room_id");

  return check_summary("room_link");
}
