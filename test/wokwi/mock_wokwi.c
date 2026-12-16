/* wokwi-api giả (C11, không POSIX để tránh trùng tên timer_t) + cầu nối cho test C++ */
#include "wokwi-api.h"
#include <stdint.h>

static float attrs[8];
static uint32_t n_attrs;
static i2c_config_t g_i2c;
static timer_config_t tcfg[4];
static int tarmed[4];
static uint32_t tdue[4];
static uint32_t n_t;
static uint32_t now_us;

uint32_t attr_init(const char *n, uint32_t v) { (void)n; attrs[n_attrs] = (float)v; return n_attrs++; }
uint32_t attr_init_float(const char *n, float v) { (void)n; attrs[n_attrs] = v; return n_attrs++; }
uint32_t attr_read(uint32_t id) { return (uint32_t)attrs[id]; }
float attr_read_float(uint32_t id) { return attrs[id]; }
pin_t pin_init(const char *n, uint32_t m) { (void)n; (void)m; return 0; }
i2c_dev_t i2c_init(const i2c_config_t *c) { g_i2c = *c; return 1; }
timer_t timer_init(const timer_config_t *c) { tcfg[n_t] = *c; return n_t++; }
void timer_start(const timer_t t, uint32_t us, bool r) { (void)r; tarmed[t] = 1; tdue[t] = now_us + us; }

/* ---- cầu nối ---- */
void bridge_set_attr(int i, float v) { attrs[i] = v; }
uint32_t bridge_now_us(void) { return now_us; }
void bridge_advance(uint32_t us)
{
  now_us += us;
  for (uint32_t i = 0; i < n_t; i++)
    if (tarmed[i] && (int32_t)(now_us - tdue[i]) >= 0) { tarmed[i] = 0; tcfg[i].callback(tcfg[i].user_data); }
}
uint32_t bridge_addr(void) { return g_i2c.address; }
int bridge_connect(uint32_t a, int read) { return g_i2c.connect(g_i2c.user_data, a, read); }
uint8_t bridge_read(void) { return g_i2c.read(g_i2c.user_data); }
int bridge_write(uint8_t b) { return g_i2c.write(g_i2c.user_data, b); }
void bridge_disconnect(void) { g_i2c.disconnect(g_i2c.user_data); }
