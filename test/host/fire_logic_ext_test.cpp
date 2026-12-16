/*
 * Test mở rộng cho fire_logic (bổ sung test/fire_logic_test.cpp):
 *   - kịch bản thực tế: nhiễu, đèn bật, nắng lên dần, máy sấy tóc
 *   - tràn millis() sau 49.7 ngày
 *   - fuzz ngẫu nhiên kiểm tra các bất biến an toàn
 *   - hồi quy cho lỗ hổng đã biết (KNOWN, xem docs/security-review.md)
 * Chạy: test/run_all.sh  (hoặc xem lệnh g++ trong đó)
 */
#include <cstdio>
#include <cstdint>
#include <random>
#include "fire_logic.h"
#include "check.h"

/* Phòng giả lập: bước 200 ms như fire_task, DHT20 có mẫu mới mỗi 1.1 s như climate_task */
struct Room {
  FireCtx c;
  uint32_t t;
  float temp = 29.0f;
  int light = 1500;
  bool temp_ok = true, light_ok = true;
  uint32_t last_sample;
  bool changed = false;

  explicit Room(uint32_t t0 = 0) : t(t0), last_sample(t0) {
    FireCfg cfg = fire_default_cfg();
    fire_init(&c, &cfg, t0);
  }
  void step() {
    FireInput in{};
    in.now_ms = t;
    in.temp_c = temp; in.temp_ok = temp_ok;
    in.temp_new = (uint32_t)(t - last_sample) >= 1100;
    if (in.temp_new) last_sample = t;
    in.light = light; in.light_ok = light_ok;
    changed = fire_step(&c, &in);
    t += 200;
  }
  void run(uint32_t ms) { for (uint32_t n = ms / 200; n; n--) step(); }
  /* chạy tối đa ms, dừng ngay khi đạt trạng thái s; trả về thời gian đã chạy (ms) hoặc -1 */
  long until(FireState s, uint32_t ms) {
    for (uint32_t n = 0; n < ms / 200; n++) { step(); if (c.state == s) return (long)(n + 1) * 200; }
    return -1;
  }
};

static void test_noise_no_alarm()
{
  SECTION("nhiễu ADC ±300 và nhiệt dao động ±0.3 °C trong 10 phút -> luôn NORMAL");
  Room r; r.run(10000);
  std::mt19937 rng(1);
  std::uniform_int_distribution<int> dl(-300, 300);
  std::uniform_real_distribution<float> dt(-0.3f, 0.3f);
  bool ok = true;
  for (int i = 0; i < 3000; i++) {
    r.light = 1500 + dl(rng); r.temp = 29.0f + dt(rng); r.step();
    if (r.c.state != FS_NORMAL) ok = false;
  }
  CHECK(ok, "nhiễu không gây cảnh báo");
}

static void test_slow_sunrise()
{
  SECTION("nắng lên dần 1500 -> 3500 trong 20 phút -> NORMAL (nền ánh sáng bám theo)");
  Room r; r.run(10000);
  bool ok = true;
  for (int i = 0; i < 6000; i++) { r.light = 1500 + i / 3; r.step(); if (r.c.state != FS_NORMAL) ok = false; }
  CHECK(ok, "không cảnh báo khi ánh sáng tăng chậm");
}

static void test_hair_dryer_only()
{
  SECTION("chỉ nhiệt tăng nhanh (máy sấy tóc), ánh sáng bình thường -> PRE_ALARM rồi NORMAL");
  Room r; r.run(10000);
  for (int i = 0; i < 6; i++) { r.temp += 1.0f; r.run(1000); }
  CHECK(r.c.state == FS_PRE_ALARM, "PRE_ALARM, không phải FIRE");
  r.run(40000);
  CHECK(r.c.state == FS_NORMAL, "về NORMAL khi hết dấu hiệu");
}

