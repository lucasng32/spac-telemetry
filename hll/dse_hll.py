#!/usr/bin/env python3
"""
HLL Design-Space Explorer
Sweeps INDEX_BITS, BYPASS, KEY_BITS and collects II, Fmax, resources.
Results saved to hll/dse_results.csv

Grid (16 points):
  - Key-width curve at IDX=9, BYPASS=4: KEY_BITS=8,16,32,64,128 (5 pts)
  - INDEX_BITS sweep at KW=32, BYPASS=4: IDX=6,7,8,9,10,11,12 (7 pts)
  - BYPASS sweep at IDX=9, KW=32: BYPASS=2,8 (2 pts)
  - Corners: IDX=6,KW=128 | IDX=12,KW=8 (2 pts)

Usage:
  python3 hll/dse_hll.py
"""

import os, sys, subprocess, re, csv, time
from pathlib import Path

HERE = Path(__file__).resolve().parent
PRJ  = HERE.parent
VITIS = "/tools/Xilinx/2025.2/Vitis/bin/vitis-run"
SETUP = "/tools/Xilinx/2025.2/Vitis/settings64.sh"
TGT   = PRJ / "dse_cache_hll"
CSV   = HERE / "dse_results.csv"

GRID = [
    # Key-width curve at midpoint
    (9, 4, 8), (9, 4, 16), (9, 4, 32), (9, 4, 64), (9, 4, 128),
    # INDEX_BITS sweep at KW=32, BYPASS=4
    (6, 4, 32), (7, 4, 32), (8, 4, 32), (9, 4, 32),
    (10, 4, 32), (11, 4, 32), (12, 4, 32),
    # BYPASS sensitivity at IDX=9, KW=32
    (9, 2, 32), (9, 8, 32),
    # Corner interactions
    (6, 4, 128), (12, 4, 8),
]


def tag(idx, bp, kw):
    return f"idx{idx}_bp{bp}_kw{kw}"


def write_tcl(path: Path, idx: int, bp: int, kw: int):
    path.write_text(f"""set hll_root {{{HERE}}}
open_project project -reset
set_top hll_top_opt
add_files ${{hll_root}}/hll_top.cpp -cflags "-I${{hll_root}} -DCFG_INDEX_BITS={idx} -DCFG_BYPASS={bp} -DCFG_KEY_BITS={kw}"
open_solution sol -flow_target vitis
set_part {{xcu26-vsva1365-2LV-e}}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64
csynth_design
exit
""")


def build_one(idx, bp, kw) -> Path:
    p = TGT / tag(idx, bp, kw) / "project"
    if (p / "sol" / "syn" / "report").is_dir():
        return p
    p.parent.mkdir(parents=True, exist_ok=True)
    tcl = p.parent / "run.tcl"
    write_tcl(tcl, idx, bp, kw)
    subprocess.run(
        f"bash -c 'source {SETUP} && {VITIS} --mode hls --tcl {tcl}'",
        shell=True, cwd=p.parent, capture_output=True, text=True, timeout=600)
    return p


def parse_fmax(proj: Path):
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("hll_sketch_opt_*.rpt")):
        text = rpt.read_text()
        m = re.search(r'ap_clk\s*\|\s*([\d.]+)\s*ns\s*\|\s*([\d.]+)\s*ns', text)
        if m:
            e = float(m.group(2))
            return round(1000.0 / e, 1) if e > 0 else None
    return None


def parse_latency_ii(proj: Path):
    for rpt in sorted((proj / "sol" / "syn" / "report").glob("hll_sketch_opt_*.rpt")):
        text = rpt.read_text()
        idx_s = text.find("Latency (cycles)")
        if idx_s < 0:
            continue
        sec = text[idx_s:]
        lines = sec.split("\n")
        for i, line in enumerate(lines):
            if "|   min   |   max   |" in line:
                for j in range(i + 1, min(i + 4, len(lines))):
                    m = re.search(
                        r'\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*[\d.]+\s*\w+\s*\|\s*[\d.]+\s*\w+\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|',
                        lines[j])
                    if m:
                        return int(m.group(1)), int(m.group(3))
                break
        break
    return None, None


