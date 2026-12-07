#include "platform.h"

#include <stddef.h>
#include "board.h"

static const uint32_t ldr_channels[] = {
  BOARD_LDR_TL_CHANNEL,
  BOARD_LDR_TR_CHANNEL,
  BOARD_LDR_BL_CHANNEL,
  BOARD_LDR_BR_CHANNEL,
};

static const uint32_t pwm_channels[] = {
  BOARD_PWM_AZ_CHANNEL,
  BOARD_PWM_EL_CHANNEL,
};

static uint32_t i2c_clock_from_timing(uint32_t timing, uint32_t i2cclk)
{
  uint32_t presc = (timing >> 28) & 0x0Fu;
  uint32_t sclh = (timing >> 8) & 0xFFu;
  uint32_t scll = timing & 0xFFu;
  uint32_t ticks = (presc + 1u) * ((scll + 1u) + (sclh + 1u));
  return ticks ? i2cclk / ticks : 0u;
}

static bool late(uint32_t start, uint32_t ms)
{
  return HAL_GetTick() - start > ms;
}

static hw_status_t i2c_wait_flag(I2C_TypeDef *i2c, uint32_t flag)
{
  uint32_t start = HAL_GetTick();
  for (;;)
  {
    bool expired = late(start, BOARD_I2C_TIMEOUT_MS);
    if ((i2c->ISR & flag) != 0u)
      return HW_OK;
    if ((i2c->ISR & I2C_ISR_NACKF) != 0u)
      return HW_NACK;
    if (expired)
      return HW_TIMEOUT;
  }
}

static void i2c_flush_txdr(I2C_TypeDef *i2c)
{
  if ((i2c->ISR & I2C_ISR_TXIS) != 0u)
    i2c->TXDR = 0u;
  if ((i2c->ISR & I2C_ISR_TXE) == 0u)
    i2c->ISR = I2C_ISR_TXE;
}

static hw_status_t i2c_begin(I2C_TypeDef *i2c, uint32_t cr2)
{
  uint32_t start = HAL_GetTick();
  while ((i2c->ISR & I2C_ISR_BUSY) != 0u)
    if (late(start, BOARD_I2C_TIMEOUT_MS) && (i2c->ISR & I2C_ISR_BUSY) != 0u)
      return HW_TIMEOUT;
  i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
  i2c_flush_txdr(i2c);
  i2c->CR2 = cr2 | I2C_CR2_AUTOEND | I2C_CR2_START;
  return HW_OK;
}

static hw_status_t i2c_end(I2C_TypeDef *i2c, hw_status_t st)
{
  hw_status_t stop = i2c_wait_flag(i2c, I2C_ISR_STOPF);
  if (st == HW_OK && stop == HW_OK && (i2c->ISR & I2C_ISR_NACKF) != 0u)
    st = HW_NACK;
  i2c->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF;
  i2c_flush_txdr(i2c);
  i2c->CR2 = 0;
  return st == HW_OK ? stop : st;
}

static hw_status_t i2c_write_raw(I2C_TypeDef *i2c, uint8_t addr7, int first, const uint8_t *data, size_t len)
{
  size_t lead = first >= 0 ? 1u : 0u;
  size_t total = len + lead;
  hw_status_t st = i2c_begin(i2c, ((uint32_t)addr7 << 1) | ((uint32_t)total << I2C_CR2_NBYTES_Pos));
  if (st != HW_OK)
    return st;
  for (size_t i = 0; i < total && st == HW_OK; i++)
  {
    st = i2c_wait_flag(i2c, I2C_ISR_TXIS);
    if (st != HW_OK)
      break;
    i2c->TXDR = i < lead ? (uint8_t)first : data[i - lead];
    uint32_t start = HAL_GetTick();
    while ((i2c->ISR & (I2C_ISR_TXIS | I2C_ISR_NACKF | I2C_ISR_STOPF)) == I2C_ISR_TXIS && !late(start, 1u))
    {
    }
  }
  return i2c_end(i2c, st);
}

static hw_status_t i2c_probe(void *ctx, uint8_t addr7)
{
  return i2c_write_raw(ctx, addr7, -1, NULL, 0);
}

static hw_status_t i2c_write_reg(void *ctx, uint8_t addr7, uint8_t reg, const uint8_t *data, size_t len)
{
  if (len > BOARD_I2C_MAX_WRITE || (len > 0u && data == NULL))
    return HW_EINVAL;
  return i2c_write_raw(ctx, addr7, reg, data, len);
}

