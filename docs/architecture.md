# Архітектура прошивки

## 1. Шари

```text
firmware/
├── Core/         код CubeMX: init периферії, IRQ, main.c (точка збирання шарів)
├── Drivers/      CMSIS + STM32C0 HAL (vendoring, не редагуються)
├── Interfaces/   контракти доступу до заліза: bus_i2c, bus_spi, hw_adc, hw_pwm, hw_sys, hw_status
├── Platform/     реалізація контрактів над HAL; board.h — єдине місце знань про плату
├── Devices/      драйвери пристроїв: ssd1306, sdcard, servo, ldr (+ fixmath, font5x7)
├── App/          прикладна логіка: кроки задач, стеження, журнал, CLI, самоперевірка, вимірювання (perf)
├── Os/           ЛР4: задачі FreeRTOS, мютекси шин, черга журналу, хуки, FreeRTOSConfig.h, команди tasks/os/hog
├── Middlewares/FreeRTOS/  FreeRTOS-Kernel V11.3.3 (git submodule, не редагується)
├── build.mk      збірка (замість згенерованого Makefile)
└── firmware.ioc  конфігурація CubeMX — джерело пінів і периферії
tools/            check_deps.py, scenarios.py, metrics.py, mem.py, captures.py, vcd_tool.py
tests/sim/        сценарії Wokwi (make sim-test)
```

| Шар | Відповідальність | Що знає | Чого не знає |
|---|---|---|---|
| **Core** | ініціалізація периферії (`MX_*_Init`), IRQ, `main()` | HAL, Platform, App — тут шари з'єднуються | — |
| **Drivers** | HAL/CMSIS від ST | регістри МК | проєкт |
| **Interfaces** | типи `bus_i2c_t`, `bus_spi_t`, `hw_adc_t`, `hw_pwm_t`, `hw_time_t`, `hw_console_t`, `hw_board_t`, `hw_status_t` | лише `<stdint.h>`, `<stddef.h>`, `<stdbool.h>` | HAL, плату, пристрої |
| **Platform** | реалізує інтерфейси над HAL; знає хендли (`hi2c1`, `hspi1`…), канали ADC/TIM, таймаути, обхід особливостей Wokwi | HAL, Core/Inc, Interfaces | Devices, App |
| **Devices** | протоколи пристроїв: команди SSD1306, SD SPI-mode, кут→імпульс, ADC→lux | Interfaces | HAL, номери пінів, App |
| **App** | кроки задач ([`tasks.md`](tasks.md)), стеження і нічний автомат (`track`), журнал на SD (`journal`), вимірювання (`perf`), CLI, самоперевірка, OLED-екран; з ОС говорить через `app_os_t` | Interfaces, Devices | HAL, Platform, піни, FreeRTOS |
| **Os** (ЛР4) | задачі, пріоритети, синхронізація, обгортки `app_hw_t` під мютексами, хуки ядра, вимірювання ОС ([`rtos-design.md`](rtos-design.md)) | App, Devices, Interfaces, FreeRTOS | HAL, Platform, піни |

## 2. Правила залежностей

Дозволені напрямки `#include` (рядок → стовпець):

| з \ до | Interfaces | Devices | App | Os | FreeRTOS | Platform | Core | HAL | `<std>` |
|---|---|---|---|---|---|---|---|---|---|
| Interfaces | + | | | | | | | | обмежений список |
| Devices | + | + | | | | | | | обмежений список |
| App | + | + | + | | | | | | обмежений список |
| Os | + | + | + | + | + | | | | будь-які |
| Platform | + | | | | | + | + | + | будь-які |
| Core | + | + | + | + | + | + | + | + | будь-які |

