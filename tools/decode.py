import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAP_DIR = os.path.join(ROOT, "docs", "captures")
OUT_DIR = os.path.join(CAP_DIR, "decoded")

SPI_BUS = "spi:clk=SCK:mosi=MOSI:miso=MISO:cs=CS:cpol=0:cpha=0"
UART_FMT = ":baudrate=115200:data_bits=8:parity=none:stop_bits=1.0:format=hex"

I2C = {
    "rate": 10_000_000,
    "runs": [("I2C", ["-P", "i2c:scl=SCL:sda=SDA"], "i2c=start:repeat-start:stop:ack:nack:address-read:address-write:data-read:data-write:warnings")],
}
SPI = {
    "rate": 100_000_000,
    "runs": [
        ("MOSI", ["-P", SPI_BUS], "spi=mosi-transfer:warnings"),
        ("MISO", ["-P", SPI_BUS], "spi=miso-transfer"),
        ("SD", ["-P", SPI_BUS + ",sdcard_spi"], "sdcard_spi=cmd-reply"),
    ],
}
UART = {
    "rate": 10_000_000,
    "runs": [
        ("TX_PA2", ["-P", "uart:rx=TX" + UART_FMT], "uart=rx-data:rx-warnings"),
        ("RX_PA3", ["-P", "uart:rx=RX" + UART_FMT], "uart=rx-data:rx-warnings"),
    ],
}
PWM = {
    "rate": 1_000_000,
    "runs": [
        ("PWM_AZ", ["-P", "pwm:data=PWM_AZ"], "pwm=duty-cycle:period"),
        ("PWM_EL", ["-P", "pwm:data=PWM_EL"], "pwm=duty-cycle:period"),
    ],
}
MARK = {
    "rate": 10_000_000,
    "runs": [("ADC_MARK", ["-P", "pwm:data=ADC_MARK"], "pwm=duty-cycle:period")],
}

PLAN = {
    "i2c_oled_cmd-data-write": I2C,
    "i2c_oled_nack-wrong-address": I2C,
    "i2c_oled_read-status-ff": I2C,
    "spi_sd_init-identify": SPI,
    "spi_sd_write-readback": SPI,
    "spi_sd_cs-disconnected": SPI,
    "pwm_servo_sweep": PWM,
    "uart_console_message": UART,
    "adc_ldr_sampling": MARK,
}

ANN_RE = re.compile(r"^(\d+)-(\d+)\s+([\w.-]+):\s?(.*)$")


def parse_vcd(path):
    names = {}
    events = []
    t = 0
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if line.startswith("$var"):
                p = line.split()
                names[p[3]] = p[4]
            elif line.startswith("#"):
                t = int(line[1:])
            elif line[0] in "01xXzZ" and line[1:] in names:
                events.append((t, line[1:], line[0] if line[0] in "01" else "0"))
    return names, events


def normalize(src, dst, rate):
    names, events = parse_vcd(src)
    step_ns = 1_000_000_000 // rate
    t0 = min((t for t, _, _ in events if t > 0), default=0)
    state = {i: "0" for i in names}
    ordered = []
    for t, i, v in events:
        if t <= t0:
            state[i] = v
        else:
            ordered.append(((t - t0) // step_ns + 1, i, v))
    last = ordered[-1][0] if ordered else 1
    with open(dst, "w") as f:
        f.write("$timescale %dns $end\n$scope module logic $end\n" % step_ns)
        for i, n in names.items():
            f.write("$var wire 1 %s %s $end\n" % (i, n))
        f.write("$upscope $end\n$enddefinitions $end\n#0\n")
        for i in names:
            f.write("%s%s\n" % (state[i], i))
        cur = 0
        for t, i, v in ordered:
            if t != cur:
                f.write("#%d\n" % t)
                cur = t
            f.write("%s%s\n" % (v, i))
        f.write("#%d\n" % (last + rate // 10_000))
    return t0, step_ns


def run_sigrok(vcd, pd, ann):
    cmd = ["sigrok-cli", "-I", "vcd:skip=0", "-i", vcd] + pd + ["-A", ann, "--protocol-decoder-samplenum"]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode != 0:
        raise RuntimeError("sigrok-cli failed: %s" % res.stderr.strip())
    return cmd[5:], res.stdout.splitlines()


def decode(name):
    plan = PLAN[name]
    src = os.path.join(CAP_DIR, name + ".vcd")
    meta_path = os.path.join(CAP_DIR, name + ".json")
    meta = json.load(open(meta_path)) if os.path.exists(meta_path) else {}
    rows = []
    shown = []
    with tempfile.TemporaryDirectory() as tmp:
        vcd = os.path.join(tmp, name + ".vcd")
        t0, step_ns = normalize(src, vcd, plan["rate"])
        for label, pd, ann in plan["runs"]:
            args, lines = run_sigrok(vcd, pd, ann)
            shown.append("%-8s sigrok-cli -I vcd -i <norm.vcd> %s" % (label, " ".join(args)))
            for line in lines:
                m = ANN_RE.match(line)
                if m:
                    s, e = int(m.group(1)), int(m.group(2))
                    rows.append(((s - 1) * step_ns / 1000.0, (e - s) * step_ns / 1000.0, label, m.group(4)))
    rows.sort(key=lambda r: (r[0], -r[1]))
    merged = []
    for r in rows:
        if merged and merged[-1][0] == r:
            merged[-1][1] += 1
        else:
            merged.append([r, 1])
    rows = [(t, d, lab, text if n == 1 else "%s  [x%d]" % (text, n)) for (t, d, lab, text), n in merged]
    os.makedirs(OUT_DIR, exist_ok=True)
    out = os.path.join(OUT_DIR, name + ".txt")
    with open(out, "w") as f:
        f.write("capture:    %s\n" % name)
        f.write("command:    %s\n" % meta.get("command", "?"))
        f.write("purpose:    %s\n" % meta.get("purpose", "?"))
        f.write("samplerate: %d Hz (Wokwi VCD has 1 ns events; timestamps divided by %d)\n" % (plan["rate"], step_ns))
        f.write("t=0:        %.6f ms of simulation time (TRIG rising edge)\n" % (t0 / 1e6))
        for line in shown:
            f.write("decoder:    %s\n" % line)
        f.write("columns:    start_us  duration_us  source  annotation\n\n")
        for t_us, d_us, label, text in rows:
            f.write("%12.3f %10.3f  %-8s %s\n" % (t_us, d_us, label, text))
    return out, len(rows)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("names", nargs="*")
    args = ap.parse_args()
    names = args.names or list(PLAN)
    bad = [n for n in names if n not in PLAN]
    if bad:
        print("unknown capture: %s" % ", ".join(bad), file=sys.stderr)
        return 2
    rc = 0
    for n in names:
        try:
            out, count = decode(n)
            print("%-30s %5d annotations -> %s" % (n, count, os.path.relpath(out, ROOT)))
            if count == 0:
                rc = 1
        except (OSError, RuntimeError) as e:
            print("%-30s FAILED %s" % (n, e), file=sys.stderr)
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
