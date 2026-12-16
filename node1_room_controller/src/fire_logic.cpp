/*
 * Luật quyết định:
 *   FIRE      : HEAT_ABS
 *               hoặc LIGHT và HEAT_RISE cùng xuất hiện trong confirm_ms
 *               hoặc (cảm biến ánh sáng lỗi) HEAT_RISE  -> nhạy hơn khi thiếu cảm biến
 *   PRE_ALARM : có ít nhất một dấu hiệu nhưng chưa đủ xác nhận
 *               (nếu DHT20 lỗi, LIGHT chỉ đưa tới PRE_ALARM)
 *   NORMAL    : PRE_ALARM mà confirm_ms không còn dấu hiệu nào
 *   FIRE (V10): DHT20 đang hoạt động thì hỏng trong lúc PRE_ALARM có dấu hiệu ánh sáng gần đây
 *               -> có thể chính đám cháy đã phá cảm biến, báo cháy (FC_SENSOR_LOST)
 *   Đèn (V01): dấu hiệu LIGHT mà ánh sáng đứng yên light_settle_ms thì mức đó thành nền mới;
 *               ngọn lửa chập chờn không bao giờ "đứng yên" nên vẫn là dấu hiệu
 * FIRE được chốt: chỉ xác nhận tại chỗ (remote IR hoặc nút) mới đưa về NORMAL,
 * không lệnh từ xa nào (dashboard, RuleChain, web) tắt được báo cháy.
 */
#include "fire_logic.h"
#include <string.h>

#define EMA_SHIFT  6    /* alpha = 1/64, ~13 s ở 5 Hz */
#define HYST_PCT   80   /* dấu hiệu đã bật chỉ tắt khi dưới 80 % ngưỡng */
#define HEAT_HYST  1.0f /* HEAT_ABS tắt khi nhiệt < temp_max - 1 °C */

FireCfg fire_default_cfg()
{
  FireCfg c;
  c.temp_max_c   = 50.0f;
  c.temp_rise_c  = 3.0f;
  c.rise_span_ms = 10000;
  c.light_delta  = 600;
  c.confirm_ms   = 15000;
  c.warmup_ms    = 5000;
  c.light_settle_ms   = 60000;
  c.light_steady_band = 150;
  return c;
}

static void set_state(FireCtx *c, FireState s, FireCause why)
{
  c->state = s;
  c->cause = why;
}

static bool recent(bool has, uint32_t seen, uint32_t now, uint32_t window)
{
  return has && (uint32_t)(now - seen) <= window;
}

void fire_init(FireCtx *c, const FireCfg *cfg, uint32_t now_ms)
{
  memset(c, 0, sizeof(*c));
  c->cfg = *cfg;
  c->state = FS_WARMUP;
  c->cause = FC_BOOT;
  c->warmup_end_ms = now_ms + cfg->warmup_ms;
}

static void temp_push(FireCtx *c, uint32_t now, float t)
{
  c->hist[c->head].ts = now;
  c->hist[c->head].t = t;
  c->head = (uint8_t)((c->head + 1) % FIRE_HIST);
  if (c->count < FIRE_HIST) c->count++;
}

/* Mức tăng so với mẫu cũ nhất còn nằm trong rise_span_ms */
static float temp_rise(const FireCtx *c, uint32_t now, float t)
{
  float ref = t;
  uint32_t best_age = 0;
  for (uint8_t i = 0; i < c->count; i++) {
    uint32_t age = now - c->hist[i].ts;
    if (age <= c->cfg.rise_span_ms && age >= best_age) {
      best_age = age;
      ref = c->hist[i].t;
    }
  }
  return t - ref;
}

static uint32_t compute_indicators(FireCtx *c, const FireInput *in, bool warm)
{
  uint32_t old = c->ind, ind = 0;

  if (in->light_ok && c->base_valid && !warm) {
    int32_t dl = in->light - (c->base_light_x16 >> 4);
    int32_t th = c->cfg.light_delta;
    bool on = (old & IND_LIGHT) ? (dl * 100 >= th * HYST_PCT) : (dl >= th);
    if (on) ind |= IND_LIGHT;
  }
  if (in->temp_ok) {
    if (in->temp_new) temp_push(c, in->now_ms, in->temp_c);
    if (temp_rise(c, in->now_ms, in->temp_c) >= c->cfg.temp_rise_c) ind |= IND_HEAT_RISE;
    float th = (old & IND_HEAT_ABS) ? c->cfg.temp_max_c - HEAT_HYST : c->cfg.temp_max_c;
    if (in->temp_c >= th) ind |= IND_HEAT_ABS;  /* có hiệu lực cả trong warm-up */
  }
  return ind;
}

