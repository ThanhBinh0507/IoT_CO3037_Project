/*
 * Test kiểm tra sức khỏe cảm biến ánh sáng (V09), node1_room_controller/src/light_health.h.
 * Mỗi mẫu = 200 ms như luồng light của firmware. Chạy: test/run_all.sh
 */
#include <random>
#include "light_health.h"
#include "check.h"

static const int PER_S = 1000 / LIGHT_SAMPLE_MS;   /* 5 mẫu / giây */

/* Cho chạy n giây với giá trị raw cố định (kèm nhiễu ±noise), trả về trạng thái cuối và có lần nào lỗi không */
static bool run(LightHealth &h, int seconds, int raw, bool invert, int noise = 0, bool *ever_bad = nullptr,
                unsigned seed = 1)
{
  std::mt19937 rng(seed);
  bool ok = true;
  for (int i = 0; i < seconds * PER_S; i++) {
    int v = raw;
    if (noise) v += (int)(rng() % (2 * noise + 1)) - noise;
    if (v < 0) v = 0;
    if (v > LIGHT_ADC_MAX) v = LIGHT_ADC_MAX;
    ok = light_health_step(h, v, invert);
    if (!ok && ever_bad) *ever_bad = true;
  }
  return ok;
}

int main()
{
  SECTION("[V09] phòng tối là số đo hợp lệ (kit: LIGHT_INVERT = 0, sáng hơn -> raw cao hơn)");
  {
    LightHealth h; bool bad = false;
    CHECK(run(h, 8 * 3600, 0, false, 0, &bad) && !bad, "tắt đèn cả đêm (raw = 0 suốt 8 giờ): không báo lỗi");
  }
  {
    LightHealth h; bool bad = false;
    CHECK(run(h, 3600, 3, false, 3, &bad) && !bad, "phòng tối có nhiễu 0..6: không báo lỗi");
  }
  {
    LightHealth h; bool bad = false;
    run(h, 600, 1500, false, 30, &bad);
    run(h, 600, 0, false, 0, &bad);
    CHECK(run(h, 60, 1500, false, 30, &bad) && !bad, "sáng -> tối 10 phút -> sáng lại: không lần nào báo lỗi");
  }

  SECTION("[V09] dính trần phía sáng mới là lỗi, sau 60 s");
  {
    LightHealth h;
    CHECK(run(h, 59, 4095, false), "dính 4095 trong 59 s: chưa báo lỗi (đèn pin chiếu thẳng vẫn hợp lệ)");
    CHECK(!run(h, 2, 4095, false), "dính 4095 quá 60 s: báo lỗi");
    CHECK(run(h, 1, 1500, false), "hết dính trần: tự hồi phục ngay");
  }
  {
    LightHealth h; bool bad = false;
    for (int k = 0; k < 20; k++) { run(h, 50, 4095, false, 0, &bad); run(h, 1, 3000, false, 0, &bad); }
    CHECK(!bad, "chập chờn (lửa, đèn nháy): 50 s ở trần rồi rớt xuống -> bộ đếm về 0, không báo lỗi");
  }
  {
    LightHealth h;
    CHECK(run(h, 30, LIGHT_ADC_MAX - LIGHT_RAIL_MARGIN - 1, false), "4089 (dưới ngưỡng trần) không tính là dính trần");
    CHECK(!run(h, 61, LIGHT_ADC_MAX - LIGHT_RAIL_MARGIN, false), "4090 tính là dính trần");
  }

  SECTION("LIGHT_INVERT = 1 (Wokwi: sáng hơn -> raw thấp hơn)");
  {
    LightHealth h; bool bad = false;
    CHECK(run(h, 3600, 4095, true, 0, &bad) && !bad, "đảo chiều: raw 4095 là phòng tối, hợp lệ");
    CHECK(!run(h, 61, 0, true), "đảo chiều: dính 0 (trần sáng) quá 60 s là lỗi");
  }

  SECTION("giá trị ADC vô nghĩa");
  {
    LightHealth h;
    bool neg = light_health_step(h, -1, false), big = light_health_step(h, 5000, false);
    CHECK(!neg && !big, "ngoài 0..4095: lỗi ngay");
    LightHealth h2;
    light_health_step(h2, -1, false);
    CHECK(light_health_step(h2, 1200, false), "giá trị hợp lệ trở lại: hồi phục ngay");
  }
  {
    LightHealth h;
    for (long i = 0; i < 100000L * PER_S; i++) light_health_step(h, 4095, false);
    CHECK(h.stuck == 0xFFFF, "đếm không tràn khi dính trần rất lâu");
  }

  return check_summary("light_health");
}