static void test_heat_abs_in_warmup()
{
  SECTION("nhiệt ≥ 50 °C ngay lúc khởi động -> FIRE không chờ warm-up");
  Room r; r.temp = 55.0f;
  long ms = r.until(FS_FIRE, 1000);
  CHECK(ms > 0 && ms <= 200, "FIRE ngay bước đầu tiên");
}

static void test_confirm_latency()
{
  SECTION("đã có dấu hiệu ánh sáng, dấu hiệu nhiệt xuất hiện -> FIRE ngay trong cùng bước");
  Room r; r.run(10000);
  r.light = 2700; r.run(1000);
  CHECK(r.c.state == FS_PRE_ALARM, "PRE_ALARM do ánh sáng");
  /* nhiệt tăng 0.9 °C mỗi mẫu: mẫu thứ 4 vượt 3 °C */
  int steps_after_rise = -1;
  for (int i = 0; i < 100 && r.c.state != FS_FIRE; i++) {
    if (r.t % 1100 < 200) r.temp += 0.9f;
    r.step();
    if ((r.c.ind & IND_HEAT_RISE) && steps_after_rise < 0) steps_after_rise = 0;
    else if (steps_after_rise >= 0 && r.c.state != FS_FIRE) steps_after_rise++;
  }
  CHECK(r.c.state == FS_FIRE && r.c.cause == FC_FIRE_CONFIRMED, "FIRE fire_confirmed");
  CHECK(steps_after_rise == 0, "không trễ thêm bước nào sau khi đủ hai dấu hiệu");
}

static void test_ack_pre_alarm_and_restore()
{
  SECTION("ack khi PRE_ALARM, ack khi NORMAL, restore rồi ack");
  Room r; r.run(10000);
  CHECK(!fire_ack(&r.c, r.t) && r.c.state == FS_NORMAL, "ack khi NORMAL bị bỏ qua");
  r.light = 2700; r.run(1000);
  CHECK(fire_ack(&r.c, r.t) && r.c.state == FS_NORMAL && r.c.cause == FC_LOCAL_ACK, "ack PRE_ALARM -> NORMAL");

  Room w;   /* đang warm-up */
  CHECK(!fire_ack(&w.c, 0) && w.c.state == FS_WARMUP, "ack khi WARMUP bị bỏ qua");
  CHECK(!fire_restore(&w.c, FS_PRE_ALARM) && w.c.state == FS_WARMUP, "restore chỉ nhận FIRE");
  CHECK(fire_restore(&w.c, FS_FIRE), "restore FIRE");
  w.run(60000);
  CHECK(w.c.state == FS_FIRE, "FIRE khôi phục vẫn chốt dù mọi số đo bình thường");
  CHECK(fire_ack(&w.c, w.t) && w.c.state == FS_NORMAL, "ack được sau restore");
}

static void test_millis_wrap()
{
  SECTION("tràn millis() (49.7 ngày): warm-up, nhiệt tuyệt đối và xác nhận chéo vẫn đúng");
  const uint32_t t0 = 0xFFFFFFFFu - 3000u;   /* warm-up kéo dài qua điểm tràn */
  Room r(t0);
  r.run(2000);
  CHECK(r.c.state == FS_WARMUP, "vẫn warm-up trước 5 s (qua điểm tràn)");
  r.run(10000);
  CHECK(r.c.state == FS_NORMAL, "NORMAL sau warm-up qua điểm tràn");

  Room a(0xFFFFFFFFu - 20000u); a.run(15000);
  a.light = 2700; a.run(2000);
  for (int i = 0; i < 6; i++) { a.temp += 1.0f; a.run(1100); }   /* qua điểm tràn ở giữa */
  CHECK(a.c.state == FS_FIRE && a.c.cause == FC_FIRE_CONFIRMED, "xác nhận chéo qua điểm tràn");

  Room h(0xFFFFFFFFu - 9000u); h.run(10000); h.temp = 52.0f; h.run(400);
  CHECK(h.c.state == FS_FIRE, "nhiệt tuyệt đối sau điểm tràn");
}

