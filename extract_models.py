#!/usr/bin/env python3
"""
Extract parametric resource models from synthesis DSE data.
Produces equation functions for DSE pipeline injection.

Usage: python3 extract_models.py
"""

import csv, math, re, json
from pathlib import Path
import numpy as np

HERE = Path(__file__).resolve().parent

# =============================================================================
# 1. Load CMS Data
# =============================================================================

def load_cms():
    """Load CMS DSE data from the original cache + key-width sweep."""
    rows = []
    csv_path = HERE / "cms" / "report_figures" / "dse_data.csv"
    if csv_path.exists():
        with open(csv_path) as f:
            for r in csv.DictReader(f):
                rows.append({
                    "D": int(r["D"]), "W": int(r["W"]), "ACC": int(r["ACC"]),
                    "II": int(r["II"]), "Lat": int(r["Lat"]),
                    "Fmax": float(r["Fmax"]), "BRAM": int(r["BRAM"]),
                    "DSP": int(r["DSP"]), "FF": int(r["FF"]), "LUT": int(r["LUT"])
                })
    return rows

def load_cms_keywidth():
    """Key-width sweep data from trials (parsed manually)."""
    # D=4, W=256, ACC=4 baseline across key widths
    return [
        {"D": 4, "W": 256, "ACC": 4, "KEY_BITS": 5,  "II": 2, "Lat": 6, "Fmax": 184.3, "BRAM": 5, "DSP": 6, "FF": 2982, "LUT": 4897},
        {"D": 4, "W": 256, "ACC": 4, "KEY_BITS": 8,  "II": 2, "Lat": 6, "Fmax": 184.3, "BRAM": 5, "DSP": 6, "FF": 3000, "LUT": 4912},
        {"D": 4, "W": 256, "ACC": 4, "KEY_BITS": 16, "II": 2, "Lat": 6, "Fmax": 184.3, "BRAM": 5, "DSP": 6, "FF": 3069, "LUT": 4970},
        {"D": 4, "W": 256, "ACC": 4, "KEY_BITS": 32, "II": 2, "Lat": 3, "Fmax": 149.6, "BRAM": 8, "DSP": 0, "FF": 2085, "LUT": 7624},
        # Interaction points
        {"D": 2, "W": 64,  "ACC": 4, "KEY_BITS": 32, "II": 2, "Lat": 3, "Fmax": 150.2, "BRAM": 4, "DSP": 0, "FF": 1350, "LUT": 4008},
        {"D": 4, "W": 256, "ACC": 8, "KEY_BITS": 32, "II": 2, "Lat": 3, "Fmax": 146.1, "BRAM": 8, "DSP": 0, "FF": 2469, "LUT": 8298},
        {"D": 8, "W": 1024,"ACC": 4, "KEY_BITS": 32, "II": 2, "Lat": 3, "Fmax":  97.3, "BRAM": 32,"DSP": 0, "FF": 3745, "LUT": 14424},
    ]

# =============================================================================
# 2. Load HLL Data
# =============================================================================

def load_hll():
    rows = []
    csv_path = HERE / "hll" / "dse_results.csv"
    if csv_path.exists():
        with open(csv_path) as f:
            for r in csv.DictReader(f):
                rows.append({
                    "INDEX_BITS": int(r["INDEX_BITS"]),
                    "BYPASS": int(r["BYPASS"]),
                    "KEY_BITS": int(r["KEY_BITS"]),
                    "II": int(r["II"]),
                    "Lat": int(r["Lat"]),
                    "Fmax": float(r["Fmax_MHz"]),
                    "BRAM": int(r["BRAM"]),
                    "DSP": int(r["DSP"]),
                    "FF": int(r["FF"]),
                    "LUT": int(r["LUT"]),
                })
    return rows

# =============================================================================
# 3. Load Switch Data
# =============================================================================

def load_switch():
    """Per-module switch data from NP 2..8 sweep."""
    # np: (hash_ff, hash_lut, rx_ff, rx_lut, sched_bram, sched_ff, sched_lut)
    raw = {
        2:  (634, 1634, 609,  141, 36,  2436, 1792),
        3:  (672, 2321, 910,  192, 81,  5127, 3798),
        4:  (1338,3056, 1211, 243, 144, 10834,7221),
        5:  (2038,3759, 1513, 422, 180, 11022,9131),
        6:  (3910,4980, 1813, 345, 324, 16975,16201),
        7:  (4886,5684, 2114, 396, 441, 28931,22691),
        8:  (5990,6388, 2415, 447, 576, 33202,28870),
    }
    return raw

# =============================================================================
# 4. Fit Models
# =============================================================================

def poly_fit(x, y, degree=2):
    coeffs = np.polyfit(x, y, degree)
    pred = np.polyval(coeffs, x)
    mape = np.mean(np.abs((y - pred) / np.where(y != 0, y, 1))) * 100
    return coeffs, pred, mape

