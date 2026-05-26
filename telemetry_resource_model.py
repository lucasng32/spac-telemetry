#!/usr/bin/env python3
"""
Parametric resource models from synthesis DSE data.
Produces piecewise-linear interpolation tables for DSE injection.

Heads-up: these are data-fit models, not analytical. MAPE targets < 15%.
"""

import numpy as np
import math

# =============================================================================
# CMS MODEL
# =============================================================================

# Base CMS data (KEY_BITS=5) from 20-point DSE sweep
# Columns: (D, W, ACC) -> (BRAM, DSP, FF, LUT, Fmax_MHz, II, Lat)
_CMS_BASE = {
    (2, 64, 4):  (3, 2, 1603, 2582, 177.8, 2, 6),
    (2, 64, 8):  (3, 2, 1880, 3215, 148.6, 2, 6),
    (2, 256, 4): (3, 2, 1651, 2642, 177.8, 2, 6),
    (2, 256, 8): (3, 2, 1928, 3275, 148.6, 2, 6),
    (2, 1024, 4):(6, 2, 1685, 2666, 177.7, 2, 6),
    (2, 1024, 8):(6, 2, 1962, 3299, 148.5, 2, 6),
    (4, 64, 4):  (5, 6, 2773, 4621, 177.8, 2, 6),
    (4, 64, 8):  (5, 6, 3050, 5254, 148.6, 2, 6),
    (4, 256, 2): (5, 6, 2717, 4401, 184.3, 2, 6),
    (4, 256, 4): (5, 6, 2857, 4713, 177.8, 2, 6),
    (4, 256, 8): (5, 6, 3134, 5346, 148.6, 2, 6),
    (4, 256, 16):(5, 6, 3697, 6594,  83.1, 2, 6),
    (4, 1024, 4):(10,6, 2932, 4769, 177.7, 2, 6),
    (4, 1024, 8):(10,6, 3209, 5402, 148.5, 2, 6),
    (8, 64, 4):  (12,8, 4466, 8079, 101.5, 2, 6),
    (8, 64, 8):  (12,8, 4869, 8969, 101.5, 2, 6),
    (8, 256, 4): (12,8, 4610, 8307, 101.5, 2, 6),
    (8, 256, 8): (12,8, 5029, 9197, 101.5, 2, 6),
    (8, 1024, 4):(24,8, 4721, 8395, 101.5, 2, 6),
    (8, 1024, 8):(24,8, 5155, 9285, 101.5, 2, 6),
}

# KEY_BITS extension data (D=4, W=256, ACC=4 unless noted)
_CMS_KEYW = {
    (4, 256, 4, 5):  (5, 6,  2982, 4897, 184.3, 2, 6),
    (4, 256, 4, 8):  (5, 6,  3000, 4912, 184.3, 2, 6),
    (4, 256, 4, 16): (5, 6,  3069, 4970, 184.3, 2, 6),
    (4, 256, 4, 32): (8, 0,  2085, 7624, 149.6, 2, 3),
    (2, 64,  4, 32): (4, 0,  1350, 4008, 150.2, 2, 3),
    (4, 256, 8, 32): (8, 0,  2469, 8298, 146.1, 2, 3),
    (8, 1024,4, 32): (32,0,  3745,14424, 97.3, 2, 3),
}


def estimate_cms_resources(D, W, ACC, KEY_BITS=5):
    """Piecewise-linear CMS resource estimates from synthesis data.
    
    Returns dict with: BRAM, DSP, FF, LUT, Fmax_MHz, II, Latency
    """
    # Try exact lookup first
    key = (D, W, ACC, KEY_BITS)
    if key in _CMS_KEYW:
        b, dsp, ff, lut, fm, ii, lat = _CMS_KEYW[key]
        return {"BRAM": b, "DSP": dsp, "FF": ff, "LUT": lut,
                "Fmax_MHz": fm, "II": ii, "Latency": lat}

    # Fall back to base table
    base_key = (D, W, ACC)
    if base_key in _CMS_BASE:
        b, dsp, ff, lut, fm, ii, lat = _CMS_BASE[base_key]
    else:
        # Interpolate nearest neighbors
        b = int(D * np.ceil(W * 32.0 / 18432.0))  # rough BRAM estimate
        ff = int(0.25 * D * W + 2700)
        lut = int(0.45 * D * W + 4247)
        dsp = 8 if D > 4 else (6 if D > 2 else 2)
        fm = 101.5 if D >= 8 else (177.8 if W <= 256 else 177.7)
        ii = 2
        lat = 6

    # Apply key-width scaling if KEY_BITS >= 32
    if KEY_BITS >= 32 and base_key in _CMS_BASE:
        # Scale factors from D=4,W=256,ACC=4 measurement
        base_ref = _CMS_BASE.get((D, W, ACC), _CMS_BASE.get((4, 256, 4)))
        kw32 = _CMS_KEYW.get((D, W, ACC, 32))
        if base_ref and kw32:
            bb, _, bff, blut, bfm, _, blat = base_ref
            kb, _, kff, klut, kfm, _, klat = kw32
            b = kb
            dsp = 0
            # Scale LUT/FF proportionally to the D=4,W=256 reference
            lut_ratio = klut / blut if blut > 0 else 1.0
            ff_ratio = kff / bff if bff > 0 else 1.0
            lut = int(lut * lut_ratio)
            ff = int(ff * ff_ratio)
            fm = min(fm, kfm)  # Fmax is the lower of the two
            lat = klat

    return {"BRAM": int(b), "DSP": int(dsp), "FF": int(ff), "LUT": int(lut),
            "Fmax_MHz": fm, "II": ii, "Latency": lat}


