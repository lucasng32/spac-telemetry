#include "hll_core.hpp"

#include <ap_int.h>
#include <hls_stream.h>

// ---------------------------------------------------------------------------
// Standalone HLL Top for synthesis and co-simulation testing.
//
// BRAM bucket array is declared here (not inside the template) so that RTL
// names stay short — same fix as the CMS implementation.
// ---------------------------------------------------------------------------

#ifndef CFG_INDEX_BITS
#define CFG_INDEX_BITS 9
#endif
#ifndef CFG_BYPASS
#define CFG_BYPASS 4
#endif
#ifndef CFG_KEY_BITS
#define CFG_KEY_BITS 5
#endif

static const int INDEX_BITS = CFG_INDEX_BITS;
static const int NUM_BUCKETS = 1 << INDEX_BITS;
static const int BYPASS = CFG_BYPASS;

typedef ap_uint<CFG_KEY_BITS> hll_key_t;

void hll_top_opt(
    hls::stream<hll_key_t> &stream_in,
    ap_uint<INDEX_BITS>      query_bucket,
    ap_uint<8>              &query_result,
    bool                     reset)
{
#pragma HLS INTERFACE axis      port = stream_in
#pragma HLS INTERFACE s_axilite port = query_bucket  bundle = ctrl
#pragma HLS INTERFACE s_axilite port = query_result  bundle = ctrl
#pragma HLS INTERFACE s_axilite port = reset         bundle = ctrl
#pragma HLS INTERFACE s_axilite port = return        bundle = ctrl

    // BRAM owned at top-level for short, clean RTL names
    static ap_uint<8> buckets[NUM_BUCKETS];
#if INDEX_BITS >= 10
#pragma HLS BIND_STORAGE variable = buckets type = RAM_T2P impl = BRAM
#endif

    hll_sketch_opt<hll_key_t, INDEX_BITS, BYPASS>(
        stream_in, query_bucket, query_result, reset, buckets);
}
