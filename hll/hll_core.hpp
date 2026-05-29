#ifndef HLL_CORE_HPP
#define HLL_CORE_HPP

#include <ap_int.h>
#include <hls_stream.h>

#include "hll_hash.hpp"

// ---------------------------------------------------------------------------
// Optimized HyperLogLog Sketch (HLS)
//
// Based on: "HyperLogLog Sketch Acceleration on FPGA"
// (Kulkarni et al., FPL 2020)
//
// Optimizations over naive HLL:
//   1. Multi-cycle column-at-a-time reset (fixes bug where only 1 bucket
//      was cleared)
//   2. Table-external BRAM (avoids Vitis 2025 255-char name limit)
//   3. Parameterized bypass cache depth
//   4. Tree-structured CLZ for better timing
// ---------------------------------------------------------------------------

template <typename K_T, int INDEX_BITS, int BYPASS_DEPTH = 4>
void hll_sketch_opt(
    hls::stream<K_T> &stream_in,
    ap_uint<INDEX_BITS> query_bucket,
    ap_uint<8> &query_result,
    bool reset,
    ap_uint<8> buckets[1 << INDEX_BITS])
{
#pragma HLS PIPELINE II = 1
#pragma HLS dependence variable = buckets dependent = false type = inter direction = RAW distance = BYPASS_DEPTH

    const int NUM_BUCKETS = 1 << INDEX_BITS;

    // --- Bypass cache ---
    // Stores recent {bucket_idx, value} pairs.  Only updated on actual BRAM
    // writes.  Non-write cycles leave the bypass unchanged.
    static ap_uint<INDEX_BITS> bypass_idx[BYPASS_DEPTH];
    static ap_uint<8>          bypass_val[BYPASS_DEPTH];
    static bool                bypass_valid[BYPASS_DEPTH];
#pragma HLS ARRAY_PARTITION variable = bypass_idx   complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_val   complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_valid complete dim = 1

    // --- Reset state ---
    static bool          reset_active = false;
    static ap_uint<32>   reset_idx    = 0;

    // ===================================================================
    // 1. RESET  (column-at-a-time over all buckets)
    // ===================================================================
    if (reset && !reset_active)
    {
        reset_active = true;
        reset_idx = 0;
        for (int b = 0; b < BYPASS_DEPTH; b++)
        {
#pragma HLS UNROLL
            bypass_valid[b] = false;
        }
    }

    if (reset_active)
    {
        if (reset_idx < NUM_BUCKETS)
        {
            buckets[reset_idx] = 0;
            reset_idx++;
        }
        else
        {
            reset_active = false;
        }
        query_result = 0;
        if (!stream_in.empty()) {
            stream_in.read(); 
        }
        return;
    }

    // ===================================================================
    // 2. HLL UPDATE  (aggregation phase)
    // ===================================================================
    bool did_update = false;
    ap_uint<INDEX_BITS> update_idx = 0;
    ap_uint<8>          update_val = 0;

    if (!stream_in.empty())
    {
        K_T item = stream_in.read();
        ap_uint<64> hash_val = hll_hash(item);
        ap_uint<INDEX_BITS> bucket_idx = hash_val.range(63, 64 - INDEX_BITS);
        ap_uint<64 - INDEX_BITS> rem = hash_val.range(63 - INDEX_BITS, 0);
        ap_uint<8> rho = hll_clz<64 - INDEX_BITS>(rem) + 1;

        // Read from BRAM, check bypass for RAW hazard
        ap_uint<8> current = buckets[bucket_idx];
        for (int b = BYPASS_DEPTH - 1; b >= 0; b--)
        {
#pragma HLS UNROLL
            if (bypass_valid[b] && (bypass_idx[b] == bucket_idx))
                current = bypass_val[b];
        }

        // Max — only write if the new rank is larger
        if (rho > current)
        {
            buckets[bucket_idx] = rho;
            did_update = true;
            update_idx = bucket_idx;
            update_val = rho;
        }
    }

    // Bypass update (shift-register, oldest is stage BYPASS_DEPTH-1)
    if (did_update)
    {
        for (int b = BYPASS_DEPTH - 1; b >= 1; b--)
        {
#pragma HLS UNROLL
            bypass_idx[b]   = bypass_idx[b - 1];
            bypass_val[b]   = bypass_val[b - 1];
            bypass_valid[b] = bypass_valid[b - 1];
        }
        bypass_idx[0]   = update_idx;
        bypass_val[0]   = update_val;
        bypass_valid[0] = true;
    }

    // ===================================================================
    // 3. QUERY  (always readable via AXI-Lite)
    // ===================================================================
    ap_uint<8> q_val = buckets[query_bucket];
    for (int b = BYPASS_DEPTH - 1; b >= 0; b--)
    {
#pragma HLS UNROLL
        if (bypass_valid[b] && (bypass_idx[b] == query_bucket))
            q_val = bypass_val[b];
    }
    query_result = q_val;
}

#endif // HLL_CORE_HPP
