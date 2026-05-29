#ifndef CMS_CORE_HPP
#define CMS_CORE_HPP

#include <ap_int.h>
#include <hls_stream.h>

#include "cms_types.hpp"
#include "cms_hash.hpp"
#include "cms_lsq.hpp"

// ---------------------------------------------------------------------------
// Optimized Count-Min Sketch (HLS) — Table-External Variant
//
// The BRAM table is passed by reference from the top-level to avoid
// deeply-nested template names exceeding the 255-char Vitis name limit.
//
// Based on: "High-Level Design Optimizations for FPGA-Based Frequency
// Estimation Sketches" - Electronics 2022
// ---------------------------------------------------------------------------

template <typename K, typename V, int D, int W, int P,
          int ACC_DEPTH, int BYPASS_DEPTH>
void cm_sketch_opt(
    hls::stream<sketch_pkt_t<K, V>> &sketch_in,
    K query_key,
    V &query_result,
    bool  reset,
    const int salts_a[D],
    const int salts_b[D],
    V sketch_table[D][W])
{
#pragma HLS PIPELINE II = 1
    // RAW hazard relief within bypass depth (Vitis equivalent of Intel ivdep)
#pragma HLS dependence variable = sketch_table dependent = false type = inter direction = RAW distance = BYPASS_DEPTH

    // --- Input Accumulator (LSQ) ---
    static K acc_key_buf[ACC_DEPTH];
    static V acc_weight_buf[ACC_DEPTH];
#pragma HLS ARRAY_PARTITION variable = acc_key_buf complete dim = 1
#pragma HLS ARRAY_PARTITION variable = acc_weight_buf complete dim = 1

    // --- Per-Row Bypass Cache ---
    static ap_uint<32> bypass_idx[D][BYPASS_DEPTH];
    static V           bypass_val[D][BYPASS_DEPTH];
    static bool        bypass_valid[D][BYPASS_DEPTH];
#pragma HLS ARRAY_PARTITION variable = bypass_idx   complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_idx   complete dim = 2
#pragma HLS ARRAY_PARTITION variable = bypass_val   complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_val   complete dim = 2
#pragma HLS ARRAY_PARTITION variable = bypass_valid complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_valid complete dim = 2

    // --- Multi-Cycle Reset State ---
    static bool          reset_active = false;
    static ap_uint<32>   reset_col   = 0;

    // ===================================================================
    // 1. RESET HANDLING (runs every cycle during reset, highest priority)
    // ===================================================================
    if (reset && !reset_active)
    {
        reset_active = true;
        reset_col = 0;
        for (int d = 0; d < D; d++)
        {
#pragma HLS UNROLL
            for (int b = 0; b < BYPASS_DEPTH; b++)
            {
#pragma HLS UNROLL
                bypass_valid[d][b] = false;
            }
        }
        for (int i = 0; i < ACC_DEPTH; i++)
        {
#pragma HLS UNROLL
            acc_weight_buf[i] = 0;
        }
    }

    if (reset_active)
    {
        if (reset_col < W)
        {
            for (int d = 0; d < D; d++)
            {
#pragma HLS UNROLL
                sketch_table[d][reset_col] = 0;
            }
            reset_col++;
        }
        else
        {
            reset_active = false;
        }
        query_result = 0;
        if (!sketch_in.empty()) {
            sketch_in.read(); 
        }
        return;
    }

    // ===================================================================
    // 2. INPUT ACCUMULATOR (LSQ) — Paper Section 5.2
    // ===================================================================
    K acc_key    = acc_key_buf[ACC_DEPTH - 1];
    V acc_weight = acc_weight_buf[ACC_DEPTH - 1];

    for (int i = ACC_DEPTH - 2; i >= 0; i--)
    {
#pragma HLS UNROLL
        if (acc_key_buf[i] == acc_key)
        {
            acc_weight      += acc_weight_buf[i];
            acc_weight_buf[i] = 0;
        }
    }

    for (int i = ACC_DEPTH - 1; i >= 1; i--)
    {
#pragma HLS UNROLL
        acc_key_buf[i]    = acc_key_buf[i - 1];
        acc_weight_buf[i] = acc_weight_buf[i - 1];
    }

    if (!sketch_in.empty())
    {
        sketch_pkt_t<K, V> pkt = sketch_in.read();
        acc_key_buf[0]    = pkt.item;
        acc_weight_buf[0] = pkt.weight;
    }
    else
    {
        acc_key_buf[0]    = 0;
        acc_weight_buf[0] = 0;
    }

    // ===================================================================
    // 3. COMPUTE HASHES + BRAM UPDATE
    // ===================================================================
    ap_uint<32> hash_idx[D];
    for (int d = 0; d < D; d++)
    {
#pragma HLS UNROLL
        hash_idx[d] = cm_hash_opt<K, W, P>(acc_key, salts_a[d], salts_b[d]);
    }

    // Single-pass read-modify-write per row (1 port: read + compute + write)
    bool has_update = (acc_weight > 0);
    V    new_vals[D];
    for (int d = 0; d < D; d++)
    {
#pragma HLS UNROLL
        V bram_val = sketch_table[d][hash_idx[d]];
        V resolved = bram_val;
        for (int b = BYPASS_DEPTH - 1; b >= 0; b--)
        {
#pragma HLS UNROLL
            if (bypass_valid[d][b] && (bypass_idx[d][b] == hash_idx[d]))
                resolved = bypass_val[d][b];
        }
        new_vals[d] = has_update ? V(resolved + acc_weight) : resolved;
    }

    if (has_update)
    {
        for (int d = 0; d < D; d++)
        {
#pragma HLS UNROLL
            sketch_table[d][hash_idx[d]] = new_vals[d];
        }
        for (int d = 0; d < D; d++)
        {
#pragma HLS UNROLL
            for (int b = BYPASS_DEPTH - 1; b >= 1; b--)
            {
#pragma HLS UNROLL
                bypass_idx[d][b]   = bypass_idx[d][b - 1];
                bypass_val[d][b]   = bypass_val[d][b - 1];
                bypass_valid[d][b] = bypass_valid[d][b - 1];
            }
            bypass_idx[d][0]   = hash_idx[d];
            bypass_val[d][0]   = new_vals[d];
            bypass_valid[d][0] = true;
        }
    }

    // ===================================================================
    // 4. QUERY ENGINE (shares read port with bypass check)
    // ===================================================================
    ap_uint<32> q_hash[D];
    for (int d = 0; d < D; d++)
    {
#pragma HLS UNROLL
        q_hash[d] = cm_hash_opt<K, W, P>(query_key, salts_a[d], salts_b[d]);
    }

    V q_vals[D];
    for (int d = 0; d < D; d++)
    {
#pragma HLS UNROLL
        V q_bram     = sketch_table[d][q_hash[d]];
        V q_resolved = q_bram;
        for (int b = BYPASS_DEPTH - 1; b >= 0; b--)
        {
#pragma HLS UNROLL
            if (bypass_valid[d][b] && (bypass_idx[d][b] == q_hash[d]))
                q_resolved = bypass_val[d][b];
        }
        q_vals[d] = q_resolved;
    }

    V min_estimate = q_vals[0];
    for (int d = 1; d < D; d++)
    {
#pragma HLS UNROLL
        if (q_vals[d] < min_estimate)
            min_estimate = q_vals[d];
    }
    query_result = min_estimate;
}

#endif // CMS_CORE_HPP
