/*
 * Lớp C mỏng quanh fire_logic.cpp để Python (tools/virtual_node1.py) gọi qua ctypes.
 * Nhờ vậy Node 1 ảo dùng ĐÚNG mã phát hiện cháy của firmware, không phải bản viết lại.
 * virtual_node1.py tự biên dịch file này thành tools/.build/libfirelogic.so.
 */
#include "fire_logic.h"

static FireCtx ctx;

extern "C" {
void fl_init(uint32_t now)
{
  FireCfg c = fire_default_cfg();
  fire_init(&ctx, &c, now);
}
int fl_step(uint32_t now, float temp, int temp_ok, int temp_new, int light, int light_ok)
{
  FireInput in{now, temp, temp_ok != 0, temp_new != 0, light, light_ok != 0};
  return fire_step(&ctx, &in);
}
int fl_ack(uint32_t now)           { return fire_ack(&ctx, now); }
int fl_restore(void)               { return fire_restore(&ctx, FS_FIRE); }
int fl_state(void)                 { return ctx.state; }
int fl_cause(void)                 { return ctx.cause; }
unsigned fl_ind(void)              { return ctx.ind; }
const char *fl_state_name(int s)   { return fire_state_name((FireState)s); }
const char *fl_cause_name(int c)   { return fire_cause_name((FireCause)c); }
}
