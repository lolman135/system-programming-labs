import argparse
import json
import sys


def load_vcd(path):
    ids = {}
    events = []
    t = 0
    with open(path) as f:
        for line in f:
            line = line.strip()
            if line.startswith("$var"):
                p = line.split()
                ids[p[3]] = p[4]
            elif line.startswith("#"):
                t = int(line[1:])
            elif line and line[0] in "01" and line[1:] in ids:
                events.append((t, ids[line[1:]], int(line[0])))
    names = sorted(set(ids.values()))
    return names, events


def ordered(events, clock, falling_first=True):
    def key(e):
        t, n, v = e
        if n == clock:
            return (t, 0 if (v == 0) == falling_first else 2)
        return (t, 1)
    return sorted(events, key=key)


def initial_levels(events, names):
    lv = {}
    for t, n, v in events:
        if n not in lv:
            lv[n] = v
    for n in names:
        lv.setdefault(n, 1)
    return lv


def decode_i2c(events, scl="SCL", sda="SDA"):
    ev = ordered([e for e in events if e[1] in (scl, sda)], scl)
    lv = {scl: 1, sda: 1}
    out = []
    frame = None
    bits = []
    rises = []
    for t, n, v in ev:
        if n == sda and lv[scl] == 1 and lv[sda] != v:
            if v == 0:
                if frame is not None:
                    out.append(frame)
                frame = {"t_start_ns": t, "restart": frame is not None and not frame.get("stopped"), "bytes": []}
                bits = []
            elif frame is not None:
                frame["t_stop_ns"] = t
                frame["stopped"] = True
                out.append(frame)
                frame = None
        if n == scl and v == 1 and lv[scl] == 0 and frame is not None:
            rises.append(t)
            bits.append(lv[sda])
            if len(bits) == 9:
                b = 0
                for x in bits[:8]:
                    b = (b << 1) | x
                frame["bytes"].append({"value": b, "ack": bits[8] == 0, "t_ns": t})
                bits = []
        lv[n] = v
    if frame is not None:
        out.append(frame)
    periods = [b - a for a, b in zip(rises, rises[1:]) if b - a < 20000]
    return out, periods


def decode_spi(events, sck="SCK", mosi="MOSI", miso="MISO", cs="CS", cpol=0, cpha=0):
    sample_rising = (cpol == 0) == (cpha == 0)
    ev = ordered([e for e in events if e[1] in (sck, mosi, miso, cs)], sck, falling_first=sample_rising)
    lv = initial_levels(ev, [sck, mosi, miso, cs])
    lv[sck] = cpol
    frames = []
    cur = None
    bits = []
    edges = []
    for t, n, v in ev:
        if n == cs and v != lv[cs]:
            if v == 0:
                cur = {"t_start_ns": t, "mosi": [], "miso": []}
                bits = []
            elif cur is not None:
                cur["t_end_ns"] = t
                frames.append(cur)
                cur = None
        if n == sck and v != lv[sck]:
            edge_rising = v == 1
            if edge_rising == sample_rising:
                edges.append(t)
                if cur is not None:
                    bits.append((lv[mosi], lv[miso]))
                    if len(bits) == 8:
                        mo = mi = 0
                        for a, b in bits:
                            mo = (mo << 1) | a
                            mi = (mi << 1) | b
                        cur["mosi"].append(mo)
                        cur["miso"].append(mi)
                        bits = []
        lv[n] = v
    if cur is not None:
        frames.append(cur)
    periods = [b - a for a, b in zip(edges, edges[1:]) if b - a < 10000]
    return frames, periods, len(edges)


def decode_uart(events, line="TX", baud=None):
    ev = [e for e in events if e[1] == line]
    if not ev:
        return [], None
    bit_ns = 1e9 / baud
    lv = 1
    out = []
    i = 0
    synced = False
    t_high = None
    times = [e[0] for e in ev]
    vals = [e[2] for e in ev]

    def level_at(t):
        lo, hi = 0, len(times) - 1
        res = 1
        while lo <= hi:
            mid = (lo + hi) // 2
            if times[mid] <= t:
                res = vals[mid]
                lo = mid + 1
            else:
                hi = mid - 1
        return res

    t_end = times[-1]
    while i < len(ev):
        t, _, v = ev[i]
        if v == 1 and lv == 0:
            t_high = t
        if v == 0 and lv == 1 and not synced:
            synced = t_high is not None and t - t_high >= 2 * bit_ns
            if not synced:
                lv = v
                i += 1
                continue
        if v == 0 and lv == 1:
            b = 0
            for k in range(8):
                b |= level_at(t + bit_ns * (1.5 + k)) << k
            stop = level_at(t + bit_ns * 9.5)
            out.append({"t_ns": t, "value": b, "stop_ok": stop == 1})
            t_next = t + bit_ns * 9.6
            lv = 1
            t_high = t_next
            while i < len(ev) and ev[i][0] < t_next:
                i += 1
            if t_next > t_end:
                break
            continue
        lv = v
        i += 1
    return out, bit_ns


