#!/usr/bin/env python3
"""Sweep NUM_PORTS 2..8 for the main repo's integrated switch_top (with telemetry).
Usage: python3 dse_switch_integrated.py
"""

import subprocess, re, csv, time, math
from pathlib import Path

HERE = Path(__file__).resolve().parent
VITIS = "/tools/Xilinx/2025.2/Vitis/bin/vitis-run"
SETUP = "/tools/Xilinx/2025.2/Vitis/settings64.sh"
TGT   = HERE / "dse_cache_switch_integrated"
CSV   = HERE / "dse_results_switch_integrated.csv"

NP_VALS = [2, 3, 4, 5, 6, 7, 8]

SRC_FILES = [
    "hash_engine.cpp", "rx_engine.cpp",
    "scheduler_nb1p_iSLIP.cpp", "scheduler_nb1p_RoundRobin.cpp",
    "scheduler_nb1p_EDRRM.cpp", "scheduler_1b1p_iSLIP.cpp",
    "scheduler_1b1p_RoundRobin.cpp",
    "switch_top.cpp",
]


def tag(np):
    return f"np{np}"


def write_tcl(path: Path, np: int):
    proj_path = path.parent / "project"
    src_root = HERE
    path.write_text(f"""open_project {proj_path} -reset
set_top switch_top
add_files {src_root}/src/hash_engine.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/rx_engine.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/scheduler_nb1p_iSLIP.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/scheduler_nb1p_RoundRobin.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/scheduler_nb1p_EDRRM.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/scheduler_1b1p_iSLIP.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/scheduler_1b1p_RoundRobin.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
add_files {src_root}/src/switch_top.cpp -cflags "-I{src_root} -I{src_root}/include -DNUM_PORTS={np}"
open_solution sol -flow_target vitis
set_part {{xcu26-vsva1365-2LV-e}}
create_clock -period 10 -name default
config_compile -name_max_length 256
config_interface -m_axi_addr64
csynth_design
exit
""")


def build_one(np):
    p = TGT / tag(np) / "project"
    if (p / "sol" / "syn" / "report").is_dir():
        return p
    p.parent.mkdir(parents=True, exist_ok=True)
    tcl = p.parent / "run.tcl"
    write_tcl(tcl, np)
    result = subprocess.run(
        f"bash -c 'source {SETUP} && {VITIS} --mode hls --tcl {tcl}'",
        shell=True, cwd=str(HERE), capture_output=True, text=True, timeout=600)
    if result.returncode != 0:
        raise RuntimeError(f"vitis-run failed: {result.stderr[-300:]}")
    return p


def parse_fmax(proj: Path):
    top = proj / "sol" / "syn" / "report" / "switch_top_csynth.rpt"
    if not top.is_file():
        return None
    text = top.read_text()
    m = re.search(r'Estimated Fmax:\s*([\d.]+)', text)
    if m: return round(float(m.group(1)), 1)
    m = re.search(r'ap_clk\s*\|\s*([\d.]+)\s*ns\s*\|\s*([\d.]+)\s*ns', text)
    if m:
        e = float(m.group(2))
        return round(1000.0 / e, 1) if e > 0 else None
    return None