Обмежений список стандартних заголовків для переносних шарів (Interfaces, Devices, App): `stdint.h`, `stddef.h`, `stdbool.h`, `stdarg.h`, `string.h`, `inttypes.h`, `limits.h`. Навіть `stdio.h` заборонено. Причина практична: `printf`/`snprintf` разом із FILE-обв'язкою newlib займають ~5–8 KB з 32 KB flash (див. журнал проблем). Замість них використовується `App/Src/fmt.c`.

Як це перевіряється автоматично, а не «на чесне слово»:
1. **`make check-deps`** (`tools/check_deps.py`). Для кожного `#include` у `Interfaces/ Devices/ App/ Platform/ Core/` скрипт визначає, якому шару належить заголовок (за каталогом `*/Inc/` або `Drivers/`), і звіряє пару з матрицею вище. Будь-яке порушення дає ненульовий код виходу, CI падає. Приклад реакції на `#include "main.h"` в App:
   ```text
   ERROR App/Src/zz_violation.c:1: App must not include Core header "main.h"
   ERROR App/Src/zz_violation.c:2: <stdio.h> is not an allowed standard header for layer App
   check-deps: 2 violation(s)
   ```
2. **Хостові тести** (`make test`, [`testing.md`](testing.md)) збирають `Interfaces/`, `Devices/` і `App/Src/fmt.c` звичайним `gcc` **без** шляхів до HAL і CMSIS. Якщо хтось обійде скрипт (наприклад, через `#include` з відносним шляхом), збірка тестів не знайде `stm32c0xx_hal.h` і впаде.

Граф залежностей, який зараз видає `check_deps.py`:
```text
App -> Devices, App -> Interfaces, Devices -> Interfaces,
Os -> App, Os -> RTOS,
Platform -> Core, Platform -> Interfaces,
Core -> HAL, Core -> Os, Core -> Platform
```

## 3. Доступ драйвера до шини

Драйвер не викликає `HAL_I2C_*`: він отримує вказівник на структуру-контракт із контекстом і вказівниками на функції. Підхід той самий, що `stmdev_ctx_t` у platform-independent драйверах ST.

```c
typedef struct
{
  void *ctx;
  uint32_t clock_hz;
  hw_status_t (*probe)(void *ctx, uint8_t addr7);
  hw_status_t (*write_reg)(void *ctx, uint8_t addr7, uint8_t reg, const uint8_t *data, size_t len);
  hw_status_t (*read)(void *ctx, uint8_t addr7, uint8_t *data, size_t len);
} bus_i2c_t;
```

- `Platform/Src/platform.c` створює екземпляр із `ctx = &hi2c1` і функціями над HAL або регістрами. Для запису I2C використано власну передачу на регістрах, причини в журналі проблем: в моделі Wokwi preload TXDR у HAL і «залишковий» TXIS губили байти.
- `Devices/Src/ssd1306.c` знає лише `bus_i2c_t`: `d->bus->write_reg(d->bus->ctx, 0x3C, 0x40, data, 32)`.
- У хостовому тесті той самий драйвер отримує fake/mock-шину з тими самими полями. Він записує послідовність транзакцій і повертає заздалегідь задані відповіді, зокрема байти з декодованих записів логічного аналізатора.

Коди помилок спільні для всіх шин: `HW_OK, HW_NACK, HW_TIMEOUT, HW_ERROR, HW_EINVAL, HW_EID, HW_ERANGE, HW_EVERIFY`. Платформа зводить до них HAL-статуси, зокрема `HAL_I2C_ERROR_AF → HW_NACK`.

Час і затримки драйвер SD теж отримує через контракт `hw_time_t`. Тому таймаути (ACMD41 ≤ 1 s, токен ≤ 200 ms, busy ≤ 500 ms) у тестах перевіряються підміною годинника, без реального очікування.

## 4. Де живуть знання про плату

