#!/usr/bin/env python3
"""Generate matplotlib PNG figures from DSE CSV data.

Usage:  python3 cms/plot_graphs.py
Output: cms/report_figures/*.png
"""

import csv, sys, re
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = Path(__file__).resolve().parent
CSV  = HERE / "report_figures" / "dse_data.csv"
OUT  = HERE / "report_figures"

# ── Load data ────────────────────────────────────────────────────────────────
DATA = []
with open(CSV) as f:
    for row in csv.DictReader(f):
        DATA.append({k: int(v) if v.isdigit() else float(v) if v.replace(".","",1).isdigit() else v
                     for k, v in row.items()})

def pts(acc=None, w_filter=None):
    """Yield data rows matching filter."""
    for r in DATA:
        if acc is not None and r["ACC"] != acc:
            continue
        if w_filter is not None and r["W"] not in w_filter:
            continue
        yield r


def ieee_style(ax, xlabel, ylabel, legend=True):
    """Apply IEEE-style formatting."""
    ax.set_xlabel(xlabel, fontsize=11)
    ax.set_ylabel(ylabel, fontsize=11)
    ax.tick_params(labelsize=9)
    ax.grid(True, linestyle=":", alpha=0.6)
    if legend:
        ax.legend(fontsize=9, loc="best")


# ── 1. Fmax vs Width ───────────────────────────────────────────────────────
def plot_fmax(acc_val, fname):
    w_vals = [64, 256, 1024]
    d_vals = sorted(set(r["D"] for r in pts(acc=acc_val)))
    markers = ["o", "s", "^", "D", "v"]
    colors  = ["#0072BD", "#D95319", "#EDB120", "#7E2F8E", "#77AC30"]

    fig, ax = plt.subplots(figsize=(5.5, 3.2))
    for i, d in enumerate(d_vals):
        x, y = [], []
        for w in w_vals:
            vals = [r["Fmax"] for r in pts(acc=acc_val) if r["D"] == d and r["W"] == w]
            if vals:
                x.append(w)
                y.append(vals[0])
        ax.semilogx(x, y, marker=markers[i % len(markers)], color=colors[i % len(colors)],
                     linewidth=1.5, markersize=6, label=f"$d = {d}$")

    ax.set_xticks(w_vals)
    ax.set_xticklabels([str(w) for w in w_vals])
    ax.set_ylim(80, 200)
    ieee_style(ax, "Width $w$", "Fmax (MHz)")
    ax.axhline(y=100, color="gray", linestyle="--", linewidth=0.8, alpha=0.5)
    ax.text(500, 102, "100 MHz target", fontsize=8, color="gray", ha="right")
    fig.tight_layout()
    fig.savefig(OUT / fname, dpi=200)
    plt.close(fig)
    print(f"  -> {fname}  ({len(w_vals)} widths, {len(d_vals)} rows)")


plot_fmax(4, "fig_fmax_vs_w_m4.png")
plot_fmax(8, "fig_fmax_vs_w_m8.png")


# ── 2. BRAM vs Width (ACC=4) ───────────────────────────────────────────────
fig, ax = plt.subplots(figsize=(5.5, 3.2))
w_vals = [64, 256, 1024]
d_vals = sorted(set(r["D"] for r in pts(acc=4)))
markers = ["o", "s", "^", "D", "v"]
colors  = ["#0072BD", "#D95319", "#EDB120", "#7E2F8E", "#77AC30"]

for i, d in enumerate(d_vals):
    x, y = [], []
    for w in w_vals:
        vals = [r["BRAM"] for r in pts(acc=4) if r["D"] == d and r["W"] == w]
        if vals:
            x.append(w)
            y.append(vals[0])
    ax.semilogx(x, y, marker=markers[i % len(markers)], color=colors[i % len(colors)],
                 linewidth=1.5, markersize=6, label=f"$d = {d}$")

ax.set_xticks(w_vals)
ax.set_xticklabels([str(w) for w in w_vals])
ieee_style(ax, "Width $w$", "BRAM-18K blocks")
fig.tight_layout()
fig.savefig(OUT / "fig_bram_vs_w_m4.png", dpi=200)
plt.close(fig)
print(f"  -> fig_bram_vs_w_m4.png")