def parse_resources(proj: Path):
    top = proj / "sol" / "syn" / "report" / "hll_top_opt_csynth.rpt"
    if not top.is_file():
        return {}
    text = top.read_text()
    m = re.search(r'\|\s*Total\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)\s*\|\s*(\d+)', text)
    if m:
        return {"BRAM": int(m.group(1)), "DSP": int(m.group(2)),
                "FF": int(m.group(3)), "LUT": int(m.group(4))}
    return {}


def parse_one(idx, bp, kw):
    proj = TGT / tag(idx, bp, kw) / "project"
    lat, ii = parse_latency_ii(proj)
    fmax = parse_fmax(proj)
    res = parse_resources(proj)
    if lat is None:
        return None
    return {"INDEX_BITS": idx, "BYPASS": bp, "KEY_BITS": kw,
            "II": ii, "Lat": lat, "Fmax_MHz": fmax, **res}


COLUMNS = ["INDEX_BITS", "BYPASS", "KEY_BITS", "II", "Lat", "Fmax_MHz", "BRAM", "DSP", "FF", "LUT"]


def dump_csv():
    rows = []
    if TGT.is_dir():
        for d in sorted(TGT.iterdir()):
            parts = d.name.split("_")
            if len(parts) == 3:
                r = parse_one(int(parts[0][3:]), int(parts[1][2:]), int(parts[2][2:]))
                if r: rows.append(r)
    rows.sort(key=lambda r: (r["INDEX_BITS"], r["BYPASS"], r["KEY_BITS"]))
    with open(CSV, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=COLUMNS)
        w.writeheader()
        for r in rows:
            w.writerow(r)
    return rows


def print_table(rows):
    rows = [r for r in rows if r is not None]
    if not rows:
        print("(no data)")
        return
    rows.sort(key=lambda r: (r["INDEX_BITS"], r["BYPASS"], r["KEY_BITS"]))
    header_cols = ["IDX", "BP",  "KW",  "II", "Lat", "Fmax", "BRAM", "DSP", "FF", "LUT"]
    print(f"  {'  '.join(f'{c:>6}' for c in header_cols)}")
    for r in rows:
        vals = [r["INDEX_BITS"], r["BYPASS"], r["KEY_BITS"], r["II"], r["Lat"],
                r.get("Fmax_MHz","?"), r.get("BRAM","?"), r.get("DSP","?"),
                r.get("FF","?"), r.get("LUT","?")]
        print(f"  {'  '.join(f'{v!s:>6}' for v in vals)}")
    print(f"  {len(rows)} points")


def main():
    print(f"HLL Design-Space Explorer")
    print(f"  Grid: {len(GRID)} points\n")

    TGT.mkdir(parents=True, exist_ok=True)
    for idx, (i, b, k) in enumerate(GRID, 1):
        t = tag(i, b, k)
        cached = (TGT / t / "project" / "sol" / "syn" / "report").is_dir()
        if cached:
            print(f"  [{idx}/{len(GRID)}] {t}  cached")
            continue
        print(f"  [{idx}/{len(GRID)}] {t}  building...", end=" ", flush=True)
        t0 = time.time()
        try:
            build_one(i, b, k)
            r = parse_one(i, b, k)
            dt = time.time() - t0
            if r:
                print(f"II={r.get('II','?')}  Lat={r.get('Lat','?')}  "
                      f"Fmax={r.get('Fmax_MHz','?')}MHz  BRAM={r.get('BRAM','?')}  ({dt:.0f}s)")
            else:
                print(f"PARSE FAILED ({dt:.0f}s)")
        except Exception as e:
            print(f"ERROR: {e}")
        dump_csv()

    rows = dump_csv()
    print("\n── Results ──\n")
    print_table(rows)
    print(f"\nCSV: {CSV}  ({len(rows)} points)")


if __name__ == "__main__":
    main()