/* ---------- Fuzz: bất biến an toàn trên 3000 kịch bản ngẫu nhiên ---------- */
static void test_fuzz_invariants()
{
  SECTION("fuzz 3000 kịch bản x 1500 bước: các bất biến an toàn");
  std::mt19937 rng(20261118);
  auto U = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
  auto P = [&](double p) { return std::bernoulli_distribution(p)(rng); };
  int v_latch = 0, v_abs = 0, v_warm = 0, v_cause = 0, v_ret = 0, v_ind = 0, v_ack = 0, v_lost = 0;

  for (int run = 0; run < 3000; run++) {
    Room r((uint32_t)rng());
    r.temp = U(20, 40); r.light = (int)U(0, 4095);
    const uint32_t warm_end = r.c.warmup_end_ms;
    for (int i = 0; i < 1500; i++) {
      if (P(0.05)) r.temp += U(-2, 4);
      if (P(0.01)) r.temp = U(15, 70);
      if (P(0.05)) r.light = (int)U(0, 4095);
      if (P(0.003)) r.temp_ok = !r.temp_ok;
      if (P(0.003)) r.light_ok = !r.light_ok;
      FireState before = r.c.state;
      uint32_t now = r.t;
      r.step();
      FireState s = r.c.state;

      if (before == FS_FIRE && s != FS_FIRE) v_latch++;                              /* chốt */
      if (r.temp_ok && r.temp >= 50.0f && s != FS_FIRE) v_abs++;                   /* ≥ 50 °C luôn FIRE */
      if ((int32_t)(now - warm_end) >= 0 && s == FS_WARMUP) v_warm++;
      if (s == FS_FIRE && !(r.c.cause == FC_HEAT_ABS || r.c.cause == FC_FIRE_CONFIRMED ||
                            r.c.cause == FC_HEAT_RISE_DEGRADED || r.c.cause == FC_RESTORED ||
                            r.c.cause == FC_SENSOR_LOST)) v_cause++;
      /* V10: chỉ vào FIRE vì mất cảm biến khi DHT20 thật sự vừa lỗi và đang PRE_ALARM */
      if (before != FS_FIRE && s == FS_FIRE && r.c.cause == FC_SENSOR_LOST &&
          (r.temp_ok || before != FS_PRE_ALARM)) v_lost++;
      if (r.changed != (before != s)) v_ret++;
      if (r.c.ind & ~7u) v_ind++;
      if (P(0.002)) {                         /* thỉnh thoảng có người bấm OK */
        FireState b = r.c.state;
        bool ok = fire_ack(&r.c, r.t);
        bool expect = (b == FS_FIRE || b == FS_PRE_ALARM);
        if (ok != expect || (ok && r.c.state != FS_NORMAL) || (!ok && r.c.state != b)) v_ack++;
      }
    }
  }
  CHECK(v_latch == 0, "FIRE chỉ rời đi bằng ack");
  CHECK(v_abs == 0, "nhiệt ≥ 50 °C (DHT20 hợp lệ) luôn là FIRE");
  CHECK(v_warm == 0, "không kẹt ở WARMUP sau 5 s");
  CHECK(v_cause == 0, "FIRE luôn có nguyên nhân hợp lệ");
  CHECK(v_ret == 0, "fire_step trả true đúng khi đổi trạng thái");
  CHECK(v_ind == 0, "chỉ dùng 3 bit dấu hiệu");
  CHECK(v_ack == 0, "fire_ack chỉ tác động FIRE/PRE_ALARM");
  CHECK(v_lost == 0, "[V10] FIRE do mất cảm biến chỉ khi DHT20 vừa lỗi trong lúc PRE_ALARM");
}

