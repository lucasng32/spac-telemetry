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
        #pragma HLS UNROLL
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
// 1. Pipeline the ENTIRE function
#pragma HLS PIPELINE II=1
    const int NUM_BUCKETS = 1 << INDEX_BITS;
    static ap_uint<8> buckets[NUM_BUCKETS];

// Only force BRAM if the array is large enough
#if INDEX_BITS >= 10
#pragma HLS BIND_STORAGE variable = buckets type = RAM_T2P impl = BRAM
#endif

#pragma HLS dependence variable=buckets type=inter direction=RAW dependent=false

    // --- 3-STAGE DEEP BYPASS CACHE ---
    static ap_uint<INDEX_BITS> bypass_idx[3] = {0, 0, 0};
    static ap_uint<8> bypass_val[3] = {0, 0, 0};
    static bool bypass_valid[3] = {false, false, false};
#pragma HLS ARRAY_PARTITION variable=bypass_idx complete dim=1
#pragma HLS ARRAY_PARTITION variable=bypass_val complete dim=1
#pragma HLS ARRAY_PARTITION variable=bypass_valid complete dim=1

    if (reset)
    {
        buckets[query_bucket] = 0;
        bypass_valid[0] = false;
        bypass_valid[1] = false;
        bypass_valid[2] = false;
        query_result = 0;
    }
    else
    {
        if (!stream_in.empty())
        {
            K_T item = stream_in.read();
            ap_uint<64> hash_value = hll_hash(item);
            ap_uint<INDEX_BITS> bucket_idx = hash_value.range(63, 64 - INDEX_BITS);
            ap_uint<64 - INDEX_BITS> remainder = hash_value.range(63 - INDEX_BITS, 0);
            ap_uint<8> rho = count_leading_zeros<64 - INDEX_BITS>(remainder) + 1;

            ap_uint<8> current_value = buckets[bucket_idx];

            // Check history from oldest (stage 2) to newest (stage 0)
            if (bypass_valid[2] && (bucket_idx == bypass_idx[2])) current_value = bypass_val[2];
            if (bypass_valid[1] && (bucket_idx == bypass_idx[1])) current_value = bypass_val[1];
            if (bypass_valid[0] && (bucket_idx == bypass_idx[0])) current_value = bypass_val[0];

            ap_uint<8> next_value = current_value;
            if (rho > current_value)
            {
                next_value = rho;
                buckets[bucket_idx] = next_value;
            }

            // Shift history registers down the pipeline
            bypass_idx[2] = bypass_idx[1];
            bypass_val[2] = bypass_val[1];
            bypass_valid[2] = bypass_valid[1];

            bypass_idx[1] = bypass_idx[0];
            bypass_val[1] = bypass_val[0];
            bypass_valid[1] = bypass_valid[0];

            bypass_idx[0] = bucket_idx;
            bypass_val[0] = next_value;
            bypass_valid[0] = true;
        }
        query_result = buckets[query_bucket];
    }
}

#endif // HLL_HPP