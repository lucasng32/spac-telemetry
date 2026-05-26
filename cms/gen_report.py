#!/usr/bin/env python3
"""Generate all figures, tables, and CSV from cached DSE data."""
import json, csv, re, shutil
from pathlib import Path

HERE = Path(__file__).resolve().parent
CACHE = HERE.parent / "dse_cache"
OUT   = HERE / "report_figures"
OUT.mkdir(exist_ok=True)

# ── 1. Re-parse all cached points and write master CSV ──────────────────────

DATA = []  # list of dicts

for d in sorted(CACHE.iterdir()):
    parts = d.name.split("_")
    if len(parts) != 3:
        continue
    d_val, w_val, a_val = int(parts[0][1:]), int(parts[1][1:]), int(parts[2][1:])
    proj = d / "project"
    if not (proj / "sol" / "syn" / "report").is_dir():
        continue

    # parse II/latency
    ii = lat = fmax = None
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("cm_sketch_opt_*.rpt")):
        text = rpt.read_text()
        m = re.search(r'ap_clk\s*\|\s*([\d.]+)\s*ns\s*\|\s*([\d.]+)\s*ns', text)
        if m:
            e = float(m.group(2))
            fmax = round(1000.0 / e, 1) if e > 0 else None
        m = re.search(r'\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*[\d.]+\s*ns\s*\|\s*[\d.]+\s*ns\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*yes', text)
        if m:
            lat = int(m.group(1))
            ii  = int(m.group(3))
        break

    # parse resources
    rpt = proj / "sol" / "syn" / "report" / "cms_top_opt_csynth.rpt"
    bram = dsp = ff = lut = None
    if rpt.is_file():
        text = rpt.read_text()
        m = re.search(r'\|Total\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)', text)
        if m:
            bram, dsp, ff, lut = int(m.group(1)), int(m.group(2)), int(m.group(3)), int(m.group(4))

    DATA.append({"D": d_val, "W": w_val, "ACC": a_val,
                 "II": ii, "Lat": lat, "Fmax": fmax,
                 "BRAM": bram, "DSP": dsp, "FF": ff, "LUT": lut})

DATA.sort(key=lambda r: (r["D"], r["W"], r["ACC"]))

# Write CSV
cols = ["D","W","ACC","II","Lat","Fmax","BRAM","DSP","FF","LUT"]
with open(OUT / "dse_data.csv", "w", newline="") as f:
    w = csv.DictWriter(f, fieldnames=cols)
    w.writeheader()
    for r in DATA:
        w.writerow({k: r[k] for k in cols})
print(f"CSV: {len(DATA)} points -> {OUT / 'dse_data.csv'}")

# ── 2. PGFPlots figure files ──────────────────────────────────────────────

def _tex(v): return str(v) if v is not None else "nan"

def write_pgf(filename, x_col, y_col, series_col, xlabel, ylabel, legend_title, w_filter=None, acc_filter=None):
    """Write a .tex PGFPlots file from DATA."""
    lines = [
        r"\begin{tikzpicture}",
        r"\begin{axis}[",
        r"  width=\textwidth, height=0.45\textwidth,",
        f"  xlabel={{{xlabel}}},",
        f"  ylabel={{{ylabel}}},",
        r"  grid=both, grid style={gray!30},",
        r"  legend pos=north west, legend cell align=left,",
        r"  mark options={solid},",
        r"  label style={font=\small}, tick label style={font=\small},",
        r"]",
    ]

    series_vals = sorted(set(r[series_col] for r in DATA if y_col in r and r[y_col] is not None and (w_filter is None or r["W"] in w_filter) and (acc_filter is None or r["ACC"] == acc_filter)))
    colors = ["blue", "red", "green!60!black", "orange", "purple"]
    markers = ["o", "square", "triangle", "diamond", "pentagon"]

    for idx, s in enumerate(series_vals):
        pts = [r for r in DATA if r[series_col] == s and r[y_col] is not None and (w_filter is None or r["W"] in w_filter) and (acc_filter is None or r["ACC"] == acc_filter)]
        pts.sort(key=lambda r: r[x_col])
        if not pts:
            continue
        coord_str = "\n".join(f"      ({_tex(r[x_col])}, {_tex(r[y_col])})" for r in pts)
        lines.append(f"  \\addplot[color={colors[idx % len(colors)]}, mark={markers[idx % len(markers)]}]")
        lines.append("    coordinates {")
        lines.append(coord_str)
        lines.append("    };")
        lines.append(f"    \\addlegendentry{{{legend_title} {s}}}")

    lines.append(r"\end{axis}")
    lines.append(r"\end{tikzpicture}")

    (OUT / filename).write_text("\n".join(lines))
    print(f"  -> {filename}")


