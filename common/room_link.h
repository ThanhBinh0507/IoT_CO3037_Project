/*
 * Gói tin ESP-NOW dùng chung giữa Node 1 (YoloUNO) và Node 2 (Yolo:Bit).
 * Cả hai node gửi broadcast nên không cần khai báo địa chỉ MAC của nhau.
 *
 * Phiên bản 2 (V02): thêm room_id. Mỗi phòng có một ROOM_ID riêng, đặt giống nhau trong
 * config.h của Node 1 và Node 2 cùng phòng. Mỗi node chỉ nhận gói mang đúng ROOM_ID của mình,
 * nên hai phòng cạnh nhau (cùng kênh Wi-Fi) không nghe lẫn PIR / báo cháy của nhau.
 * room_id chỉ chống nghe nhầm, KHÔNG chống giả mạo: gói không mã hóa, không xác thực (V11).
 */
#pragma once
#include <stdint.h>

#define ROOM_LINK_MAGIC   0xB17Eu
#define ROOM_LINK_VERSION 2   /* 2: thêm room_id (V02); gói phiên bản 1 bị từ chối */

enum : uint8_t {
  LINK_PRESENCE   = 1,  /* Node 2 -> Node 1: trạng thái PIR, mỗi giây và khi thay đổi */
  LINK_ROOM_STATE = 2,  /* Node 1 -> Node 2: trạng thái phòng, nhịp 2 s và khi đổi trạng thái */
};

/* Trùng giá trị với FireState trong node1 (fire_logic.h) */
enum : uint8_t { ROOM_WARMUP = 0, ROOM_NORMAL = 1, ROOM_PRE_ALARM = 2, ROOM_FIRE = 3 };

typedef struct __attribute__((packed)) {
  uint16_t magic;
  uint8_t  version;
  uint8_t  type;
  uint8_t  node_id;
  uint8_t  motion;      /* LINK_PRESENCE: 1 = có chuyển động */
  uint8_t  room_state;  /* LINK_ROOM_STATE */
  uint8_t  flags;       /* dự phòng */
  uint32_t seq;         /* tăng dần, dùng để đếm gói mất */
  uint32_t uptime_ms;
  uint16_t room_id;     /* V02: mã phòng, 1..65535 (0 không hợp lệ) */
} room_link_msg_t;

static inline bool room_link_valid(const uint8_t *data, int len)
{
  if (len != (int)sizeof(room_link_msg_t)) return false;
  const room_link_msg_t *m = (const room_link_msg_t *)data;
  return m->magic == ROOM_LINK_MAGIC && m->version == ROOM_LINK_VERSION;
}

/* Gói hợp lệ VÀ thuộc đúng phòng room_id. Mỗi node dùng hàm này trong callback nhận ESP-NOW. */
static inline bool room_link_for_room(const uint8_t *data, int len, uint16_t room_id)
{
  if (room_id == 0 || !room_link_valid(data, len)) return false;
  const room_link_msg_t *m = (const room_link_msg_t *)data;
  return m->room_id == room_id;
}