def fmt_eq(coeffs, var='x'):
    terms = []
    deg = len(coeffs) - 1
    for i, c in enumerate(coeffs):
        p = deg - i
        if abs(c) < 0.01:
            continue
        if p == 0:
            terms.append(f"{c:.2f}")
        elif p == 1:
            terms.append(f"{c:.2f}*{var}")
        else:
            terms.append(f"{c:.2f}*{var}**{p}")
    return " + ".join(terms).replace("+ -", "- ")

# -- CMS model --
def model_cms():
    print("=" * 60)
    print("CMS PARAMETRIC MODEL")
    print("=" * 60)

    rows = load_cms()
    if not rows:
        print("  No CMS data found")
        return {}

    # BRAM: D * ceil(W * 32 / 1024) — analytical model
    # DSP: depends on D, and KEY_BITS
    xs_d = np.array([r["D"] for r in rows])
    xs_w = np.array([r["W"] for r in rows])
    xs_a = np.array([r["ACC"] for r in rows])

    bram = np.array([r["BRAM"] for r in rows])
    dsp  = np.array([r["DSP"] for r in rows])
    xs_lut = np.array([r["LUT"] for r in rows])
    xs_ff  = np.array([r["FF"] for r in rows])
    xs_fmax = np.array([r["Fmax"] for r in rows])

    # Build compound variable: D*W (table size proxy) and ACC
    dw = xs_d * xs_w  # proxy for total counter bits

    # LUT model: LUT = base(D,W) + ACC * k_lut
    # Fit base on ACC=4 points, then ACC slope
    is_acc4 = xs_a == 4
    is_acc8 = xs_a == 8

    if np.sum(is_acc4) >= 3:
        coeffs_lut, pred_lut, mape_lut = poly_fit(dw[is_acc4], xs_lut[is_acc4], 1)
        print(f"\n  LUT (ACC=4): {fmt_eq(coeffs_lut, 'D*W')}")
        print(f"    MAPE: {mape_lut:.1f}%")

    if np.sum(is_acc8) >= 3:
        coeffs_lut8, pred_lut8, mape_lut8 = poly_fit(dw[is_acc8], xs_lut[is_acc8], 1)
        print(f"\n  LUT (ACC=8): {fmt_eq(coeffs_lut8, 'D*W')}")
        print(f"    MAPE: {mape_lut8:.1f}%")

    # ACC slope
    if np.sum(is_acc4) > 0 and np.sum(is_acc8) > 0:
        common = set(zip(xs_d[is_acc4], xs_w[is_acc4])) & set(zip(xs_d[is_acc8], xs_w[is_acc8]))
        lut_delta = []
        for d_val, w_val in common:
            v4 = [r for r in rows if r["D"]==d_val and r["W"]==w_val and r["ACC"]==4]
            v8 = [r for r in rows if r["D"]==d_val and r["W"]==w_val and r["ACC"]==8]
            if v4 and v8:
                lut_delta.append(v8[0]["LUT"] - v4[0]["LUT"])
        if lut_delta:
            avg_delta = np.mean(lut_delta)
            print(f"\n  LUT per ACC step (4->8): ~{avg_delta/4:.0f} LUT/ACC")
            print(f"  LUT(D,W,ACC) = base_LUT(D,W) + ACC * {avg_delta/4:.0f}")

    # FF model
    coeffs_ff, pred_ff, mape_ff = poly_fit(dw, xs_ff, 1)
    print(f"\n  FF: {fmt_eq(coeffs_ff, 'D*W')}")
    print(f"    MAPE: {mape_ff:.1f}%")

    # BRAM: analytical
    bram_pred = xs_d * np.ceil(xs_w * 32 / 1024)
    bram_mape = np.mean(np.abs((bram - bram_pred) / np.where(bram > 0, bram, 1))) * 100
    print(f"\n  BRAM: D * ceil(W * 32 / 1024)")
    print(f"    MAPE: {bram_mape:.1f}%")

    # Fmax model — depends on D and KEY_BITS
    kw_data = load_cms_keywidth()
    kw_vals = [r["KEY_BITS"] for r in kw_data]
    fmax_kw = [r["Fmax"] for r in kw_data]
    print(f"\n  Fmax vs KEY_BITS (D=4,W=256):")
    for r in kw_data:
        print(f"    KEY_BITS={r['KEY_BITS']:>3}: Fmax={r['Fmax']:.0f} MHz")

    cms_model = {
        "II": 2,
        "Lat": lambda kb: 6 if kb <= 16 else 3,
        "BRAM_formula": "D * ceil(W * 32.0 / 1024.0)",
        "DSP": "0 if KEY_BITS >= 32 else (0 if D <= 2 else 6 if D <= 4 else 8)",
        "LUT_coeffs_lut": coeffs_lut.tolist() if np.sum(is_acc4) >= 3 else [],
        "FF_coeffs": coeffs_ff.tolist(),
    }

    return cms_model