def parse_instance_table(proj: Path):
    """Parse per-module resources from the Instance utilization table."""
    top = proj / "sol" / "syn" / "report" / "switch_top_csynth.rpt"
    if not top.is_file():
        return {}
    text = top.read_text()
    # Find the instance resource table
    idx = text.find('|           Instance           |           Module          | BRAM_18K')
    if idx < 0:
        idx = text.find("|       Instance       |       Module      | BRAM_18K")
    if idx < 0:
        return {}
    modules = {}
    for line in text[idx:idx+3000].split('\n'):
        line = line.strip()
        if not line.startswith('|') or 'control_s_axi' in line or 'Block_entry' in line or 'entry_proc' in line:
            continue
        # Parse: |instance_U0           |module_name               | BRAM| DSP|  FF| LUT| URAM|
        parts = [p.strip() for p in line.split('|') if p.strip()]
        if len(parts) < 6:
            continue
        name = parts[1]  # module name (second column)
        try:
            bram = int(parts[2])
            dsp  = int(parts[3])
            ff   = int(parts[4])
            lut  = int(parts[5])
        except ValueError:
            continue
        if 'full_lookup' in name:
            modules['hash'] = {'BRAM': bram, 'DSP': dsp, 'FF': ff, 'LUT': lut}
        elif 'rx_wrapper' in name or 'rx_engine' in name:
            modules['rx'] = {'BRAM': bram, 'DSP': dsp, 'FF': ff, 'LUT': lut}
        elif 'scheduler' in name:
            modules['sched'] = {'BRAM': bram, 'DSP': dsp, 'FF': ff, 'LUT': lut}
        elif 'telemetry' in name:
            modules['telemetry'] = {'BRAM': bram, 'DSP': dsp, 'FF': ff, 'LUT': lut}
    return modules


def parse_one(np):
    proj = TGT / tag(np) / "project"
    fmax = parse_fmax(proj)
    modules = parse_instance_table(proj)
    result = {"NP": np, "Fmax_MHz": fmax}
    for mod_name, res in modules.items():
        for k, v in res.items():
            result[f"{mod_name}_{k}"] = v
    return result if modules else None


def dump_csv(rows):
    if not rows:
        return
    all_keys = set()
    for r in rows:
        all_keys.update(r.keys())
    cols = ["NP", "Fmax_MHz"] + sorted(k for k in all_keys if k not in ["NP", "Fmax_MHz"])
    with open(CSV, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for r in rows:
            w.writerow(r)


def main():
    print(f"Integrated Switch DSE Sweep ({len(NP_VALS)} points)")
    print(f"  Source: main repo src/switch_top.cpp (with telemetry)")
    print(f"  Clock: 10 ns (100 MHz), Part: xcu26\n")

    TGT.mkdir(parents=True, exist_ok=True)
    for idx, np in enumerate(NP_VALS, 1):
        cached = (TGT / tag(np) / "project" / "sol" / "syn" / "report").is_dir()
        if cached:
            print(f"  [{idx}/{len(NP_VALS)}] np={np}  cached")
            continue
        print(f"  [{idx}/{len(NP_VALS)}] np={np}  building...", end=" ", flush=True)
        t0 = time.time()
        try:
            build_one(np)
            r = parse_one(np)
            dt = time.time() - t0
            if r:
                print(f"Fmax={r.get('Fmax_MHz','?')}MHz  "
                      f"hash_LUT={r.get('hash_LUT','?')}  "
                      f"sched_LUT={r.get('sched_LUT','?')}  "
                      f"tel_LUT={r.get('telemetry_LUT','?')}  ({dt:.0f}s)")
            else:
                print(f"PARSE FAILED ({dt:.0f}s)")
        except Exception as e:
            print(f"ERROR: {e}")

    rows = []
    for np in NP_VALS:
        try:
            r = parse_one(np)
            if r: rows.append(r)
        except:
            pass
    dump_csv(rows)

    if rows:
        print(f"\n── Results ({len(rows)} points) ──")
        rows.sort(key=lambda r: r["NP"])
        for r in rows:
            tel_lut = r.get('telemetry_LUT', 0)
            tel_bram = r.get('telemetry_BRAM', 0)
            print(f"  np={r['NP']:>2}  Fmax={r.get('Fmax_MHz','?'):>7}  "
                  f"hash_LUT={r.get('hash_LUT','?'):>5}  "
                  f"rx_LUT={r.get('rx_LUT','?'):>4}  "
                  f"sched_LUT={r.get('sched_LUT','?'):>5}  "
                  f"tel_LUT={tel_lut:>5}  "
                  f"tel_BRAM={tel_bram:>3}")
        print(f"\n  CSV: {CSV}")


if __name__ == "__main__":
    main()