1. `firmware/firmware.ioc` — первинне джерело: піни, AF, мітки (`SD_CS`, `LD4`, `DBG_TRIG`, `ADC_MARK`, `B1`), NVIC, тактування.
2. `firmware/Core/Inc/main.h` — мітки, згенеровані з `.ioc` (`SD_CS_Pin`, `SD_CS_GPIO_Port`…).
3. `firmware/Platform/Inc/board.h` — **єдине** місце, де ці мітки зіставляються з функціями продукту: хендли (`BOARD_I2C = &hi2c1`), канали ADC для кожного LDR, канали TIM3 для AZ/EL, таймаути шин, розмір кільцевого буфера UART.
4. `diagram.json` і `docs/pinout.md` відповідають цим трьом файлам рядок у рядок.

Devices і App не містять жодного номера піна чи каналу, тільки логічні індекси (`LDR_TL…LDR_BR`, `APP_PWM_CH_AZ`). Перенести прошивку на іншу плату означає змінити `.ioc` і `board.h`.

## 5. Співіснування з CubeMX

- Власний код у генерованих файлах є лише між `USER CODE BEGIN/END`. У `main.c` це includes, блок `2` (`platform_init()`, збирання `app_hw_t`, `app_init()`) і цикл `WHILE` (`app_poll()`).
- Зміни конфігурації, які CubeMX сам кладе поза секціями `USER CODE`, внесено **і** в `.ioc`, **і** у згенеровані файли так, як їх згенерував би CubeMX. Тому повторна генерація дає той самий код:

  | Зміна | `.ioc` | Згенеровані файли |
  |---|---|---|
  | PB10 `DBG_TRIG`, PA15 `ADC_MARK` — GPIO output | `Mcu.Pin18/19`, `PA15.*`, `PB10.*` | `main.h`, `gpio.c` |
  | PC13 `B1` — pull-up | `PC13.GPIO_PuPd=GPIO_PULLUP` | `gpio.c` |
  | USART2 IRQ | `NVIC.USART2_IRQn=true…` | `usart.c` (NVIC у MspInit/MspDeInit), `stm32c0xx_it.c/.h` (`USART2_IRQHandler`) |

- **Makefile.** У `.ioc` вказано `TargetToolchain=Makefile`, тож CubeMX перезаписує `firmware/Makefile` при кожній генерації. Тому збірка проєкту — це `firmware/build.mk`, а кореневий `Makefile` викликає `make -C firmware -f build.mk`. Якщо після генерації з'явиться `firmware/Makefile`, він не використовується, і його можна видалити.
- Обмеження секцій USER CODE: CubeMX зберігає текст лише всередині маркерів і лише у файлах, які сам генерує. Нові файли в `Platform/ Devices/ App/ Interfaces/` CubeMX не чіпає взагалі. Тому прикладний код і живе поза `Core/`.

## 6. Бібліотеки та версії

| Компонент | Версія | Як зафіксовано |
|---|---|---|
| STM32Cube FW_C0 (HAL) | V1.4.1 | vendoring у `firmware/Drivers/STM32C0xx_HAL_Driver`; версія — у `firmware.ioc` (`ProjectManager.FirmwarePackage`) |
| CMSIS Device STM32C0xx | V1.4.1 | vendoring; `__STM32C0_CMSIS_VERSION` у `stm32c0xx.h` |
| CMSIS Core(M) | 5.6 (`cmsis_version.h` V5.0.5) | vendoring |
| STM32CubeMX | 6.18.1 (DB.6.0.181) | `firmware.ioc` |
| GNU Arm toolchain | gcc 10.3.1 (`15:10.3-2021.07-4`), binutils 2.38, newlib-nano 3.3.0 | `docker/Dockerfile`, apt-пакети з точними версіями |
| Хостовий компілятор тестів | gcc 11 (`4:11.2.0-1ubuntu1`) | `docker/Dockerfile` |
| sigrok | `sigrok-cli 0.7.2-1`, `libsigrokdecode4 0.5.3-2ubuntu1`, `libsigrok4 0.5.2-3build1` | `docker/Dockerfile` |
| gcovr | `5.0-2` | `docker/Dockerfile` |
| Тестовий фреймворк | немає: `assert.h` + макроси `tests/host/check.h` | у репозиторії |
| Базовий образ | `ubuntu:22.04` | `docker/Dockerfile` |
| Wokwi CLI | 0.28.0 | використовується локально та в CI (інсталятор Wokwi) |
| FreeRTOS-Kernel | V11.3.3 | git submodule `firmware/Middlewares/FreeRTOS` (CI: `submodules: true`) |
| Інші сторонні бібліотеки | немає | FatFs свідомо не підключено у ЛР2: SD працює сирими блоками |

