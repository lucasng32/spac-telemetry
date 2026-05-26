#!/usr/bin/env python3
"""
Throughput, accuracy, and resource-efficiency analysis.
Compares our DSE results against the paper (Ebrahim 2022, Tables 2-4).

Outputs:
  cms/report_figures/fig_throughput_vs_bram.png
  cms/report_figures/fig_err_vs_resource.png
  cms/report_figures/tab_comparison_paper.txt   (LaTeX)
"""

import csv, math
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = Path(__file__).resolve().parent
CSV  = HERE / "report_figures" / "dse_data.csv"
OUT  = HERE / "report_figures"

# ── Load our data ────────────────────────────────────────────────────────────
DATA = []
with open(CSV) as f:
    for row in csv.DictReader(f):
        DATA.append({k: int(v) if v.isdigit() else float(v)
                     if v.replace(".","",1).replace("-","",1).isdigit() else v
                     for k, v in row.items()})

def throughput_mus(r):
    """Million updates / second = fmax / II."""
    return round(r["Fmax"] / r["II"], 1)

def accuracy_eps(w):
    """Standard CMS error bound ε = e/w."""
    return round(math.e / w, 6)

def accuracy_delta(d):
    """Standard CMS confidence δ = e^{-d}."""
    return round(math.exp(-d), 6)

def bram_per_dwidth(d, w):
    """Approximate BRAM-18K count for a (d,w) configuration."""
    return d * math.ceil(w * 32 / 1024)

# ── Paper comparison table ───────────────────────────────────────────────────
# Paper Table 3 (optimised, Arria 10, m=8)
paper = [
    # d     w        II  fmax  thru  chip
    (16, 2**16, 1, 255, 255, "Arria 10"),
    ( 8, 2**17, 1, 232, 232, "Arria 10"),
    ( 4, 2**18, 1, 234, 234, "Arria 10"),
]

# Our closest equivalents (ACC=m=8, W chosen to match paper's width scale)
our = [
    # d  w   acc  II  fmax   bram dsp  lut   ff
    r for r in DATA if r["ACC"] == 8 and r["W"] in [64, 256, 1024]
]

# Build comparison LaTeX table
lines = []
lines.append(r"\begin{table}[h]")
lines.append(r"\centering")
lines.append(r"\caption{Comparison with prior work (Ebrahim 2022, Table~3). "
             r"Our data uses $m=8$, $b=4$, XCU26, 10\,ns.}")
lines.append(r"\label{tab:paper_compare}")
lines.append(r"\begin{tabular}{lcccccccc}")
lines.append(r"\toprule")
lines.append(r" & & & & & \multicolumn{2}{c}{Throughput} \\")
lines.append(r"\cmidrule{6-7}")
lines.append(r"Design & $d$ & $w$ & II & Fmax & M upd/s & Eq.\ $\varepsilon$ & Device \\")
lines.append(r"\midrule")

# Paper rows
for d, w, ii, fm, thr, chip in paper:
    eps = accuracy_eps(w)
    lines.append(f"Paper [{d},{2**16 if w==2**16 else ''}] & {d} & $2^{{{int(math.log2(w))}}}$ & {ii} & {fm} & {thr} & {eps} & {chip} \\\\")

lines.append(r"\midrule")

# Our rows (ACC=8)
for r in sorted(our, key=lambda x: (x["D"], x["W"])):
    thr = throughput_mus(r)
    eps = accuracy_eps(r["W"])
    w_str = r["W"]
    if r["W"] in [64, 256, 1024]:
        w_str = f"${r['W']}$"
    lines.append(f"Ours & {r['D']} & {w_str} & {r['II']} & {r['Fmax']:.0f} & {thr} & {eps} & XCU26 \\\\")

lines.append(r"\bottomrule")
lines.append(r"\end{tabular}")
lines.append(r"\end{table}")

(OUT / "tab_comparison_paper.tex").write_text("\n".join(lines))
print("  -> tab_comparison_paper.tex")


# ── Throughput vs BRAM scatter plot (sweep all points) ──────────────────────
fig, ax = plt.subplots(figsize=(5.5, 3.5))

