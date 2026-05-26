#ifndef CMS_HPP
#define CMS_HPP

#include <ap_int.h>
#include <hls_stream.h>

template <typename I, typename W>
struct sketch_pkt_t
{
    I item;
    W weight;
};

template <typename K, int W, int P>
ap_uint<32> cm_hash(K key, int salt_a, int salt_b)
{
#pragma HLS INLINE
    unsigned long long hash = (unsigned long long)key * salt_a + salt_b;
    return (ap_uint<32>)((hash % P) % W);
}

template <typename K, typename V, int D, int W, int P>
void cm_sketch(
    hls::stream<sketch_pkt_t<K, V>> &sketch_in,
    K query_key,
    V &query_result,
    bool reset,
    const int salts_a[D],
    const int salts_b[D])
{
    static V sketch_table[D][W];
#pragma HLS ARRAY_PARTITION variable = sketch_table complete dim = 1
#pragma HLS BIND_STORAGE variable = sketch_table type = RAM_T2P impl = BRAM
#pragma HLS pipeline II = 1

    if (reset)
    {
        for (int d = 0; d < D; d++)
        {
#pragma HLS UNROLL
            for (int w = 0; w < W; w++)
            {
                sketch_table[d][w] = 0;
            }
        }
    }

    if (!sketch_in.empty())
    {
        sketch_pkt_t<K, V> pkt = sketch_in.read();
        for (int d = 0; d < D; d++)
        {
#pragma HLS UNROLL
            ap_uint<32> idx = cm_hash<K, W, P>(pkt.item, salts_a[d], salts_b[d]);
            sketch_table[d][idx] += pkt.weight;
        }
    }

    V min_estimate = ~((V)0);
    for (int d = 0; d < D; d++)
    {
#pragma HLS UNROLL
        ap_uint<32> idx = cm_hash<K, W, P>(query_key, salts_a[d], salts_b[d]);
        V val = sketch_table[d][idx];
        if (val < min_estimate)
        {
            min_estimate = val;
        }
    }
    query_result = min_estimate;
}

#endif // CMS_HPP