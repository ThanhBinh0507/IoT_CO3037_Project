/* Luồng giao diện tại chỗ: LCD 16x2, remote IR, nút BOOT */
#include "watchdog.h"
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRutils.h>

static LiquidCrystal_I2C lcd(LCD_I2C_ADDR, 16, 2);
static IRrecv irrecv(PIN_IR_RX);
static bool ir_started = false;   /* chỉ bật IR một lần, kể cả khi luồng bị khởi động lại */

static void toggle(const char *dev)
{
  String err;
  int v = outputs_value(dev);
  if (!strcmp(dev, "curtain")) v = v ? 0 : 100;
  else v = !v;
  outputs_request(dev, v, "remote IR", &err);
}

static void handle_ir(uint64_t code)
{
  if (code == IR_KEY_ACK) {
    g_ack_request = true;
    event_log("Remote IR: xác nhận cảnh báo tại chỗ");
  } else if (code == IR_KEY_FAN)     toggle("fan");
  else if (code == IR_KEY_OUTLET)    toggle("outlet");
  else if (code == IR_KEY_LAMP)      toggle("lamp");
  else if (code == IR_KEY_CURTAIN)   toggle("curtain");
  else Serial.printf("IR code: 0x%llX (chưa gán phím)\n", (unsigned long long)code);
}

static void lcd_print_line(uint8_t row, const char *text)
{
  char buf[17];
  snprintf(buf, sizeof buf, "%-16s", text);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

static void lcd_update(uint32_t now)
{
  Readings r = readings_get();
  RoomStatus s = status_get();
  Outputs o = outputs_get();
  char l1[24], l2[24];

  if (r.temp_ok) snprintf(l1, sizeof l1, "%4.1fC %2.0f%% L%4d", r.temp_c, r.hum, r.light);
  else           snprintf(l1, sizeof l1, "DHT20 loi L%4d", r.light);
  if (g_sim_temp != 0 || g_sim_light != 0) {   /* V08: nhắc đang giả lập */
    if (r.temp_ok) snprintf(l1, sizeof l1, "SIM %4.1fC L%4d", r.temp_c, r.light);
    else           snprintf(l1, sizeof l1, "SIM DHT20 loi");
  }

  int32_t vac = vacant_seconds(r, now);
  uint8_t f = fault_mask();
  switch (s.state) {
  case FS_FIRE:
    strcpy(l1, "!!! CO CHAY !!!");
    strcpy(l2, (now / 1500) & 1 ? "Ra ngoai ngay" : "Bam OK xac nhan");
    break;
  case FS_PRE_ALARM:
    snprintf(l2, sizeof l2, "CANH BAO %s", (s.ind & IND_LIGHT) ? "anh sang" : "nhiet");
    break;
  case FS_WARMUP:
    strcpy(l2, "Khoi dong...");
    break;
  default:
    if (f) {
      char names[24];
      snprintf(l2, sizeof l2, "LOI %s", fault_names(f, names, sizeof names));
    } else if (vac < 0) {
      snprintf(l2, sizeof l2, "Q%d O%d D%d N2:--", o.fan, o.outlet, o.lamp);
    } else if (vac == 0) {
      snprintf(l2, sizeof l2, "Co nguoi Q%d O%d", o.fan, o.outlet);
    } else {
      snprintf(l2, sizeof l2, "Trong %lum Q%d O%d", (unsigned long)(vac / 60), o.fan, o.outlet);
    }
  }
  if (i2c_take(200)) {
    lcd_print_line(0, l1);
    lcd_print_line(1, l2);
    i2c_give();
  }
}

void ui_task(void *)
{
  if (i2c_take(500)) {
    lcd.init();
    lcd.backlight();
    i2c_give();
  }
  if (!ir_started) {
    irrecv.enableIRIn();
    ir_started = true;
  }
  pinMode(PIN_ACK_BUTTON, INPUT_PULLUP);

  decode_results res;
  uint32_t pressed_at = 0, last_lcd = 0;
  bool btn_done = false;

  for (;;) {
    task_beat(TK_UI);
    uint32_t now = millis();

    if (irrecv.decode(&res)) {
      if (!res.repeat && res.value != kRepeat) handle_ir(res.value);
      irrecv.resume();
    }

    /* Giữ nút BOOT 1.5 s = xác nhận (dự phòng khi mất remote) */
    if (digitalRead(PIN_ACK_BUTTON) == LOW) {
      if (!pressed_at) pressed_at = now;
      if (!btn_done && now - pressed_at > 1500) {
        btn_done = true;
        g_ack_request = true;
        event_log("Nút BOOT: xác nhận cảnh báo tại chỗ");
      }
    } else {
      pressed_at = 0;
      btn_done = false;
    }

    if (now - last_lcd >= 500) {
      last_lcd = now;
      lcd_update(now);
    }
    task_sleep(TK_UI, 50);
  }
}
