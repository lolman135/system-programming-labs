# Дизайн прошивки на FreeRTOS (ЛР4)

Продукт, CLI, формати логів і вимірювальний код ті самі, що в ЛР3. Змінено лише модель виконання: замість `app_poll()` працюють задачі FreeRTOS. Порівняння з super loop — у [`comparison.md`](comparison.md), звіт — у [`lab4-report.md`](lab4-report.md).

## 1. Ядро і збірка

| Параметр | Значення |
|---|---|
| Ядро | FreeRTOS-Kernel **V11.3.3**, git submodule `firmware/Middlewares/FreeRTOS` |
| Порт | `portable/GCC/ARM_CM0` (Cortex-M0+: без MPU, без BASEPRI, критична секція = PRIMASK) |
| Купа | `heap_4` (злиття вільних блоків, є `xPortGetMinimumEverFreeHeapSize`; `heap_1` її не має) |
| Файли ядра | `tasks.c`, `list.c`, `queue.c`, `port.c`, `portasm.c`, `heap_4.c`. Без `timers.c`, `event_groups.c`, `stream_buffer.c` |
| Конфігурація | [`firmware/Os/Inc/FreeRTOSConfig.h`](../firmware/Os/Inc/FreeRTOSConfig.h) |
| Прапори | `-Os -flto`; `port.c` і `portasm.c` без LTO (див. журнал проблем, п. 1) |

Щоб помістити ядро в 32 KB flash, ініціалізацію периферії переписано з HAL на LL/регістри (з HAL лишились `stm32c0xx_hal.c` і `hal_cortex.c`): 30 928 → 24 396 B. Super loop перезібрано з тими самими LL-драйверами і переміряно. Це базова лінія для порівняння (`docs/metrics/superloop-ll/`).

## 2. Шари

Додано шар `Os` (`firmware/Os/`). App, Devices та Interfaces про ОС не знають, тому хостові тести збираються без ядра.

```text
Core ──> Os ──> App ──> Devices ──> Interfaces
  │       └──> FreeRTOS (Middlewares)
  └──> Platform ──> HAL/LL
```

| Шар | Що робить у ЛР4 |
|---|---|
| `Os/Src/os.c` | створює задачі, мютекси і чергу; обгортає `app_hw_t` (I²C, SPI, ADC, UART під мютексами, `delay_ms` → `vTaskDelay`); хуки ядра; команди `tasks`, `os`, `hog` |
| `App` | замість `app_poll()` дає кроки задач (`app_cli_step`, `app_sense_step`, `app_oled_step`, `app_log_step`, …) і функції «скільки чекати до наступного запуску». З ОС говорить через `app_os_t`: `post(req, arg)` (розбудити задачу або поставити запит у чергу) і `command(argc, argv)` (команди ОС у CLI) |
| `Platform` | кільце міток часу кнопки замість одного прапорця; вкладена критична секція `board->critical` (PRIMASK) |
| `Core` | `main()` викликає `os_start()`; `SysTick_Handler` → `HAL_IncTick()` + `os_tick()`; EXTI/USART ISR → `os_button_isr()` / `os_uart_isr()`; `SVC_Handler`/`PendSV_Handler` дає порт |

`make check-deps` перевіряє нову матрицю: `Os → App, Devices, Interfaces, RTOS`; `Core → Os`. Порушень 0.

## 3. Задачі

| Задача | Пріоритет | Стек, слова | Пробудження | Що виконує |
|---|---|---|---|---|
| `button` | 5 | 160 | лічильне сповіщення з EXTI | `app_button_step` поки є події в кільці: зміна режиму, паркування, подія `mode` |
| `sense` | 4 | 160 | `xTaskDelayUntil`, період `per_sense` (100 ms, `period sense`); якщо дедлайн пропущено — новий відлік від «зараз» і сон на повний період | 4 × ADC → lux → стеження → серво |
| `cli` | 3 | 320 | сповіщення з USART RX ISR | самоперевірка і `app_init` при старті, потім створює решту задач; розбір рядків, усі команди, дамп журналу |
| `oled` | 2 | 160 | `ulTaskNotifyTake` з таймаутом до наступного кадру; `app_redraw()` будить одразу | кадр OLED (500 ms, `period oled`), повторне підключення OLED раз на 5 s |
| `stream` | 2 | 160 | таймаут 1 s або `stream on` | рядок `STREAM` |
| `journal` | 1 | 192 | черга `q_log` (4 × 8 B) з таймаутом до наступного запису | періодичний запис (10 s), запис за подією (`LOG`), `log fill n` (`FILL`), повторне підключення SD раз на 10 s |
| `IDLE` | 0 | 64 | — | ядро |

Пріоритети за дедлайнами з [`tasks.md`](tasks.md): кнопка (50 ms) і вимірювання (період 100 ms) вище за все, що довго тримає шину. Найдовші операції (OLED flush до 130 ms, запис SD-блока 24 ms, дамп журналу до 1 s) — у найнижчих задачах або в `cli`, яку витісняють `button` і `sense`. `log fill` виконується в `journal`, а не в `cli`, тому CLI лишається чутливим під час довгого запису. Розміри стеків підібрано за `stack_free_min_words` після всіх сценаріїв (запас ≥ 33 слів, див. звіт).

