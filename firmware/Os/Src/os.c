#include "os.h"

#include <inttypes.h>
#include <string.h>
#include "FreeRTOS.h"
#include "app_ctx.h"
#include "fmt.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"

#define OS_LOCK_MS 200u
#define OS_LOG_QUEUE 4u
#define OS_TASKS_MAX 7u
#define OS_PING_N 100u
#define OS_TICK_SAMPLE 64u
#define OS_RT_SHIFT 4u

#define OS_PRIO_BUTTON 5u
#define OS_PRIO_SENSE 4u
#define OS_PRIO_CLI 3u
#define OS_PRIO_OLED 2u
#define OS_PRIO_STREAM 2u
#define OS_PRIO_JOURNAL 1u

#ifndef OS_STACK_BUTTON
#define OS_STACK_BUTTON 160u
#endif
#ifndef OS_STACK_SENSE
#define OS_STACK_SENSE 160u
#endif
#ifndef OS_STACK_CLI
#define OS_STACK_CLI 320u
#endif
#ifndef OS_STACK_OLED
#define OS_STACK_OLED 160u
#endif
#ifndef OS_STACK_STREAM
#define OS_STACK_STREAM 160u
#endif
#ifndef OS_STACK_JOURNAL
#define OS_STACK_JOURNAL 192u
#endif

#ifdef OS_SPI_BINSEM
#define OS_SPI_LOCK_NAME "binsem"
#else
#define OS_SPI_LOCK_NAME "mutex"
#endif

void xPortSysTickHandler(void);

typedef struct
{
  uint32_t req;
  uint32_t arg;
} os_req_t;

typedef struct
{
  const char *name;
  TaskFunction_t fn;
  uint16_t words;
  UBaseType_t prio;
  TaskHandle_t *handle;
} os_task_t;

static const app_hw_t *raw;
static app_hw_t hw;
static bus_i2c_t i2c;
static bus_spi_t spi;
static hw_adc_t adc;
static hw_time_t tim;
static hw_console_t con;
static hw_board_t board;
static app_ctx_t *C;

static SemaphoreHandle_t lock_i2c;
static SemaphoreHandle_t lock_spi;
static SemaphoreHandle_t lock_adc;
static SemaphoreHandle_t lock_uart;
static TaskHandle_t spi_holder;
static QueueHandle_t q_log;

static TaskHandle_t h_button;
static TaskHandle_t h_sense;
static TaskHandle_t h_cli;
static TaskHandle_t h_oled;
static TaskHandle_t h_stream;
static TaskHandle_t h_journal;
static TaskHandle_t h_idle;

static uint32_t rt_total;
static uint32_t rt_frac;
static uint32_t rt_last;
static uint32_t idle_acc;
static uint32_t idle_in;
static bool in_idle;
static uint32_t win_ticks;
static uint32_t win_start;
static uint32_t win_idle;
static uint32_t tick_count;
static volatile bool ping_armed;
static volatile uint32_t ping_t0;
static perf_stat_t st_tick;
static perf_stat_t st_ping;
static perf_stat_t st_spi_wait;
static uint32_t q_full;
static uint32_t lock_timeouts;
static uint32_t snap_total;
static uint32_t snap_run[OS_TASKS_MAX];

static void t_button(void *arg);
static void t_sense(void *arg);
static void t_cli(void *arg);
static void t_oled(void *arg);
static void t_stream(void *arg);
static void t_journal(void *arg);

static const os_task_t tasks[] = {
  { "cli", t_cli, OS_STACK_CLI, OS_PRIO_CLI, &h_cli },
  { "button", t_button, OS_STACK_BUTTON, OS_PRIO_BUTTON, &h_button },
  { "sense", t_sense, OS_STACK_SENSE, OS_PRIO_SENSE, &h_sense },
  { "oled", t_oled, OS_STACK_OLED, OS_PRIO_OLED, &h_oled },
  { "stream", t_stream, OS_STACK_STREAM, OS_PRIO_STREAM, &h_stream },
  { "journal", t_journal, OS_STACK_JOURNAL, OS_PRIO_JOURNAL, &h_journal },
};

static uint32_t cyc(void)
{
  return raw->time->now_cyc(raw->time->ctx);
}