static hw_status_t i2c_read(void *ctx, uint8_t addr7, uint8_t *data, size_t len)
{
  I2C_TypeDef *i2c = ctx;
  if (data == NULL || len == 0u || len > 255u)
    return HW_EINVAL;
  hw_status_t st = i2c_begin(i2c, ((uint32_t)addr7 << 1) | I2C_CR2_RD_WRN | ((uint32_t)len << I2C_CR2_NBYTES_Pos));
  if (st != HW_OK)
    return st;
  for (size_t i = 0; i < len && st == HW_OK; i++)
  {
    st = i2c_wait_flag(i2c, I2C_ISR_RXNE);
    if (st == HW_OK)
      data[i] = (uint8_t)i2c->RXDR;
  }
  return i2c_end(i2c, st);
}

static bus_i2c_t i2c_bus = {
  .ctx = BOARD_I2C,
  .probe = i2c_probe,
  .write_reg = i2c_write_reg,
  .read = i2c_read,
};

static hw_status_t spi_wait(SPI_TypeDef *spi, uint32_t flag)
{
  uint32_t start = HAL_GetTick();
  while ((spi->SR & flag) == 0u)
    if (late(start, BOARD_SPI_TIMEOUT_MS) && (spi->SR & flag) == 0u)
      return HW_TIMEOUT;
  return HW_OK;
}

static hw_status_t spi_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len)
{
  SPI_TypeDef *spi = ctx;
  LL_SPI_Enable(spi);
  for (size_t i = 0; i < len; i++)
  {
    if (spi_wait(spi, SPI_SR_TXE) != HW_OK)
      return HW_TIMEOUT;
    LL_SPI_TransmitData8(spi, tx ? tx[i] : 0xFFu);
    if (spi_wait(spi, SPI_SR_RXNE) != HW_OK)
      return HW_TIMEOUT;
    uint8_t b = LL_SPI_ReceiveData8(spi);
    if (rx)
      rx[i] = b;
  }
  return HW_OK;
}

static void spi_select(void *ctx, bool active)
{
  (void)ctx;
  if (active)
    LL_GPIO_ResetOutputPin(BOARD_SD_CS_PORT, BOARD_SD_CS_PIN);
  else
    LL_GPIO_SetOutputPin(BOARD_SD_CS_PORT, BOARD_SD_CS_PIN);
}

static uint32_t spi_set_clock(void *ctx, uint32_t max_hz)
{
  SPI_TypeDef *spi = ctx;
  uint32_t pclk = SystemCoreClock;
  uint32_t br = 0;
  while (br < 7u && (pclk >> (br + 1u)) > max_hz)
    br++;
  LL_SPI_Disable(spi);
  LL_SPI_SetBaudRatePrescaler(spi, br << SPI_CR1_BR_Pos);
  return pclk >> (br + 1u);
}

static const bus_spi_t spi_bus = {
  .ctx = BOARD_SPI,
  .xfer = spi_xfer,
  .select = spi_select,
  .set_clock = spi_set_clock,
};

static bool adc_until(ADC_TypeDef *adc, uint32_t (*done)(const ADC_TypeDef *))
{
  uint32_t start = HAL_GetTick();
  while (done(adc) == 0u)
    if (late(start, BOARD_ADC_TIMEOUT_MS) && done(adc) == 0u)
      return false;
  return true;
}

static uint32_t adc_disabled(const ADC_TypeDef *adc)
{
  return LL_ADC_IsEnabled(adc) == 0u;
}

static hw_status_t adc_read(void *ctx, uint8_t index, uint16_t *raw)
{
  ADC_TypeDef *adc = ctx;
  if (index >= sizeof ldr_channels / sizeof ldr_channels[0] || raw == NULL)
    return HW_EINVAL;
  LL_ADC_REG_SetSequencerChannels(adc, ldr_channels[index]);
  LL_GPIO_SetOutputPin(BOARD_ADC_MARK_PORT, BOARD_ADC_MARK_PIN);
  hw_status_t res = HW_OK;
  LL_ADC_Enable(adc);
  if (!adc_until(adc, LL_ADC_IsActiveFlag_ADRDY))
    res = HW_ERROR;
  else
  {
    LL_ADC_ClearFlag_EOC(adc);
    LL_ADC_ClearFlag_EOS(adc);
    LL_ADC_ClearFlag_OVR(adc);
    LL_ADC_REG_StartConversion(adc);
    if (!adc_until(adc, LL_ADC_IsActiveFlag_EOC))
      res = HW_TIMEOUT;
    else
      *raw = LL_ADC_REG_ReadConversionData12(adc);
  }
  LL_GPIO_ResetOutputPin(BOARD_ADC_MARK_PORT, BOARD_ADC_MARK_PIN);
  if (LL_ADC_REG_IsConversionOngoing(adc) != 0u)
    LL_ADC_REG_StopConversion(adc);
  uint32_t start = HAL_GetTick();
  while (LL_ADC_REG_IsConversionOngoing(adc) != 0u && !late(start, BOARD_ADC_TIMEOUT_MS))
  {
  }
  if (LL_ADC_IsEnabled(adc) != 0u)
    LL_ADC_Disable(adc);
  LL_ADC_ClearFlag_ADRDY(adc);
  adc_until(adc, adc_disabled);
  return res;
}

