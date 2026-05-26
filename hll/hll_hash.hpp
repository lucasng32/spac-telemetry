#ifndef HLL_HASH_HPP
#define HLL_HASH_HPP

#include <ap_int.h>

// ---------------------------------------------------------------------------
// 64-bit MurmurHash3 (finalizer only)
// From https://github.com/aappleby/smhasher
// ---------------------------------------------------------------------------

template <typename K_T>
ap_uint<64> hll_hash(K_T key)
{
#pragma HLS INLINE
    ap_uint<64> k = key;
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

// ---------------------------------------------------------------------------
// Leading-zero counter (tree-structured for timing)
// Returns position of the most-significant 1 bit + 1, or W if x == 0.
// ---------------------------------------------------------------------------

template <int W>
ap_uint<8> hll_clz(ap_uint<W> x)
{
#pragma HLS INLINE
    if (x == 0)
        return (ap_uint<8>)W;
    ap_uint<8> n = 0;
    ap_uint<W> y;
    // Hierarchical: halves, quarters, eighths...
    // Works for any W <= 64
    constexpr int H = 6; // enough for up to 64 bits
    for (int i = 0; i < H; i++) {
#pragma HLS UNROLL
        int s = 1 << (H - 1 - i);
        if (s < W) {
            y = x >> s;
            if (y != 0) {
                n += (ap_uint<8>)s;
                x = y;
            }
        }
    }
    return n + (ap_uint<8>)1;
}

#endif // HLL_HASH_HPP