static void fatal(const char *what, const char *name)
{
  taskDISABLE_INTERRUPTS();
  char buf[64];
  size_t n = fmt_buf(buf, sizeof buf, "FATAL %s %s\r\n", what, name);
  raw->con->write(raw->con->ctx, buf, n < sizeof buf ? n : sizeof buf - 1u);
  for (;;)
  {
  }
}

void os_assert_failed(int line)
{
  char num[12];
  (void)fmt_buf(num, sizeof num, "%d", line);
  fatal("assert line", num);
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
  (void)task;
  fatal("stack overflow in", name);
}

void vApplicationMallocFailedHook(void)
{
  fatal("malloc failed", pcTaskGetName(NULL));
}

uint32_t os_run_time(void)
{
  uint32_t now = cyc();
  if ((int32_t)(now - rt_last) <= 0)
    return rt_total;
  rt_frac += now - rt_last;
  rt_last = now;
  rt_total += rt_frac >> OS_RT_SHIFT;
  rt_frac &= (1u << OS_RT_SHIFT) - 1u;
  return rt_total;
}

void os_trace_switch(void)
{
  uint32_t now = rt_total;
  if (in_idle)
    idle_acc += now - idle_in;
  in_idle = h_idle != NULL && xTaskGetCurrentTaskHandle() == h_idle;
  idle_in = now;
}

void vApplicationTickHook(void)
{
  if (C == NULL || ++win_ticks < configTICK_RATE_HZ)
    return;
  win_ticks = 0;
  uint32_t now = os_run_time();
  uint32_t idle = idle_acc + (in_idle ? now - idle_in : 0u);
  uint32_t win = now - win_start;
  uint32_t idle_d = idle - win_idle;
  app_load_window(C, win > idle_d ? win - idle_d : 0u, win);
  win_start = now;
  win_idle = idle;
}

void os_tick(void)
{
  if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    return;
  if (++tick_count % OS_TICK_SAMPLE != 0u)
  {
    xPortSysTickHandler();
    return;
  }
  uint32_t t0 = cyc();
  xPortSysTickHandler();
  perf_add(&st_tick, cyc() - t0);
}

static void notify_isr(TaskHandle_t h)
{
  if (h == NULL || xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED)
    return;
  BaseType_t woken = pdFALSE;
  vTaskNotifyGiveFromISR(h, &woken);
  portYIELD_FROM_ISR(woken);
}

void os_button_isr(void)
{
  notify_isr(h_button);
}

void os_uart_isr(void)
{
  notify_isr(h_cli);
}

static TickType_t ticks(uint32_t ms)
{
  if (ms == APP_WAIT_FOREVER)
    return portMAX_DELAY;
  return ms == 0u ? 0u : pdMS_TO_TICKS(ms) + 1u;
}

static bool take(SemaphoreHandle_t m)
{
  if (xSemaphoreTake(m, pdMS_TO_TICKS(OS_LOCK_MS)) == pdTRUE)
    return true;
  lock_timeouts++;
  return false;
}

static hw_status_t w_probe(void *ctx, uint8_t addr7)
{
  (void)ctx;
  if (!take(lock_i2c))
    return HW_TIMEOUT;
  hw_status_t st = raw->i2c->probe(raw->i2c->ctx, addr7);
  xSemaphoreGive(lock_i2c);
  return st;
}

static hw_status_t w_write_reg(void *ctx, uint8_t addr7, uint8_t reg, const uint8_t *data, size_t len)
{
  (void)ctx;
  if (!take(lock_i2c))
    return HW_TIMEOUT;
  hw_status_t st = raw->i2c->write_reg(raw->i2c->ctx, addr7, reg, data, len);
  xSemaphoreGive(lock_i2c);
  return st;
}

static hw_status_t w_read(void *ctx, uint8_t addr7, uint8_t *data, size_t len)
{
  (void)ctx;
  if (!take(lock_i2c))
    return HW_TIMEOUT;
  hw_status_t st = raw->i2c->read(raw->i2c->ctx, addr7, data, len);
  xSemaphoreGive(lock_i2c);
  return st;
}

static hw_status_t w_adc(void *ctx, uint8_t index, uint16_t *value)
{
  (void)ctx;
  if (!take(lock_adc))
    return HW_TIMEOUT;
  hw_status_t st = raw->adc->read(raw->adc->ctx, index, value);
  xSemaphoreGive(lock_adc);
  return st;
}