# =============================================================================
# HLL MODEL
# =============================================================================

def estimate_hll_resources(INDEX_BITS, BYPASS=4, KEY_BITS=32):
    """Piecewise HLL resource estimates from synthesis data.

    INDEX_BITS: 6..12 (buckets = 2^INDEX_BITS)
    BYPASS: bypass cache depth (2, 4, 8)
    KEY_BITS: hash key width (8..128)

    Returns dict with: BRAM, DSP, FF, LUT, Fmax_MHz, II, Latency
    """
    if INDEX_BITS <= 6:
        # LUTRAM mode: no BRAM, II=1, Latency=1, low Fmax
        lut = 5068 if KEY_BITS >= 128 else 5068
        ff = 646
        return {"BRAM": 0, "DSP": 16, "FF": ff, "LUT": lut,
                "Fmax_MHz": 51.3, "II": 1, "Latency": 1}

    # BRAM mode (INDEX_BITS >= 7)
    # BRAM: 0 for 7-8, 2 for 9-11, 4 for 12
    if INDEX_BITS <= 8:
        bram = 0
    elif INDEX_BITS <= 11:
        bram = 2
    else:
        bram = 4

    # DSP: roughly constant ~16, varies with key width
    if KEY_BITS <= 16:
        dsp = 13
    elif KEY_BITS <= 32:
        dsp = 16
    else:
        dsp = 10

    # Base LUT/FF at BYPASS=4, KEY_BITS=32
    base_lut = 2030
    base_ff = 800

    # BYPASS scaling (measured at INDEX_BITS=9, KEY_BITS=32)
    if BYPASS == 2:
        base_lut = 1587
        base_ff = 607
    elif BYPASS == 8:
        base_lut = 2582
        base_ff = 1010

    # Fmax (stable across INDEX_BITS 7-12)
    fmax = 136.0

    return {"BRAM": bram, "DSP": dsp, "FF": base_ff, "LUT": base_lut,
            "Fmax_MHz": fmax, "II": 2, "Latency": 5}


# =============================================================================
# SWITCH PIPELINE MODEL
# =============================================================================

def estimate_switch_module(module_type, num_ports):
    """Polynomial regression models for switch pipeline components.

    module_type: 'hash', 'rx', 'scheduler'
    num_ports: 2..8

    Returns dict with: BRAM, DSP, FF, LUT, Latency, II
    """
    n = num_ports

    if module_type == 'hash':
        # FullLookupTable, Fmax ~479 MHz
        lut = int(11.50 * n**2 + 703.29 * n + 124.64)
        ff  = int(109.81 * n**2 - 131.38 * n + 253.57)
        bram = 0
        dsp = 0
        lat = int(math.ceil(n / 2.0) + 1)
        ii = 1
    elif module_type == 'rx':
        lut = int(-6.10 * n**2 + 111.95 * n - 70.71)
        ff  = int(-0.05 * n**2 + 301.48 * n + 6.14)
        bram = 0
        dsp = 0
        lat = 2
        ii = 1
    elif module_type == 'scheduler':
        # scheduler_nb1p (NBuffersPerPort)
        lut = int(553.81 * n**2 - 966.67 * n + 1587.71)
        ff  = int(603.27 * n**2 - 816.77 * n + 2092.79)
        bram = int(11.14 * n**2 - 21.43 * n + 38.57)
        dsp = 0
        lat = int(0.679 * n + 3.5)
        ii = 1
    else:
        return {}

    return {"BRAM": bram, "DSP": dsp, "FF": ff, "LUT": lut,
            "Latency": lat, "II": ii}


# =============================================================================
# Quick self-test
# =============================================================================

if __name__ == "__main__":
    print("CMS self-check:")
    for d, w, a in [(2, 256, 4), (4, 256, 4), (8, 1024, 8)]:
        r = estimate_cms_resources(d, w, a)
        kb32 = estimate_cms_resources(d, w, a, 32)
        print(f"  D={d},W={w},ACC={a}: KB5={r['LUT']}LUT KB32={kb32['LUT']}LUT")

    print("\nHLL self-check:")
    for idx in [6, 9, 12]:
        r = estimate_hll_resources(idx)
        print(f"  IDX={idx}: BRAM={r['BRAM']}, LUT={r['LUT']}, II={r['II']}")

    print("\nSwitch self-check:")
    for np in [2, 4, 8]:
        h = estimate_switch_module('hash', np)
        s = estimate_switch_module('scheduler', np)
        print(f"  NP={np}: hash LUT={h['LUT']}, sched LUT={s['LUT']}")
