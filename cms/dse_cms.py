#!/usr/bin/env python3
"""
CMS Design-Space Explorer
Sweeps D (rows), W (width), ACC (LSQ depth) and collects II, Fmax, resources.
Results printed as a table and saved to cms/dse_results.csv

Usage:
  python3 cms/dse_cms.py              # full grid (60 pts, ~15 min)
  python3 cms/dse_cms.py --quick      # reduced grid (18 pts, ~5 min)
  python3 cms/dse_cms.py --report     # re-parse cached results only
"""

import os, sys, subprocess, re, csv, math, time
from pathlib import Path
from itertools import product
from typing import Optional

HERE = Path(__file__).resolve().parent
PRJ   = HERE.parent
VITIS = "/tools/Xilinx/2025.2/Vitis/bin/vitis-run"
SETUP = "/tools/Xilinx/2025.2/Vitis/settings64.sh"
TGT   = PRJ / "dse_cache"          # one sub-dir per parameter point
CSV   = HERE / "dse_results.csv"

# ── Parameter grid ──────────────────────────────────────────────────────────
D_VALS   = [2, 4, 8]
W_VALS   = [64, 128, 256, 512, 1024]
ACC_VALS = [2, 4, 8, 16]
BYPASS   = 4
KEY_BITS = 5
VAL_BITS = 32

QUICK_W   = [64, 256, 1024]
QUICK_ACC = [4, 8]


# ── Helpers ─────────────────────────────────────────────────────────────────

def tag(d, w, a):
    return f"d{d}_w{w}_a{a}"


def write_tcl(path: Path, d: int, w: int, acc: int):
    path.write_text(f"""set cmscpp {{{HERE}/cms_top.cpp}}
set cflags {{-I{HERE} -I{PRJ} -DCFG_DEPTH={d} -DCFG_WIDTH={w} -DCFG_ACC={acc} -DCFG_BYPASS={BYPASS} -DCFG_KEY_BITS={KEY_BITS} -DCFG_VAL_BITS={VAL_BITS}}}
open_project project -reset
set_top cms_top_opt
add_files $cmscpp -cflags $cflags
open_solution sol -flow_target vitis
set_part {{xcu26-vsva1365-2LV-e}}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64
csynth_design
exit
""")


def build_one(d, w, acc) -> Path:
    """Run synthesis for a single (d,w,acc) point, return output dir."""
    p = TGT / tag(d, w, acc) / "project"
    if (p / "sol" / "syn" / "report").is_dir():
        return p                     # already built
    p.parent.mkdir(parents=True, exist_ok=True)
    tcl = p.parent / "run.tcl"
    write_tcl(tcl, d, w, acc)
    subprocess.run(
        f"bash -c 'source {SETUP} && {VITIS} --mode hls --tcl {tcl}'",
        shell=True, cwd=p.parent, capture_output=True, text=True, timeout=600)
    return p


# ── Report parsing ──────────────────────────────────────────────────────────

_II_LAT_RE = re.compile(
    r'\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*[\d.]+\s*ns\s*\|\s*[\d.]+\s*ns\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*yes')


def parse_ii(proj: Path) -> Optional[int]:
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("cm_sketch_opt_*.rpt")):
        m = _II_LAT_RE.search(rpt.read_text())
        if m: return int(m.group(3))
    return None


def parse_fmax(proj: Path) -> Optional[float]:
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("cm_sketch_opt_*.rpt")):
        m = re.search(r'ap_clk\s*\|\s*([\d.]+)\s*ns\s*\|\s*([\d.]+)\s*ns', rpt.read_text())
        if m:
            e = float(m.group(2))
            return round(1000.0 / e, 1) if e > 0 else None
    return None


def parse_latency(proj: Path) -> Optional[int]:
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("cm_sketch_opt_*.rpt")):
        m = _II_LAT_RE.search(rpt.read_text())
        if m: return int(m.group(1))
    return None