# Colour by ACC, shape by D
acc_colors = {2: "#0072BD", 4: "#D95319", 8: "#EDB120", 16: "#7E2F8E"}
d_markers = {2: "o", 4: "s", 8: "^"}

for r in DATA:
    thr = throughput_mus(r)
    bram = r["BRAM"]
    acc = r["ACC"]
    d   = r["D"]
    ax.scatter(bram, thr, c=acc_colors.get(acc, "#000"),
               marker=d_markers.get(d, "."), s=80, alpha=0.8,
               edgecolors="k", linewidths=0.3,
               label=f"D={d}, ACC={acc}" if (d, acc) == (2, 2) else "")

# Paper reference points (for comparison) — approximate BRAM from formula
for d, w, ii, fm, thr, chip in paper:
    bram_est = bram_per_dwidth(d, w)
    ax.scatter(bram_est, thr, marker="*", s=250, c="green",
               edgecolors="k", linewidths=0.5, zorder=5,
               label=f"Paper d={d}" if d == 16 else "")

# Annotate paper points
for d, w, ii, fm, thr, chip in paper:
    bram_est = bram_per_dwidth(d, w)
    ax.annotate(f"Paper\nd={d}", (bram_est, thr),
                xytext=(15, 5), textcoords="offset points", fontsize=7,
                color="green")

ax.set_xlabel("BRAM-18K blocks", fontsize=11)
ax.set_ylabel("Throughput (M updates/s)", fontsize=11)
ax.grid(True, linestyle=":", alpha=0.6)
ax.tick_params(labelsize=9)
ax.legend(fontsize=7, loc="lower right", ncol=2,
          title="Marker shape = D, colour = ACC",
          title_fontsize=7)
fig.tight_layout()
fig.savefig(OUT / "fig_throughput_vs_bram.png", dpi=200)
plt.close(fig)
print("  -> fig_throughput_vs_bram.png")


# ── Error bound vs resource (ε vs BRAM+throughput) ──────────────────────────
fig, ax1 = plt.subplots(figsize=(5.5, 3.5))
ax2 = ax1.twinx()

# Plot epsilon on left axis, throughput on right axis
for r in sorted(DATA, key=lambda x: (x["W"], x["D"], x["ACC"])):
    if r["ACC"] != 4:
        continue
    eps = accuracy_eps(r["W"])
    thr = throughput_mus(r)
    bram = r["BRAM"]
    ax1.scatter(bram, eps, marker="o", s=60, c="#0072BD", alpha=0.7, zorder=3)
    ax2.scatter(bram, thr, marker="s", s=60, c="#D95319", alpha=0.7, zorder=3)

# Annotate with (d,w) labels
for r in sorted(DATA, key=lambda x: (x["W"], x["D"], x["ACC"])):
    if r["ACC"] != 4 or r["BRAM"] in [3, 5, 10, 12, 24]:
        eps = accuracy_eps(r["W"])
        thr = throughput_mus(r)
        bram = r["BRAM"]
        # Only annotate key points
        if r["W"] in [256] and r["ACC"] == 4:
            ax1.annotate(f"d={r['D']},w={r['W']}",
                        (bram, eps), xytext=(5, 5),
                        textcoords="offset points", fontsize=7)

ax1.set_xlabel("BRAM-18K blocks", fontsize=11)
ax1.set_ylabel("Error bound $\\varepsilon$ (← smaller is better)", fontsize=11, color="#0072BD")
ax2.set_ylabel("Throughput M upd/s (→ larger is better)", fontsize=11, color="#D95319")
ax1.tick_params(axis="y", labelcolor="#0072BD")
ax2.tick_params(axis="y", labelcolor="#D95319")
ax1.tick_params(labelsize=9)
ax2.tick_params(labelsize=9)
ax1.grid(True, linestyle=":", alpha=0.6)

# Reference line: ε = e/w for common widths
for w_ref in [64, 256, 1024]:
    eps_ref = accuracy_eps(w_ref)
    ax1.axhline(y=eps_ref, color="#0072BD", linestyle="--", alpha=0.3, linewidth=0.5)

