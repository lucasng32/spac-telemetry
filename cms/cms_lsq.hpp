#ifndef CMS_LSQ_HPP
#define CMS_LSQ_HPP

#include <ap_int.h>
#include <hls_stream.h>
#include "cms_types.hpp"

// ---------------------------------------------------------------------------
// Pre-Update Weight Accumulation (Load-Store Queue)
//
// Paper Section 5.2: A shift-register window of size L accumulates weights
// for duplicate keys before they reach the hash/BRAM stage. This:
//   1. Breaks memory dependency for L iterations (enables II=1)
//   2. Reduces BRAM access rate for skewed streams (power savings)
//   3. Merges back-to-back updates to the same key
//
// Architecture: items enter at position 0, shift forward each cycle, and
// the oldest (position L-1) is "committed" after accumulating weights from
// any newer matching entries. Matched entries become zero-weight bubbles.
// ---------------------------------------------------------------------------

template <typename K, typename V, int L>
void cm_input_accumulator(
    hls::stream<sketch_pkt_t<K, V>> &in,
    hls::stream<sketch_pkt_t<K, V>> &out)
{
#pragma HLS PIPELINE II = 1

    static K key_buf[L];
    static V weight_buf[L];
#pragma HLS ARRAY_PARTITION variable = key_buf complete dim = 1
#pragma HLS ARRAY_PARTITION variable = weight_buf complete dim = 1

    // Commitment stage: process oldest entry (position L-1)
    K commit_key = key_buf[L - 1];
    V commit_weight = weight_buf[L - 1];

    // Accumulate weights from newer matching entries (L-2 down to 0)
    for (int i = L - 2; i >= 0; i--)
    {
#pragma HLS UNROLL
        if (key_buf[i] == commit_key)
        {
            commit_weight += weight_buf[i];
            weight_buf[i] = 0;
        }
    }

    // Shift forward: position i moves to i+1
    for (int i = L - 1; i >= 1; i--)
    {
#pragma HLS UNROLL
        key_buf[i] = key_buf[i - 1];
        weight_buf[i] = weight_buf[i - 1];
    }

    // Insert new item at position 0
    if (!in.empty())
    {
        sketch_pkt_t<K, V> pkt = in.read();
        key_buf[0] = pkt.item;
        weight_buf[0] = pkt.weight;
    }
    else
    {
        key_buf[0] = 0;
        weight_buf[0] = 0;
    }

    // Output accumulated item (skip zero-weight bubbles)
    if (commit_weight > 0)
    {
        sketch_pkt_t<K, V> out_pkt;
        out_pkt.item = commit_key;
        out_pkt.weight = commit_weight;
        out.write(out_pkt);
    }
}

#endif // CMS_LSQ_HPP
