#ifndef HLL_HPP
#define HLL_HPP

#include <ap_int.h>
#include <hls_stream.h>

template <int W>
ap_uint<8> count_leading_zeros(ap_uint<W> x)
{
#pragma HLS INLINE
    if (x == 0)
        return W;
    ap_uint<8> count = 0;
    for (int i = W - 1; i >= 0; --i)
    {
        if (x[i] == 0)
        {
            count++;
        }
        else
        {
            break;
        }
    }
    return count;
}

template <typename K_T>
ap_uint<64> hll_hash(K_T key)
{
#pragma HLS INLINE
    // murmur hash3 64-bit implementation from https://github.com/aappleby/smhasher/blob/master/src/MurmurHash3.cpp
    ap_uint<64> k = key;
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    k ^= k >> 33;
    return k;
}

template <typename K_T, int INDEX_BITS>
void hll_sketch(
    hls::stream<K_T> &stream_in,
    ap_uint<INDEX_BITS> query_bucket,
    ap_uint<8> &query_result,
    bool reset)
{
    const int NUM_BUCKETS = 1 << INDEX_BITS;
    static ap_uint<8> buckets[NUM_BUCKETS];
#pragma HLS BIND_STORAGE variable = buckets type = RAM_T2P impl = BRAM
    if (reset)
    {
        for (int i = 0; i < NUM_BUCKETS; i++)
        {
#pragma HLS pipeline II = 1
            buckets[i] = 0;
        }
    }
    if (!stream_in.empty())
    {
        K_T item = stream_in.read();
        ap_uint<64> hash_value = hll_hash(item);
        ap_uint<INDEX_BITS> bucket_idx = hash_value.range(63, 64 - INDEX_BITS);
        ap_uint<64 - INDEX_BITS> remainder = hash_value.range(63 - INDEX_BITS, 0);
        ap_uint<8> rho = count_leading_zeros<64 - INDEX_BITS>(remainder) + 1;
        ap_uint<8> current_value = buckets[bucket_idx];
        if (rho > current_value)
        {
            buckets[bucket_idx] = rho;
        }
    }
    query_result = buckets[query_bucket];
}

#endif // HLL_HPP