static const hw_adc_t adc_dev = {
  .ctx = BOARD_ADC,
  .vref_mv = BOARD_ADC_VREF_MV,
  .full_scale = BOARD_ADC_FULL_SCALE,
  .read = adc_read,
};

static uint32_t tim_tick_hz(const TIM_TypeDef *tim)
{
  return SystemCoreClock / (tim->PSC + 1u);
}

static volatile uint32_t *pwm_ccr(TIM_TypeDef *tim, uint8_t ch)
{
  return &tim->CCR1 + (pwm_channels[ch] - 1u);
}

static hw_status_t pwm_set_us(void *ctx, uint8_t ch, uint16_t pulse_us)
{
  TIM_TypeDef *tim = ctx;
  if (ch >= sizeof pwm_channels / sizeof pwm_channels[0])
    return HW_EINVAL;
  uint32_t ticks = (uint32_t)(((uint64_t)pulse_us * tim_tick_hz(tim)) / 1000000u);
  if (ticks > tim->ARR)
    return HW_ERANGE;
  *pwm_ccr(tim, ch) = ticks;
  return HW_OK;
}

static uint16_t pwm_get_us(void *ctx, uint8_t ch)
{
  TIM_TypeDef *tim = ctx;
  if (ch >= sizeof pwm_channels / sizeof pwm_channels[0])
    return 0;
  return (uint16_t)(((uint64_t)*pwm_ccr(tim, ch) * 1000000u) / tim_tick_hz(tim));
}

static uint32_t pwm_period_us(void *ctx)
{
  TIM_TypeDef *tim = ctx;
  return (uint32_t)(((uint64_t)(tim->ARR + 1u) * 1000000u) / tim_tick_hz(tim));
}

static hw_status_t pwm_start(void *ctx)
{
  TIM_TypeDef *tim = ctx;
  for (size_t i = 0; i < sizeof pwm_channels / sizeof pwm_channels[0]; i++)
    tim->CCER |= TIM_CCER_CC1E << (4u * (pwm_channels[i] - 1u));
  LL_TIM_EnableCounter(tim);
  return HW_OK;
}

static const hw_pwm_t pwm_dev = {
  .ctx = BOARD_PWM_TIM,
  .start = pwm_start,
  .set_us = pwm_set_us,
  .get_us = pwm_get_us,
  .period_us = pwm_period_us,
};

static uint32_t time_now_ms(void *ctx)
{
  (void)ctx;
  return HAL_GetTick();
}

static void tick_sample(uint32_t *ms, uint32_t *elapsed)
{
  uint32_t t;
  uint32_t val;
  uint32_t pend;
  do
  {
    t = uwTick;
    val = SysTick->VAL;
    pend = SCB->ICSR & SCB_ICSR_PENDSTSET_Msk;
  } while (t != uwTick);
  uint32_t load = SysTick->LOAD;
  if (pend != 0u && val > (load >> 1))
    t++;
  *ms = t;
  *elapsed = load - val;
}

static uint32_t cyc_per_ms;

static uint32_t cyc_now(void)
{
  uint32_t ms;
  uint32_t el;
  tick_sample(&ms, &el);
  return ms * cyc_per_ms + el;
}

static uint32_t time_now_cyc(void *ctx)
{
  (void)ctx;
  return cyc_now();
}

static uint32_t time_now_us(void *ctx)
{
  (void)ctx;
  uint32_t ms;
  uint32_t el;
  tick_sample(&ms, &el);
  return ms * 1000u + el / (cyc_per_ms / 1000u);
}

static void time_delay_ms(void *ctx, uint32_t ms)
{
  (void)ctx;
  HAL_Delay(ms);
}

static hw_time_t time_dev = {
  .ctx = NULL,
  .now_ms = time_now_ms,
  .now_us = time_now_us,
  .now_cyc = time_now_cyc,
  .delay_ms = time_delay_ms,
};

