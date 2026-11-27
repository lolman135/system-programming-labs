# Базова лінія для ЛР4

Цей документ фіксує, **як** вимірювався super loop у ЛР3 і **що** вийшло. У ЛР4 (та сама плата, той самий продукт, але з ОС) ці сценарії і цей інструментарій використовуються без змін. Порівнювати можна лише результати однієї методики.

## 1. Умови вимірювань

| Параметр | Значення |
|---|---|
| Стенд | Wokwi (форма B), `diagram.json` з репозиторію; варіанти схеми генерує `tools/scenarios.py` (поле `patch`/`extra`) |
| МК | STM32C031C6, HSI 48 MHz, flash 1 WS (`sysclk_hz=48000000` у самоперевірці) |
| Збірка | `make build`: `-Os -flto`, `nano.specs`; FLASH 30 928 B, RAM 6 872 B |
| Ідентифікатор прошивки | `src=59a85c56` у рядках `BOOT` і `STATS BEGIN` (SHA-1 вихідних файлів, `FW_SRC` у `build.mk`). Усі логи в `docs/metrics/logs/` мають однаковий `src` |
| UART | USART2 115 200 8N1, приймання в ISR, кільце 128 B, черга міток EOL на 16 |
| I²C / SPI | I²C1 100 kHz (фактично 103 896 Hz за самоперевіркою), SPI1 12 MHz після ініціалізації SD |
| Вимірювальний код | увімкнений завжди (немає окремої «release» збірки): `perf`, `evt`, службові GPIO |
| Час | **симульований**: лічильник тактів на SysTick і час симулятора в VCD |

## 2. Інструментарій

### 2.1. Вимірювання у прошивці

| Механізм | Де | Як працює |
|---|---|---|
| Лічильник тактів | `Platform/Src/platform.c: cyc_now()`, контракт `hw_time_t.now_cyc` | Cortex-M0+ не має DWT CYCCNT. Тому `cyc = uwTick × (LOAD+1) + (LOAD − VAL)`. Читання повторюється, поки `uwTick` не стабілізується. Якщо SysTick уже pending, а `VAL` перезавантажився, додається 1 мс (так буває всередині ISR із пріоритетом вище SysTick). Переповнення через 2³² / 48 MHz = 89.5 s, різниці беруться за модулем 2³². `now_us` переповнюється через 71.6 хв |
| Час задачі | `app_poll()` | `now_cyc` до і після кожної задачі, що повернула `true`; `perf_add()` дає min/avg/max/n (сума в 64 бітах) |
| Період циклу | `ST_LOOP` | від початку одного проходу `app_poll()` до початку наступного |
| Джитер | `perf_jitter_mark()` на початку тіла `sense`/`oled`/`log` | `dt − period` зі знаком; `missed += dt/period − 1`, якщо `dt ≥ 2·period`; гістограма за модулем: < 100 µs, < 1 ms, < 10 ms, < 100 ms, ≥ 100 ms. Примусове оновлення OLED не рахується як періодичний запуск |
| Реакція на кнопку | EXTI ISR ставить мітку `now_cyc`; `task_button` рахує `now_cyc − мітка` на вході | `btn_latency` = від спаду PC13 до початку обробки |
| Реакція на команду | USART ISR ставить мітку на `\r`/`\n`; `cli_feed` бере її перед виконанням рядка | `cmd_latency` = від останнього байта команди до початку виконання (відповідь починається одразу) |
| Навантаження CPU | вікна по 1 s | частка часу в задачах, що працювали, ‰; `last` — останнє вікно, `max` — найгірше |
| Стек | `platform_stack_paint()` на старті (до `HAL_Init`) | заповнення `0xDEADBEEF` від `_end` до MSP − 64 B; `mem` шукає перше змінене слово знизу |
| Журнал подій | `app_evt()` | кільце на 64 записи `t_us, name, arg`: boot, ready, first_ldr, btn_irq, btn_react, mode, log_write, log_fail, cmd_rx, cmd_done, oled/sd lost/back |
| Вартість вимірювань | `stats` → `OVERHEAD` | один виклик `now_cyc` = 550 тактів, імпульс probe = 1 145 тактів, 1000 ітерацій `volatile`-циклу = 84 720 тактів (симульовано) |

### 2.2. Команди прошивки

