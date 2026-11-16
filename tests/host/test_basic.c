#include <limits.h>
#include <stdarg.h>
#include "check.h"
#include "fmt.h"
#include "hw_status.h"

static size_t vb(char *buf, size_t size, const char *f, ...)
{
  va_list ap;
  va_start(ap, f);
  size_t n = fmt_vbuf(buf, size, f, ap);
  va_end(ap);
  return n;
}

static void status_strings(void)
{
  CHECK_STR(hw_status_str(HW_OK), "OK");
  CHECK_STR(hw_status_str(HW_NACK), "NACK");
  CHECK_STR(hw_status_str(HW_TIMEOUT), "TIMEOUT");
  CHECK_STR(hw_status_str(HW_ERROR), "ERROR");
  CHECK_STR(hw_status_str(HW_EINVAL), "EINVAL");
  CHECK_STR(hw_status_str(HW_EID), "EID");
  CHECK_STR(hw_status_str(HW_ERANGE), "ERANGE");
  CHECK_STR(hw_status_str(HW_EVERIFY), "EVERIFY");
  CHECK_STR(hw_status_str((hw_status_t)99), "UNKNOWN");
}

void suite_status(void)
{
  RUN(status_strings);
}

static void fmt_integers(void)
{
  char b[64];
  CHECK_EQ(fmt_buf(b, sizeof b, "%d|%i|%u", -42, 7, 4000000000u), 16);
  CHECK_STR(b, "-42|7|4000000000");
  fmt_buf(b, sizeof b, "%ld %lu", LONG_MIN, ULONG_MAX);
  CHECK_STR(b, "-9223372036854775808 18446744073709551615");
  fmt_buf(b, sizeof b, "%x %X %02X %08lX", 255u, 0xBEEFu, 5u, 0xC0FF8000ul);
  CHECK_STR(b, "ff BEEF 05 C0FF8000");
  fmt_buf(b, sizeof b, "%05d|%5d|%-5d|", -42, 42, 42);
  CHECK_STR(b, "-0042|   42|42   |");
  fmt_buf(b, sizeof b, "%hu %d", (unsigned short)65535, 0);
  CHECK_STR(b, "65535 0");
}

static void fmt_text(void)
{
  char b[64];
  fmt_buf(b, sizeof b, "[%s][%-6s][%6s][%c][%3c]", "ab", "ldr", "sd", 'Z', 'q');
  CHECK_STR(b, "[ab][ldr   ][    sd][Z][  q]");
  vb(b, sizeof b, "%s", (const char *)NULL);
  CHECK_STR(b, "(null)");
  fmt_buf(b, sizeof b, "100%%");
  CHECK_STR(b, "100%");
  vb(b, sizeof b, "a%qb");
  CHECK_STR(b, "aqb");
  vb(b, sizeof b, "tail%");
  CHECK_STR(b, "tail");
}

static void fmt_truncation(void)
{
  char b[8];
  memset(b, 'x', sizeof b);
  CHECK_EQ(fmt_buf(b, 4, "abcdef"), 6);
  CHECK_STR(b, "abc");
  CHECK_EQ(b[4], 'x');
  CHECK_EQ(fmt_buf(b, 0, "abc"), 3);
  CHECK_EQ(b[0], 'a');
  CHECK_EQ(fmt_buf(b, 1, "%d", 12345), 5);
  CHECK_STR(b, "");
}

static void parse_i32(void)
{
  int32_t v = 0;
  CHECK(fmt_parse_i32("123", &v) && v == 123);
  CHECK(fmt_parse_i32("-45", &v) && v == -45);
  CHECK(fmt_parse_i32("+7", &v) && v == 7);
  CHECK(fmt_parse_i32("2147483647", &v) && v == INT32_MAX);
  CHECK(fmt_parse_i32("-2147483648", &v) && v == INT32_MIN);
  v = 99;
  CHECK(!fmt_parse_i32("2147483648", &v));
  CHECK(!fmt_parse_i32("99999999999", &v));
  CHECK(!fmt_parse_i32("", &v));
  CHECK(!fmt_parse_i32("-", &v));
  CHECK(!fmt_parse_i32("12a", &v));
  CHECK(!fmt_parse_i32(" 1", &v));
  CHECK(!fmt_parse_i32(NULL, &v));
  CHECK_EQ(v, 99);
}

static void split(void)
{
  char line[] = "  set\taz  90 ";
  char *argv[4];
  CHECK_EQ(fmt_split(line, argv, 4), 3);
  CHECK_STR(argv[0], "set");
  CHECK_STR(argv[1], "az");
  CHECK_STR(argv[2], "90");
  char many[] = "a b c d e";
  CHECK_EQ(fmt_split(many, argv, 2), 2);
  CHECK_STR(argv[0], "a");
  CHECK_STR(argv[1], "b c d e");
  char empty[] = "   ";
  CHECK_EQ(fmt_split(empty, argv, 4), 0);
}

void suite_fmt(void)
{
  RUN(fmt_integers);
  RUN(fmt_text);
  RUN(fmt_truncation);
  RUN(parse_i32);
  RUN(split);
}