bool fire_step(FireCtx *c, const FireInput *in)
{
  const uint32_t now = in->now_ms;
  const uint32_t w = c->cfg.confirm_ms;
  const FireState before = c->state;
  const bool warm = (int32_t)(now - c->warmup_end_ms) < 0;

  if (!c->base_valid && in->light_ok) {
    c->base_light_x16 = (int32_t)in->light << 4;
    c->base_valid = true;
  }

  uint32_t ind = compute_indicators(c, in, warm);

  /* V01: ánh sáng đứng yên khi đang có dấu hiệu -> học mức mới làm nền */
  if ((ind & IND_LIGHT) && c->state != FS_FIRE) {
    int32_t d = in->light - c->settle_ref;
    if (!c->settling || d > c->cfg.light_steady_band || d < -c->cfg.light_steady_band) {
      c->settling = true;
      c->settle_ref = in->light;
      c->settle_start_ms = now;
    } else if ((uint32_t)(now - c->settle_start_ms) >= c->cfg.light_settle_ms) {
      c->base_light_x16 = (int32_t)in->light << 4;
      ind &= ~IND_LIGHT;
      c->settling = false;
    }
  } else {
    c->settling = false;
  }
  c->ind = ind;
  if (ind & IND_LIGHT)     { c->has_light = true; c->seen_light_ms = now; }
  if (ind & IND_HEAT_RISE) { c->has_heat = true;  c->seen_heat_ms = now; }

  bool r_light  = recent(c->has_light, c->seen_light_ms, now, w);
  bool r_heat   = recent(c->has_heat, c->seen_heat_ms, now, w);
  bool fire_abs = ind & IND_HEAT_ABS;
  bool degraded = !in->light_ok && (ind & IND_HEAT_RISE);
  /* V10: DHT20 vừa mất (true -> false) khi đang PRE_ALARM vì ánh sáng gần đây */
  bool lost     = c->prev_temp_ok && !in->temp_ok && c->state == FS_PRE_ALARM && r_light;
  c->prev_temp_ok = in->temp_ok;
  bool fire     = fire_abs || (r_light && r_heat) || degraded || lost;

  switch (c->state) {
  case FS_WARMUP:
  case FS_NORMAL:
  case FS_PRE_ALARM:
    if (fire) {
      set_state(c, FS_FIRE, fire_abs ? FC_HEAT_ABS
                            : degraded ? FC_HEAT_RISE_DEGRADED
                            : (r_light && r_heat) ? FC_FIRE_CONFIRMED : FC_SENSOR_LOST);
    } else if (c->state == FS_WARMUP) {
      if (!warm) set_state(c, FS_NORMAL, FC_WARMUP_DONE);
    } else if (c->state == FS_NORMAL) {
      if (ind) {
        c->last_ind_ms = now;
        set_state(c, FS_PRE_ALARM, FC_INDICATOR);
      }
    } else { /* PRE_ALARM */
      if (ind) c->last_ind_ms = now;
      else if ((uint32_t)(now - c->last_ind_ms) >= w) set_state(c, FS_NORMAL, FC_NOT_CONFIRMED);
    }
    break;
  case FS_FIRE:
  default:
    break; /* chốt */
  }

  /* Nền ánh sáng chỉ bám theo môi trường khi mọi thứ yên ổn */
  if (in->light_ok && !(ind & IND_LIGHT) && (c->state == FS_WARMUP || c->state == FS_NORMAL)) {
    c->base_light_x16 += (((int32_t)in->light << 4) - c->base_light_x16) >> EMA_SHIFT;
  }
  return c->state != before;
}

bool fire_ack(FireCtx *c, uint32_t now_ms)
{
  (void)now_ms;
  if (c->state != FS_FIRE && c->state != FS_PRE_ALARM) return false;
  c->has_light = c->has_heat = false;
  c->ind = 0;
  set_state(c, FS_NORMAL, FC_LOCAL_ACK);
  return true;
}

bool fire_restore(FireCtx *c, FireState s)
{
  if (s != FS_FIRE) return false;
  set_state(c, FS_FIRE, FC_RESTORED);
  return true;
}

const char *fire_state_name(FireState s)
{
  switch (s) {
  case FS_WARMUP:    return "WARMUP";
  case FS_NORMAL:    return "NORMAL";
  case FS_PRE_ALARM: return "PRE_ALARM";
  case FS_FIRE:      return "FIRE";
  }
  return "?";
}

const char *fire_cause_name(FireCause c)
{
  switch (c) {
  case FC_BOOT:               return "boot";
  case FC_WARMUP_DONE:        return "warmup_done";
  case FC_HEAT_ABS:           return "heat_absolute";
  case FC_FIRE_CONFIRMED:     return "fire_confirmed";
  case FC_HEAT_RISE_DEGRADED: return "heat_rise_degraded";
  case FC_INDICATOR:          return "indicator";
  case FC_NOT_CONFIRMED:      return "not_confirmed";
  case FC_LOCAL_ACK:          return "local_ack";
  case FC_RESTORED:           return "restored_after_reset";
  case FC_SENSOR_LOST:        return "sensor_lost_in_alarm";
  }
  return "?";
}
