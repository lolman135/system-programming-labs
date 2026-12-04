#include "check.h"

unsigned check_count;

int main(void)
{
  printf("host tests\n");
  suite_status();
  suite_fmt();
  suite_fixmath();
  suite_ldr();
  suite_servo();
  suite_sd_util();
  suite_sd_proto();
  suite_ssd1306();
  suite_perf();
  suite_track();
  suite_journal();
  printf("ALL PASSED: %u checks\n", check_count);
  return 0;
}
