import argparse
import json
import os
import subprocess
import sys
import tempfile

import captures
from captures import ROOT, build_diagram

LOG_DIR = os.path.join(ROOT, "docs", "metrics", "logs")
VCD_DIR = os.path.join(ROOT, "docs", "captures", "lr3")

SIGNALS = captures.SIGNALS
SIGNALS.update(BTN="nucleo:PC13", P_TASK="nucleo:PB13", P_LONG="nucleo:PB14", P_REACT="nucleo:PB15")


def cmd(text, wait=None):
    s = [{"write-serial": text + "\n"}]
    if wait:
        s.append({"wait-serial": wait})
    return s


def delay(ms):
    return [{"delay": "%dms" % ms}]


def control(part, name, value):
    return [{"set-control": {"part-id": part, "name": name, "value": value}}]


def lux(tl, tr, bl, br):
    out = []
    for part, v in (("ldr_tl", tl), ("ldr_tr", tr), ("ldr_bl", bl), ("ldr_br", br)):
        out += control(part, "lux", v)
    return out


def press(n, period_ms, hold_ms=30):
    out = []
    for _ in range(n):
        out += control("btn_b1", "pressed", 1) + delay(hold_ms) + control("btn_b1", "pressed", 0)
        out += delay(period_ms - hold_ms)
    return out


def random_gaps(n, lo, hi, seed):
    x, out = seed, []
    for _ in range(n):
        x = (1103515245 * x + 12345) % 2 ** 31
        out.append(lo + x % (hi - lo))
    return out


def dump():
    return (cmd("stats", "STATS END") + delay(20) + cmd("evt", "EVT END") + delay(20) + cmd("mem", "stack_free") + delay(50)
            + cmd("tasks") + delay(100) + cmd("os") + delay(100))


def reset():
    return cmd("stats reset", "OK stats reset") + cmd("tasks reset")