static void console_write(void *ctx, const char *s, size_t len)
{
  USART_TypeDef *u = ctx;
  for (size_t i = 0; i < len; i++)
  {
    uint32_t start = HAL_GetTick();
    while (!LL_USART_IsActiveFlag_TXE_TXFNF(u))
      if (late(start, BOARD_UART_TIMEOUT_MS) && !LL_USART_IsActiveFlag_TXE_TXFNF(u))
        return;
    LL_USART_TransmitData8(u, (uint8_t)s[i]);
  }
  uint32_t start = HAL_GetTick();
  while (!LL_USART_IsActiveFlag_TC(u))
    if (late(start, BOARD_UART_TIMEOUT_MS) && !LL_USART_IsActiveFlag_TC(u))
      return;
}

static volatile uint8_t rx_ring[BOARD_UART_RX_RING];
static volatile uint16_t rx_head;
static volatile uint16_t rx_tail;
static volatile uint32_t eol_ring[BOARD_UART_EOL_RING];
static volatile uint8_t eol_head;
static volatile uint8_t eol_tail;
static volatile uint32_t cnt[HW_CNT_COUNT];

void platform_uart_irq(void)
{
  USART_TypeDef *u = BOARD_UART;
  uint32_t isr = u->ISR;
  if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) != 0u)
  {
    u->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    if ((isr & USART_ISR_ORE) != 0u)
      cnt[HW_CNT_RX_OVERRUN]++;
  }
  if ((isr & USART_ISR_RXNE_RXFNE) == 0u)
    return;
  uint8_t b = (uint8_t)u->RDR;
  uint16_t next = (uint16_t)((rx_head + 1u) % BOARD_UART_RX_RING);
  if (next == rx_tail)
  {
    cnt[HW_CNT_RX_DROPPED]++;
    return;
  }
  rx_ring[rx_head] = b;
  rx_head = next;
  if (b != '\r' && b != '\n')
    return;
  uint8_t en = (uint8_t)((eol_head + 1u) % BOARD_UART_EOL_RING);
  if (en == eol_tail)
  {
    cnt[HW_CNT_EOL_DROPPED]++;
    return;
  }
  eol_ring[eol_head] = cyc_now();
  eol_head = en;
}

static int console_getc(void *ctx)
{
  (void)ctx;
  if (rx_tail == rx_head)
    return -1;
  int c = rx_ring[rx_tail];
  rx_tail = (uint16_t)((rx_tail + 1u) % BOARD_UART_RX_RING);
  return c;
}

static bool console_eol_time(void *ctx, uint32_t *t_cyc)
{
  (void)ctx;
  if (eol_tail == eol_head)
    return false;
  *t_cyc = eol_ring[eol_tail];
  eol_tail = (uint8_t)((eol_tail + 1u) % BOARD_UART_EOL_RING);
  return true;
}

static hw_console_t console_dev = {
  .ctx = BOARD_UART,
  .write = console_write,
  .getc = console_getc,
  .eol_time = console_eol_time,
};

static volatile uint32_t btn_ring[BOARD_BTN_RING];
static volatile uint8_t btn_head;
static volatile uint8_t btn_tail;

void platform_button_irq(void)
{
  cnt[HW_CNT_BTN_EDGES]++;
  uint8_t next = (uint8_t)((btn_head + 1u) % BOARD_BTN_RING);
  if (next == btn_tail)
    return;
  btn_ring[btn_head] = cyc_now();
  btn_head = next;
}

static bool board_button_event(void *ctx, uint32_t *t_cyc)
{
  (void)ctx;
  if (btn_tail == btn_head)
    return false;
  *t_cyc = btn_ring[btn_tail];
  btn_tail = (uint8_t)((btn_tail + 1u) % BOARD_BTN_RING);
  return true;
}

static uint32_t crit_depth;
static uint32_t crit_primask;

static void board_critical(void *ctx, bool enter)
{
  (void)ctx;
  if (enter)
  {
    uint32_t pm = __get_PRIMASK();
    __disable_irq();
    if (crit_depth++ == 0u)
      crit_primask = pm;
    return;
  }
  if (crit_depth > 0u && --crit_depth == 0u)
    __set_PRIMASK(crit_primask);
}

extern uint8_t _estack;
extern uint8_t _end;

#define STACK_PATTERN 0xDEADBEEFu

static uint32_t *stack_lo(void)
{
  return (uint32_t *)(((uintptr_t)&_end + 3u) & ~(uintptr_t)3u);
}

static uint32_t *stack_hi(void)
{
  return (uint32_t *)(uintptr_t)&_estack;
}

void platform_stack_paint(void)
{
  uint32_t *p = stack_lo();
  uint32_t *sp = (uint32_t *)__get_MSP();
  while (p < sp - 16)
    *p++ = STACK_PATTERN;
}

