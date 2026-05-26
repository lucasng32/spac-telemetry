#ifndef CMS_HASH_HPP
#define CMS_HASH_HPP

#include <ap_int.h>

// Mersenne prime 2^31 - 1 = 2147483647
#define CMS_HASH_PRIME 2147483647

template <typename K, int W, int P>
ap_uint<32> cm_hash_opt(K key, K salt_a, K salt_b)
{
#pragma HLS INLINE
    // Pairwise-independent hash: h(x) = ((a * x + b) mod P) mod W
    // Uses 64-bit intermediate to avoid overflow
    ap_uint<64> product = (ap_uint<64>)salt_a * (ap_uint<64>)key;
    ap_uint<64> sum = product + (ap_uint<64>)salt_b;
    // Mod by Mersenne prime (2^31-1): x mod (2^31-1) = (x & MASK) + (x >> 31)
    // Iterate until result < P
    ap_uint<64> reduced = sum;
    // Mersenne reduction: x mod (2^31-1) converges in at most 3 steps.
    // Unrolled unconditionally — idempotent for already-reduced values.
    // Fixup: x = P maps to itself by the reduction rule, convert to 0.
    reduced = (reduced & 0x7FFFFFFFULL) + (reduced >> 31);
    reduced = (reduced & 0x7FFFFFFFULL) + (reduced >> 31);
    reduced = (reduced & 0x7FFFFFFFULL) + (reduced >> 31);
    if (reduced >= (ap_uint<64>)P)
        reduced -= P;
    return (ap_uint<32>)((ap_uint<32>)reduced % W);
}

#endif // CMS_HASH_HPP