SCENARIOS = [
    {
        "name": "s1_idle",
        "purpose": "S1 idle: no commands, constant light, startup events, 10 s of free running",
        "steps": delay(500) + cmd("evt", "EVT END") + reset() + delay(10000) + dump(),
    },
    {
        "name": "s2_nominal",
        "purpose": "S2 nominal: moving light source, periodic status commands, one button press, stream on",
        "steps": reset() + cmd("stream on", "OK stream=1")
        + lux(2000, 500, 2000, 500) + delay(2000) + cmd("status", "STATUS")
        + lux(500, 2000, 500, 2000) + delay(2000) + cmd("status", "STATUS")
        + lux(500, 500, 2000, 2000) + delay(2000) + press(1, 500)
        + cmd("status", "STATUS") + delay(2000) + press(1, 500)
        + lux(1500, 1500, 300, 300) + delay(3000) + cmd("stream off", "OK stream=0") + dump(),
    },
    {
        "name": "s3_worst",
        "purpose": "S3 worst: sense 20 ms, oled 100 ms, stream on, moving light, button pressed during journal fill and journal dump",
        "steps": cmd("period sense 20", "OK period") + cmd("period oled 100", "OK period") + cmd("stream on", "OK stream=1")
        + lux(2000, 200, 1500, 100)
        + sum([cmd("log fill 20") + delay(40) + press(1, 600) + cmd("status", "STATUS") + delay(300)
               + cmd("log") + delay(40) + press(1, 300 + 130 * i) + delay(300)
               + lux(200 + 300 * i, 2000 - 300 * i, 100, 1500) for i in range(5)], [])
        + cmd("stream off", "OK stream=0") + dump(),
    },
    {
        "name": "x1_long_vs_periodic",
        "purpose": "6.2.1 long op vs periodic task: 'log fill 100' (~2.5 s of SD writes) while sense runs at 100 ms",
        "channels": ["P_TASK", "P_LONG", "P_REACT", "TRIG"],
        "steps": reset() + delay(1000) + cmd("trig on", "OK trig=1") + delay(300) + cmd("log fill 100", "log fill")
        + delay(300) + cmd("trig off", "OK trig=0") + dump(),
    },
    {
        "name": "x2_button_storm",
        "purpose": "6.2.2 40 button presses (period 80 ms) during long journal writes and OLED redraws",
        "channels": ["BTN", "P_REACT", "P_LONG", "P_TASK", "TRIG"],
        "steps": reset() + cmd("trig on", "OK trig=1") + cmd("log fill 150") + press(40, 80) + delay(500)
        + cmd("trig off", "OK trig=0") + dump(),
    },
    {
        "name": "x2b_button_latency",
        "purpose": "6.2.2 press pairs 60 ms apart: annotated reaction latency, P_LONG after each reaction (forced OLED redraw + journal)",
        "channels": ["BTN", "P_REACT", "P_LONG", "P_TASK", "TRIG"],
        "steps": reset() + cmd("trig on", "OK trig=1") + delay(300)
        + sum([press(1, 60) + press(1, 700) for _ in range(3)], []) + cmd("trig off", "OK trig=0") + dump(),
    },
    {
        "name": "x2c_button_random",
        "purpose": "6.2.2 40 presses at random moments (seeded gaps 150..450 ms) in S2 load: reaction latency distribution",
        "channels": ["BTN", "P_REACT", "P_LONG", "P_TASK", "TRIG"],
        "steps": reset() + cmd("stream on", "OK stream=1") + lux(2000, 500, 1500, 500) + cmd("trig on", "OK trig=1")
        + sum([press(1, g) for g in random_gaps(40, 150, 450, 3)], []) + cmd("trig off", "OK trig=0")
        + cmd("stream off", "OK stream=0") + dump(),
    },
    {
        "name": "x3_uart_flood",
        "purpose": "6.2.3 UART flood: 30 commands in one burst, one 300-byte line, burst during a long op",
        "steps": reset() + [{"write-serial": "status\n" * 30}] + delay(3000)
        + [{"write-serial": "x" * 300 + "\n"}] + delay(500)
        + cmd("log fill 40") + delay(50) + [{"write-serial": "status\n" * 30}] + delay(4000)
        + [{"write-serial": "\n"}] + delay(200) + dump(),
    },
    {
        "name": "x4_device_fail",
        "purpose": "6.2.4 runtime faults: OLED address lost, SD CS stuck, recovery after 'fault off'",
        "steps": reset() + delay(1000) + cmd("fault oled", "OK fault") + delay(6000) + cmd("status", "STATUS")
        + cmd("fault off", "OK fault") + delay(6000) + cmd("status", "STATUS")
        + cmd("fault sd", "OK fault") + cmd("log fill 3", "log fill") + delay(11000) + cmd("status", "STATUS")
        + cmd("fault off", "OK fault") + delay(11000) + cmd("status", "STATUS") + cmd("log fill 3", "log fill") + dump(),
    },
    {
        "name": "x4b_no_sd_at_boot",
        "purpose": "6.2.4 FR-13: SD CS wire removed, boot and work without journal",
        "patch": {"sd:CS": None},
        "steps": delay(3000) + cmd("status", "STATUS") + cmd("log", "ERR log") + press(1, 300) + delay(500) + dump(),
    },
    {
        "name": "x4c_sda_to_gnd",
        "purpose": "6.2.4 I2C SDA (PB9) shorted to GND: timeouts on every OLED access, other tasks keep running",
        "extra": [["nucleo:PB9", "nucleo:GND.2", "red", []]],
        "steps": delay(3000) + cmd("status", "STATUS") + delay(6000) + cmd("status", "STATUS") + dump(),
    },
    {
        "name": "x5_breaking_point",
        "purpose": "6.2.5 breaking point: sense period 50 -> 1 ms and oled period 500 -> 50 ms",
        "steps": sum([cmd("period sense %d" % p, "OK period") + delay(3000) + cmd("stats", "STATS END") + delay(20)
                      for p in (50, 20, 10, 7, 5, 3, 1)], [])
        + cmd("period sense 100", "OK period")
        + sum([cmd("period oled %d" % p, "OK period") + delay(3000) + cmd("stats", "STATS END") + delay(20)
               for p in (200, 100, 50)], []) + dump(),
    },
    {
        "name": "x6_long_run",
        "purpose": "6.2.6 long run 140 s in S2 load (Wokwi free plan closes a CLI session after 5 min wall time), stats every 20 s",
        "timeout": 280000,
        "steps": reset() + cmd("stream on", "OK stream=1")
        + sum([lux(*l) + delay(20000) + cmd("stats", "STATS END") + delay(20)
               for l in [(2000, 500, 2000, 500), (500, 2000, 500, 2000), (2000, 2000, 500, 500), (500, 500, 2000, 2000)] * 2][:7], [])
        + cmd("stream off", "OK stream=0") + dump(),
    },
    {
        "name": "fr03_tracking",
        "purpose": "FR-03/04: light from the left, then from the top, then a sub-threshold change (open loop in Wokwi)",
        "steps": reset() + lux(2000, 500, 2000, 500) + delay(300) + cmd("status", "STATUS") + delay(1000) + cmd("status", "STATUS")
        + cmd("set az 90", "OK az") + cmd("set el 45", "OK el") + cmd("mode auto", "OK mode")
        + lux(2000, 2000, 500, 500) + delay(300) + cmd("status", "STATUS") + delay(1000) + cmd("status", "STATUS")
        + cmd("set az 90", "OK az") + cmd("set el 45", "OK el") + lux(500, 500, 500, 500) + cmd("mode auto", "OK mode")
        + cmd("stats reset", "OK stats") + lux(530, 500, 500, 500) + delay(2000) + cmd("status", "STATUS") + dump(),
    },
    {
        "name": "fr07_night",
        "purpose": "FR-07: all sensors 1 lux for > 10 s -> NIGHT and park, light back -> AUTO",
        "steps": lux(2000, 500, 2000, 500) + delay(1000) + cmd("status", "STATUS") + lux(1, 1, 1, 1)
        + [{"wait-serial": "EV mode=NIGHT"}] + cmd("status", "STATUS") + lux(500, 500, 500, 500)
        + [{"wait-serial": "EV mode=AUTO"}] + cmd("status", "STATUS") + dump(),
    },
    {
        "name": "fr09_journal",
        "purpose": "FR-09/11: 62 s of work with one button mode change, then dump the journal",
        "steps": delay(30000) + press(1, 300) + delay(31700) + cmd("log", "LOG END") + delay(50),
    },
    {
        "name": "fr12_cal",
        "purpose": "FR-12: TL sensor reads 20 % high (simulated mismatch), cal, reboot, coefficients reloaded",
        "steps": lux(600, 500, 500, 500) + delay(300) + cmd("status", "STATUS") + cmd("cal", "cal status")
        + delay(300) + cmd("status", "STATUS") + cmd("reboot") + [{"wait-serial": "INIT"}, {"wait-serial": "READY"}]
        + delay(300) + cmd("status", "STATUS") + delay(50),
    },
    {
        "name": "fr13_no_oled",
        "purpose": "FR-13: OLED SDA wire removed, boot and keep tracking",
        "patch": {"oled:SDA": None},
        "steps": lux(2000, 500, 2000, 500) + delay(2000) + cmd("status", "STATUS") + delay(4000) + dump(),
    },
    {
        "name": "x8_powerloss",
        "purpose": "6.2.8 reset in the middle of a 512-byte SD block write, then journal check after reboot",
        "steps": cmd("log fill 5", "log fill") + cmd("log", "LOG END") + cmd("fault powerloss", "OK fault")
        + cmd("log fill 5") + [{"wait-serial": "READY"}] + delay(300) + cmd("log", "ERR log")
        + [{"wait-serial": "OK sd back"}] + cmd("log", "LOG END") + cmd("log fill 2", "log fill")
        + cmd("log", "LOG END") + delay(50),
    },
]