static void test_fuzz_single_source_never_fire()
{
  SECTION("fuzz: một nguồn dấu hiệu duy nhất (hai cảm biến còn tốt, < 50 °C) không bao giờ gây FIRE");
  std::mt19937 rng(7);
  int light_only = 0, heat_only = 0;
  for (int run = 0; run < 500; run++) {
    Room a; a.run(6000);
    for (int i = 0; i < 2000; i++) { a.light = (int)(rng() % 4096); a.step(); }
    if (a.c.state == FS_FIRE) light_only++;

    Room b; b.run(6000);
    for (int i = 0; i < 2000; i++) {
      b.temp = 25.0f + (float)(rng() % 240) / 10.0f;   /* 25..48.9 °C, nhảy tùy ý */
      b.step();
    }
    if (b.c.state == FS_FIRE) heat_only++;
  }
  CHECK(light_only == 0, "chỉ ánh sáng -> không FIRE");
  CHECK(heat_only == 0, "chỉ nhiệt dao động dưới 50 °C -> không FIRE");
}

/* ---------- V01: đèn (ánh sáng đứng yên) khác ngọn lửa (chập chờn) ---------- */
static void test_V01_lamp_returns_to_normal()
{
  SECTION("[V01] bật đèn phòng (ánh sáng tăng rồi giữ nguyên) -> về NORMAL sau ≤ 2 phút");
  Room r; r.run(10000);
  r.light = 2700;                 /* bật đèn trần / LED của chính Node 1 rọi vào cảm biến */
  long ms = r.until(FS_NORMAL, 120000 + 200);
  r.run(1000);
  CHECK(ms > 0 && r.c.state == FS_NORMAL, "[V01] ánh sáng đứng yên 60 s được học làm nền, PRE_ALARM không kẹt");
  printf("    về NORMAL sau %.1f s\n", ms / 1000.0);
  r.run(60000);
  CHECK(r.c.state == FS_NORMAL, "[V01] đèn vẫn bật thêm 1 phút: vẫn NORMAL");

  SECTION("[V01] đèn có nhiễu ADC ±60 vẫn được coi là đứng yên");
  Room n; n.run(10000);
  std::mt19937 rng(3);
  long t = -1;
  for (int i = 0; i < 600 && t < 0; i++) {
    n.light = 2700 + (int)(rng() % 121) - 60; n.step();
    if (n.c.state == FS_NORMAL && i > 5) t = (long)i * 200;
  }
  CHECK(t > 0 && t <= 120000, "[V01] đèn có nhiễu nhỏ cũng về NORMAL ≤ 2 phút");

  SECTION("[V01] hệ quả cũ: đèn đang bật + máy sấy tóc -> không còn FIRE giả");
  Room f; f.run(10000);
  f.light = 2700; f.run(10UL * 60 * 1000);      /* bật đèn 10 phút trước */
  for (int i = 0; i < 6; i++) { f.temp += 1.0f; f.run(1000); }
  CHECK(f.c.state != FS_FIRE, "[V01] đèn đã bật 10 phút + nhiệt tăng 6 °C -> PRE_ALARM, không FIRE");
  CHECK(f.c.state == FS_PRE_ALARM, "[V01] vẫn cảnh báo sớm vì nhiệt tăng nhanh");
}

