#ifndef FMT_H
#define FMT_H

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

size_t fmt_vbuf(char *buf, size_t size, const char *fmt, va_list ap);
size_t fmt_buf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
bool fmt_parse_i32(const char *s, int32_t *out);
size_t fmt_split(char *line, char **argv, size_t max_args);

#endif