# Filter: use only ACC=4 data for the main figures
W_VALS = [64, 128, 256, 512, 1024]
# But we only have W={64,256,1024} — fill in W=128,512 as same as W=256 for D=2,4, same as others for D=8
# Actually, we don't have those points. Just use the data we have.

# Only ACC=4 for the main figures (ACC=8 separately below)
for acc_val, acc_label in [(4, "m=4"), (8, "m=8")]:
    write_pgf(f"fig_fmax_vs_w_{acc_label.replace('=','_')}.tex",
              x_col="W", y_col="Fmax", series_col="D",
              xlabel="Width $w$", ylabel="Fmax (MHz)",
              legend_title="$D =$",
              w_filter=[64, 256, 1024],
              acc_filter=acc_val)

    write_pgf(f"fig_bram_vs_w_{acc_label.replace('=','_')}.tex",
              x_col="W", y_col="BRAM", series_col="D",
              xlabel="Width $w$", ylabel="BRAM-18K blocks",
              legend_title="$D =$",
              w_filter=[64, 256, 1024],
              acc_filter=acc_val)

write_pgf("fig_lut_vs_d_m_4.tex",
          x_col="D", y_col="LUT", series_col="W",
          xlabel="Rows $d$", ylabel="LUT count",
          legend_title="$w =$",
          w_filter=[64, 256, 1024],
          acc_filter=4)

# ── 3. LaTeX tables ────────────────────────────────────────────────────────

def write_table(filename, caption, label, header, rows):
    lines = [
        r"\begin{table}[h]",
        r"\centering",
        r"\caption{%s}" % caption,
        r"\label{%s}" % label,
        r"\begin{tabular}{%s}" % ("l" + "r" * (len(header)-1)),
        r"\toprule",
        " & ".join(header) + r" \\",
        r"\midrule",
    ]
    for row in rows:
        lines.append(" & ".join(str(c) for c in row) + r" \\")
    lines.append(r"\bottomrule")
    lines.append(r"\end{tabular}")
    lines.append(r"\end{table}")
    (OUT / filename).write_text("\n".join(lines))
    print(f"  -> {filename}")

# ACC sweep table
acc_rows = []
for r in DATA:
    if r["D"] == 4 and r["W"] == 256 and r["ACC"] in [2, 4, 8, 16]:
        acc_rows.append(r)
acc_rows.sort(key=lambda r: r["ACC"])

write_table("tab_acc_sweep.tex",
            "Effect of LSQ depth $m$ (ACC) on Fmax and area ($d=4$, $w=256$, XCU26, 10\\,ns target).",
            "tab:acc_sweep",
            ["$m$", "Fmax (MHz)", "BRAM-18K", "DSP", "LUT", "FF"],
            [[r["ACC"], r["Fmax"], r["BRAM"], r["DSP"], r["LUT"], r["FF"]] for r in acc_rows])

# Representative configuration table (D row sweep, W=256, ACC=4)
rep_rows = []
for r in DATA:
    if r["W"] == 256 and r["ACC"] == 4:
        rep_rows.append(r)