Невикористані частини CMSIS (DSP, NN, RTOS) виключено в `.gitignore`.

## 7. Модулі HAL

У ЛР4 ініціалізацію і драйвери Platform переписано на LL/регістри, щоб звільнити місце під ядро. Компілюються лише `hal` (`HAL_Init`, `HAL_Delay`, `HAL_GetTick`, `HAL_IncTick`, `HAL_SetTickFreq`) і `hal_cortex` (`HAL_SYSTICK_Config`); `HAL_MODULES` у `build.mk`. Таблиця нижче описує стан ЛР2–ЛР3.

У `stm32c0xx_hal_conf.h` (генерується CubeMX) увімкнено ADC, I2C, SPI, TIM, UART, GPIO, EXTI, DMA, RCC, FLASH, PWR, CORTEX. Заголовки потрібні всі: типи DMA входять у хендли ADC/I2C/SPI/UART, а макроси FLASH і PWR використовують RCC і MspInit. Компілюються ж лише `.c`-файли, без яких прошивка не лінкується. Це перевірено експериментом: кожен модуль по черзі прибирали зі збірки.

| `.c`-модуль | Компілюється | Без нього не лінкується |
|---|---|---|
| `hal` | так | `HAL_Delay`, `HAL_GetTick`, `HAL_IncTick` |
| `hal_cortex` | так | `HAL_NVIC_SetPriority`, `HAL_NVIC_EnableIRQ`, `HAL_SYSTICK_Config` |
| `hal_rcc`, `hal_rcc_ex` | так | `HAL_RCC_OscConfig`, `HAL_RCC_ClockConfig`, `HAL_RCCEx_PeriphCLKConfig` |
| `hal_gpio` | так | `HAL_GPIO_Init/ReadPin/WritePin` |
| `hal_dma` | так | `HAL_DMA_Abort`, `HAL_DMA_Abort_IT` (викликаються з IRQ/error-шляхів UART/I2C/SPI) |
| `hal_adc` | так | `HAL_ADC_Init/ConfigChannel/Start/PollForConversion/GetValue` |
| `hal_i2c`, `hal_i2c_ex` | так | `HAL_I2C_Init/IsDeviceReady/Master_Receive`, `HAL_I2CEx_ConfigAnalog/DigitalFilter` |
| `hal_spi` | так | `HAL_SPI_Init/TransmitReceive` |
| `hal_tim`, `hal_tim_ex` | так | `HAL_TIM_Base_Init/PWM_*`, `HAL_TIMEx_MasterConfigSynchronization` |
| `hal_uart`, `hal_uart_ex` | так | `HAL_UART_Init/Transmit/Receive_IT/IRQHandler`, `HAL_UARTEx_*Callback` |
| `hal_adc_ex`, `hal_dma_ex`, `hal_spi_ex`, `hal_flash`, `hal_flash_ex`, `hal_pwr`, `hal_pwr_ex`, `hal_exti` | **ні** | — (лінкується без них) |

## 8. Політика попереджень і розмір

