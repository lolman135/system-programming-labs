import argparse
import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

from metrics import edges, pulses
from vcd_tool import load_vcd

ORDER = ["BTN", "P_REACT", "P_LONG", "P_TASK"]


def trace(ev, name, t0, t1, origin):
    lv, xs, ys = None, [], []
    for t, n, v in ev:
        if n != name:
            continue
        if t <= t0:
            lv = v
            continue
        if t > t1:
            break
        if lv is not None:
            xs += [t, t]
            ys += [lv, v]
        lv = v
    lv = 0 if lv is None else lv
    xs = [t0] + xs + [t1]
    ys = [ys[0] if ys else lv] + ys + [lv]
    return [(x - origin) / 1e6 for x in xs], ys


def plot_long(a, names, ev):
    starts = [t for t, _ in pulses(ev, "P_LONG")]
    if not starts:
        print("no P_LONG in", a.vcd)
        return 1
    tp = max(pulses(ev, "P_LONG"), key=lambda p: p[1])[0]
    t0, t1 = tp - int(a.before * 1e6), tp + int(a.after * 1e6)
    chans = [n for n in ("P_LONG", "P_TASK") if n in names]
    fig, ax = plt.subplots(figsize=(11, 0.9 * len(chans) + 1.4))
    for k, n in enumerate(chans):
        y0 = (len(chans) - 1 - k) * 1.6
        xs, ys = trace(ev, n, t0, t1, tp)
        ax.step(xs, [y0 + v for v in ys], where="post", lw=1.0, color="#1f4e79")
        ax.text(-a.before - 1, y0 + 0.4, n, ha="right", va="center", fontsize=10, family="monospace")
    inside = [s for s, _ in pulses(ev, "P_TASK") if t0 <= s <= t1]
    ax.axvline(0, color="#c00000", lw=0.8, ls="--")
    ax.set_xlim(-a.before, a.after)
    ax.set_ylim(-0.4, len(chans) * 1.6 + 0.6)
    ax.set_yticks([])
    ax.set_xlabel("ms від початку довгої операції (час симулятора Wokwi, форма B)")
    ax.set_title("%s: P_TASK у вікні — %d імпульсів" % (os.path.basename(a.vcd), len(inside)), fontsize=11)
    for s in ("top", "right", "left"):
        ax.spines[s].set_visible(False)
    fig.tight_layout()
    out = a.out or a.vcd[:-4] + ".png"
    fig.savefig(out, dpi=130)
    print("wrote %s: %d P_TASK pulses in window" % (out, len(inside)))
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("vcd")
    ap.add_argument("--press", type=int, default=-1, help="index of BTN press to centre on, -1 = slowest reaction")
    ap.add_argument("--before", type=float, default=20.0, help="ms before the press")
    ap.add_argument("--after", type=float, default=140.0, help="ms after the press")
    ap.add_argument("--long", action="store_true", help="window around the first P_LONG rise of the longest operation, no press markers")
    ap.add_argument("-o", "--out")
    a = ap.parse_args()
    names, ev = load_vcd(a.vcd)
    ev.sort()
    if a.long:
        return plot_long(a, names, ev)
    react = [t for t, _ in pulses(ev, "P_REACT")]
    presses = [(t, next((r for r in react if r >= t), None)) for t in edges(ev, "BTN", 0)]
    if not presses:
        print("no BTN presses in", a.vcd)
        return 1
    i = a.press if a.press >= 0 else max(range(len(presses)), key=lambda k: (presses[k][1] or 0) - presses[k][0])
    tp, tr = presses[i]
    t0, t1 = tp - int(a.before * 1e6), tp + int(a.after * 1e6)
    chans = [n for n in ORDER if n in names]
    fig, ax = plt.subplots(figsize=(11, 0.9 * len(chans) + 1.4))
    for k, n in enumerate(chans):
        y0 = (len(chans) - 1 - k) * 1.6
        xs, ys = trace(ev, n, t0, t1, tp)
        ax.step(xs, [y0 + v for v in ys], where="post", lw=1.4, color="#1f4e79")
        ax.text(-a.before - 1, y0 + 0.4, n, ha="right", va="center", fontsize=10, family="monospace")
        if n == "P_LONG" or n == "P_TASK":
            for s, w in pulses(ev, n):
                if s <= t1 and s + w >= t0 and w > max(2e6, 0.04 * (t1 - t0)):
                    ax.annotate("%.1f ms" % (w / 1e6), ((s - tp) / 1e6 + w / 2e6, y0 + 1.12), ha="center", fontsize=8, color="#444")
    ax.axvline(0, color="#c00000", lw=0.8, ls="--")
    if tr is not None:
        ax.axvline((tr - tp) / 1e6, color="#c00000", lw=0.8, ls="--")
        ytop = (len(chans) - 1) * 1.6 + 1.5
        ax.annotate("", xy=((tr - tp) / 1e6, ytop), xytext=(0, ytop),
                    arrowprops=dict(arrowstyle="<->", color="#c00000"))
        ax.text(max((tr - tp) / 2e6, a.after * 0.15), ytop + 0.15, "BTN ↓ → P_REACT ↑ = %.3f ms" % ((tr - tp) / 1e6),
                ha="center", color="#c00000", fontsize=10)
    ax.set_xlim(-a.before, a.after)
    ax.set_ylim(-0.4, len(chans) * 1.6 + 0.6)
    ax.set_yticks([])
    ax.set_xlabel("ms від натискання (час симулятора Wokwi, форма B)")
    ax.set_title("%s, натискання №%d з %d" % (os.path.basename(a.vcd), i + 1, len(presses)), fontsize=11)
    for s in ("top", "right", "left"):
        ax.spines[s].set_visible(False)
    fig.tight_layout()
    out = a.out or a.vcd[:-4] + ".png"
    fig.savefig(out, dpi=130)
    print("wrote %s: press %d, latency %s ms" % (out, i + 1, "%.3f" % ((tr - tp) / 1e6) if tr else "—"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
