/*
 * Kiểm tra sức khỏe cảm biến ánh sáng (V09).
 *
 * Trước đây: giá trị ADC dính 0 HOẶC 4095 suốt 10 s bị coi là cảm biến hỏng. Phòng tắt đèn ban đêm
 * cho giá trị gần 0 một cách hợp lệ, nên mỗi đêm hệ thống báo "lỗi cảm biến ánh sáng", gửi
 * notification và chuyển sang chế độ chỉ dựa vào nhiệt.
 *
 * Bây giờ:
 *   - Phía TỐI (raw thấp, hoặc raw cao khi LIGHT_INVERT = 1) luôn là số đo hợp lệ: phòng tối.
 *   - Phía SÁNG dính trần (bão hòa hoặc chạm 3,3 V) liên tục LIGHT_STUCK_MS mới là lỗi. Ánh sáng
 *     thật (đèn pin, nắng, lửa) hiếm khi giữ đúng trần lâu như vậy; ngọn lửa còn chập chờn.
 *
 * Đánh đổi: dây tín hiệu tuột mà ADC trôi về phía tối thì không phân biệt được với phòng tối,
 * nên không còn báo lỗi. Khi đó phát hiện cháy vẫn còn ngưỡng nhiệt tuyệt đối (≥ 50 °C); ánh sáng
 * "tối mãi" không gây báo cháy giả. Ghi trong docs/bao-cao-5.2-han-che.md.
 *
 * C++ thuần, không phụ thuộc Arduino: có unit test test/host/light_health_test.cpp.
 */
#pragma once
#include <stdint.h>

#define LIGHT_ADC_MAX      4095
#define LIGHT_RAIL_MARGIN  5        /* trong 5 đơn vị ADC tính từ biên = đang dính biên */
#define LIGHT_SAMPLE_MS    200      /* chu kỳ luồng light */
#define LIGHT_STUCK_MS     60000    /* dính trần phía sáng 60 s mới là lỗi */

struct LightHealth {
  uint16_t stuck = 0;   /* số mẫu liên tiếp dính trần phía sáng */
};

/* Giá trị raw có đang dính trần phía SÁNG không. invert = LIGHT_INVERT (sáng hơn -> raw thấp hơn). */
static inline bool light_at_bright_rail(int raw, bool invert)
{
  return invert ? raw <= LIGHT_RAIL_MARGIN : raw >= LIGHT_ADC_MAX - LIGHT_RAIL_MARGIN;
}

/* Gọi mỗi mẫu. Trả về true nếu cảm biến được coi là hoạt động bình thường. */
static inline bool light_health_step(LightHealth &h, int raw, bool invert)
{
  if (raw < 0 || raw > LIGHT_ADC_MAX) {         /* ADC trả giá trị vô nghĩa: lỗi ngay */
    h.stuck = LIGHT_STUCK_MS / LIGHT_SAMPLE_MS;
    return false;
  }
  if (light_at_bright_rail(raw, invert)) {
    if (h.stuck < 0xFFFF) h.stuck++;
  } else {
    h.stuck = 0;
  }
  return h.stuck < LIGHT_STUCK_MS / LIGHT_SAMPLE_MS;
}
