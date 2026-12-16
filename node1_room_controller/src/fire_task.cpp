/* Luồng phát hiện cháy: chạy fire_logic 5 Hz, công bố trạng thái phòng */
#include "watchdog.h"

void fire_task(void *)
{
  FireCtx ctx;
  FireCfg cfg = fire_default_cfg();
  fire_init(&ctx, &cfg, millis());

  /* Chip vừa reset trong lúc đang báo cháy -> vào lại FIRE ngay */
  Persist saved = persist_get();
  if (saved.state == FS_FIRE && fire_restore(&ctx, FS_FIRE)) {
    event_log("Khôi phục BÁO CHÁY sau khi khởi động lại (boot #%lu)",
              (unsigned long)saved.boot_count);
    DATA_LOCK();
    g_want.fan = g_want.outlet = g_want.lamp = false;
    g_status.state = ctx.state; g_status.cause = ctx.cause; g_status.since_ms = millis();
    DATA_UNLOCK();
  }

  uint32_t last_seq = 0;
  for (;;) {
    task_beat(TK_FIRE);
    uint32_t now = millis();
    Readings r = readings_get();

    FireInput in;
    in.now_ms   = now;
    in.temp_c   = r.temp_c;
    in.temp_ok  = r.temp_ok && !(fault_mask() & (1 << FB_CLIMATE));
    in.temp_new = r.temp_seq != last_seq;
    in.light    = r.light;
    in.light_ok = r.light_ok && !(fault_mask() & (1 << FB_LIGHT));
    last_seq = r.temp_seq;

    bool changed = fire_step(&ctx, &in);
    if (g_ack_request) {
      g_ack_request = false;
      if (fire_ack(&ctx, now)) changed = true;
    }

    DATA_LOCK();
    g_status.ind = ctx.ind;
    if (changed) {
      g_status.state = ctx.state;
      g_status.cause = ctx.cause;
      g_status.since_ms = now;
      if (ctx.state == FS_FIRE) {
        /* sau khi xác nhận, thiết bị vẫn tắt cho tới khi người dùng bật lại */
        g_want.fan = g_want.outlet = g_want.lamp = false;
      }
    }
    DATA_UNLOCK();

    if (changed) {
      FireState st = ctx.state;
      FireCause ca = ctx.cause;
      persist_update([&](Persist &p) { p.state = st; p.cause = ca; });
      g_state_dirty = true;
      event_log("Trạng thái phòng: %s (%s) T=%.1f L=%d",
                fire_state_name(ctx.state), fire_cause_name(ctx.cause), r.temp_c, r.light);
    }
    task_sleep(TK_FIRE, 200);
  }
}
