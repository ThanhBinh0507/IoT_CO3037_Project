/* Luồng cảm biến: DHT20 (I2C) và cảm biến ánh sáng (ADC) */
#include "watchdog.h"
#include <Wire.h>
#include <DHT20.h>
#include "light_health.h"

static DHT20 dht(&Wire);

void climate_task(void *)
{
  uint8_t bad = 0;
  if (i2c_take(500)) { dht.begin(); i2c_give(); }

  for (;;) {
    task_beat(TK_CLIMATE);
    int st = -1;
    float t = NAN, h = NAN;

    if (i2c_take(300)) {
      st = dht.read();         /* ~80 ms, giữ bus trong lúc đọc */
      i2c_give();
      t = dht.getTemperature();
      h = dht.getHumidity();
    }
    bool ok = (st == DHT20_OK) && t > TEMP_PLAUSIBLE_MIN && t < TEMP_PLAUSIBLE_MAX
              && h >= 0 && h <= 100;

    if (ok) {
      bad = 0;
      fault_report(FB_CLIMATE, false, "");
      t += g_sim_temp;
      DATA_LOCK();
      g_read.temp_c = t;
      g_read.hum = h;
      g_read.temp_ok = true;
      g_read.temp_seq++;
      DATA_UNLOCK();
    } else if (++bad >= 3) {   /* 3 lần đọc lỗi liên tiếp */
      DATA_LOCK(); g_read.temp_ok = false; DATA_UNLOCK();
      char why[24];
      snprintf(why, sizeof why, "doc loi (ma %d)", st);
      fault_report(FB_CLIMATE, true, why);
    }
    task_sleep(TK_CLIMATE, 1100);  /* DHT20 cần >= 1 s giữa hai lần đọc */
  }
}

void light_task(void *)
{
  LightHealth health;
  analogReadResolution(12);

  for (;;) {
    task_beat(TK_LIGHT);
    int raw = analogRead(PIN_LIGHT);
    int v = LIGHT_INVERT ? 4095 - raw : raw;

    /* V09: phòng tối (giá trị phía tối) là số đo hợp lệ, không phải lỗi.
     * Chỉ coi là hỏng khi dính trần phía sáng liên tục 60 s (xem light_health.h). */
    bool ok = light_health_step(health, raw, LIGHT_INVERT);
    fault_report(FB_LIGHT, !ok, "dinh tran sang 60 s");

    v = constrain(v + g_sim_light, 0, 4095);
    DATA_LOCK();
    g_read.light = v;
    g_read.light_ok = ok;
    DATA_UNLOCK();
    task_sleep(TK_LIGHT, 200);
  }
}
