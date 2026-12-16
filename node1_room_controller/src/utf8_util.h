/* Tiện ích UTF-8 thuần (không Arduino) để unit test được trên máy tính. */
#pragma once
#include <stdint.h>
#include <string.h>

/* V13: chuỗi bị vsnprintf cắt cụt có thể dừng giữa một ký tự tiếng Việt nhiều byte.
 * Bỏ ký tự cuối nếu nó không đủ byte, để không gửi UTF-8 hỏng lên CoreIOT / N06. */
static inline void utf8_trim_tail(char *s)
{
  size_t len = strlen(s);
  if (!len) return;
  size_t i = len - 1;                     /* lùi về byte đầu của ký tự cuối */
  while (i > 0 && ((uint8_t)s[i] & 0xC0) == 0x80) i--;
  uint8_t lead = (uint8_t)s[i];
  size_t need = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 1;
  if (len - i < need) s[i] = 0;           /* ký tự cuối bị cắt dở -> bỏ hẳn */
}
