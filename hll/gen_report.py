#!/usr/bin/env python3
"""Generate HLL report figures, tables, and CSV from DSE data.

Usage:  python3 hll/gen_report.py
Output: hll/report_figures/*.png, *.tex
"""

import csv, math, re
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

HERE = Path(__file__).resolve().parent
CSV  = HERE / "dse_results.csv"
OUT  = HERE / "report_figures"
OUT.mkdir(exist_ok=True)

# ── Load data ──
DATA = []
with open(CSV) as f:
    for row in csv.DictReader(f):
        DATA.append({k: int(v) if v.isdigit() else float(v) for k, v in row.items()})


def pts(**filt):
    for r in DATA:
        if all(r[k] == v for k, v in filt.items()):
            yield r


def ieee_style(ax, xlabel, ylabel, legend=True):
    ax.set_xlabel(xlabel, fontsize=11)
    ax.set_ylabel(ylabel, fontsize=11)
    ax.tick_params(labelsize=9)
    ax.grid(True, linestyle=":", alpha=0.6)
    if legend: ax.legend(fontsize=9, loc="best")


def hll_accuracy(idx):
    """Standard error of HLL = 1.04 / sqrt(m) where m = 2^idx."""
    return round(1.04 / math.sqrt(2**idx), 4)


def hll_throughout(r):
    return round(r["Fmax_MHz"] / r["II"], 1)

# ── 1. Fmax vs INDEX_BITS ──
fig, ax = plt.subplots(figsize=(5.5, 3.2))
bp_vals = sorted(set(r["BYPASS"] for r in pts()))
colors = ["#0072BD", "#D95319", "#EDB120"]
markers = ["o", "s", "^"]