static void w_write(void *ctx, const char *s, size_t len)
{
  (void)ctx;
  if (!take(lock_uart))
    return;
  raw->con->write(raw->con->ctx, s, len);
  xSemaphoreGive(lock_uart);
}

static bool spi_enter(void)
{
  TaskHandle_t me = xTaskGetCurrentTaskHandle();
  if (spi_holder == me)
    return false;
  uint32_t t0 = cyc();
  (void)xSemaphoreTake(lock_spi, portMAX_DELAY);
  spi_holder = me;
  uint32_t waited = cyc() - t0;
  taskENTER_CRITICAL();
  perf_add(&st_spi_wait, waited);
  taskEXIT_CRITICAL();
  return true;
}

static void spi_leave(void)
{
  spi_holder = NULL;
  xSemaphoreGive(lock_spi);
}

static hw_status_t w_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
  (void)ctx;
  bool took = spi_enter();
  hw_status_t st = raw->spi->xfer(raw->spi->ctx, tx, rx, len);
  if (took)
    spi_leave();
  return st;
}

static void w_select(void *ctx, bool active)
{
  (void)ctx;
  if (active)
    (void)spi_enter();
  raw->spi->select(raw->spi->ctx, active);
  if (!active && spi_holder == xTaskGetCurrentTaskHandle())
    spi_leave();
}

static uint32_t w_clock(void *ctx, uint32_t max_hz)
{
  (void)ctx;
  bool took = spi_enter();
  uint32_t hz = raw->spi->set_clock(raw->spi->ctx, max_hz);
  if (took)
    spi_leave();
  return hz;
}

static void w_delay(void *ctx, uint32_t ms)
{
  (void)ctx;
  vTaskDelay(pdMS_TO_TICKS(ms) + 1u);
}

static uint32_t w_counter(void *ctx, hw_counter_t id)
{
  (void)ctx;
  if (id == HW_CNT_HEAP_USED)
    return (uint32_t)(configTOTAL_HEAP_SIZE - xPortGetMinimumEverFreeHeapSize());
  return raw->board->counter(raw->board->ctx, id);
}

static bool notify(TaskHandle_t h)
{
  if (h == NULL)
    return false;
  xTaskNotifyGive(h);
  return true;
}

static bool os_post(void *ctx, app_req_t req, uint32_t arg)
{
  (void)ctx;
  if (req == APP_REQ_OLED)
    return notify(h_oled);
  if (req == APP_REQ_STREAM)
    return notify(h_stream);
  os_req_t r = { req, arg };
  if (xQueueSend(q_log, &r, 0) == pdTRUE)
    return true;
  q_full++;
  return false;
}

static void run(st_id_t id, bool (*fn)(app_ctx_t *c))
{
  uint32_t t0 = app_cyc(C);
  if (fn(C))
    app_stat(C, id, app_cyc(C) - t0);
}

static void t_button(void *arg)
{
  (void)arg;
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    uint32_t now = app_cyc(C);
    if (ping_armed)
    {
      perf_add(&st_ping, now - ping_t0);
      ping_armed = false;
    }
    for (;;)
    {
      uint32_t t0 = app_cyc(C);
      if (!app_button_step(C))
        break;
      app_stat(C, ST_BUTTON, app_cyc(C) - t0);
    }
  }
}

static void t_sense(void *arg)
{
  (void)arg;
  TickType_t last = xTaskGetTickCount();
  for (;;)
  {
    TickType_t period = pdMS_TO_TICKS(C->per_sense);
    if (period == 0u)
      period = 1u;
    if (xTaskDelayUntil(&last, period) == pdFALSE)
    {
      last = xTaskGetTickCount();
      (void)xTaskDelayUntil(&last, period);
    }
    uint32_t t0 = app_cyc(C);
    app_sense_step(C);
    app_stat(C, ST_SENSE, app_cyc(C) - t0);
  }
}

static void t_oled(void *arg)
{
  (void)arg;
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, ticks(app_oled_wait_ms(C)));
    run(ST_OLED, app_oled_step);
    run(ST_RETRY, app_oled_retry);
  }
}

static void t_stream(void *arg)
{
  (void)arg;
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, ticks(app_stream_wait_ms(C)));
    run(ST_STREAM, app_stream_step);
  }
}