# ── 3. LUT vs Depth (ACC=4) ────────────────────────────────────────────────
fig, ax = plt.subplots(figsize=(5.5, 3.2))
w_sweep = [64, 256, 1024]
d_sweep = sorted(set(r["D"] for r in pts(acc=4)))
markers = ["o", "s", "^", "D", "v"]
colors  = ["#0072BD", "#D95319", "#EDB120", "#7E2F8E", "#77AC30"]

for i, w in enumerate(w_sweep):
    x, y = [], []
    for d in d_sweep:
        vals = [r["LUT"] for r in pts(acc=4) if r["D"] == d and r["W"] == w]
        if vals:
            x.append(d)
            y.append(vals[0])
    ax.plot(x, y, marker=markers[i % len(markers)], color=colors[i % len(colors)],
            linewidth=1.5, markersize=6, label=f"$w = {w}$")

ax.set_xticks(d_sweep)
ieee_style(ax, "Rows $d$", "LUT count")
fig.tight_layout()
fig.savefig(OUT / "fig_lut_vs_d_m4.png", dpi=200)
plt.close(fig)
print(f"  -> fig_lut_vs_d_m4.png")


# ── 4. ACC sweep bar chart ─────────────────────────────────────────────────
fig, ax1 = plt.subplots(figsize=(5.5, 3.2))
acc_vals = [2, 4, 8, 16]
d4_w256 = [r for r in pts() if r["D"] == 4 and r["W"] == 256 and r["ACC"] in acc_vals]
d4_w256.sort(key=lambda r: r["ACC"])

x = np.arange(len(acc_vals))
w = 0.35

fmax_vals = [r["Fmax"] for r in d4_w256]
bram_vals = [r["BRAM"] for r in d4_w256]

ax1.bar(x, fmax_vals, w, color="#0072BD", label="Fmax (MHz)")
ax1.set_ylabel("Fmax (MHz)", fontsize=11, color="#0072BD")
ax1.tick_params(axis="y", labelcolor="#0072BD")
ax1.set_ylim(0, 220)
ax1.axhline(y=100, color="gray", linestyle="--", linewidth=0.8, alpha=0.5)

ax2 = ax1.twinx()
ax2.bar(x + w, bram_vals, w, color="#D95319", label="BRAM-18K")
ax2.set_ylabel("BRAM-18K", fontsize=11, color="#D95319")
ax2.tick_params(axis="y", labelcolor="#D95319")
ax2.set_ylim(0, 8)

ax1.set_xticks(x + w / 2)
ax1.set_xticklabels([str(a) for a in acc_vals])
ax1.set_xlabel("LSQ depth $m$", fontsize=11)
ax1.grid(True, axis="y", linestyle=":", alpha=0.6)

# combined legend
lines1, labels1 = ax1.get_legend_handles_labels()
lines2, labels2 = ax2.get_legend_handles_labels()
ax1.legend(lines1 + lines2, labels1 + labels2, fontsize=9, loc="upper right")

fig.tight_layout()
fig.savefig(OUT / "fig_acc_sweep.png", dpi=200)
plt.close(fig)
print(f"  -> fig_acc_sweep.png")


# ── 5. Resource summary table on a canvas ──────────────────────────────────
fig, ax = plt.subplots(figsize=(7, 1.8))
ax.axis("off")
headers = ["$d$", "$w$", "$m$", "II", "Fmax\n(MHz)", "BRAM", "DSP", "LUT", "FF"]
rep = [r for r in pts() if r["ACC"] == 4 and r["W"] == 256]
rep.sort(key=lambda r: r["D"])

cell_text = [[r["D"], r["W"], r["ACC"], r["II"], f"{r['Fmax']:.0f}",
              r["BRAM"], r["DSP"], r["LUT"], r["FF"]] for r in rep]

table = ax.table(cellText=cell_text, colLabels=headers, loc="center", cellLoc="center")
table.auto_set_font_size(False)
table.set_fontsize(9)
table.scale(1, 1.4)
for (row, col), cell in table.get_celld().items():
    if row == 0:
        cell.set_text_props(weight="bold")
        cell.set_facecolor("#E8E8E8")

fig.tight_layout()
fig.savefig(OUT / "fig_rep_table.png", dpi=200)
plt.close(fig)
print(f"  -> fig_rep_table.png")

print(f"\nAll figures saved to {OUT}/")
