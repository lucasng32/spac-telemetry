#include "cms_core.hpp"

#include <ap_int.h>
#include <hls_stream.h>

#ifndef CFG_DEPTH
#define CFG_DEPTH 4
#endif
#ifndef CFG_WIDTH
#define CFG_WIDTH 200
#endif
#ifndef CFG_ACC
#define CFG_ACC 8
#endif
#ifndef CFG_BYPASS
#define CFG_BYPASS 4
#endif
#ifndef CFG_KEY_BITS
#define CFG_KEY_BITS 5
#endif
#ifndef CFG_VAL_BITS
#define CFG_VAL_BITS 32
#endif

#define CFG_PRIME CMS_HASH_PRIME

typedef ap_uint<CFG_KEY_BITS> cms_key_t;
typedef ap_uint<CFG_VAL_BITS> cms_val_t;

// Pre-computed pairwise-independent hash salts for up to 16 rows.
// Only CFG_DEPTH of these are used. Added in pairs for as many rows as needed.
static const int tbl_salt_a[16] = {
    13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73};
static const int tbl_salt_b[16] = {
    101, 202, 303, 404, 505, 606, 707, 808,
    909, 1010, 1111, 1212, 1313, 1414, 1515, 1616};

void cms_top_opt(
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> &sketch_in,
    cms_key_t   query_key,
    cms_val_t  &query_result,
    bool        reset)
{
#pragma HLS INTERFACE axis      port = sketch_in
#pragma HLS INTERFACE s_axilite port = query_key    bundle = ctrl
#pragma HLS INTERFACE s_axilite port = query_result  bundle = ctrl
#pragma HLS INTERFACE s_axilite port = reset         bundle = ctrl
#pragma HLS INTERFACE s_axilite port = return        bundle = ctrl

    static cms_val_t sketch_table[CFG_DEPTH][CFG_WIDTH];
#pragma HLS ARRAY_PARTITION variable = sketch_table complete dim = 1
#pragma HLS BIND_STORAGE   variable = sketch_table type = RAM_T2P impl = BRAM

    cm_sketch_opt<cms_key_t, cms_val_t, CFG_DEPTH, CFG_WIDTH, CFG_PRIME,
                  CFG_ACC, CFG_BYPASS>(
        sketch_in, query_key, query_result, reset,
        tbl_salt_a, tbl_salt_b, sketch_table);
}