static void t_journal(void *arg)
{
  (void)arg;
  for (;;)
  {
    os_req_t r;
    if (xQueueReceive(q_log, &r, ticks(app_log_wait_ms(C))) == pdTRUE && r.req == APP_REQ_FILL)
      app_log_fill(C, r.arg);
    run(ST_LOG, app_log_step);
    run(ST_RETRY, app_sd_retry);
  }
}

static bool os_command(void *ctx, int argc, char **argv);

static const app_os_t os_api = {
  .ctx = NULL,
  .post = os_post,
  .command = os_command,
};

static void create(const os_task_t *t)
{
  if (xTaskCreate(t->fn, t->name, t->words, NULL, t->prio, t->handle) != pdPASS)
    fatal("task create failed", t->name);
}

static void t_cli(void *arg)
{
  (void)arg;
  app_init(&hw, &os_api);
  C = app_ctx();
  h_idle = xTaskGetIdleTaskHandle();
  taskENTER_CRITICAL();
  win_start = os_run_time();
  taskEXIT_CRITICAL();
  for (size_t i = 1; i < sizeof tasks / sizeof tasks[0]; i++)
    create(&tasks[i]);
  for (;;)
  {
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    run(ST_CLI, app_cli_step);
  }
}

static uint32_t rt_us(const app_ctx_t *c, uint32_t rt)
{
  return (uint32_t)(((uint64_t)rt << OS_RT_SHIFT) / c->hw->time->cyc_per_us);
}

static void task_row(app_ctx_t *c, TaskHandle_t h, uint32_t words, uint32_t slot, uint32_t span, bool reset)
{
  uint32_t run = ulTaskGetRunTimeCounter(h);
  if (reset)
  {
    snap_run[slot] = run;
    return;
  }
  run -= snap_run[slot];
  uint32_t run_us = rt_us(c, run);
  uint32_t pm = span > 0u ? (uint32_t)((uint64_t)run * 1000u / span) : 0u;
  app_out(c, "TASK name=%s prio=%u run_us=%" PRIu32 " load_pm=%" PRIu32 " stack_words=%" PRIu32 " stack_free_min_words=%u\r\n",
          pcTaskGetName(h), (unsigned)uxTaskPriorityGet(h), run_us, pm, words, (unsigned)uxTaskGetStackHighWaterMark(h));
}

static void cmd_tasks(app_ctx_t *c, bool reset)
{
  taskENTER_CRITICAL();
  uint32_t now = os_run_time();
  taskEXIT_CRITICAL();
  uint32_t span = now - snap_total;
  size_t n = sizeof tasks / sizeof tasks[0];
  if (reset)
    snap_total = now;
  else
    app_out(c, "TASKS BEGIN t_ms=%" PRIu32 " n=%u span_us=%" PRIu32 "\r\n", app_now(c), (unsigned)(n + 1u),
            rt_us(c, span));
  for (size_t i = 0; i < n; i++)
    task_row(c, *tasks[i].handle, tasks[i].words, i, span, reset);
  task_row(c, h_idle, configMINIMAL_STACK_SIZE, n, span, reset);
  if (reset)
  {
    app_out(c, "OK tasks reset t_ms=%" PRIu32 "\r\n", app_now(c));
    return;
  }
  app_out(c, "HEAP free=%u min_ever_free=%u total=%u\r\n", (unsigned)xPortGetFreeHeapSize(),
          (unsigned)xPortGetMinimumEverFreeHeapSize(), (unsigned)configTOTAL_HEAP_SIZE);
  app_out(c, "TASKS END\r\n");
}

static void stat_kv(app_ctx_t *c, const char *name, const perf_stat_t *s)
{
  app_out(c, " %s_n=%" PRIu32 " %s_min=%" PRIu32 " %s_avg=%" PRIu32 " %s_max=%" PRIu32, name, s->n, name, s->min, name,
          perf_avg(s), name, s->max);
}

