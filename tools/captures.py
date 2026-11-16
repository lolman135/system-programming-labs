import argparse
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_DIR = os.path.join(ROOT, "docs", "captures")

SIGNALS = {
    "SCL": "nucleo:PB8",
    "SDA": "nucleo:PB9",
    "SCK": "nucleo:PB3",
    "MOSI": "nucleo:PB5",
    "MISO": "nucleo:PB4",
    "CS": "nucleo:D10",
    "PWM_AZ": "nucleo:PA6",
    "PWM_EL": "nucleo:PA7",
    "TX": "nucleo:PA2",
    "RX": "nucleo:PA3",
    "ADC_MARK": "nucleo:PA15",
    "TRIG": "nucleo:PB10",
}

CAPTURES = [
    {
        "name": "i2c_oled_cmd-data-write",
        "command": "cap i2c",
        "channels": ["SCL", "SDA", "TRIG"],
        "purpose": "SSD1306 @0x3C: probe, 2-byte command 81 7F, window command, 16-byte GDDRAM data write",
    },
    {
        "name": "i2c_oled_nack-wrong-address",
        "command": "cap i2c-nack",
        "channels": ["SCL", "SDA", "TRIG"],
        "purpose": "deliberate anomaly: probe and write to 0x3D where no device answers",
    },
    {
        "name": "i2c_oled_read-status-ff",
        "command": "cap i2c-read",
        "channels": ["SCL", "SDA", "TRIG"],
        "purpose": "anomaly: status read, address is ACKed but Wokwi SSD1306 never drives SDA, HAL returns OK with 0xFF",
    },
    {
        "name": "spi_sd_init-identify",
        "command": "cap spi-init",
        "channels": ["SCK", "MOSI", "MISO", "CS", "TRIG"],
        "purpose": "SD SPI-mode init: 80 clocks, CMD0, CMD8, CMD55/ACMD41, CMD58, CMD9 (CSD), CMD10 (CID)",
    },
    {
        "name": "spi_sd_write-readback",
        "command": "cap spi-rw",
        "channels": ["SCK", "MOSI", "MISO", "CS", "TRIG"],
        "purpose": "CMD24 single block write with data token, data response and busy, CMD13 status, CMD17 read-back",
    },
    {
        "name": "spi_sd_cs-disconnected",
        "command": "cap spi-init",
        "channels": ["SCK", "MOSI", "MISO", "CS", "TRIG"],
        "purpose": "deliberate anomaly: sd:CS wire removed, card never selected, MISO stays high, CMD0 gets no R1",
        "patch": {"sd:CS": None},
    },
    {
        "name": "pwm_servo_sweep",
        "command": "cap pwm",
        "channels": ["PWM_AZ", "PWM_EL", "TRIG"],
        "purpose": "TIM3 CH1/CH2: AZ 0/90/180 deg and EL 0/45/90 deg, 50 ms each",
    },
    {
        "name": "uart_console_message",
        "command": "cap uart",
        "channels": ["TX", "RX", "TRIG"],
        "purpose": "USART2 TX of a known string, RX shows the command typed by the scenario",
    },
    {
        "name": "adc_ldr_sampling",
        "command": "cap adc",
        "channels": ["ADC_MARK", "TRIG"],
        "purpose": "10 rounds of 4-channel conversions at 100 ms period, ADC_MARK high during each conversion",
        "controls": [
            {"part-id": "ldr_tl", "name": "lux", "value": 2000},
            {"part-id": "ldr_tr", "name": "lux", "value": 1000},
            {"part-id": "ldr_bl", "name": "lux", "value": 100},
            {"part-id": "ldr_br", "name": "lux", "value": 10},
        ],
    },
]