- Власний код і Core: `-Wall -Wextra -Werror`. Збірка без жодного попередження.
- Вендорський код (`Drivers/`, `system_stm32c0xx.c`, `syscalls.c`, `sysmem.c`): `-Wall -Wextra` з точковим придушенням `-Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers`. Заголовки HAL і CMSIS підключено через `-isystem`, тож їхні попередження не потрапляють у власний код.
- `-Os -flto -ffunction-sections -fdata-sections -Wl,--gc-sections`, newlib-nano.
- Поточний розмір (ЛР4, FreeRTOS): **FLASH 32 684 / 32 768 B (99.74 %)**, **RAM 12 208 / 12 288 B (99.35 %, з резервом MSP 768 B)**, з них купа ОС 6 400 B, кадровий буфер SSD1306 — 1 KB, буфери блоків SD — 1.5 KB. Ядро FreeRTOS компілюється з `-Wall -Wextra` як вендорський код, `port.c`/`portasm.c` — без LTO.

## 9. Виконання

ЛР4: `main()` → `MX_*_Init()` → `platform_init()` → `os_start(&hw)`: об'єкти ОС, задача `cli`, `vTaskStartScheduler()`. `cli` виконує `app_init()` (самоперевірка) і створює решту задач ([`rtos-design.md`](rtos-design.md)).

ЛР2–ЛР3: `main()` → `MX_*_Init()` → `platform_init()` → `app_init(&hw)` (самоперевірка) → нескінченний `app_poll()`.

`app_poll()` — кооперативний розклад без RTOS (ЛР3):

| Задача | Період | Вимога PRD |
|---|---|---|
| прийом символів UART (кільцевий буфер 128 B, наповнюється в IRQ) → CLI | кожна ітерація | FR-10 |
| опитування 4 LDR | 100 ms | FR-02 (≥ 10 Гц; виміряно 99.9 ms) |
| оновлення OLED (лише змінені сторінки), LD4 heartbeat | 500 ms | FR-08 (≥ 2 Гц) |
| рядок `DATA …` (якщо `stream on`) | 1000 ms | — |

### Формат самоперевірки

Вивід розбирається автоматично: один рядок на пристрій, поля розділено пробілами, параметри мають вигляд `key=value`.

```text
SELFTEST BEGIN fw=<name> sysclk_hz=<n>
ST <device> <interface> <OK|WARN|FAIL> key=value ...
SELFTEST END ok=<n> warn=<n> fail=<n>
READY
```

Приклад (Wokwi):

```text
SELFTEST BEGIN fw=heliostat-lr2 sysclk_hz=48000000
ST uart     USART2    OK   baud=115200 frame=8N1
ST led      GPIO_PA5  OK   set1=1 set0=0
ST button   GPIO_PC13 OK   pressed=0
ST pwm      TIM3      OK   start=OK period_us=20000 freq_hz=50
ST servo_az TIM3_CH1  OK   range=0..180 test_deg=180 test_us=2000 reject_deg=181:ERANGE park_deg=90 park_us=1500
ST servo_el TIM3_CH2  OK   range=0..90 test_deg=90 test_us=1500 reject_deg=91:ERANGE park_deg=0 park_us=1000
ST ldr_tl   ADC1_IN0  OK   status=OK raw=1001 mv=807 ohm=3237 lux=499
ST ldr_tr   ADC1_IN1  OK   status=OK raw=1001 mv=807 ohm=3237 lux=499
ST ldr_bl   ADC1_IN4  OK   status=OK raw=1001 mv=807 ohm=3237 lux=499
ST ldr_br   ADC1_IN18 OK   status=OK raw=1001 mv=807 ohm=3237 lux=499
ST oled     I2C1      OK   addr=0x3C probe=OK neighbour=0x3D:NACK clock_hz=103896 init_bytes=25 init=OK flush=OK
ST sd       SPI1      OK   type=SDHC r7=000001AA ocr=0xC0FF8000 blocks=16384 mb=8 cid=OK mid=0x42 oid=CM pnm=WOKWI psn=0xFECAFECA clock_hz=12000000 rw_lba=16383 rw=OK mismatch=0 crc_err=0
SELFTEST END ok=12 warn=0 fail=0
READY
```