Політика перевантаження `sense`: якщо крок (5.4 ms) довший за період, `xTaskDelayUntil` уже не блокує, і задача з пріоритетом 4 забирає весь процесор. Тому при пропуску дедлайна задача спить ще один повний період. Під перевантаженням вона працює рідше, пропуски рахує `JITTER missed`, а нижчі задачі отримують процесор (журнал проблем, п. 5).

`app_init()` (самоперевірка, відкриття журналу, екран) виконується **всередині задачі `cli`** після старту планувальника. Причина: на CM0 будь-який виклик API ядра до `vTaskStartScheduler()` лишає переривання вимкненими (`uxCriticalNesting` = 0xAAAAAAAA). Самоперевірці потрібні `HAL_Delay` і UART, тож вона мала б зависнути.

## 4. Синхронізація

| Об'єкт | Тип | Хто бере | Навіщо |
|---|---|---|---|
| `lock_i2c` | мютекс | `oled`, `cli` (самоперевірка) | одна транзакція I²C |
| `lock_spi` | мютекс (у варіанті `-DOS_SPI_BINSEM` — бінарний семафор) | `journal`, `cli` (`sd read`, `cal`, дамп) | береться на `select(true)`, віддається на `select(false)`: команда і дані SD-блока не переплітаються з іншою задачею |
| `lock_adc` | мютекс | `sense`, `cli` | одне перетворення |
| `lock_uart` | мютекс | усі, хто друкує | один `app_out` = цілий рядок у консолі |
| `q_log` | черга 4 × `{req, arg}` | `cli`, `button` → `journal` | `LOG`, `FILL n`; переповнення → `ERR log fill busy` і лічильник `q_full` |
| сповіщення | `vTaskNotifyGiveFromISR` / `xTaskNotifyGive` | ISR → `button`, `cli`; `cli` → `oled`, `stream` | найдешевший механізм пробудження, лічильний: жодне натискання не втрачається |
| `board->critical` | PRIMASK | `app_evt`, `app_stat` (лічильники perf) | короткі оновлення спільних структур |

Таймаут взяття мютексу 200 ms. Якщо він минає, обгортка повертає `HW_TIMEOUT` і збільшує `lock_timeouts`. SPI береться з `portMAX_DELAY`, бо незавершена SD-транзакція гірша за очікування. Вкладеності мютексів немає, тож взаємне блокування неможливе.

## 5. Переривання і час

| Джерело | Пріоритет NVIC (2 біти) | Обробник |
|---|---|---|
| USART2 RX | 0 | байт у кільце, мітка EOL, `vTaskNotifyGiveFromISR(cli)` |
| EXTI13 (B1) | 1 | мітка `now_cyc` у кільце (16), `vTaskNotifyGiveFromISR(button)` |
| SysTick | 3 | `HAL_IncTick()`, потім `xPortSysTickHandler()` (після старту планувальника) |
| PendSV, SVC | 3 | порт FreeRTOS |

`reboot` і імітація втрати живлення викликають `NVIC_SystemReset()` із задачі. Перед цим Platform вимикає переривання й обнуляє `CONTROL`, щоб ядро перейшло з PSP на MSP. У моделі Wokwi без цього прошивка після скидання падала (журнал проблем, п. 10).

Один SysTick на 1 kHz для HAL і ядра, тому `now_cyc()` (такти від `uwTick` і `SysTick->VAL`) не змінився. У варіанті `-DOS_TICK_HZ=100` `main()` викликає `HAL_SetTickFreq(10 ms)`, щоб `uwTick` лишався в мілісекундах, а `cyc_now()` рахує через `SystemCoreClock / 1000`, а не через `LOAD`.

Драйвери Platform і Devices переписано так, щоб таймаут не спрацьовував хибно після витіснення: термін рахується від початку кожного кроку, а не всієї транзакції, і після його спливу умова перевіряється ще раз. Цикл синхронізації після запису `TXDR` в I²C (обхід «залишкового» TXIS у Wokwi з ЛР2) обмежено 1–2 ms і помилки не повертає: після витіснення TXIS уже означає запит наступного байта (журнал проблем, пп. 3–4).

## 6. Конфігурація (ключові пункти)