# -- HLL model --
def model_hll():
    print("\n" + "=" * 60)
    print("HLL PARAMETRIC MODEL")
    print("=" * 60)

    rows = load_hll()
    if not rows:
        print("  No HLL data found")
        return {}

    idx = np.array([r["INDEX_BITS"] for r in rows])
    bp  = np.array([r["BYPASS"] for r in rows])
    kw  = np.array([r["KEY_BITS"] for r in rows])
    lut = np.array([r["LUT"] for r in rows])
    ff  = np.array([r["FF"] for r in rows])
    bram = np.array([r["BRAM"] for r in rows])
    dsp  = np.array([r["DSP"] for r in rows])
    fmax = np.array([r["Fmax"] for r in rows])

    # INDEX_BITS=6 is a special LUTRAM mode, exclude from main fit
    is_bram_mode = idx >= 7

    # BRAM: 0 for idx<9, ceil(buckets/1024) ~ 2**(idx-10)+1 for idx>=9
    # For 8-bit buckets: BRAM = ceil(2^idx / 1024) = 2**(idx-10)
    for i in range(6, 13):
        buckets = 1 << i
        bram_est = max(1, int(np.ceil(buckets / 1024.0)))
        actual = [r["BRAM"] for r in rows if r["INDEX_BITS"]==i]
        if actual:
            print(f"  IDX={i}: buckets={buckets}, BRAM est={bram_est}, actual={actual[0]}")

    # Fmax and latency are constant for idx >= 7
    print(f"\n  Fmax (idx>=7): {np.mean(fmax[is_bram_mode]):.0f} MHz")
    print(f"  II: 2 (idx>=7), 1 (idx<=6)")
    print(f"  Latency: 5 (idx>=7), 1 (idx<=6)")

    # LUT model for idx >= 7
    if np.sum(is_bram_mode) >= 3:
        coeffs_lut, pred_lut, mape_lut = poly_fit(idx[is_bram_mode], lut[is_bram_mode], 0)
        print(f"\n  LUT (BRAM mode): constant ~{coeffs_lut[0]:.0f}")
        print(f"    MAPE: {mape_lut:.1f}%")

    # BYPASS effect
    bp4 = [r for r in rows if r["INDEX_BITS"]==9 and r["KEY_BITS"]==32]
    for r in bp4:
        print(f"  BYPASS={r['BYPASS']}: LUT={r['LUT']}, FF={r['FF']}")

    # DSP is nearly constant
    print(f"\n  DSP (typical): {np.mean(dsp):.0f}")

    return {
        "II": "1 if INDEX_BITS <= 6 else 2",
        "Latency": "1 if INDEX_BITS <= 6 else 5",
        "BRAM": "0 if INDEX_BITS < 9 else 2 if 9 <= INDEX_BITS <= 11 else 4 if INDEX_BITS >= 12 else 8",
        "DSP": "const ~16",
        "LUT": "~2030 (BRAM mode, idx >= 7)",
        "FF": "~790 (BRAM mode, idx >= 7)",
    }

# -- Switch model --
def model_switch():
    print("\n" + "=" * 60)
    print("SWITCH PIPELINE MODEL")
    print("=" * 60)

    raw = load_switch()
    np_vals = np.array(list(raw.keys()))
    hash_ff  = np.array([raw[n][0] for n in np_vals])
    hash_lut = np.array([raw[n][1] for n in np_vals])
    rx_ff    = np.array([raw[n][2] for n in np_vals])
    rx_lut   = np.array([raw[n][3] for n in np_vals])
    sched_bram = np.array([raw[n][4] for n in np_vals])
    sched_ff   = np.array([raw[n][5] for n in np_vals])
    sched_lut  = np.array([raw[n][6] for n in np_vals])

    for name, y_ff, y_lut, y_bram in [
        ("hash", hash_ff, hash_lut, None),
        ("rx", rx_ff, rx_lut, None),
        ("scheduler", sched_ff, sched_lut, sched_bram)]:

        coeffs_lut, _, mape_lut = poly_fit(np_vals, y_lut, 2)
        coeffs_ff, _, mape_ff = poly_fit(np_vals, y_ff, 2)

        print(f"\n  {name}:")
        print(f"    LUT(np) = {fmt_eq(coeffs_lut, 'np')}")
        print(f"      MAPE: {mape_lut:.1f}%")
        print(f"    FF(np)  = {fmt_eq(coeffs_ff, 'np')}")
        print(f"      MAPE: {mape_ff:.1f}%")
        if y_bram is not None:
            coeffs_bram, _, mape_bram = poly_fit(np_vals, y_bram, 2)
            print(f"    BRAM(np) = {fmt_eq(coeffs_bram, 'np')}")
            print(f"      MAPE: {mape_bram:.1f}%")

    coeffs_fmax, _, _ = poly_fit(np_vals, np.ones_like(np_vals) * 479, 0)
    print(f"\n  Fmax: constant {coeffs_fmax[0]:.0f} MHz (control-path limited)")

    return {}

# =============================================================================
# 5. Main
# =============================================================================

if __name__ == "__main__":
    cms = model_cms()
    hll = model_hll()
    sw  = model_switch()

    print("\n" + "=" * 60)
    print("SUMMARY FOR DSE INJECTION")
    print("=" * 60)
    print("\nCMS:")
    for k, v in cms.items():
        print(f"  {k}: {v}")
    print("\nHLL:")
    for k, v in hll.items():
        print(f"  {k}: {v}")
