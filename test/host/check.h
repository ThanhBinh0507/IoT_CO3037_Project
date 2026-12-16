/*
 * Khung test tối giản dùng chung cho các test C++ chạy trên máy tính.
 *
 *   CHECK(cond, msg)        bất biến phải đúng; sai -> FAIL, test trả mã lỗi 1
 *   KNOWN(cond, id, msg)    hành vi ĐÚNG mong muốn nhưng firmware hiện tại chưa đạt
 *                           (lỗ hổng đã ghi trong docs/security-review.md, mã id).
 *                           Sai -> KNOWN-ISSUE (không làm đỏ bộ test).
 *                           Đúng -> FIXED?: lỗ hổng có vẻ đã được sửa, hãy đổi KNOWN thành CHECK.
 */
#pragma once
#include <cstdio>

static int g_pass = 0, g_fail = 0, g_known = 0, g_xpass = 0;

#define CHECK(cond, msg) do { if (cond) g_pass++; else { \
  printf("  FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); g_fail++; } } while (0)

#define KNOWN(cond, id, msg) do { if (cond) { \
  printf("  FIXED? [%s] %s -> đổi KNOWN thành CHECK\n", id, msg); g_xpass++; } \
  else { printf("  KNOWN-ISSUE [%s] %s\n", id, msg); g_known++; } } while (0)

#define SECTION(name) puts(name)

static inline int check_summary(const char *suite)
{
  printf("RESULT %s pass=%d fail=%d known=%d fixed=%d\n", suite, g_pass, g_fail, g_known, g_xpass);
  return g_fail ? 1 : 0;
}
