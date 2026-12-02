#include "fmt.h"

typedef struct
{
  char *buf;
  size_t size;
  size_t len;
} sink_t;

static void put(sink_t *s, char c)
{
  if (s->len + 1u < s->size)
    s->buf[s->len] = c;
  s->len++;
}

static void put_padded(sink_t *s, const char *str, size_t n, unsigned width, bool left, char pad)
{
  if (!left && pad == '0' && n > 0u && str[0] == '-')
  {
    put(s, '-');
    str++;
    n--;
    if (width > 0u)
      width--;
  }
  size_t fill = width > n ? width - n : 0u;
  if (!left)
    while (fill-- > 0u)
      put(s, pad);
  while (n-- > 0u)
    put(s, *str++);
  if (left)
    while (fill-- > 0u)
      put(s, ' ');
}

static size_t utoa_base(unsigned long v, unsigned base, bool upper, char *out)
{
  const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
  char tmp[24];
  size_t n = 0;
  do
  {
    tmp[n++] = digits[v % base];
    v /= base;
  } while (v != 0u);
  for (size_t i = 0; i < n; i++)
    out[i] = tmp[n - 1u - i];
  return n;
}

size_t fmt_vbuf(char *buf, size_t size, const char *fmt, va_list ap)
{
  sink_t s = { buf, size, 0 };
  while (*fmt != '\0')
  {
    if (*fmt != '%')
    {
      put(&s, *fmt++);
      continue;
    }
    fmt++;
    bool left = false;
    char pad = ' ';
    for (;; fmt++)
    {
      if (*fmt == '-')
        left = true;
      else if (*fmt == '0')
        pad = '0';
      else
        break;
    }
    unsigned width = 0;
    while (*fmt >= '0' && *fmt <= '9')
      width = width * 10u + (unsigned)(*fmt++ - '0');
    int lng = 0;
    while (*fmt == 'l' || *fmt == 'h')
    {
      if (*fmt == 'l')
        lng = 1;
      fmt++;
    }
    char num[24];
    size_t n = 0;
    char conv = *fmt;
    if (conv == '\0')
      break;
    fmt++;
    switch (conv)
    {
      case 'd':
      case 'i':
      {
        long v = lng ? va_arg(ap, long) : (long)va_arg(ap, int);
        unsigned long u = v < 0 ? 0ul - (unsigned long)v : (unsigned long)v;
        if (v < 0)
          num[n++] = '-';
        n += utoa_base(u, 10, false, &num[n]);
        put_padded(&s, num, n, width, left, pad);
        break;
      }
      case 'u':
      case 'x':
      case 'X':
      {
        unsigned long u = lng ? va_arg(ap, unsigned long) : (unsigned long)va_arg(ap, unsigned);
        n = utoa_base(u, conv == 'u' ? 10u : 16u, conv == 'X', num);
        put_padded(&s, num, n, width, left, pad);
        break;
      }
      case 'c':
        num[0] = (char)va_arg(ap, int);
        put_padded(&s, num, 1, width, left, ' ');
        break;
      case 's':
      {
        const char *str = va_arg(ap, const char *);
        if (str == 0)
          str = "(null)";
        size_t len = 0;
        while (str[len] != '\0')
          len++;
        put_padded(&s, str, len, width, left, ' ');
        break;
      }
      default:
        put(&s, conv);
        break;
    }
  }
  if (size > 0u)
    buf[s.len < size ? s.len : size - 1u] = '\0';
  return s.len;
}

size_t fmt_buf(char *buf, size_t size, const char *fmt, ...)
{
  va_list ap;
  va_start(ap, fmt);
  size_t n = fmt_vbuf(buf, size, fmt, ap);
  va_end(ap);
  return n;
}

bool fmt_parse_i32(const char *s, int32_t *out)
{
  if (s == 0 || *s == '\0')
    return false;
  bool neg = false;
  if (*s == '-' || *s == '+')
  {
    neg = *s == '-';
    s++;
  }
  if (*s == '\0')
    return false;
  int64_t v = 0;
  for (; *s != '\0'; s++)
  {
    if (*s < '0' || *s > '9')
      return false;
    v = v * 10 + (*s - '0');
    if (v > (int64_t)INT32_MAX + 1)
      return false;
  }
  if (neg)
    v = -v;
  if (v > INT32_MAX || v < INT32_MIN)
    return false;
  *out = (int32_t)v;
  return true;
}

size_t fmt_split(char *line, char **argv, size_t max_args)
{
  size_t argc = 0;
  char *p = line;
  while (*p != '\0' && argc < max_args)
  {
    while (*p == ' ' || *p == '\t')
      *p++ = '\0';
    if (*p == '\0')
      break;
    argv[argc++] = p;
    while (*p != '\0' && *p != ' ' && *p != '\t')
      p++;
  }
  return argc;
}