| Команда | Вивід | Призначення |
|---|---|---|
| `stats` | `STATS BEGIN t_ms fw src` · `STAT name n min_us avg_us max_us` (loop, cli, button, sense, oled, journal, stream, retry, btn_latency, cmd_latency, uart_tx) · `JITTER name period_us n min_us max_us missed hist` · `OVERHEAD` · `LOAD last_pm max_pm windows` · `CNT …` · `STATS END` | усі метрики від останнього `stats reset` |
| `stats reset` | `OK stats reset t_ms=` | початок вимірювального вікна |
| `evt` | `EVT BEGIN n lost` · `EVT t_us name arg` · `EVT END` | журнал подій (очищується після виводу) |
| `mem` | `MEM stack_used stack_area stack_free ctx heap` | глибина стека (stack painting) |
| `period sense\|oled <ms>` | `OK period sense= oled=` | зміна навантаження; скидає статистику |
| `fault oled\|sd\|powerloss\|off` | `OK fault= t_ms=` | емуляція відмов: OLED переходить на адресу 0x3D (NACK); SD — CS не активується; powerloss — `NVIC_SystemReset()` посеред передачі блока 512 B |
| `log fill <n>` | `OK log fill n= status= ms=` | n записів у журнал поспіль: керована довга операція |
| `trig on\|off` | `OK trig=` | вікно запису аналізатора (PB10) |

### 2.3. Хост-скрипти