def measure_pwm(events, line):
    ev = [e for e in events if e[1] == line]
    rises = [t for t, _, v in ev if v == 1]
    cycles = []
    for t, _, v in ev:
        pass
    i = 0
    while i < len(ev) - 1:
        if ev[i][2] == 1:
            t_rise = ev[i][0]
            j = i + 1
            while j < len(ev) and ev[j][2] == 1:
                j += 1
            if j >= len(ev):
                break
            high = ev[j][0] - t_rise
            nxt = [r for r in rises if r > t_rise]
            period = nxt[0] - t_rise if nxt else None
            cycles.append({"t_ns": t_rise, "high_ns": high, "period_ns": period})
            i = j
        i += 1
    return cycles


def measure_pulses(events, line):
    ev = [e for e in events if e[1] == line]
    out = []
    for a, b in zip(ev, ev[1:]):
        if a[2] == 1 and b[2] == 0:
            out.append({"t_ns": a[0], "width_ns": b[0] - a[0]})
    return out


def first_edge(events, line, level):
    for t, n, v in events:
        if n == line and v == level:
            return t
    return None


def fmt_hex(bs):
    return " ".join("%02X" % b for b in bs)


def cmd_i2c(args, names, events):
    frames, periods = decode_i2c(events)
    trig = first_edge(events, "TRIG", 1)
    for fr in frames:
        if not fr["bytes"]:
            continue
        a = fr["bytes"][0]["value"]
        rw = "R" if a & 1 else "W"
        acks = "".join("A" if b["ack"] else "N" for b in fr["bytes"])
        dur = (fr.get("t_stop_ns", fr["bytes"][-1]["t_ns"]) - fr["t_start_ns"]) / 1000
        print("%10.3f us  %s addr=0x%02X %s  data=[%s]  ack=%s  dur=%.1f us" % (
            (fr["t_start_ns"] - (trig or 0)) / 1000, "Sr" if fr["restart"] else "S ", a >> 1, rw,
            fmt_hex([b["value"] for b in fr["bytes"][1:]]), acks, dur))
    if periods:
        avg = sum(periods) / len(periods)
        print("SCL period: min=%.3f us avg=%.3f us max=%.3f us -> f=%.1f Hz (n=%d)" % (
            min(periods) / 1000, avg / 1000, max(periods) / 1000, 1e9 / avg, len(periods)))
    if trig is not None and frames:
        print("TRIG rise -> first START: %.3f us" % ((frames[0]["t_start_ns"] - trig) / 1000))


def cmd_spi(args, names, events):
    frames, periods, n_edges = decode_spi(events, cpol=args.cpol, cpha=args.cpha)
    trig = first_edge(events, "TRIG", 1)
    for fr in frames:
        mo, mi = fr["mosi"], fr["miso"]
        if args.max_bytes and len(mo) > args.max_bytes:
            tail = " ... (%d bytes)" % len(mo)
            mo, mi = mo[: args.max_bytes], mi[: args.max_bytes]
        else:
            tail = ""
        dur = (fr.get("t_end_ns", fr["t_start_ns"]) - fr["t_start_ns"]) / 1000
        print("%10.3f us CS low %.1f us" % ((fr["t_start_ns"] - (trig or 0)) / 1000, dur))
        print("    MOSI: %s%s" % (fmt_hex(mo), tail))
        print("    MISO: %s%s" % (fmt_hex(mi), tail))
        if tail and args.tail:
            print("    MOSI tail: %s" % fmt_hex(fr["mosi"][-args.tail:]))
            print("    MISO tail: %s" % fmt_hex(fr["miso"][-args.tail:]))
    if periods:
        hist = {}
        for p in periods:
            hist[round(p / 10) * 10] = hist.get(round(p / 10) * 10, 0) + 1
        top = sorted(hist.items(), key=lambda kv: -kv[1])[:3]
        print("SCK sample-edge spacing (ns:count): %s" % ", ".join("%d:%d" % kv for kv in top))
        p0 = top[0][0]
        print("SCK dominant period %.3f us -> f=%.1f kHz; sample edges with CS high: %d" % (
            p0 / 1000, 1e6 / p0, n_edges - sum(len(f["mosi"]) * 8 for f in frames)))
    if trig is not None and frames:
        print("TRIG rise -> first CS low: %.3f us" % ((frames[0]["t_start_ns"] - trig) / 1000))