def parse_resources(proj: Path):
    rpt = proj / "sol" / "syn" / "report" / "cms_top_opt_csynth.rpt"
    if not rpt.is_file(): return {}
    text = rpt.read_text()
    m = re.search(r'\|Total\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)', text)
    if m:
        return {"BRAM": int(m.group(1)), "DSP": int(m.group(2)),
                "FF": int(m.group(3)), "LUT": int(m.group(4))}
    return {}


def parse_one(d, w, acc):
    proj = TGT / tag(d, w, acc) / "project"
    ii   = parse_ii(proj)
    fmax = parse_fmax(proj)
    lat  = parse_latency(proj)
    res  = parse_resources(proj)
    if ii is None:
        return None
    return {"D": d, "W": w, "ACC": acc, "II": ii, "Lat": lat,
            "Fmax_MHz": fmax, **res}


# ── Table ──────────────────────────────────────────────────────────────────

COLUMNS = ["D", "W", "ACC", "II", "Lat", "Fmax_MHz", "BRAM", "DSP", "FF", "LUT"]


def fmt(val, width):
    if val is None: return "?".center(width)
    if isinstance(val, float): return f"{val:>{width}.1f}"
    return f"{val:>{width}}"


def print_table(rows):
    rows = [r for r in rows if r is not None]
    if not rows:
        print("(no data)")
        return
    rows.sort(key=lambda r: (r["D"], r["W"], r["ACC"]))
    hdr = "  ".join(fmt(c, 8 if c == "Fmax_MHz" else 6) for c in COLUMNS)
    sep = "─" * len(hdr)
    print(f"  {sep}")
    print(f"  {hdr}")
    print(f"  {sep}")
    for r in rows:
        vals = "  ".join(fmt(r[c], 8 if c == "Fmax_MHz" else 6) for c in COLUMNS)
        print(f"  {vals}")
    print(f"  {sep}")
    print(f"  {len(rows)} points")


# ── Main ────────────────────────────────────────────────────────────────────

def dump_csv():
    """Scan cache dir, parse every point found, write CSV."""
    rows = []
    if TGT.is_dir():
        for d in sorted(TGT.iterdir()):
            parts = d.name.split("_")
            if len(parts) == 3:
                r = parse_one(int(parts[0][1:]), int(parts[1][1:]), int(parts[2][1:]))
                if r: rows.append(r)
    rows.sort(key=lambda r: (r["D"], r["W"], r["ACC"]))
    with open(CSV, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=COLUMNS)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    return rows


def main():
    quick = "--quick" in sys.argv
    report_only = "--report" in sys.argv
    w_vals = QUICK_W if quick else W_VALS
    a_vals = QUICK_ACC if quick else ACC_VALS
    grid   = list(product(D_VALS, w_vals, a_vals))

    print(f"CMS Design-Space Explorer")
    print(f"  Grid: {len(grid)} points "
          f"(D={D_VALS} × W={w_vals} × ACC={a_vals}, BYPASS={BYPASS})\n")

    if not report_only:
        TGT.mkdir(parents=True, exist_ok=True)
        for idx, (d, w, acc) in enumerate(grid, 1):
            t = tag(d, w, acc)
            cached = (TGT / t / "project" / "sol" / "syn" / "report").is_dir()
            if cached:
                print(f"  [{idx}/{len(grid)}] {t}  cached")
                continue
            print(f"  [{idx}/{len(grid)}] {t}  building...", end=" ", flush=True)
            t0 = time.time()
            try:
                build_one(d, w, acc)
                r = parse_one(d, w, acc)
                dt = time.time() - t0
                if r:
                    print(f"II={r.get('II','?')}  Fmax={r.get('Fmax_MHz','?')}MHz  "
                          f"BRAM={r.get('BRAM','?')}  ({dt:.0f}s)")
                else:
                    print(f"PARSE FAILED ({dt:.0f}s)")
            except Exception as e:
                print(f"ERROR: {e}")
            dump_csv()   # persist incremental results

    rows = dump_csv()   # full re-parse of everything
    print("\n── Results ──\n")
    print_table(rows)
    print(f"\nCSV: {CSV}  ({len(rows)} points)")


if __name__ == "__main__":
    main()