def build_diagram(base, cap):
    d = json.loads(json.dumps(base))
    names = cap["channels"]
    for p in d["parts"]:
        if p["id"] == "logic":
            p["attrs"] = {
                "channelNames": ",".join(names),
                "triggerMode": "level",
                "triggerLevel": "high",
                "triggerPin": "D%d" % names.index("TRIG"),
            }
    conns = []
    for c in d["connections"]:
        if c[0].startswith("logic:") and c[0] != "logic:GND":
            continue
        patch = cap.get("patch", {})
        if c[0] in patch:
            if patch[c[0]] is None:
                continue
            c = [c[0], patch[c[0]]] + c[2:]
        conns.append(c)
    for i, n in enumerate(names):
        conns.append(["logic:D%d" % i, SIGNALS[n], "gray", []])
    d["connections"] = conns
    return d


def build_scenario(cap):
    lines = ["name: %s" % cap["name"], "version: 1", "steps:", '  - wait-serial: "READY"']
    for c in cap.get("controls", []):
        lines += [
            "  - set-control:",
            "      part-id: %s" % c["part-id"],
            "      name: %s" % c["name"],
            "      value: %s" % c["value"],
        ]
    if cap.get("controls"):
        lines.append("  - delay: 50ms")
    lines += ['  - write-serial: "%s\\n"' % cap["command"], '  - wait-serial: "CAP END"', "  - delay: 20ms"]
    return "\n".join(lines) + "\n"


def run(cap, base, wokwi, timeout_ms):
    os.makedirs(OUT_DIR, exist_ok=True)
    vcd = os.path.join(OUT_DIR, cap["name"] + ".vcd")
    log = os.path.join(OUT_DIR, cap["name"] + ".log")
    diag_path = os.path.join(ROOT, ".capture-diagram.json")
    with open(diag_path, "w") as f:
        json.dump(build_diagram(base, cap), f, indent=1)
    with tempfile.NamedTemporaryFile("w", suffix=".yaml", delete=False) as f:
        f.write(build_scenario(cap))
        scen = f.name
    cmd = [wokwi, "--quiet", "--timeout", str(timeout_ms), "--diagram-file", diag_path, "--scenario", scen,
           "--vcd-file", vcd, "--serial-log-file", log, ROOT]
    try:
        res = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    finally:
        os.unlink(scen)
        os.unlink(diag_path)
    meta = {
        "name": cap["name"],
        "command": cap["command"],
        "purpose": cap["purpose"],
        "channels": {"D%d" % i: {"signal": n, "pin": SIGNALS[n]} for i, n in enumerate(cap["channels"])},
        "trigger": {"mode": "level", "pin": "D%d" % cap["channels"].index("TRIG"), "level": "high", "signal": "TRIG (PB10)"},
        "timescale": "1 ns (event based VCD)",
        "controls": cap.get("controls", []),
        "patch": cap.get("patch", {}),
        "exit_code": res.returncode,
    }
    with open(os.path.join(OUT_DIR, cap["name"] + ".json"), "w") as f:
        json.dump(meta, f, indent=2)
        f.write("\n")
    return res


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("names", nargs="*")
    ap.add_argument("--wokwi", default=os.environ.get("WOKWI_CLI", "wokwi-cli"))
    ap.add_argument("--timeout", type=int, default=20000)
    ap.add_argument("--list", action="store_true")
    args = ap.parse_args()
    if args.list:
        for c in CAPTURES:
            print("%-30s %s" % (c["name"], c["purpose"]))
        return 0
    with open(os.path.join(ROOT, "diagram.json")) as f:
        base = json.load(f)
    selected = [c for c in CAPTURES if not args.names or c["name"] in args.names]
    failed = 0
    for cap in selected:
        res = run(cap, base, args.wokwi, args.timeout)
        ok = res.returncode == 0
        failed += 0 if ok else 1
        print("%-30s %s" % (cap["name"], "OK" if ok else "FAIL rc=%d" % res.returncode))
        if not ok:
            sys.stdout.write(res.stdout[-800:] + res.stderr[-800:])
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
