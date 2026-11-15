# Геліостат на STM32 (NUCLEO-C031C6)

Двовісна платформа сонячної панелі, що стежить за найяскравішим джерелом світла: чотири фоторезистори, два серво, OLED SSD1306, microSD. Розробка й перевірка ведуться в симуляторі Wokwi.

## Швидкий старт

Потрібно: Docker, `wokwi-cli` і змінна `WOKWI_CLI_TOKEN`, Python 3.

```sh
make image        # образ із тулчейном (один раз)
make build        # прошивка: firmware/build/firmware.{elf,hex,bin}
make check-deps   # перевірка правил залежностей між шарами
make flash        # запуск у Wokwi, очікування SELFTEST END без FAIL
make sim-test     # сценарії tests/sim/*.yaml (самоперевірка, CLI, відгук LDR)
make test         # хостові unit-тести + покриття (tests/build/coverage/index.html)
make captures     # записи логічного аналізатора → docs/captures/*.vcd
make decode       # декодування записів sigrok-cli → docs/captures/decoded/
make monitor      # інтерактивна консоль (115200 8N1), команда help
```

## Структура

```text
docker/Dockerfile        тулчейн із зафіксованими версіями
firmware/                Core (CubeMX) · Drivers (HAL) · Interfaces · Platform · Devices · App · build.mk
tools/                   check_deps.py · captures.py · decode.py · vcd_tool.py
tests/host/              хостові unit-тести (assert.h) і fake-шини
tests/sim/               сценарії Wokwi
docs/PRD.md              вимоги
docs/hardware-components.md
docs/pinout.md           піни, адреси, живлення, шини, конфлікти, інструкція з підключення
docs/architecture.md     шари, правила залежностей, CubeMX, версії, component diagram
docs/captures/           VCD + UART-логи + параметри записів, decoded/, analysis.md
docs/testing.md          хостові тести, покриття, тестові вектори з VCD
diagram.json             схема Wokwi
```
