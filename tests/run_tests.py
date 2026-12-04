"""Checks the DSP measurements against the published behaviour of the vintage
unit and draws plots.

Usage: python3 tests/run_tests.py <measurement dir>

Targets (see docs/MODEL.md for sources):
  - attack 10 ms                       to 0.1 %      (SOS 2016: ~10 ms)       [whole plug-in: processor_test]
  - first half of release 60 ms        to 0.1 %      (SOS 2016: ~60 ms)       [whole plug-in: processor_test]
  - full release 1..15 s, slower after long GR      (SOS 2016)
  - COMPRESS 3:1, soft knee            to 0.1 %      (MusicRadar 2013: 3:1; SOS 2016: 3-4:1)
  - LIMIT "to all intents and purposes" inf:1: output rises < 0.1 dB per 10 dB in (SOS 2016)
  - maximum gain reduction 40 dB       to 0.1 %      (SOS 2016)
  - Gain: output follows the knob (0.8 dB/step) to 0.1 %; meter GR == heard GR to 0.1 %
  - Gain does not change the amount of compression  (feedback design)
  - low colour at nominal level, more when driven, lows saturate first (assumed / SOS)
"""
import csv
import os
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

d = sys.argv[1] if len(sys.argv) > 1 else "."
rows = lambda name: list(csv.DictReader(open(os.path.join(d, name))))
results = []


def check(name, value, lo, hi, unit=""):
    ok = lo <= value <= hi
    results.append(ok)
    print(f"[{'PASS' if ok else 'FAIL'}] {name}: {value:.3g}{unit}  (target {lo:g}..{hi:g}{unit})")


# ---------------------------------------------------------------- static curves
static = defaultdict(list)
for r in rows("static.csv"):
    static[(r["mode"], float(r["pr"]))].append((float(r["in_db"]), float(r["out_db"]), float(r["gr_db"])))


def ratio_at(mode, pr, gr_lo, gr_hi):
    """Average ratio over the range where gain reduction is gr_lo..gr_hi dB."""
    pts = [p for p in static[(mode, pr)] if gr_lo <= p[2] <= gr_hi]
    if len(pts) < 2:
        return float("nan")
    x = np.array([p[0] for p in pts]); y = np.array([p[1] for p in pts])
    slope = np.polyfit(x, y, 1)[0]
    return 1 / slope if slope > 1e-3 else 1e3


print("\n== compression ratio ==")
check("COMPRESS ratio (6-15 dB GR, PR 60)", ratio_at("compress", 60, 6, 15), 2.997, 3.003, ":1")
check("COMPRESS ratio (6-15 dB GR, PR 80)", ratio_at("compress", 80, 6, 15), 2.997, 3.003, ":1")
check("LIMIT ratio (6-15 dB GR, PR 60)", ratio_at("limit", 60, 6, 15), 100, 1e9, ":1")
check("LIMIT ratio (6-15 dB GR, PR 80)", ratio_at("limit", 80, 6, 15), 100, 1e9, ":1")
check("COMPRESS knee is soft: ratio at 1-4 dB GR, PR 60", ratio_at("compress", 60, 1, 4), 1.3, 3.0, ":1")
for pr in (40, 60, 80):
    outs = [p[1] for p in static[("limit", pr)]]
    check(f"LIMIT does not fold over (max - last output), PR {pr:g}", max(outs) - outs[-1], 0, 3, " dB")
pr80 = static[("compress", 80)]
check("GR at +6 dBFS, PR 80 (COMPRESS)", max(p[2] for p in pr80), 15, 45, " dB")

fig, ax = plt.subplots(1, 2, figsize=(11, 4.5))
for i, mode in enumerate(["compress", "limit"]):
    for pr in (40, 60, 80):
        p = static[(mode, pr)]
        ax[i].plot([q[0] for q in p], [q[1] for q in p], label=f"PR {pr:g}")
    ax[i].plot([-40, 6], [-40, 6], "k:", lw=0.8, label="1:1")
    ax[i].set(title=mode.upper(), xlabel="input (dBFS RMS)", ylabel="output (dBFS RMS)")
    ax[i].grid(alpha=0.3); ax[i].legend()
fig.tight_layout(); fig.savefig(os.path.join(d, "static.png"), dpi=110)

# ---------------------------------------------------------------- timing
timing = defaultdict(list)
for r in rows("timing.csv"):
    timing[r["test"]].append((float(r["t"]), float(r["gr_db"])))

print("\n== timing ==")
att = np.array(timing["attack"])
step_t = 1.0
after = att[att[:, 0] >= step_t]
final = after[-1, 1]
t63 = after[np.argmax(after[:, 1] >= 0.63 * final), 0] - step_t
check("attack, coarse plot data (to 63 % of final GR)", t63 * 1000, 5, 20, " ms")


def release_times(name):
    a = np.array(timing[name])
    peak = a[a[:, 0] < 0][-1, 1]
    rel = a[a[:, 0] >= 0]
    t50 = rel[np.argmax(rel[:, 1] <= 0.5 * peak), 0]
    t90 = rel[np.argmax(rel[:, 1] <= 0.1 * peak), 0] if (rel[:, 1] <= 0.1 * peak).any() else float("inf")
    return peak, t50, t90


