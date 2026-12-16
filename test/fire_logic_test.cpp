/*
 * Unit test cho fire_logic chạy trên máy tính, không cần board:
 *   g++ -std=c++17 -I../node1_room_controller/src fire_logic_test.cpp \
 *       ../node1_room_controller/src/fire_logic.cpp -o fire_logic_test && ./fire_logic_test
 */
#include <cstdio>
#include <cstdlib>
#include "fire_logic.h"

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { printf("  FAIL: %s (line %d)\n", msg, __LINE__); fails++; } } while (0)

struct Sim {
  FireCtx c;
  uint32_t t = 0;
  float temp = 28.0f;
  int light = 1500;
  bool temp_ok = true, light_ok = true;
  uint32_t last_temp_ms = 0;

  Sim() { FireCfg cfg = fire_default_cfg(); fire_init(&c, &cfg, 0); }

  /* chạy n ms ở 5 Hz, DHT20 lấy mẫu 1 Hz */
  void run(uint32_t ms) {
    for (uint32_t end = t + ms; t < end; t += 200) {
      FireInput in{};
      in.now_ms = t; in.temp_c = temp; in.temp_ok = temp_ok;
      in.temp_new = (t - last_temp_ms >= 1000);
      if (in.temp_new) last_temp_ms = t;
      in.light = light; in.light_ok = light_ok;
      fire_step(&c, &in);
    }
  }
};

static void test_warmup_to_normal() {
  puts("warm-up -> NORMAL");
  Sim s; s.run(3000);
  CHECK(s.c.state == FS_WARMUP, "con trong warm-up o 3 s");
  s.run(3000);
  CHECK(s.c.state == FS_NORMAL, "NORMAL sau 5 s");
}

static void test_light_only_pre_alarm_then_normal() {
  puts("chi anh sang (bat den pin) -> PRE_ALARM -> NORMAL");
  Sim s; s.run(30000);
  s.light = 2600; s.run(2000);
  CHECK(s.c.state == FS_PRE_ALARM, "PRE_ALARM khi anh sang tang dot ngot");
  s.light = 1500; s.run(16000);
  CHECK(s.c.state == FS_NORMAL, "ve NORMAL sau cua so xac nhan");
}

static void test_light_plus_heat_rise_fire() {
  puts("anh sang + nhiet tang nhanh -> FIRE_CONFIRMED");
  Sim s; s.run(30000);
  s.light = 2600; s.run(2000);
  for (int i = 0; i < 5; i++) { s.temp += 1.0f; s.run(1000); }
  CHECK(s.c.state == FS_FIRE, "FIRE");
  CHECK(s.c.cause == FC_FIRE_CONFIRMED, "cause = fire_confirmed");
}

static void test_heat_abs_fire_and_latch() {
  puts("nhiet vuot nguong -> FIRE, chot, ack ve NORMAL");
  Sim s; s.run(30000);
  s.temp = 55.0f; s.run(1200);
  CHECK(s.c.state == FS_FIRE && s.c.cause == FC_HEAT_ABS, "FIRE heat_absolute");
  s.temp = 28.0f; s.run(60000);
  CHECK(s.c.state == FS_FIRE, "van chot sau khi het nong");
  CHECK(fire_ack(&s.c, s.t), "ack chap nhan");
  s.run(2000);
  CHECK(s.c.state == FS_NORMAL, "NORMAL sau ack");
}

static void test_ack_while_still_hot_retriggers() {
  puts("ack khi van con nong -> bao lai ngay");
  Sim s; s.run(30000);
  s.temp = 60.0f; s.run(1200);
  fire_ack(&s.c, s.t); s.run(400);
  CHECK(s.c.state == FS_FIRE, "FIRE lai vi nhiet van tren nguong");
}

static void test_degraded_light_fault() {
  puts("cam bien anh sang loi + nhiet tang nhanh -> FIRE (che do suy giam)");
  Sim s; s.run(30000);
  s.light_ok = false;
  for (int i = 0; i < 5; i++) { s.temp += 1.0f; s.run(1000); }
  CHECK(s.c.state == FS_FIRE && s.c.cause == FC_HEAT_RISE_DEGRADED, "FIRE heat_rise_degraded");
}

static void test_temp_fault_light_only_pre() {
  puts("DHT20 loi + anh sang -> chi PRE_ALARM");
  Sim s; s.run(30000);
  s.temp_ok = false; s.light = 3000; s.run(20000);
  CHECK(s.c.state == FS_PRE_ALARM, "khong bao chay khi chi co mot nguon");
}

static void test_slow_heating_no_alarm() {
  puts("nhiet tang cham (troi nang) -> khong bao");
  Sim s; s.run(30000);
  for (int i = 0; i < 60; i++) { s.temp += 0.1f; s.run(5000); }  /* +6 C trong 5 phut */
  CHECK(s.c.state == FS_NORMAL, "NORMAL");
}

static void test_restore() {
  puts("khoi phuc FIRE sau reset");
  Sim s;
  CHECK(fire_restore(&s.c, FS_FIRE), "restore");
  CHECK(s.c.state == FS_FIRE && s.c.cause == FC_RESTORED, "FIRE restored");
}

int main() {
  test_warmup_to_normal();
  test_light_only_pre_alarm_then_normal();
  test_light_plus_heat_rise_fire();
  test_heat_abs_fire_and_latch();
  test_ack_while_still_hot_retriggers();
  test_degraded_light_fault();
  test_temp_fault_light_only_pre();
  test_slow_heating_no_alarm();
  test_restore();
  printf(fails ? "\n%d check(s) FAILED\n" : "\nAll tests passed\n", fails);
  return fails ? 1 : 0;
}