def inversion(name, lock):
    return {
        "name": name,
        "os": True,
        "purpose": "7.2.1 priority inversion (%s): journal (prio 1) holds SPI during 'log fill', oled (prio 2) redraws every 50 ms, "
                   "cli (prio 3) needs SPI for 'sd read'" % lock,
        "channels": ["P_LONG", "P_TASK", "TRIG"],
        "steps": reset() + cmd("period oled 50", "OK period") + cmd("stream on", "OK stream=1") + cmd("trig on", "OK trig=1")
        + cmd("log fill 150") + delay(100) + sum([cmd("sd read 100", "crc_err=") + delay(120) for _ in range(20)], [])
        + cmd("trig off", "OK trig=0") + [{"wait-serial": "log fill n=150"}] + cmd("stream off", "OK stream=0") + dump(),
    }


OS_SCENARIOS = [
    inversion("os1_inversion_mutex", "mutex, default build"),
    inversion("os1_inversion_binsem", "binary semaphore, -DOS_SPI_BINSEM"),
    {
        "name": "os2_stack_overflow",
        "os": True,
        "purpose": "7.2.2 stack overflow: stream task stack cut to 100 words (-DOS_STACK_STREAM=100), 'stream on' overflows it",
        "timeout": 20000,
        "steps": delay(300) + cmd("stream on") + [{"wait-serial": "FATAL stack overflow"}] + delay(50),
    },
    {
        "name": "os3_starvation",
        "os": True,
        "purpose": "7.2.3 starvation: cli (prio 3) busy-spins 3 s in 'hog 3000', lower tasks (oled, stream, journal) starve, sense and button keep running",
        "channels": ["P_TASK", "P_REACT", "TRIG"],
        "steps": reset() + cmd("stream on", "OK stream=1") + lux(2000, 500, 2000, 500) + delay(1000) + cmd("trig on", "OK trig=1")
        + cmd("hog 3000") + delay(1000) + press(1, 300) + [{"wait-serial": "OK hog"}] + cmd("trig off", "OK trig=0") + delay(1000)
        + cmd("stream off", "OK stream=0") + dump(),
    },
    {
        "name": "os4_queue_full",
        "os": True,
        "purpose": "7.2.4 queue exhaustion: 8 'log fill 30' in one burst, journal queue holds 4 requests, the rest are rejected",
        "steps": reset() + [{"write-serial": "log fill 30\n" * 8}] + delay(8000) + dump(),
    },
    {
        "name": "os5_heap_exhausted",
        "os": True,
        "purpose": "7.2.5 heap exhaustion: OS heap cut to 4096 B (-DOS_HEAP_SIZE=4096), task creation fails, malloc-failed hook",
        "timeout": 20000,
        "steps": [{"wait-serial": "FATAL malloc failed"}] + delay(50),
    },
]


