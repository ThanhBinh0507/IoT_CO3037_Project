/* Arduino giả tối thiểu để chạy thư viện DHT20 thật với custom chip Wokwi trên máy tính */
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cmath>
extern uint32_t g_now_us;
void sim_advance_us(uint32_t us);
inline uint32_t millis() { return g_now_us / 1000; }
inline void delay(uint32_t ms) { sim_advance_us(ms * 1000); }
inline void yield() { sim_advance_us(100); }
