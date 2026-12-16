/*
 * Logic phát hiện cháy và máy trạng thái của phòng.
 *
 * C/C++ thuần, không gọi Arduino hay FreeRTOS: thời gian hiện tại là tham số
 * đầu vào, nên có thể chạy unit test trên máy tính (test/fire_logic_test.cpp).
 *
 * Ý tưởng chuyển thể từ fusion.c của FireGuard-RT
 * (https://github.com/kanekinori123-ctrl/fire-guard-rt), rút gọn cho bộ kit
 * không có cảm biến khói/gas: chỉ dùng DHT20 (nhiệt) và cảm biến ánh sáng.
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>

enum FireState : uint8_t {
  FS_WARMUP    = 0,  /* vài giây đầu: dựng giá trị nền ánh sáng */
  FS_NORMAL    = 1,
  FS_PRE_ALARM = 2,  /* một dấu hiệu chưa được xác nhận */
  FS_FIRE      = 3,  /* báo cháy, chốt cho tới khi xác nhận tại chỗ */
};

enum FireCause : uint8_t {
  FC_BOOT = 0,
  FC_WARMUP_DONE,
  FC_HEAT_ABS,          /* nhiệt độ vượt ngưỡng tuyệt đối */
  FC_FIRE_CONFIRMED,    /* ánh sáng tăng đột ngột + nhiệt tăng nhanh trong cùng cửa sổ */
  FC_HEAT_RISE_DEGRADED,/* cảm biến ánh sáng lỗi: chỉ cần nhiệt tăng nhanh */
  FC_INDICATOR,         /* vào PRE_ALARM */
  FC_NOT_CONFIRMED,     /* PRE_ALARM hết cửa sổ, về NORMAL */
  FC_LOCAL_ACK,         /* người trong phòng xác nhận bằng remote IR / nút */
  FC_RESTORED,          /* khôi phục báo cháy sau khi chip khởi động lại */
  FC_SENSOR_LOST,       /* V10: DHT20 hỏng giữa lúc có dấu hiệu ánh sáng (lửa có thể đã phá cảm biến) */
};

/* Cờ dấu hiệu */
#define IND_LIGHT     (1u << 0)  /* ánh sáng tăng đột ngột so với nền: ngọn lửa */
#define IND_HEAT_RISE (1u << 1)  /* nhiệt tăng nhanh trong rise_span_ms */
#define IND_HEAT_ABS  (1u << 2)  /* nhiệt vượt temp_max_c */

struct FireCfg {
  float    temp_max_c;    /* ngưỡng tuyệt đối */
  float    temp_rise_c;   /* mức tăng coi là "tăng nhanh" */
  uint32_t rise_span_ms;  /* khoảng thời gian xét mức tăng */
  int      light_delta;   /* mức tăng ánh sáng so với nền (đơn vị ADC 0..4095) */
  uint32_t confirm_ms;    /* cửa sổ xác nhận chéo giữa hai dấu hiệu */
  uint32_t warmup_ms;
  /* V01: ánh sáng tăng rồi đứng yên (bật đèn) khác ngọn lửa (chập chờn). Nếu khi có dấu hiệu
   * LIGHT mà ánh sáng ổn định trong light_settle_ms (dao động < light_steady_band) thì coi
   * mức mới là nền: đèn được "học", phòng về NORMAL sau light_settle_ms + confirm_ms. */
  uint32_t light_settle_ms;
  int      light_steady_band;
};

FireCfg fire_default_cfg();

struct FireInput {
  uint32_t now_ms;
  float    temp_c;
  bool     temp_ok;    /* DHT20 đang hoạt động và dữ liệu hợp lệ */
  bool     temp_new;   /* có mẫu nhiệt mới trong bước này */
  int      light;      /* đã chuẩn hóa: lớn hơn = sáng hơn */
  bool     light_ok;
};

#define FIRE_HIST 16

struct FireCtx {
  FireCfg   cfg;
  FireState state;
  FireCause cause;
  uint32_t  ind;

  int32_t   base_light_x16;  /* trung bình trượt hàm mũ, fixed point x16 */
  bool      base_valid;

  /* V01: theo dõi ánh sáng đứng yên khi đang có dấu hiệu LIGHT */
  bool      settling;
  int32_t   settle_ref;
  uint32_t  settle_start_ms;

  /* V10: phát hiện DHT20 vừa chuyển từ hoạt động sang lỗi */
  bool      prev_temp_ok;

  bool      has_light, has_heat;
  uint32_t  seen_light_ms, seen_heat_ms;
  uint32_t  warmup_end_ms;
  uint32_t  last_ind_ms;

  struct { uint32_t ts; float t; } hist[FIRE_HIST];
  uint8_t   head, count;
};

void fire_init(FireCtx *c, const FireCfg *cfg, uint32_t now_ms);
/* Chạy một bước; trả về true nếu trạng thái thay đổi (xem c->cause) */
bool fire_step(FireCtx *c, const FireInput *in);
/* Xác nhận tại chỗ: FIRE / PRE_ALARM -> NORMAL */
bool fire_ack(FireCtx *c, uint32_t now_ms);
/* Vào lại FIRE ngay sau reset (không qua warm-up) */
bool fire_restore(FireCtx *c, FireState s);

const char *fire_state_name(FireState s);
const char *fire_cause_name(FireCause c);