static void test_V01_flicker_still_fire()
{
  SECTION("[V01] TC 2.6: ánh sáng chập chờn ±400 quanh mức cao (ngọn lửa) + nhiệt tăng -> vẫn FIRE");
  std::mt19937 rng(11);
  Room r; r.run(10000);
  for (int i = 0; i < 400; i++) { r.light = 2800 + (int)(rng() % 801) - 400; r.step(); }   /* 80 s > light_settle_ms */
  CHECK(r.c.state == FS_PRE_ALARM && (r.c.ind & IND_LIGHT), "[V01] lửa chập chờn 80 s: dấu hiệu ánh sáng không bị học thành nền");
  for (int i = 0; i < 40 && r.c.state != FS_FIRE; i++) {
    if (r.t % 1100 < 200) r.temp += 1.0f;
    r.light = 2800 + (int)(rng() % 801) - 400; r.step();
  }
  CHECK(r.c.state == FS_FIRE && r.c.cause == FC_FIRE_CONFIRMED, "[V01] chập chờn + nhiệt tăng 3 °C -> FIRE fire_confirmed");

  SECTION("[V01] đèn đã được học làm nền, sau đó có lửa chập chờn + nhiệt tăng -> FIRE");
  Room l; l.run(10000);
  l.light = 2000; l.run(5UL * 60 * 1000);
  CHECK(l.c.state == FS_NORMAL, "đèn bật 5 phút -> NORMAL");
  for (int i = 0; i < 50; i++) { l.light = 3000 + (int)(rng() % 801) - 400; l.step(); }
  for (int i = 0; i < 40 && l.c.state != FS_FIRE; i++) {
    if (l.t % 1100 < 200) l.temp += 1.0f;
    l.light = 3000 + (int)(rng() % 801) - 400; l.step();
  }
  CHECK(l.c.state == FS_FIRE && l.c.cause == FC_FIRE_CONFIRMED, "[V01] lửa trên nền đèn vẫn được xác nhận");

  SECTION("[V01] ánh sáng tăng rồi giữ nguyên, nhiệt tăng ngay sau đó (trong cửa sổ) -> vẫn FIRE");
  Room q; q.run(10000);
  q.light = 2600; q.run(2000);
  for (int i = 0; i < 5; i++) { q.temp += 1.0f; q.run(1000); }
  CHECK(q.c.state == FS_FIRE && q.c.cause == FC_FIRE_CONFIRMED, "[V01] không làm chậm xác nhận chéo khi lửa bùng sáng đều");
}

/* ---------- V10: DHT20 hỏng giữa lúc có dấu hiệu ---------- */
static void test_V10_dht_dies_during_pre_alarm()
{
  SECTION("[V10] đang PRE_ALARM (ánh sáng) thì DHT20 hỏng -> leo thang FIRE (thiếu cảm biến thì nhạy hơn)");
  Room r; r.run(10000);
  r.light = 3000; r.run(2000);
  r.temp_ok = false;
  long ms = r.until(FS_FIRE, 30000);
  CHECK(r.c.state == FS_FIRE && r.c.cause == FC_SENSOR_LOST, "[V10] FIRE sensor_lost_in_alarm");
  CHECK(ms > 0 && ms <= 200, "[V10] leo thang ngay bước DHT20 mất");

  SECTION("[V10] DHT20 hỏng khi phòng bình thường -> không báo cháy");
  Room n; n.run(10000);
  n.temp_ok = false; n.run(30000);
  CHECK(n.c.state == FS_NORMAL, "[V10] chỉ mất cảm biến, không có dấu hiệu -> NORMAL (lỗi cảm biến báo qua đường khác)");

  SECTION("[V10] DHT20 đã hỏng TRƯỚC khi có ánh sáng -> chỉ PRE_ALARM (giữ test gốc)");
  Room b; b.run(10000);
  b.temp_ok = false; b.run(2000);
  b.light = 3000; b.run(20000);
  CHECK(b.c.state == FS_PRE_ALARM, "[V10] một nguồn duy nhất -> không FIRE");

  SECTION("[V10] đèn đã được học làm nền, sau đó DHT20 hỏng -> không báo cháy");
  Room l; l.run(10000);
  l.light = 2700; l.run(3UL * 60 * 1000);
  l.temp_ok = false; l.run(30000);
  CHECK(l.c.state != FS_FIRE, "[V10] mất DHT20 khi chỉ có đèn bật -> không FIRE giả");
}

int main()
{
  test_noise_no_alarm();
  test_slow_sunrise();
  test_hair_dryer_only();
  test_heat_abs_in_warmup();
  test_confirm_latency();
  test_ack_pre_alarm_and_restore();
  test_millis_wrap();
  test_fuzz_invariants();
  test_fuzz_single_source_never_fire();
  test_V01_lamp_returns_to_normal();
  test_V01_flicker_still_fire();
  test_V10_dht_dies_during_pre_alarm();
  return check_summary("fire_logic_ext");
}
