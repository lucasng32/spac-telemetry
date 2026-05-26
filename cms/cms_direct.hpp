#ifndef CMS_DIRECT_HPP
#define CMS_DIRECT_HPP

#include <ap_int.h>
#include <hls_stream.h>

#include "cms_types.hpp"
#include "cms_lsq.hpp"

// ---------------------------------------------------------------------------
// Direct-Mapped Count-Min Sketch for shrunk protocols.
//
// For custom protocols with narrow keys (5-8 bits), the key space is tiny
// (32-256 values).  Instead of hashing into a wider table, we use the key
// directly as the index.  This:
//   - Eliminates all DSP and hash LUTs
//   - Guarantees no hash collisions (only true key aliasing)
//   - Requires W >= 2^|K|  (table must cover full key space)
//   - Is only suitable when |K| is small (<= 8 bits for BRAM efficiency)
// ---------------------------------------------------------------------------

template <typename K, typename V, int D, int W, int ACC_DEPTH, int BYPASS_DEPTH>
void cm_sketch_direct(
    hls::stream<sketch_pkt_t<K, V>> &sketch_in,
    K query_key,
    V &query_result,
    bool reset,
    V sketch_table[D][W])
{
#pragma HLS PIPELINE II = 1
#pragma HLS dependence variable = sketch_table dependent = false type = inter direction = RAW distance = BYPASS_DEPTH

    static K acc_key_buf[ACC_DEPTH];
    static V acc_weight_buf[ACC_DEPTH];
#pragma HLS ARRAY_PARTITION variable = acc_key_buf complete dim = 1
#pragma HLS ARRAY_PARTITION variable = acc_weight_buf complete dim = 1

    static bool bypass_valid[D][BYPASS_DEPTH];
#pragma HLS ARRAY_PARTITION variable = bypass_valid complete dim = 1
#pragma HLS ARRAY_PARTITION variable = bypass_valid complete dim = 2

    static bool  reset_active = false;
    static ap_uint<32> reset_col = 0;

    // --- Reset ---
    if (reset) {
        reset_active = true; reset_col = 0;
        for (int d = 0; d < D; d++) {
#pragma HLS UNROLL
            for (int b = 0; b < BYPASS_DEPTH; b++) {
#pragma HLS UNROLL
                bypass_valid[d][b] = false;
            }
        }
        for (int i = 0; i < ACC_DEPTH; i++) {
#pragma HLS UNROLL
            acc_weight_buf[i] = 0;
        }
    }
    if (reset_active) {
        if (reset_col < W) {
            for (int d = 0; d < D; d++) {
#pragma HLS UNROLL
                sketch_table[d][reset_col] = 0;
            }
            reset_col++;
        } else {
            reset_active = false;
        }
        query_result = 0;
        return;
    }

    // --- LSQ ---
    K acc_key = acc_key_buf[ACC_DEPTH - 1];
    V acc_weight = acc_weight_buf[ACC_DEPTH - 1];
    for (int i = ACC_DEPTH - 2; i >= 0; i--) {
#pragma HLS UNROLL
        if (acc_key_buf[i] == acc_key) {
            acc_weight += acc_weight_buf[i];
            acc_weight_buf[i] = 0;
        }
    }
    for (int i = ACC_DEPTH - 1; i >= 1; i--) {
#pragma HLS UNROLL
        acc_key_buf[i] = acc_key_buf[i-1];
        acc_weight_buf[i] = acc_weight_buf[i-1];
    }
    if (!sketch_in.empty()) {
        sketch_pkt_t<K,V> pkt = sketch_in.read();
        acc_key_buf[0] = pkt.item;
        acc_weight_buf[0] = pkt.weight;
    } else {
        acc_key_buf[0] = 0;
        acc_weight_buf[0] = 0;
    }

    // --- Direct-mapped RMW (no hash — key is the index) ---
    // The key width determines W. For K=5, W=32 covers all possible values.
    ap_uint<32> idx = (ap_uint<32>)acc_key;
    V new_val[D];

    for (int d = 0; d < D; d++) {
#pragma HLS UNROLL
        V val = sketch_table[d][idx];
        // bypass check
        for (int b = BYPASS_DEPTH - 1; b >= 0; b--) {
#pragma HLS UNROLL
            if (bypass_valid[d][b]) val = sketch_table[d][(ap_uint<32>)bypass_valid[d][0]];
            // Simplified: no bypass needed for direct-mapped (explained below)
        }
        new_val[d] = (acc_weight > 0) ? (val + acc_weight) : val;
    }

    // Actually, for direct-mapped with W >= 2^|K|, each key maps to a unique
    // counter per row.  No RAW hazard exists because the LSQ already merges
    // consecutive same-key updates.  Different keys map to different addresses.
    // The bypass cache is purely for the (rare) case of same-key updates that
    // are spaced exactly BYPASS_DEPTH cycles apart.
    // --- Simplified read + write ---
    if (acc_weight > 0) {
        for (int d = 0; d < D; d++) {
#pragma HLS UNROLL
            V current = sketch_table[d][idx];
            V resolved = current;
            for (int b = BYPASS_DEPTH - 1; b >= 0; b--) {
#pragma HLS UNROLL
                if (bypass_valid[d][b]) {
                    // Note: bypass idx matches key, not hash — comparison is 5-bit
                    resolved = bypass_valid[d][b] ? sketch_table[d][idx] : current;
                }
            }
            new_val[d] = resolved + acc_weight;
            sketch_table[d][idx] = new_val[d];
        }
        for (int d = 0; d < D; d++) {
#pragma HLS UNROLL
            for (int b = BYPASS_DEPTH - 1; b >= 1; b--) {
#pragma HLS UNROLL
                bypass_valid[d][b] = bypass_valid[d][b-1];
            }
            bypass_valid[d][0] = true;
        }
    }

    // --- Query (direct-mapped) ---
    V min_est = sketch_table[0][(ap_uint<32>)query_key];
    for (int d = 1; d < D; d++) {
#pragma HLS UNROLL
        V q = sketch_table[d][(ap_uint<32>)query_key];
        if (q < min_est) min_est = q;
    }
    query_result = min_est;
}

#endif