static void cmd_os(app_ctx_t *c)
{
  memset(&st_ping, 0, sizeof st_ping);
  for (unsigned i = 0; i < OS_PING_N; i++)
  {
    ping_t0 = app_cyc(c);
    ping_armed = true;
    xTaskNotifyGive(h_button);
  }
  app_out(c, "OS kernel=%s port=GCC/ARM_CM0 heap=heap_4 tick_hz=%u heap_total=%u spi_lock=%s tasks=%u\r\n",
          tskKERNEL_VERSION_NUMBER, (unsigned)configTICK_RATE_HZ, (unsigned)configTOTAL_HEAP_SIZE, OS_SPI_LOCK_NAME,
          (unsigned)uxTaskGetNumberOfTasks());
  perf_stat_t tick;
  perf_stat_t wait;
  taskENTER_CRITICAL();
  tick = st_tick;
  wait = st_spi_wait;
  taskEXIT_CRITICAL();
  app_out(c, "OS unit=cyc cyc_per_us=%" PRIu32, c->hw->time->cyc_per_us);
  stat_kv(c, "ctxsw", &st_ping);
  stat_kv(c, "tick", &tick);
  stat_kv(c, "spi_wait", &wait);
  app_out(c, " q_full=%" PRIu32 " lock_timeouts=%" PRIu32 "\r\n", q_full, lock_timeouts);
#ifdef OS_DIAG
  static volatile uint32_t dv = 48000u;
  uint32_t d0 = 0;
  uint32_t d1 = 0;
  uint32_t d2 = 0;
  for (unsigned i = 0; i < OS_PING_N; i++)
  {
    uint32_t t0 = cyc();
    uint32_t t1 = cyc();
    dv = dv / (dv / 1000u);
    uint32_t t2 = cyc();
    (void)os_run_time();
    d0 += t1 - t0;
    d1 += t2 - t1;
    d2 += cyc() - t2;
    dv = 48000u;
  }
  app_out(c, "DIAG pair=%" PRIu32 " div2=%" PRIu32 " run_time=%" PRIu32 "\r\n", d0 / OS_PING_N, d1 / OS_PING_N, d2 / OS_PING_N);
#endif
}

static void cmd_hog(app_ctx_t *c, int argc, char **argv)
{
  int32_t ms = 0;
  if (argc != 2 || !fmt_parse_i32(argv[1], &ms) || ms <= 0 || ms > 60000)
  {
    app_out(c, "ERR usage: hog <ms>\r\n");
    return;
  }
  uint32_t t0 = app_now(c);
  while (app_now(c) - t0 < (uint32_t)ms)
  {
  }
  app_out(c, "OK hog ms=%" PRId32 "\r\n", ms);
}

static bool os_command(void *ctx, int argc, char **argv)
{
  (void)ctx;
  const char *cmd = argv[0];
  if (strcmp(cmd, "help") == 0)
    app_out(C, "CMD tasks [reset] | os | hog <ms>\r\n");
  else if (strcmp(cmd, "tasks") == 0 && argc <= 2)
    cmd_tasks(C, argc == 2 && strcmp(argv[1], "reset") == 0);
  else if (strcmp(cmd, "os") == 0 && argc == 1)
    cmd_os(C);
  else if (strcmp(cmd, "hog") == 0)
    cmd_hog(C, argc, argv);
  else
    return false;
  return true;
}

void os_start(const app_hw_t *hw_raw)
{
  raw = hw_raw;
  i2c = *raw->i2c;
  i2c.probe = w_probe;
  i2c.write_reg = w_write_reg;
  i2c.read = w_read;
  spi = *raw->spi;
  spi.xfer = w_xfer;
  spi.select = w_select;
  spi.set_clock = w_clock;
  adc = *raw->adc;
  adc.read = w_adc;
  tim = *raw->time;
  tim.delay_ms = w_delay;
  con = *raw->con;
  con.write = w_write;
  board = *raw->board;
  board.counter = w_counter;
  hw = (app_hw_t){ .i2c = &i2c, .spi = &spi, .adc = &adc, .pwm = raw->pwm, .time = &tim, .con = &con, .board = &board };
  lock_i2c = xSemaphoreCreateMutex();
  lock_adc = xSemaphoreCreateMutex();
  lock_uart = xSemaphoreCreateMutex();
#ifdef OS_SPI_BINSEM
  lock_spi = xSemaphoreCreateBinary();
  if (lock_spi != NULL)
    xSemaphoreGive(lock_spi);
#else
  lock_spi = xSemaphoreCreateMutex();
#endif
  q_log = xQueueCreate(OS_LOG_QUEUE, sizeof(os_req_t));
  if (lock_i2c == NULL || lock_adc == NULL || lock_uart == NULL || lock_spi == NULL || q_log == NULL)
    fatal("os objects", "");
  create(&tasks[0]);
  rt_last = cyc();
  vTaskStartScheduler();
  fatal("scheduler exited", "");
}