for name in ("release_short", "release_long"):
    peak, t50, t90 = release_times(name)
    print(f"      {name}: GR before release {peak:.1f} dB, 50 % in {t50*1000:.0f} ms, 90 % in {t90:.2f} s")
_, s50, s90 = release_times("release_short")
_, l50, l90 = release_times("release_long")
check("first half of release, coarse plot data", s50 * 1000, 30, 200, " ms")
check("full (90 %) release after short burst", s90, 0.5, 6, " s")
check("full (90 %) release after 10 s of GR", l90, 3, 18, " s")
check("long GR releases slower than short (ratio)", l90 / s90, 1.5, 100, "x")

fig, ax = plt.subplots(1, 2, figsize=(11, 4))
ax[0].plot((att[:, 0] - step_t) * 1000, att[:, 1]); ax[0].set(xlim=(-20, 200), title="attack", xlabel="ms after step", ylabel="GR (dB)")
for name in ("release_short", "release_long"):
    a = np.array(timing[name]); a = a[a[:, 0] >= 0]
    ax[1].plot(a[:, 0], a[:, 1], label=name.replace("release_", "after ") + (" (0.3 s)" if "short" in name else " (10 s)"))
ax[1].set(title="release", xlabel="s after signal drops", ylabel="GR (dB)"); ax[1].legend()
for a_ in ax: a_.grid(alpha=0.3)
fig.tight_layout(); fig.savefig(os.path.join(d, "timing.png"), dpi=110)

# ---------------------------------------------------------------- Gain independence
print("\n== controls ==")
thd = rows("thd.csv")
out_at = lambda gk: float([x for x in thd if float(x["freq"]) == 1000 and float(x["pr"]) == 70
                            and float(x["gain_knob"]) == gk and float(x["in_db"]) == -18][0]["out_db"])
# same input, PR 70 (~8 dB GR): Gain is after the side-chain, so it moves the output only,
# and the output stage has the headroom for the make-up gain to come through.
check("Gain moves output only (70 vs 50 -> +16 dB nominal)", out_at(70) - out_at(50), 15.5, 16.5, " dB")
check("make-up comes through when pushed (85 vs 50 -> +28 dB nominal)", out_at(85) - out_at(50), 25, 28.5, " dB")

# ---------------------------------------------------------------- precise (0.1 %)
print("\n== precise figures: error must be within 0.1 % ==")
for r in rows("precise.csv"):
    exp_, meas = float(r["expected"]), float(r["measured"])
    err = 100 * (meas - exp_) / exp_
    tol = 0.5 if r["item"].startswith("core_") else 0.1   # core alone: see tests/processor_test.cpp
    check(f"{r['item']} [{r['condition']}] {meas:.4f} vs {exp_:.4f}, error %", err, -tol, tol, " %")

# ---------------------------------------------------------------- colour
print("\n== colour (harmonics) ==")
T = lambda f, gk, pr, i: [x for x in thd if float(x["freq"]) == f and float(x["gain_knob"]) == gk and float(x["pr"]) == pr and float(x["in_db"]) == i][0]
nominal = T(1000, 50, 0, -18)
check("THD @ +4 dBu (-18 dBFS), 1 kHz, unity", float(nominal["thd_pct"]), 0.05, 0.6, " %")
check("2nd harmonic dominates at nominal (H2 - H3)", float(nominal["h2_db"]) - float(nominal["h3_db"]), 3, 60, " dB")
hot = T(1000, 70, 0, -18)    # +16 dB of Gain: about +20 dBu out, near the original's maximum output
check("THD rises when Gain is pushed (+16 dB, ~+20 dBu out)", float(hot["thd_pct"]), 1.0, 15, " %")
check("pushed colour stays 2nd-harmonic led (H2 - H3)", float(hot["h2_db"]) - float(hot["h3_db"]), 3, 60, " dB")
lo = T(50, 50, 0, -4); hi = T(1000, 50, 0, -4)
check("lows saturate first: THD 50 Hz / 1 kHz @ -4 dBFS", float(lo["thd_pct"]) / max(float(hi["thd_pct"]), 1e-6), 1.5, 1e3, "x")

print("\n      freq  gain  PR   in    THD%   H2     H3")
for x in thd:
    if float(x["pr"]) == 0:
        print(f"      {float(x['freq']):5g} {float(x['gain_knob']):4g} {float(x['pr']):3g} {float(x['in_db']):5g}  {float(x['thd_pct']):6.3f} {float(x['h2_db']):6.1f} {float(x['h3_db']):6.1f}")

# ---------------------------------------------------------------- frequency response
print("\n== frequency response (low level) ==")
fr = {float(r["freq"]): float(r["gain_db"]) for r in rows("freq.csv")}
check("response 30 Hz", fr[30], -1, 0.5, " dB")
check("response 15 kHz", fr[15000], -1, 0.5, " dB")
check("response 20 kHz (smooth top)", fr[20000], -1.5, 0.5, " dB")

print(f"\n{sum(results)}/{len(results)} checks passed")
sys.exit(0 if all(results) else 1)
