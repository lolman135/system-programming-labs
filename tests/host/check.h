#ifndef CHECK_H
#define CHECK_H

#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>

extern unsigned check_count;

#define CHECK(cond)                                                                                                   \
  do                                                                                                                  \
  {                                                                                                                   \
    check_count++;                                                                                                    \
    assert(cond);                                                                                                     \
  } while (0)

#define CHECK_EQ(actual, expected)                                                                                    \
  do                                                                                                                  \
  {                                                                                                                   \
    long long a_ = (long long)(actual);                                                                               \
    long long e_ = (long long)(expected);                                                                             \
    check_count++;                                                                                                    \
    if (a_ != e_)                                                                                                     \
      fprintf(stderr, "%s:%d: %s = %lld (0x%llX), expected %lld (0x%llX)\n", __FILE__, __LINE__, #actual, a_,        \
              (unsigned long long)a_, e_, (unsigned long long)e_);                                                    \
    assert(a_ == e_);                                                                                                 \
  } while (0)

#define CHECK_NEAR(actual, expected, tol)                                                                             \
  do                                                                                                                  \
  {                                                                                                                   \
    double a_ = (double)(actual);                                                                                     \
    double e_ = (double)(expected);                                                                                   \
    double d_ = a_ > e_ ? a_ - e_ : e_ - a_;                                                                          \
    check_count++;                                                                                                    \
    if (d_ > (double)(tol))                                                                                           \
      fprintf(stderr, "%s:%d: %s = %.6f, expected %.6f +- %.6f\n", __FILE__, __LINE__, #actual, a_, e_, (double)(tol)); \
    assert(d_ <= (double)(tol));                                                                                      \
  } while (0)

#define CHECK_STR(actual, expected)                                                                                   \
  do                                                                                                                  \
  {                                                                                                                   \
    const char *a_ = (actual);                                                                                        \
    const char *e_ = (expected);                                                                                      \
    check_count++;                                                                                                    \
    if (strcmp(a_, e_) != 0)                                                                                          \
      fprintf(stderr, "%s:%d: %s = \"%s\", expected \"%s\"\n", __FILE__, __LINE__, #actual, a_, e_);                 \
    assert(strcmp(a_, e_) == 0);                                                                                      \
  } while (0)

#define CHECK_MEM(actual, expected, len)                                                                              \
  do                                                                                                                  \
  {                                                                                                                   \
    check_count++;                                                                                                    \
    assert(memcmp((actual), (expected), (len)) == 0);                                                                 \
  } while (0)

#define RUN(fn)                                                                                                       \
  do                                                                                                                  \
  {                                                                                                                   \
    unsigned before_ = check_count;                                                                                   \
    fn();                                                                                                             \
    printf("  ok  %-44s %4u checks\n", #fn, check_count - before_);                                                  \
  } while (0)

void suite_status(void);
void suite_fmt(void);
void suite_fixmath(void);
void suite_ldr(void);
void suite_servo(void);
void suite_sd_util(void);
void suite_sd_proto(void);
void suite_ssd1306(void);
void suite_perf(void);
void suite_track(void);
void suite_journal(void);

#endif