def yaml_value(v):
    if isinstance(v, str):
        return json.dumps(v)
    return str(v)


def build_scenario(sc):
    lines = ["name: %s" % sc["name"], "version: 1", "steps:", '  - wait-serial: "READY"']
    for step in sc["steps"]:
        (key, val), = step.items()
        if isinstance(val, dict):
            lines.append("  - %s:" % key)
            lines += ["      %s: %s" % (k, yaml_value(v)) for k, v in val.items()]
        else:
            lines.append("  - %s: %s" % (key, yaml_value(val)))
    return "\n".join(lines) + "\n"


def run(sc, base, wokwi, log_dir=LOG_DIR, vcd_dir=VCD_DIR, elf=None):
    os.makedirs(log_dir, exist_ok=True)
    log = os.path.join(log_dir, sc["name"] + ".log")
    diag = dict(sc, channels=sc.get("channels", ["TRIG"]))
    diag_path = os.path.join(ROOT, ".scenario-diagram.json")
    d = build_diagram(base, diag)
    d["connections"] += sc.get("extra", [])
    with open(diag_path, "w") as f:
        json.dump(d, f, indent=1)
    with tempfile.NamedTemporaryFile("w", suffix=".yaml", delete=False) as f:
        f.write(build_scenario(sc))
        scen = f.name
    cmdline = [wokwi, "--quiet", "--timeout", str(sc.get("timeout", 120000)), "--diagram-file", diag_path,
               "--scenario", scen, "--serial-log-file", log]
    if elf:
        cmdline += ["--elf", os.path.abspath(elf)]
    if "channels" in sc:
        os.makedirs(vcd_dir, exist_ok=True)
        cmdline += ["--vcd-file", os.path.join(vcd_dir, sc["name"] + ".vcd")]
        meta = {
            "name": sc["name"],
            "purpose": sc["purpose"],
            "channels": {"D%d" % i: {"signal": n, "pin": SIGNALS[n]} for i, n in enumerate(sc["channels"])},
            "trigger": "level high on TRIG (PB10), set by 'trig on'",
            "timing": "simulated (Wokwi, Form B)",
        }
        with open(os.path.join(vcd_dir, sc["name"] + ".json"), "w") as f:
            json.dump(meta, f, indent=2)
            f.write("\n")
    try:
        return subprocess.run(cmdline + [ROOT], cwd=ROOT, capture_output=True, text=True)
    finally:
        os.unlink(scen)
        os.unlink(diag_path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("names", nargs="*")
    ap.add_argument("--wokwi", default=os.environ.get("WOKWI_CLI", "wokwi-cli"))
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--yaml", action="store_true")
    ap.add_argument("--logs", default=LOG_DIR)
    ap.add_argument("--vcd", default=VCD_DIR)
    ap.add_argument("--elf")
    args = ap.parse_args()
    selected = [s for s in SCENARIOS + OS_SCENARIOS if s["name"] in args.names or not args.names and not s.get("os")]
    if args.list:
        for s in SCENARIOS + OS_SCENARIOS:
            print("%-22s %s" % (s["name"], s["purpose"]))
        return 0
    if args.yaml:
        for s in selected:
            sys.stdout.write(build_scenario(s))
        return 0
    with open(os.path.join(ROOT, "diagram.json")) as f:
        base = json.load(f)
    failed = 0
    for sc in selected:
        res = run(sc, base, args.wokwi, args.logs, args.vcd, args.elf)
        ok = res.returncode == 0
        failed += 0 if ok else 1
        print("%-22s %s" % (sc["name"], "OK" if ok else "FAIL rc=%d" % res.returncode), flush=True)
        if not ok:
            sys.stdout.write(res.stdout[-800:] + res.stderr[-800:])
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
