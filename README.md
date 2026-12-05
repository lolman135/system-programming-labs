# Геліостат на STM32 (NUCLEO-C031C6)

Двовісна платформа сонячної панелі, що стежить за найяскравішим джерелом світла: чотири фоторезистори, два серво, OLED SSD1306, microSD. Розробка й перевірка ведуться в симуляторі Wokwi.

## Швидкий старт

Потрібно: Docker, `wokwi-cli` і змінна `WOKWI_CLI_TOKEN`, Python 3.

```sh
git submodule update --init   # FreeRTOS-Kernel V11.3.3 (firmware/Middlewares/FreeRTOS)
make image        # образ із тулчейном (один раз)
make build        # прошивка: firmware/build/firmware.{elf,hex,bin}
make check-deps   # перевірка правил залежностей між шарами
make flash        # запуск у Wokwi, очікування SELFTEST END без FAIL
make sim-test     # сценарії tests/sim/*.yaml (самоперевірка, CLI, відгук LDR)
make test         # хостові unit-тести + покриття (tests/build/coverage/index.html)
make scenarios    # сценарії вимірювань ЛР3 → docs/metrics/logs/, docs/captures/lr3/ (S="s1_idle x1_long_vs_periodic" — вибірково)
make metrics      # зведення логів і VCD → docs/metrics/summary.md
make mem          # пам'ять: секції, модулі, символи, -fstack-usage → docs/metrics/memory.md
make decode       # декодування записів шин ЛР2 sigrok-cli → docs/captures/decoded/
make compare      # ЛР4: super loop vs FreeRTOS (логи, ELF, map без LTO) → docs/metrics/comparison.md
make variant VARIANT=binsem VFLAGS=-DOS_SPI_BINSEM   # варіант збірки для сценаріїв ОС → firmware/build-binsem/
make monitor      # інтерактивна консоль (115200 8N1), команда help
```

## Структура

```text
docker/Dockerfile        тулчейн із зафіксованими версіями
firmware/                Core (CubeMX) · Drivers (HAL/LL) · Interfaces · Platform · Devices · App · Os (ЛР4) · Middlewares/FreeRTOS · build.mk
tools/                   check_deps.py · scenarios.py · metrics.py · mem.py · captures.py · decode.py · vcd_tool.py
tests/host/              хостові unit-тести (assert.h) і fake-шини
tests/sim/               сценарії Wokwi
docs/PRD.md              вимоги
docs/hardware-components.md
docs/pinout.md           піни, адреси, живлення, шини, конфлікти, інструкція з підключення
docs/architecture.md     шари, правила залежностей, CubeMX, версії, component diagram
docs/captures/           VCD + UART-логи + параметри записів, decoded/, analysis.md
docs/testing.md          хостові тести, покриття, тестові вектори з VCD
docs/tasks.md            задачі super loop: період/подія, дедлайн, ISR, службові GPIO
docs/metrics/            логи прогонів (logs/), summary.md, memory.md
docs/captures/lr3/       записи аналізатора ЛР3 (кнопка, довгі операції)
docs/limitations.md      реєстр обмежень super loop
docs/baseline-lab4.md    базова лінія для ЛР4
docs/lab3-report.md      звіт ЛР3
docs/rtos-design.md      ЛР4: задачі, пріоритети, синхронізація, конфігурація FreeRTOS
docs/comparison.md       ЛР4: порівняння super loop і FreeRTOS, перевірка гіпотез H1–H8
docs/lab4-report.md      звіт ЛР4
docs/metrics/superloop-ll/  ЛР4: базова лінія (super loop на LL-драйверах): ELF, map, логи
docs/metrics/rtos/       ЛР4: прошивка FreeRTOS: ELF, map, логи; rtos-os/ і rtos-tick100/ — сценарії ОС
diagram.json             схема Wokwi
```