| Команда | Що робить |
|---|---|
| `make scenarios` / `python3 tools/scenarios.py [імена]` | генерує YAML-сценарій Wokwi і варіант `diagram.json` (канали аналізатора, `patch` — видалити провід, `extra` — додати провід), запускає `wokwi-cli`, пише `docs/metrics/logs/<ім'я>.log`, для сценаріїв із `channels` — `docs/captures/lr3/<ім'я>.vcd` + `.json` (канали, тригер) |
| `python3 tools/scenarios.py --list` / `--yaml <ім'я>` | список сценаріїв / показати згенерований YAML |
| `make metrics` | `tools/metrics.py`: розбирає всі логи й VCD → `docs/metrics/summary.md` (таблиці задач, порівняння з PRD, пам'ять, старт, точка зламу, тривалий прогін, аналізатор) |
| `make mem` | `tools/mem.py`: секції release-ELF, розміри модулів (окрема збірка без LTO з `-fstack-usage` у `firmware/build-mem`), 20 найбільших символів, 15 найбільших кадрів стека → `docs/metrics/memory.md` |
| `make test`, `make sim-test` | хостові тести (зокрема модель замкненого контуру FR-05) і базові сценарії Wokwi |

### 2.4. Логічний аналізатор

`wokwi-logic-analyzer`, 8 каналів, `triggerMode=level`, `triggerLevel=high`, тригер на `TRIG` (PB10). Призначення каналів задає поле `channels` сценарію, воно ж записується в `<ім'я>.json` поруч із VCD:

| Сигнал | Пін | Значення |
|---|---|---|
| `BTN` | PC13 | кнопка B1 (0 = натиснута) |
| `P_TASK` | PB13 | тіло `sense` |
| `P_LONG` | PB14 | OLED flush, запис журналу, `log fill` |
| `P_REACT` | PB15 | тіло `button` |
| `TRIG` | PB10 | вікно запису |

`tools/metrics.py` рахує ширини імпульсів і затримку `BTN ↓ → P_REACT ↑`. Ті самі VCD відкриваються в PulseView так само, як у ЛР2.

## 3. Сценарії

Кожен сценарій починається з холодного старту симуляції й очікування `READY`. Освітленість LDR задається `set-control … lux`, кнопка — `set-control btn_b1 pressed 1/0` (утримання 30 ms, дребезг у схемі вимкнено). Точні кроки — `python3 tools/scenarios.py --yaml <ім'я>`.

| Сценарій | Розділ методички | Що робиться | Тривалість (симуляція) |
|---|---|---|---|
| `s1_idle` | S1 | без команд, сталі 500 lux, 10 s вільної роботи; на старті — `evt` (час старту) | ≈ 11 s |
| `s2_nominal` | S2 | `stream on`, джерело світла переміщується 5 разів, `status` кожні 2 s, 2 натискання B1 | ≈ 15 s |
| `s3_worst` | S3 | `period sense 20`, `period oled 100`, `stream on`, 5 циклів: `log fill 20` + натискання під час нього, `status`, `log` (дамп журналу, до 110 рядків) + натискання під час нього, переміщення світла | ≈ 10 s |
| `x1_long_vs_periodic` | 6.2.1 | `log fill 100` (≈ 2.4 s записів SD) на тлі `sense` кожні 100 ms; VCD: P_TASK, P_LONG, P_REACT | ≈ 5 s |
| `x2_button_storm` | 6.2.2 | 40 натискань із періодом 80 ms під час `log fill 150`; VCD: BTN, P_REACT, P_LONG, P_TASK | ≈ 5 s |
| `x2b_button_latency` | 6.2.2 | 3 пари натискань із інтервалом 60 ms; анотований запис затримки реакції | ≈ 3 s |
| `x2c_button_random` | 6.2.2 | 40 натискань у псевдовипадкові моменти (інтервали 150–450 ms, LCG із seed 3) при навантаженні S2 | ≈ 13 s |
| `x3_uart_flood` | 6.2.3 | 30 × `status` однією пачкою; рядок 300 B; `log fill 40` + ще 30 × `status` під час нього | ≈ 10 s |
| `x4_device_fail` | 6.2.4 | `fault oled` 6 s → `fault off`; `fault sd` 11 s → `fault off`; після кожного кроку `status`, далі `log fill 3` | ≈ 37 s |
| `x4b_no_sd_at_boot` | 6.2.4, FR-13 | провід `sd:CS` видалено; старт, `status`, `log`, натискання | ≈ 4 s |
| `x4c_sda_to_gnd` | 6.2.4 | додано провід PB9 (SDA) → GND; старт і 9 s роботи | ≈ 10 s |
| `x5_breaking_point` | 6.2.5 | `period sense` 50 → 20 → 10 → 7 → 5 → 3 → 1 ms, потім `period oled` 200 → 100 → 50 ms; по 3 s і `stats` на кожен крок | ≈ 33 s |
| `x6_long_run` | 6.2.6 | S2 (stream, світло змінюється кожні 20 s), `stats` кожні 20 s, 140 s | ≈ 141 s |
| `s1_idle` (подія `evt`) | 6.2.7 | час від скидання до `READY` і до першого виміру LDR | — |
| `x8_powerloss` | 6.2.8 | `log fill 5`, `log`, `fault powerloss`, `log fill 5` → скидання посеред запису блока; після старту очікування `OK sd back`, `log`, `log fill 2`, `log` | ≈ 15 s |
| `fr03_tracking` | FR-03/04 | світло зліва, потім зверху, потім зміна TL на 6 % (нижче зони нечутливості) | ≈ 6 s |
| `fr07_night` | FR-07 | 1 lux на всіх LDR до `EV mode=NIGHT`, потім 500 lux до `EV mode=AUTO` | ≈ 13 s |
| `fr09_journal` | FR-09/11 | 62 s роботи з одним натисканням B1, потім `log` | ≈ 63 s |
| `fr12_cal` | FR-12 | TL = 600 lux, решта 500 (емульований розкид датчиків), `cal`, `reboot`, `status` | ≈ 3 s |
| `fr13_no_oled` | FR-13 | провід `oled:SDA` видалено; старт, світло зліва, 6 s роботи | ≈ 7 s |

Обмеження стенда: безкоштовний план Wokwi закриває сесію `wokwi-cli` через 5 хв реального часу (`API Error: Connection timed out after 5 minutes`). Симуляція йде приблизно вдвічі повільніше за реальний час, тому найдовший прогін — 140 s замість години. Переповнення 32-бітного лічильника тактів (89.5 s) у ньому відбувається один раз. Переповнення `now_us` (71.6 хв) перевіряється лише хостовим тестом `counter_wrap`.

## 4. Фінальні метрики ЛР3

Збірка `src=59a85c56`, усі значення симульовані.

| Метрика | S1 | S2 | S3 | Вимога | Спосіб |
|---|---|---|---|---|---|
| `btn_latency` max | — | 0.2 ms | 666.6 ms | ≤ 50 ms | лічильник; аналізатор |
| `cmd_latency` max | 0.2 ms | 11.5 ms | 87.4 ms | ≤ 100 ms | лічильник |
| джитер `sense` min…max | −0.1…+0.2 ms | −41.6…+4.5 ms | −14.3…+706.7 ms | — | лічильник |
| пропуски `sense` | 0 | 0 | 259 | 0 | лічильник |
| джитер `oled` max / пропуски | 0.1 ms / 0 | 12.7 ms / 0 | 656.8 ms / 36 | ≥ 2 Hz | лічильник |
| найдовший прохід циклу | 37.2 ms | 87.4 ms | 793.5 ms | — | лічильник |
| навантаження CPU max (1 s) | 11.5 % | 28.3 % | 84.9 % | — | лічильник |
| `sense` / `oled` / `journal` / `stream`, max | 5.5 / 31.5 / 24.6 / — ms | 5.9 / 101.3 / 24.6 / 8.6 ms | 6.1 / 73.3 / 24.6 / 9.0 ms | — | лічильник; `P_TASK`, `P_LONG` |
| стек (painting) / heap | 1 128 B / 0 | 1 128 B / 0 | 1 128 B / 0 | — | `mem` |

| Сценарій 6.2 | Ключовий результат |
|---|---|
| `x1_long_vs_periodic` | `log fill 100` = 2 444 ms (`P_LONG`); `sense` джитер max 2 361 ms, 23 пропуски |
| `x2_button_storm` | 40 фронтів → 1 подія; затримка 3 670.9 ms (аналізатор 3 670.8 ms) |
| `x2c_button_random` | 40/40 подій; `btn_latency` 0.027 / 0.237 / 4.224 ms; `cmd_latency` max 133.7 ms (команда одразу після старту) |
| `x3_uart_flood` | 37 відповідей із 60; `rx_dropped=152`, `eol_dropped=7`; `cmd_latency` max 1 130 ms |
| `x4_device_fail` | `retry` max 255.3 ms; джитер `sense` max 163.6 ms, 1 пропуск; відновлення OLED ≤ 5 s, SD ≤ 10 s |
| `x4c_sda_to_gnd` | спроба відновлення OLED = 21.0 ms раз на 5 s; джитер `sense` ±21.1 ms |
| `x5_breaking_point` | перші пропуски `sense` при 10 ms; насичення ≈ 5.8 ms (≈ 170 Hz, 97 %); OLED 50 ms: пропусків немає, найдовший прохід 30.4 ms |
| `x6_long_run` | 140 s, 710 255 проходів, 1 407 `sense`, 3 пропуски (від самого `stats`), стек 1 128 B незмінний, `log_err=0` |
| `s1_idle` (старт) | `READY` 618.1 ms, перший запис журналу 745.5 ms, перший LDR 751.1 ms |
| `x8_powerloss` | журнал цілий (`bad=0`); SD повертається через 10 s повтором |
| пам'ять | FLASH 30 928 B (94.4 %), RAM 6 872 B (55.9 %), `ctx` 3 848 B |
| вартість вимірювань | `now_cyc` 550 тактів, probe 1 145 тактів, `volatile`-цикл 84.7 такту/ітерацію |

Повні таблиці — у [`metrics/summary.md`](metrics/summary.md) і [`metrics/memory.md`](metrics/memory.md).

## 5. Гіпотези для ЛР4

З реєстру обмежень ([`limitations.md`](limitations.md)):

| № | Метрика | ЛР3 (super loop) | Очікування ЛР4 (ОС) |
|---|---|---|---|
| H1 | `btn_latency` max у S3 | 666.6 ms | ≤ 1 ms |
| H2 | джитер `sense` max у S3 / `missed` | 706.7 ms / 259 | ≤ 1 ms / 0 |
| H3 | частка часу CPU у задачах, S2 (з DMA) | 28.3 % | < 10 % |
| H4 | `x3_uart_flood`: `rx_dropped` / `cmd_latency` max | 152 B / 1 130 ms | 0 / ≤ 100 ms |
| H5 | `x4_device_fail`: джитер `sense` max / `missed` | 163.6 ms / 1 | ≤ 1 ms / 0 |
| H6 | `x2_button_storm`: `btn_events` із 40 | 1 | 40 |
| H7 | `x2c_button_random`: джитер `sense` max | 60.3 ms | ≤ 1 ms |
| H8 | ціна: FLASH / RAM / стек | 30 928 B / 6 872 B / 1 128 B | +5–9 KB / +2–4 KB (попередня оцінка) / стек на задачу; не вміститься без скорочення функцій |