def cmd_uart(args, names, events):
    data, bit_ns = decode_uart(events, args.line, args.baud)
    trig = first_edge(events, "TRIG", 1)
    if not data:
        print("no frames")
        return
    text = "".join(chr(d["value"]) if 32 <= d["value"] < 127 else "\\x%02X" % d["value"] for d in data)
    print("line=%s bit=%.1f ns (%.0f baud) frames=%d stop_errors=%d" % (
        args.line, bit_ns, 1e9 / bit_ns, len(data), sum(1 for d in data if not d["stop_ok"])))
    print("bytes: %s" % fmt_hex([d["value"] for d in data]))
    print("text : %s" % text)
    if trig is not None:
        print("TRIG rise -> first start bit: %.3f us" % ((data[0]["t_ns"] - trig) / 1000))


def cmd_pwm(args, names, events):
    for line in args.lines:
        cycles = measure_pwm(events, line)
        groups = []
        for c in cycles:
            if groups and abs(groups[-1]["high_ns"] - c["high_ns"]) < 2000:
                groups[-1]["n"] += 1
                if c["period_ns"]:
                    groups[-1]["periods"].append(c["period_ns"])
            else:
                groups.append({"high_ns": c["high_ns"], "n": 1, "periods": [c["period_ns"]] if c["period_ns"] else []})
        for g in groups:
            per = sum(g["periods"]) / len(g["periods"]) if g["periods"] else float("nan")
            print("%s: high=%.3f us x%d period=%.3f us (%.2f Hz) duty=%.2f %%" % (
                line, g["high_ns"] / 1000, g["n"], per / 1000, 1e9 / per if per else 0, 100 * g["high_ns"] / per if per else 0))


def cmd_pulses(args, names, events):
    p = measure_pulses(events, args.line)
    if not p:
        print("no pulses")
        return
    widths = [x["width_ns"] for x in p]
    print("%s: %d pulses, width min=%.3f us avg=%.3f us max=%.3f us" % (
        args.line, len(p), min(widths) / 1000, sum(widths) / len(widths) / 1000, max(widths) / 1000))
    if args.group:
        starts = [x["t_ns"] for x in p][:: args.group]
        d = [b - a for a, b in zip(starts, starts[1:])]
        if d:
            print("group of %d period: min=%.3f ms avg=%.3f ms max=%.3f ms" % (
                args.group, min(d) / 1e6, sum(d) / len(d) / 1e6, max(d) / 1e6))
        inner = [p[i + 1]["t_ns"] - p[i]["t_ns"] for i in range(len(p) - 1) if (i + 1) % args.group]
        if inner:
            print("spacing inside group: min=%.3f us avg=%.3f us max=%.3f us" % (
                min(inner) / 1000, sum(inner) / len(inner) / 1000, max(inner) / 1000))


def cmd_info(args, names, events):
    print("signals: %s" % ", ".join(names))
    print("events : %d" % len(events))
    if events:
        print("span   : %.3f ms .. %.3f ms" % (events[0][0] / 1e6, events[-1][0] / 1e6))
    for n in names:
        c = sum(1 for e in events if e[1] == n)
        print("  %-9s %d edges" % (n, c))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("vcd")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("info")
    sub.add_parser("i2c")
    s = sub.add_parser("spi")
    s.add_argument("--cpol", type=int, default=0)
    s.add_argument("--cpha", type=int, default=0)
    s.add_argument("--max-bytes", type=int, default=24)
    s.add_argument("--tail", type=int, default=0)
    u = sub.add_parser("uart")
    u.add_argument("--line", default="TX")
    u.add_argument("--baud", type=float, default=115200.0)
    w = sub.add_parser("pwm")
    w.add_argument("lines", nargs="+")
    q = sub.add_parser("pulses")
    q.add_argument("line")
    q.add_argument("--group", type=int, default=0)
    args = ap.parse_args()
    names, events = load_vcd(args.vcd)
    {"info": cmd_info, "i2c": cmd_i2c, "spi": cmd_spi, "uart": cmd_uart, "pwm": cmd_pwm, "pulses": cmd_pulses}[args.cmd](
        args, names, events)
    return 0


if __name__ == "__main__":
    sys.exit(main())