for i, bp in enumerate(bp_vals):
    kw32 = sorted(list(pts(BYPASS=bp, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])
    if not kw32: continue
    x = [r["INDEX_BITS"] for r in kw32]
    y = [r["Fmax_MHz"] for r in kw32]
    ax.plot(x, y, marker=markers[i], color=colors[i], linewidth=1.5, markersize=6,
            label=f"BYPASS={bp}")

ax.axhline(y=100, color="gray", linestyle="--", linewidth=0.8, alpha=0.5)
ax.text(10, 102, "100 MHz target", fontsize=8, color="gray", ha="right")
ieee_style(ax, "INDEX_BITS (p)", "Fmax (MHz)")
fig.tight_layout()
fig.savefig(OUT / "fig_fmax_vs_idx.png", dpi=200)
plt.close(fig)
print("  -> fig_fmax_vs_idx.png")

# ── 2. LUT vs INDEX_BITS ──
fig, ax = plt.subplots(figsize=(5.5, 3.2))
kw32_all = sorted(list(pts(BYPASS=4, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])
x = [r["INDEX_BITS"] for r in kw32_all]
y = [r["LUT"] for r in kw32_all]
ax.plot(x, y, marker="o", color="#0072BD", linewidth=1.5, markersize=6)
ax.axvline(x=6.5, color="#D95319", linestyle="--", linewidth=1, alpha=0.7)
ax.text(6.6, 3500, "BRAM threshold", fontsize=8, color="#D95319")
ieee_style(ax, "INDEX_BITS (p)", "LUT count", legend=False)
fig.tight_layout()
fig.savefig(OUT / "fig_lut_vs_idx.png", dpi=200)
plt.close(fig)
print("  -> fig_lut_vs_idx.png")

# ── 3. BRAM vs INDEX_BITS ──
fig, ax = plt.subplots(figsize=(5.5, 3.2))
kw32_all = sorted(list(pts(BYPASS=4, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])
x = [r["INDEX_BITS"] for r in kw32_all]
y = [r["BRAM"] for r in kw32_all]
ax.plot(x, y, marker="s", color="#D95319", linewidth=1.5, markersize=6)
ieee_style(ax, "INDEX_BITS (p)", "BRAM-18K blocks", legend=False)
fig.tight_layout()
fig.savefig(OUT / "fig_bram_vs_idx.png", dpi=200)
plt.close(fig)
print("  -> fig_bram_vs_idx.png")

# ── 4. BYPASS sweep bar chart (IDX=9, KW=32) ──
fig, ax1 = plt.subplots(figsize=(4.5, 3.0))
bp_pts = sorted(list(pts(INDEX_BITS=9, KEY_BITS=32)), key=lambda r: r["BYPASS"])
x_lbl = [f"BYPASS={r['BYPASS']}" for r in bp_pts]
x_pos = np.arange(len(bp_pts))
w = 0.35

lut_vals = [r["LUT"] for r in bp_pts]
ff_vals  = [r["FF"] for r in bp_pts]

bars1 = ax1.bar(x_pos, lut_vals, w, color="#0072BD", label="LUT")
bars2 = ax1.bar(x_pos + w, ff_vals, w, color="#D95319", label="FF")

for bar, val in zip(bars1, lut_vals):
    ax1.text(bar.get_x() + bar.get_width()/2, bar.get_height() + 30,
             str(val), ha="center", fontsize=8)
for bar, val in zip(bars2, ff_vals):
    ax1.text(bar.get_x() + bar.get_width()/2, bar.get_height() + 30,
             str(val), ha="center", fontsize=8)

ax1.set_xticks(x_pos + w/2)
ax1.set_xticklabels(x_lbl)
ax1.set_ylabel("Resources", fontsize=11)
ax1.legend(fontsize=9)
ieee_style(ax1, "", "Resources", legend=True)
fig.tight_layout()
fig.savefig(OUT / "fig_bypass_bars.png", dpi=200)
plt.close(fig)
print("  -> fig_bypass_bars.png")

# ── 5. Throughput vs BRAM scatter ──
fig, ax = plt.subplots(figsize=(5.5, 3.5))
idx_markers = {6: "D", 7: "s", 8: "o", 9: "^", 10: "v", 11: "<", 12: ">"}
kw_colors = {8: "#0072BD", 16: "#D95319", 32: "#EDB120", 64: "#7E2F8E", 128: "#77AC30"}

plotted = set()
for r in DATA:
    thr = hll_throughout(r)
    bram = r["BRAM"]
    kw = r["KEY_BITS"]
    idx = r["INDEX_BITS"]
    label = f"p={idx}" if idx not in plotted else ""
    plotted.add(idx)
    m = idx_markers.get(idx, "o")
    c = kw_colors.get(kw, "#888")
    ax.scatter(bram, thr, marker=m, c=c, s=80, alpha=0.8,
               edgecolors="k", linewidths=0.3, label=label if label else "")

ax.set_xlabel("BRAM-18K blocks", fontsize=11)
ax.set_ylabel("Throughput (M updates/s)", fontsize=11)
ax.grid(True, linestyle=":", alpha=0.6)
ax.tick_params(labelsize=9)
ax.legend(fontsize=7, loc="lower left", title="Shape=INDEX_BITS, Color=KEY_BITS",
          title_fontsize=7, ncol=2)
fig.tight_layout()
fig.savefig(OUT / "fig_throughput_vs_bram.png", dpi=200)
plt.close(fig)
print("  -> fig_throughput_vs_bram.png")

# ── 6. Error vs Resource (INDEX_BITS) ──
fig, ax1 = plt.subplots(figsize=(5.5, 3.5))
ax2 = ax1.twinx()

idx_all = sorted(list(pts(BYPASS=4, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])
for r in idx_all:
    eps = hll_accuracy(r["INDEX_BITS"])
    thr = hll_throughout(r)
    ax1.scatter(r["BRAM"], eps, marker="o", s=60, c="#0072BD", alpha=0.7)
    ax2.scatter(r["BRAM"], thr, marker="s", s=60, c="#D95319", alpha=0.7)
    ax1.annotate(f"p={r['INDEX_BITS']}", (r["BRAM"], eps),
                 xytext=(5, 5), textcoords="offset points", fontsize=7)

ax1.set_xlabel("BRAM-18K blocks", fontsize=11)
ax1.set_ylabel("HLL Std Error (lower is better)", fontsize=11, color="#0072BD")
ax2.set_ylabel("Throughput M upd/s (higher is better)", fontsize=11, color="#D95319")
ax1.tick_params(axis="y", labelcolor="#0072BD")
ax2.tick_params(axis="y", labelcolor="#D95319")
ax1.grid(True, linestyle=":", alpha=0.6)
fig.tight_layout()
fig.savefig(OUT / "fig_err_vs_resource.png", dpi=200)
plt.close(fig)
print("  -> fig_err_vs_resource.png")

# ── 7. Representative table PNG ──
fig, ax = plt.subplots(figsize=(7, 2.0))
ax.axis("off")
headers = ["$p$ (idx)", "$m=2^p$", "Bypass", "II", "Fmax (MHz)", "BRAM", "DSP", "LUT", "FF"]
rep = sorted(list(pts(BYPASS=4, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])
cell_text = [[r["INDEX_BITS"], 1<<r["INDEX_BITS"], r["BYPASS"], r["II"],
              f"{r['Fmax_MHz']:.0f}", r["BRAM"], r["DSP"], r["LUT"], r["FF"]]
             for r in rep]
table = ax.table(cellText=cell_text, colLabels=headers, loc="center", cellLoc="center")
table.auto_set_font_size(False)
table.set_fontsize(8)
table.scale(1, 1.3)
for row, cell in table.get_celld().items():
    if row == 0:
        cell.set_text_props(weight="bold")
        cell.set_facecolor("#E8E8E8")
fig.tight_layout()
fig.savefig(OUT / "fig_rep_table.png", dpi=200)
plt.close(fig)
print("  -> fig_rep_table.png")

# ── 8. Architecture diagram (TikZ) ──
arch = r"""\begin{tikzpicture}[font=\small, >=stealth,
    box/.style={rectangle, draw, minimum width=2.0cm, minimum height=0.7cm, align=center},
    mem/.style={rectangle, draw, minimum width=1.5cm, minimum height=0.5cm, align=center, fill=blue!8},
    fun/.style={rectangle, draw, minimum width=1.5cm, minimum height=0.5cm, align=center}]

  \node (input) [box] {Stream In};
  \node (hash)  [fun, right=1.6cm of input] {Hash\\Murmur3};
  \node (clz)   [fun, right=1.4cm of hash] {CLZ\\$\rho(w)$};
  \node (bram)  [mem, above=1.0cm of clz] {BRAM\\Buckets};
  \node (bypass)[fun, below=1.2cm of bram, xshift=0.5cm] {Bypass\\$b$-deep};
  \node (query) [box, below=1.2cm of bypass] {Query Bucket};

  \draw[->,thick] (input) -- (hash);
  \draw[->,thick] (hash) -- (clz);
  \draw[->,thick] (clz.east) -- ++(0.3,0) |- (bram.east);
  \draw[->,thick] (bram.west) -| (bypass.east);
  \draw[->,thick] (bypass.west) -- ++(-1.0,0) |- (bram.west);
  \draw[->,thick] (query.east) -| (bram.south);
  \draw[->,thick] (bram.south) |- (query.north);
  \node (result) [box, right=1.2cm of query] {Result};
  \draw[->,thick] (query) -- (result);
\end{tikzpicture}"""
(OUT / "fig_architecture.tex").write_text(arch)
print("  -> fig_architecture.tex")

# ── 9. LaTeX tables ──
def write_table(filename, caption, label, header, rows):
    lines = [
        r"\begin{table}[h]", r"\centering",
        r"\caption{%s}" % caption, r"\label{%s}" % label,
        r"\begin{tabular}{%s}" % ("l" + "r" * (len(header)-1)),
        r"\toprule", " & ".join(header) + r" \\", r"\midrule",
    ]
    for row in rows:
        lines.append(" & ".join(str(c) for c in row) + r" \\")
    lines.extend([r"\bottomrule", r"\end{tabular}", r"\end{table}"])
    (OUT / filename).write_text("\n".join(lines))
    print(f"  -> {filename}")

# Representative
rep_rows = [[r["INDEX_BITS"], 1<<r["INDEX_BITS"], r["BYPASS"], r["II"],
             r["Lat"], f"{r['Fmax_MHz']:.0f}", r["BRAM"], r["DSP"], r["LUT"], r["FF"]]
            for r in sorted(list(pts(BYPASS=4, KEY_BITS=32)), key=lambda r: r["INDEX_BITS"])]
write_table("tab_representative.tex",
    "HLL representative configurations (KEY_BITS=32, BYPASS=4, XCU26).",
    "tab:hll_repr",
    ["$p$", "$m=2^p$", "Bypass", "II", "Lat", "Fmax", "BRAM", "DSP", "LUT", "FF"],
    rep_rows)

# BYPASS sweep
bp_rows = [[r["BYPASS"], r["II"], r["Lat"], f"{r['Fmax_MHz']:.0f}",
            r["BRAM"], r["DSP"], r["FF"], r["LUT"]]
           for r in sorted(list(pts(INDEX_BITS=9, KEY_BITS=32)), key=lambda r: r["BYPASS"])]
write_table("tab_bypass_sweep.tex",
    "Effect of BYPASS depth ($p=9$, KEY_BITS=32, XCU26).",
    "tab:hll_bypass",
    ["BYPASS", "II", "Lat", "Fmax", "BRAM", "DSP", "FF", "LUT"],
    bp_rows)

# Full throughput table
thr_rows = [[r["INDEX_BITS"], r["BYPASS"], r["KEY_BITS"], r["II"], r["Lat"],
             f"{r['Fmax_MHz']:.0f}", f"{hll_throughout(r):.0f}",
             hll_accuracy(r["INDEX_BITS"]), r["BRAM"], r["LUT"], r["FF"]]
            for r in sorted(DATA, key=lambda r: (r["INDEX_BITS"], r["BYPASS"], r["KEY_BITS"]))]
write_table("tab_throughput_all.tex",
    "Throughput, accuracy, and resource for all HLL DSE points (XCU26, 10\,ns).",
    "tab:hll_throughput",
    ["$p$", "Bypass", "KW", "II", "Lat", "Fmax", "Thru", "$\\sigma$", "BRAM", "LUT", "FF"],
    thr_rows)

print(f"\nAll outputs in {OUT}/")