| Параметр | Значення | Чому |
|---|---|---|
| `configUSE_PREEMPTION` | 1 | мета роботи: витіснення довгих операцій |
| `configTICK_RATE_HZ` | 1000 (`OS_TICK_HZ`) | спільний з HAL; 100 Hz — сценарій 7.2.6 |
| `configMAX_PRIORITIES` | 6 | 0…5 за таблицею задач |
| `configTOTAL_HEAP_SIZE` | 6400 (`OS_HEAP_SIZE`) | 5976 B зайнято після створення всіх об'єктів, решта — запас |
| `configSUPPORT_DYNAMIC_ALLOCATION` | 1, static 0 | усе виділяється при старті, далі `malloc` не викликається |
| `configUSE_MUTEXES` | 1 | успадкування пріоритету |
| `configUSE_TIMERS`, event groups, stream buffers, recursive mutex, counting semaphores | 0 | не потрібні; flash |
| `configCHECK_FOR_STACK_OVERFLOW` | 2 | хук `vApplicationStackOverflowHook` → `FATAL stack overflow in <task>` |
| `configUSE_MALLOC_FAILED_HOOK` | 1 | `FATAL malloc failed <task>` |
| `configGENERATE_RUN_TIME_STATS` | 1 | лічильник = такти / 16 (1/3 µs), без ділень, переповнення через 1431 s; крок `now_cyc()` назад ігнорується (журнал проблем, пп. 6–7) |
| `configUSE_TRACE_FACILITY` | 0 | `uxTaskGetSystemState` замінено прямими запитами за хендлами: −390 B flash |
| `configUSE_TICK_HOOK` | 1 | вікна `LOAD` по 1 s |
| `traceTASK_SWITCHED_IN` | `os_trace_switch()` | облік часу IDLE для `LOAD` |
| `configASSERT` | лише з `-DOS_ASSERT` | +688 B, не вміщується у 32 KB разом з усім іншим |

## 7. Вимірювання ОС

| Метрика | Як | Команда |
|---|---|---|
| CPU на задачу | run-time stats, різниця від `tasks reset` | `tasks` → `TASK name prio run_us load_pm …` |
| Стек на задачу | `uxTaskGetStackHighWaterMark` (заповнення 0xA5 ядром) | `tasks` → `stack_words`, `stack_free_min_words` |
| Купа ОС | `xPortGetFreeHeapSize`, `xPortGetMinimumEverFreeHeapSize` | `tasks` → `HEAP free min_ever_free total`; `mem` → `heap=` (зайнято на піку) |
| `LOAD` | 1 − частка IDLE у вікні 1 s (хук тіку + `traceTASK_SWITCHED_IN`) | `stats` → `LOAD` (той самий формат, що в ЛР3) |
| Вартість тіку | `now_cyc` навколо `xPortSysTickHandler`, кожен 64-й тік | `os` → `tick_min/avg/max` |
| Перемикання контексту | `cli` (3) робить `xTaskNotifyGive(button)` (5) і знімає мітку; `button` після `ulTaskNotifyTake` знімає другу; 100 разів | `os` → `ctxsw_*` |
| ISR → задача | `btn_latency` (EXTI → початок обробки в `button`), `cmd_latency` (EOL у USART ISR → виконання в `cli`) | `stats` |
| Очікування SPI | час у `xSemaphoreTake(lock_spi)` | `os` → `spi_wait_*` |
| Розмір ядра | map-файл окремої збірки без LTO | `make compare` → [`metrics/comparison.md`](metrics/comparison.md) |
| Хронологія | службові піни: `P_TASK` (`sense`), `P_LONG` (OLED flush, запис журналу, `log fill`), `P_REACT` (`button`) | VCD у `docs/captures/rtos/` |

## 8. Варіанти збірки для сценаріїв розділу 7.2

`make variant VARIANT=<ім'я> VFLAGS=<прапори>` → `firmware/build-<ім'я>/firmware.elf`, далі `tools/scenarios.py --elf … <сценарій>`.

| Варіант | Прапори | Сценарій |
|---|---|---|
| основний | — | `os1_inversion_mutex`, `os3_starvation`, `os4_queue_full`, усі сценарії ЛР3 |
| `binsem` | `-DOS_SPI_BINSEM` | `os1_inversion_binsem` |
| `stack` | `-DOS_STACK_STREAM=100u` | `os2_stack_overflow` |
| `heap` | `-DOS_HEAP_SIZE=4096` | `os5_heap_exhausted` |
| `tick100` | `-DOS_TICK_HZ=100` | `s1_idle`, `s2_nominal`, `s3_worst` з тіком 100 Hz |

## 9. Пам'ять

| | super loop (LL) | FreeRTOS |
|---|---|---|
| FLASH | 24 396 B | 32 684 B (99.74 % з 32 KB) |
| RAM (статично, з резервом стека в лінкер-скрипті) | 6 360 B (резерв 2 048 B) | 12 208 B (резерв 768 B), з них купа ОС 6 400 B |
| Ядро (map, без LTO) | — | 5 507 B flash, 252 B RAM + купа |
| Адаптер `os.c` (map, без LTO) | — | 3 998 B flash, 370 B RAM |
| Стек MSP (`mem`) | 7 976 B області, використано 1 032 B (усі задачі на одному стеку) | 848 B області, використано 280 B (лише `main` до старту і переривання) |
| Стеки задач (у купі ОС) | — | 1 216 слів = 4 864 B, на піку зайнято 872 слова = 3 488 B (72 %) |

Вільного flash лишилось 84 B. Подальші функції потребують або чіпа з 64 KB, або відмови від частини діагностики.