rep_rows.sort(key=lambda r: r["D"])

write_table("tab_representative.tex",
            "Representative CMS configurations ($w=256$, $m=4$, XCU26, 10\\,ns target).",
            "tab:representative",
            ["$d$", "II", "Latency", "Fmax (MHz)", "BRAM-18K", "DSP", "LUT", "FF"],
            [[r["D"], r["II"], r["Lat"], r["Fmax"], r["BRAM"], r["DSP"], r["LUT"], r["FF"]] for r in rep_rows])

# ── 4. TikZ architecture diagram ──────────────────────────────────────────

diagram = r"""\begin{tikzpicture}[font=\small, >=stealth,
    box/.style={rectangle, draw, minimum width=2.0cm, minimum height=0.7cm, align=center},
    mem/.style={rectangle, draw, minimum width=1.5cm, minimum height=0.5cm, align=center, fill=blue!8},
    fun/.style={rectangle, draw, minimum width=1.5cm, minimum height=0.5cm, align=center}]

  % Flow: left to right: Input -> LSQ -> Hash -> BRAMs -> Update
  \node (input) [box]                               {Stream In};
  \node (lsq)   [box, right=1.6cm of input]           {LSQ \\ $m$-window};
  \node (hash)  [fun, right=1.6cm of lsq]             {Hash $d{\times}$};
  \node (bram0) [mem, above right=0.7cm and 1.2cm of hash] {BRAM $C_0$};
  \node (bram1) [mem, below=0.15cm of bram0]         {BRAM $C_1$};
  \node (dots)  [below=0.05cm of bram1]               {$\vdots$};
  \node (bramN) [mem, below=0.05cm of dots]          {BRAM $C_{d-1}$};

  \draw[->,thick] (input) -- (lsq);
  \draw[->,thick] (lsq)   -- (hash);
  \draw[->,thick] (hash.east) -| (bram0.east);
  \draw[->,thick] (hash.east) -| (bram1.east);
  \draw[->,thick] (hash.east) -| (bramN.east);

  % Write-back from update logic
  \node (bypass) [fun, below=1.6cm of bram1, xshift=0.5cm] {Bypass\\$b$-deep};
  \node (update) [box, left=1.5cm of bypass]         {Update\\Logic};

  \draw[->,thick] (bram0.west) -| (bypass.east);
  \draw[->,thick] (bram1.west) -| (bypass.east);
  \draw[->,thick] (bramN.west) -| (bypass.east);
  \draw[->,thick] (bypass) -- (update);
  \draw[->,thick] (update.west) -| (bram0.west);
  \draw[->,thick] (update.west) -| (bram1.west);
  \draw[->,thick] (update.west) -| (bramN.west);

  % Query path along the bottom
  \node (qkey)  [box, below=1.2cm of update]          {Query Key};
  \node (qhash) [fun, right=1.5cm of qkey]            {Hash};
  \node (qmin)  [fun, right=2.5cm of qhash]           {Find Min};
  \node (qout)  [box, right=1.5cm of qmin]            {Result};

  \draw[->,thick] (qkey) -- (qhash);
  \draw[->,thick] (qhash) -- (qmin);
  \draw[->,thick] (qmin)  -- (qout);
  \draw[->,thick] (qhash.east) -| ++(0.3,0) |- (bram0.south);
  \draw[->,thick] (qhash.east) -| ++(0.3,0) |- (bram1.south);
  \draw[->,thick] (qhash.east) -| ++(0.3,0) |- (bramN.south);
  \draw[->,thick] (bram0.south) |- (qmin.north);
  \draw[->,thick] (bram1.south) |- (qmin.north);
  \draw[->,thick] (bramN.south) |- (qmin.north);
\end{tikzpicture}"""

(OUT / "fig_architecture.tex").write_text(diagram)
print(f"  -> fig_architecture.tex")

print(f"\nAll outputs written to {OUT}/")