Методика правдоподібності для кожного пристрою:

| Пристрій | Перевірка |
|---|---|
| LDR | raw не на рейках (8…4087); перерахунок raw → mV → Ω → lux за моделлю дільника збігається із заданим `lux` (500 → 499; 2000/1000/100/10 → 447/680/2045/3413 raw при розрахункових 447/680/2045/3412) |
| Серво | CCR, прочитаний назад, відповідає куту (180° → 2000 µs); кут поза межами відхиляється (`ERANGE`); період таймера, обчислений з PSC/ARR, = 20 000 µs; на аналізаторі ширина імпульсу збігається до мікросекунди |
| SSD1306 | ACK на 0x3C і NACK на 0x3D (шина не «відповідає на все»); ініціалізація й запис кадру без NACK; вміст GDDRAM відновлюється з декодованих I2C-транзакцій |
| microSD | луна CMD8 = `1AA`; OCR із CCS; CID/CSD; ємність із CSD = розмір образу; запис шаблону в останній блок, читання назад і побайтове порівняння, CRC16 даних збігається, вихідний вміст блока відновлюється |
| LED / кнопка | запис ODR і читання назад; кнопка у спокої не натиснута (pull-up) |

### CLI

Продуктові команди (FR-10): `status`, `mode auto|manual`, `set az|el <deg>`, `park`, `cal`, `log`, `reboot`. Діагностика й вимірювання (ЛР3): `help`, `selftest`, `stats [reset]`, `evt`, `mem`, `period sense|oled <ms>`, `fault oled|sd|powerloss|off`, `log fill <n>`, `stream on|off`, `trig on|off`, `sd read <lba>`. Невідома команда або неправильний аргумент дають рядок `ERR …`. Призначення кожної команди і формат її виводу описано в [`baseline-lab4.md`](baseline-lab4.md).

Команди `cap <name>` ЛР2 видалено в ЛР3, щоб звільнити flash (~1.9 KB, журнал проблем ЛР3 №1). Записи шин ЛР2 і прошивка, що їх створила, залишаються в тегу `lab2`. `DBG_TRIG` (PB10) тепер керується командою `trig on|off` і задає вікно запису для сценаріїв ЛР3.

## 10. Component diagram

```mermaid
flowchart TB
  subgraph Core["Core (CubeMX)"]
    main["main.c<br/>MX_*_Init, app_init, app_poll"]
    it["stm32c0xx_it.c<br/>SysTick, USART2 IRQ, EXTI4_15"]
  end
  subgraph App["App"]
    app["app.c<br/>розклад, OLED-екран"]
    st["selftest.c"]
    cli["cli.c"]
    cap["capture.c"]
    fmt["fmt.c"]
  end
  subgraph Devices["Devices"]
    ssd["ssd1306 + font5x7"]
    sd["sdcard"]
    servo["servo"]
    ldr["ldr + fixmath"]
  end
  subgraph Interfaces["Interfaces"]
    ii2c["bus_i2c_t"]
    ispi["bus_spi_t"]
    iadc["hw_adc_t"]
    ipwm["hw_pwm_t"]
    isys["hw_time_t / hw_console_t / hw_board_t"]
  end
  subgraph Platform["Platform"]
    plat["platform.c<br/>адаптери над HAL"]
    board["board.h<br/>хендли, канали, таймаути"]
  end
  HAL["Drivers: STM32C0 HAL + CMSIS"]

  main --> app
  main --> plat
  it --> HAL
  app --> st & cli & cap & fmt
  st & cap --> ssd & sd & servo & ldr
  app --> ssd & ldr & servo
  ssd --> ii2c
  sd --> ispi
  sd --> isys
  servo --> ipwm
  ldr --> iadc
  app --> isys
  plat -. реалізує .-> ii2c & ispi & iadc & ipwm & isys
  plat --> board
  plat --> HAL
  board --> main
```
