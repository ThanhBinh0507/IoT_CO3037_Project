/*
 * Unit test cho utf8_trim_tail (V13):
 *   g++ -std=c++17 -I../node1_room_controller/src utf8_util_test.cpp -o utf8_util_test && ./utf8_util_test
 */
#include <cstdio>
#include <cstring>
#include "utf8_util.h"

static int fails = 0;
static bool valid_utf8(const char *s)
{
  const unsigned char *p = (const unsigned char *)s;
  while (*p) {
    int n = *p < 0x80 ? 1 : (*p >> 5) == 6 ? 2 : (*p >> 4) == 14 ? 3 : (*p >> 3) == 30 ? 4 : 0;
    if (!n) return false;
    for (int k = 1; k < n; k++) if ((p[k] & 0xC0) != 0x80) return false;
    p += n;
  }
  return true;
}

int main()
{
  const char *src = "WATCHDOG: light treo khi giữ bus I2C -> khởi động lại chip";
  int bad_before = 0, bad_after = 0;
  for (size_t cap = 2; cap <= strlen(src) + 1; cap++) {
    char buf[128];
    snprintf(buf, cap, "%s", src);
    if (!valid_utf8(buf)) bad_before++;
    utf8_trim_tail(buf);
    if (!valid_utf8(buf)) { bad_after++; printf("  FAIL cap=%zu\n", cap); }
    if (strncmp(buf, src, strlen(buf)) != 0) { fails++; printf("  FAIL prefix cap=%zu\n", cap); }
  }
  printf("cắt ở mọi độ dài: %d lần hỏng UTF-8 trước khi sửa, %d sau khi sửa\n", bad_before, bad_after);
  fails += bad_after;
  char ascii[] = "abc";
  utf8_trim_tail(ascii);
  if (strcmp(ascii, "abc")) { fails++; puts("  FAIL ascii giữ nguyên"); }
  char full[] = "khởi";
  utf8_trim_tail(full);
  if (strcmp(full, "khởi")) { fails++; puts("  FAIL chuỗi đủ ký tự giữ nguyên"); }
  printf(fails ? "\n%d check(s) FAILED\n" : "\nAll tests passed\n", fails);
  return fails != 0;
}