fig.tight_layout()
fig.savefig(OUT / "fig_err_vs_resource.png", dpi=200)
plt.close(fig)
print("  -> fig_err_vs_resource.png")


# ── Throughput table (all our points) ───────────────────────────────────────
lines = []
lines.append(r"\begin{table}[h]")
lines.append(r"\centering")
lines.append(r"\caption{Throughput, accuracy, and resource for all DSE points "
             r"(XCU26, 10\,ns).  Throughput $= f_{\max} / \mathrm{II}$.  "
             r"Error bound $\varepsilon = e/w$.  Confidence $\delta = e^{-d}$.}")
lines.append(r"\label{tab:throughput_all}")
lines.append(r"\begin{tabular}{rrrrrrrrrr}")
lines.append(r"\toprule")
lines.append(r"$d$ & $w$ & $m$ & II & Fmax & Throughput & $\varepsilon$ & "
             r"BRAM & LUT & FF \\")
lines.append(r"\midrule")

for r in sorted(DATA, key=lambda x: (x["D"], x["W"], x["ACC"])):
    thr = throughput_mus(r)
    eps = accuracy_eps(r["W"])
    lines.append(f"{r['D']} & {r['W']} & {r['ACC']} & {r['II']} & "
                 f"{r['Fmax']:.0f} & {thr} & {eps} & "
                 f"{r['BRAM']} & {r['LUT']} & {r['FF']} \\\\")

lines.append(r"\bottomrule")
lines.append(r"\end{tabular}")
lines.append(r"\end{table}")

(OUT / "tab_throughput_all.tex").write_text("\n".join(lines))
print("  -> tab_throughput_all.tex")


# ── Throughput bar chart (our best points, colour-coded by ACC) ─────────────
fig, ax = plt.subplots(figsize=(6, 3.5))
acc_colors_map = {4: "#0072BD", 8: "#D95319", 2: "#EDB120", 16: "#7E2F8E"}

# Pick representative configurations
labels = []
thrs   = []
fmaxs  = []
brams  = []
accs   = []
ds     = []

for r in DATA:
    if r["W"] == 256 and r["ACC"] in [4, 8]:
        labels.append(f"d={r['D']}\nm={r['ACC']}")
        thrs.append(throughput_mus(r))
        fmaxs.append(r["Fmax"])
        brams.append(r["BRAM"])
        accs.append(r["ACC"])
        ds.append(r["D"])

x = np.arange(len(labels))
w = 0.55

bars = ax.bar(x, thrs, w, color=[acc_colors_map.get(a, "#888") for a in accs],
              edgecolor="k", linewidth=0.5)

# Annotate with Fmax and BRAM on each bar
for i, (bar, thr, fm, br) in enumerate(zip(bars, thrs, fmaxs, brams)):
    ax.text(bar.get_x() + bar.get_width()/2, bar.get_height() + 3,
            f"{thr}", ha="center", fontsize=8, fontweight="bold")
    ax.text(bar.get_x() + bar.get_width()/2, bar.get_height()/2,
            f"{fm:.0f} MHz\n{br} BRAM", ha="center", fontsize=7, color="white",
            fontweight="bold")

ax.set_xticks(x)
ax.set_xticklabels(labels, fontsize=9)
ax.set_ylabel("Throughput (M updates/s)", fontsize=11)
ax.set_ylim(0, max(thrs) * 1.25)
ax.grid(True, axis="y", linestyle=":", alpha=0.6)
ax.tick_params(labelsize=9)

# Legend
from matplotlib.patches import Patch
legend_elements = [Patch(facecolor=acc_colors_map[a], label=f"m={a}")
                   for a in [4, 8]]
ax.legend(handles=legend_elements, fontsize=9, loc="upper right",
          title="ACC (LSQ depth)", title_fontsize=9)

fig.tight_layout()
fig.savefig(OUT / "fig_throughput_bars.png", dpi=200)
plt.close(fig)
print("  -> fig_throughput_bars.png")

print(f"\nAll analysis outputs in {OUT}/")
