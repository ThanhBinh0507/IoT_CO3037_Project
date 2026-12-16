/*
 * Luồng chấp hành: áp trạng thái phòng + yêu cầu người dùng xuống phần cứng, 20 Hz.
 *
 * | Trạng thái | Ổ cắm | Quạt | Đèn/LED RGB                  | Cửa sổ (servo) |
 * | WARMUP     | theo yêu cầu        | xanh dương nháy        | theo yêu cầu   |
 * | NORMAL     | theo yêu cầu        | LED 0 xanh lá; 1-3 đèn | theo yêu cầu   |
 * | PRE_ALARM  | theo yêu cầu        | LED 0 vàng nháy 2 Hz   | theo yêu cầu   |
 * | FIRE       | NGẮT | TẮT          | đỏ / xanh lá xen kẽ 2 Hz (hướng thoát) | theo FIRE_WINDOW_PCT |
 * Có lỗi cảm biến khi NORMAL: LED 0 vàng nháy 1 Hz.
 */
#include "watchdog.h"
#include <Adafruit_NeoPixel.h>
#include <esp_arduino_version.h>

static Adafruit_NeoPixel px(NEOPIXEL_COUNT, PIN_RGB_LEDS, NEO_GRB + NEO_KHZ800);

/* Servo 50 Hz bằng LEDC, không cần thư viện */
#define SERVO_CH 4
static void servo_begin()
{
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcAttach(PIN_SERVO, 50, 14);
#else
  ledcSetup(SERVO_CH, 50, 14);
  ledcAttachPin(PIN_SERVO, SERVO_CH);
#endif
}
static void servo_percent(uint8_t pct)
{
  uint32_t us = 500 + (uint32_t)pct * 1900 / 100;  /* 500 us = 0°, 2400 us = 180° */
  uint32_t duty = us * 16383 / 20000;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(PIN_SERVO, duty);
#else
  ledcWrite(SERVO_CH, duty);
#endif
}

void act_task(void *)
{
  pinMode(PIN_FAN, OUTPUT);
  pinMode(PIN_OUTLET, OUTPUT);
  servo_begin();
  px.begin();
  px.setBrightness(60);

  int last_fan = -1, last_outlet = -1, last_curtain = -1;
  bool fire_applied = false;

  for (;;) {
    task_beat(TK_ACT);
    uint32_t now = millis();
    RoomStatus s = status_get();
    Outputs w = outputs_get();
    uint8_t faults = fault_mask();
    bool fire = s.state == FS_FIRE;

    bool fan = fire ? false : w.fan;
    bool outlet = fire ? false : w.outlet;
    uint8_t curtain = fire ? fire_window_pct(w.curtain) : w.curtain;

    if (fan != last_fan)         { digitalWrite(PIN_FAN, fan ? FAN_ON_LEVEL : !FAN_ON_LEVEL); last_fan = fan; }
    if (outlet != last_outlet)   { digitalWrite(PIN_OUTLET, outlet ? OUTLET_ON_LEVEL : !OUTLET_ON_LEVEL); last_outlet = outlet; }
    if (curtain != last_curtain) { servo_percent(curtain); last_curtain = curtain; }

    bool blink1 = (now / 500) & 1, blink2 = (now / 250) & 1;
    uint32_t lamp = (!fire && w.lamp) ? px.Color(255, 220, 160) : 0;
    uint32_t status_px;
    switch (s.state) {
    case FS_WARMUP:    status_px = blink1 ? px.Color(0, 0, 255) : 0; break;
    case FS_PRE_ALARM: status_px = blink2 ? px.Color(255, 160, 0) : 0; break;
    case FS_FIRE:      status_px = 0; break;
    default:           status_px = (faults && blink1) ? px.Color(255, 160, 0) : px.Color(0, 80, 0);
    }
    for (int i = 0; i < NEOPIXEL_COUNT; i++) {
      uint32_t c = (i == 0) ? status_px : lamp;
      if (fire) c = ((i + (now / 250)) & 1) ? px.Color(255, 0, 0) : px.Color(0, 255, 0);
      px.setPixelColor(i, c);
    }
    px.show();

    /* Đo độ trễ phản ứng: từ lúc vào FIRE tới lúc đã ngắt điện + mở cửa */
    if (fire && !fire_applied) {
      fire_applied = true;
      event_log("Đã ngắt ổ cắm, tắt quạt, cửa sổ %u%%: %lu ms sau phát hiện",
                (unsigned)curtain, (unsigned long)(now - s.since_ms));
    }
    if (!fire) fire_applied = false;

    task_sleep(TK_ACT, 50);
  }
}
