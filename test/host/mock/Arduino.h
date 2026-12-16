/*
 * Arduino/FreeRTOS giả lập tối thiểu để biên dịch app.cpp trên máy tính.
 * Chỉ đủ cho những gì app.cpp dùng; KHÔNG phải mô phỏng đầy đủ ESP32.
 * Đồng hồ millis() do test điều khiển (mock_ms).
 */
#pragma once
#include <cstdint>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <cmath>
#include <string>
#include <deque>
#include <vector>

/* ---------- Đồng hồ ---------- */
extern uint32_t mock_ms;
inline uint32_t millis() { return mock_ms; }

template <typename A, typename B> inline auto min(A a, B b) -> decltype(a < b ? a : b) { return a < b ? a : b; }
template <typename A, typename B> inline auto max(A a, B b) -> decltype(a > b ? a : b) { return a > b ? a : b; }
template <typename T, typename L, typename H> inline T constrain(T x, L lo, H hi) { return x < lo ? (T)lo : x > hi ? (T)hi : x; }

/* ---------- String (đủ dùng) ---------- */
class String {
public:
  String() {}
  String(const char *s) : s_(s ? s : "") {}
  String(const std::string &s) : s_(s) {}
  String &operator=(const char *s) { s_ = s ? s : ""; return *this; }
  const char *c_str() const { return s_.c_str(); }
  size_t length() const { return s_.size(); }
  bool operator==(const char *o) const { return s_ == o; }
  bool operator!=(const char *o) const { return s_ != o; }
  String &operator+=(char c) { s_ += c; return *this; }
private:
  std::string s_;
};

/* ---------- Serial: ghi lại toàn bộ output để test kiểm tra ---------- */
struct MockSerial {
  std::string out;
  int printf(const char *fmt, ...) {
    char b[512];
    va_list ap; va_start(ap, fmt); int n = vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    out += b;
    return n;
  }
  void println(const char *s = "") { out += s; out += "\n"; }
  void print(const char *s) { out += s; }
};
extern MockSerial Serial;

/* ---------- FreeRTOS giả ---------- */
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
extern int mock_lock_depth;
#define portENTER_CRITICAL(m) (void)(m), mock_lock_depth++
#define portEXIT_CRITICAL(m)  (void)(m), mock_lock_depth--
#define RTC_NOINIT_ATTR
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(x) (x)
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);

struct MockQueue { size_t item, cap; std::deque<std::vector<uint8_t>> q; };
typedef MockQueue *QueueHandle_t;
inline QueueHandle_t xQueueCreate(size_t cap, size_t item) { return new MockQueue{item, cap, {}}; }
inline int xQueueSend(QueueHandle_t q, const void *p, int) {
  if (q->q.size() >= q->cap) return pdFALSE;
  const uint8_t *b = (const uint8_t *)p; q->q.emplace_back(b, b + q->item); return pdTRUE;
}
inline int xQueueReceive(QueueHandle_t q, void *p, int) {
  if (q->q.empty()) return pdFALSE;
  memcpy(p, q->q.front().data(), q->item); q->q.pop_front(); return pdTRUE;
}

typedef int *SemaphoreHandle_t;
inline SemaphoreHandle_t xSemaphoreCreateMutex() { return new int(0); }
inline int xSemaphoreTake(SemaphoreHandle_t s, int) { if (*s) return pdFALSE; *s = 1; return pdTRUE; }
inline int xSemaphoreGive(SemaphoreHandle_t s) { *s = 0; return pdTRUE; }
inline TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t) { return nullptr; }