static uint32_t stack_used(void)
{
  const uint32_t *p = stack_lo();
  while (p < stack_hi() && *p == STACK_PATTERN)
    p++;
  return (uint32_t)((uintptr_t)stack_hi() - (uintptr_t)p);
}

static uint32_t board_counter(void *ctx, hw_counter_t id)
{
  (void)ctx;
  if (id == HW_CNT_STACK_USED)
    return stack_used();
  if (id == HW_CNT_STACK_AREA)
    return (uint32_t)((uintptr_t)stack_hi() - (uintptr_t)stack_lo());
  return id < HW_CNT_COUNT ? cnt[id] : 0u;
}

static void board_pin_port(hw_pin_t pin, GPIO_TypeDef **port, uint16_t *mask)
{
  switch (pin)
  {
    case HW_PIN_LED:
      *port = BOARD_LED_PORT;
      *mask = BOARD_LED_PIN;
      return;
    case HW_PIN_TRIG:
      *port = BOARD_TRIG_PORT;
      *mask = BOARD_TRIG_PIN;
      return;
    case HW_PIN_ADC_MARK:
      *port = BOARD_ADC_MARK_PORT;
      *mask = BOARD_ADC_MARK_PIN;
      return;
    case HW_PIN_PROBE_TASK:
      *port = BOARD_PROBE_TASK_PORT;
      *mask = BOARD_PROBE_TASK_PIN;
      return;
    case HW_PIN_PROBE_LONG:
      *port = BOARD_PROBE_LONG_PORT;
      *mask = BOARD_PROBE_LONG_PIN;
      return;
    case HW_PIN_PROBE_REACT:
      *port = BOARD_PROBE_REACT_PORT;
      *mask = BOARD_PROBE_REACT_PIN;
      return;
  }
  *port = NULL;
  *mask = 0;
}

static void board_pin_write(void *ctx, hw_pin_t pin, bool level)
{
  (void)ctx;
  GPIO_TypeDef *port;
  uint16_t mask;
  board_pin_port(pin, &port, &mask);
  if (port != NULL && level)
    LL_GPIO_SetOutputPin(port, mask);
  else if (port != NULL)
    LL_GPIO_ResetOutputPin(port, mask);
}

static bool board_pin_read(void *ctx, hw_pin_t pin)
{
  (void)ctx;
  GPIO_TypeDef *port;
  uint16_t mask;
  board_pin_port(pin, &port, &mask);
  if (port == NULL)
    return false;
  return (port->ODR & mask) != 0u;
}

static bool board_button(void *ctx)
{
  (void)ctx;
  return LL_GPIO_IsInputPinSet(BOARD_BUTTON_PORT, BOARD_BUTTON_PIN) == 0u;
}

static uint32_t board_sysclk(void *ctx)
{
  (void)ctx;
  SystemCoreClockUpdate();
  return SystemCoreClock;
}

static void board_reset(void *ctx)
{
  (void)ctx;
  __disable_irq();
  __set_CONTROL(0u);
  __ISB();
  NVIC_SystemReset();
}

static const hw_board_t board_dev = {
  .ctx = NULL,
  .pin_write = board_pin_write,
  .pin_read = board_pin_read,
  .button_pressed = board_button,
  .button_event = board_button_event,
  .counter = board_counter,
  .sysclk_hz = board_sysclk,
  .reset = board_reset,
  .critical = board_critical,
};

void platform_init(void)
{
  i2c_bus.clock_hz = i2c_clock_from_timing(BOARD_I2C->TIMINGR, SystemCoreClock);
  console_dev.baud = BOARD_UART_BAUD;
  cyc_per_ms = SystemCoreClock / 1000u;
  time_dev.cyc_per_us = SystemCoreClock / 1000000u;
  LL_USART_EnableIT_RXNE_RXFNE(BOARD_UART);
  LL_GPIO_SetOutputPin(BOARD_SD_CS_PORT, BOARD_SD_CS_PIN);
}

const bus_i2c_t *platform_i2c(void)
{
  return &i2c_bus;
}

const bus_spi_t *platform_spi(void)
{
  return &spi_bus;
}

const hw_adc_t *platform_adc(void)
{
  return &adc_dev;
}

const hw_pwm_t *platform_pwm(void)
{
  return &pwm_dev;
}

const hw_time_t *platform_time(void)
{
  return &time_dev;
}

const hw_console_t *platform_console(void)
{
  return &console_dev;
}

const hw_board_t *platform_board(void)
{
  return &board_dev;
}
