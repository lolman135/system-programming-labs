# Записи логічного аналізатора

> **ЛР3.** Записи часових характеристик super loop лежать у [`lr3/`](lr3/) і створюються `make scenarios` (`tools/scenarios.py`), опис — у [`../baseline-lab4.md`](../baseline-lab4.md). Записи шин нижче зроблено прошивкою ЛР2: команд `cap <name>` у прошивці ЛР3 немає, тому `tools/captures.py` відтворює їх лише на тегу `lab2`.

Форма B: компонент `wokwi-logic-analyzer`, 8 каналів, файли VCD. Кожен запис відтворюється однією командою (на тегу `lab2`):

```sh
python3 tools/captures.py                       # усі записи
python3 tools/captures.py spi_sd_write-readback # один запис
python3 tools/captures.py --list                # перелік
```

`tools/captures.py` для кожного запису:
1. копіює `diagram.json` і перепідключає канали D0…D7 аналізатора на потрібні сигнали (решта схеми не змінюється, крім явних `patch` для аномалій);
2. вмикає тригер `level`/`high` на канал з `DBG_TRIG` (PB10);
3. запускає `wokwi-cli` зі сценарієм: дочекатися `READY` → (за потреби змінити `lux`) → надіслати команду `cap <name>` → дочекатися `CAP END`;
4. зберігає `<name>.vcd` (сигнали), `<name>.log` (UART, тобто що «думала» прошивка) і `<name>.json` (параметри запису).

Прошивка піднімає `DBG_TRIG` безпосередньо перед транзакцією і опускає одразу після. Тому в режимі `level` у файл потрапляє лише вікно цієї транзакції, без трафіку старту й фонових оновлень OLED. Час у VCD відраховується від старту симуляції, одиниця — 1 ns.

**Частота дискретизації.** Wokwi пише VCD подієво: кожна зміна рівня з точністю до 1 ns, тобто еквівалент 1 GS/s без обмеження глибини, крім `bufferSize` = 10⁶ подій. Для PulseView при імпорті VCD задається downsampling. Для SPI на 12 MHz потрібно щонайменше 4 відліки на період, тобто ≥ 50 MS/s (дільник ≤ 20). Для I²C 100 kHz і UART 115200 вистачає 1–2 MS/s.

**Однакові мітки часу.** Wokwi змінює дані в ту саму наносекунду, що й тактовий фронт (SDA разом зі спадом SCL, MOSI разом зі спадом SCK). Порядок рядків у VCD при цьому довільний. Декодер, що обробляє події строго за порядком у файлі, бачить хибні START/STOP. `tools/vcd_tool.py` упорядковує події з однаковою міткою (спад такту → дані → фронт такту). Для PulseView це не проблема, бо він працює з дискретизованими відліками.

## Перелік

| Файл | Команда | Канали | Що видно | Статус |
|---|---|---|---|---|
| `i2c_oled_cmd-data-write` | `cap i2c` | D0 SCL (PB8), D1 SDA (PB9), D2 TRIG | probe 0x3C; команда `00 81 7F`; вікно `00 21 00 0F 22 07 07`; 16 байтів GDDRAM `40 01 02 04…` | OK |
| `i2c_oled_nack-wrong-address` | `cap i2c-nack` | D0 SCL, D1 SDA, D2 TRIG | свідома аномалія: адреса 0x3D → NACK у 9-му такті, STOP | NACK, як очікувалось |
| `i2c_oled_read-status-ff` | `cap i2c-read` | D0 SCL, D1 SDA, D2 TRIG | аномалія: читання статусу — ACK адреси `0x79`, далі `FF` і NACK майстра; HAL повертає OK | розбіжність HAL/шина |
| `spi_sd_init-identify` | `cap spi-init` | D0 SCK (PB3), D1 MOSI (PB5), D2 MISO (PB4), D3 CS (PB0), D4 TRIG | 80 тактів при CS = High; CMD0 → `01`; CMD8 → `01 00 00 01 AA`; CMD55/ACMD41 → `01`/`00`; CMD58 → `00 C0 FF 80 00`; CMD9 → CSD; CMD10 → CID | OK |
| `spi_sd_write-readback` | `cap spi-rw` | як вище | CMD24 (адреса `0x3FFF`) → `00`, токен `FE`, 512 B, CRC16 `49 73`, data response `05`, 17 B busy; CMD13 → `00 00`; CMD17 → токен, ті самі 512 B, CRC `49 73` | OK |
| `spi_sd_cs-disconnected` | `cap spi-init` | як вище; **дріт `sd:CS` видалено** | свідома аномалія: CMD0 повторюється 10 разів, MISO = `FF`; прошивка → `TIMEOUT stage=cmd0` | TIMEOUT, як очікувалось |
| `pwm_servo_sweep` | `cap pwm` | D0 PWM_AZ (PA6), D1 PWM_EL (PA7), D2 TRIG | AZ 0/90/180° і EL 0/45/90° по 50 ms | OK |
| `uart_console_message` | `cap uart` | D0 TX (PA2), D1 RX (PA3), D2 TRIG | `UART-CAP U 0123456789\r\n` на 115200 8N1 | OK |
| `adc_ldr_sampling` | `cap adc` | D0 ADC_MARK (PA15), D1 TRIG | 10 раундів × 4 перетворення, період 100 ms; перед записом lux = 2000/1000/100/10 | OK |

## Попередні вимірювання (`tools/vcd_tool.py`)

Незалежний декодер на Python для перехресної перевірки. Декодування штатними декодерами sigrok — `make decode` → [`decoded/`](decoded/), аналіз і порівняння зі специфікаціями — [`analysis.md`](analysis.md).

| Запис | Виміряно | Розрахунок / очікування |
|---|---|---|
| I²C | SCL 10.000 µs (100 kHz); між байтами до 14.25 µs | TIMINGR → 103.9 kHz без t_SYNC; Standard mode ≤ 100 kHz |
| I²C | TRIG↑ → перший START = 1.44 ms | `HAL_Delay(1)` охоронного інтервалу (1–2 ms) |
| SPI init | SCK 2.65–2.68 µs (373–377 kHz) | 48 MHz / 128 = 375 kHz |
| SPI робота | SCK 80–100 ns (10–12.5 MHz) | 48 MHz / 4 = 12 MHz |
| SPI запис блока | CS low 21.7 ms на 544 байти | 544 · 8 / 12 MHz = 0.36 ms → накладні витрати HAL домінують (~40 µs/байт) |
| PWM | 20.000 ms; 1000.000 / 1500.000 / 2000.000 µs (AZ); 1000 / 1250 / 1500 µs (EL) | 20 ms; 1000 + кут · 1000 / 180 µs |
| UART | біт 8.68–8.70 µs, 23 кадри, 0 помилок стоп-біта | BRR = 417 → 8.6875 µs |
| ADC | мітка 29.4 µs × 40; період раунду 99.4–100.0 ms; крок між каналами 1.32–1.35 ms | 2.17 µs власне перетворення + HAL; 100 ms розклад |

Відтворити: `python3 tools/vcd_tool.py docs/captures/<file>.vcd {i2c|spi|uart|pwm <lines>|pulses <line>|info}`.
