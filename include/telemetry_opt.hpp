#ifndef TELEMETRY_OPT_HPP
#define TELEMETRY_OPT_HPP

#include "common.hpp"
#include "packet.hpp"
#include "../cms/cms_core.hpp"
#include "../cms/cms_types.hpp"
#include "../hll/hll_core.hpp"

#ifdef SPAC_ENABLE_CMS
const int CFG_DEPTH = CMS_DEPTH;
const int CFG_WIDTH = CMS_WIDTH;
const int CFG_PRIME = CMS_HASH_PRIME;
#ifndef CMS_ACC
#define CMS_ACC 4
#endif
#ifndef CMS_BYPASS
#define CMS_BYPASS 4
#endif
const int S_A[4] = {13, 17, 19, 23};
const int S_B[4] = {101, 202, 303, 404};
typedef ap_uint<32> cms_val_t;
#endif

#ifdef SPAC_ENABLE_HLL
typedef ap_uint<8> hll_val_t;
#ifndef HLL_BYPASS
#define HLL_BYPASS 4
#endif
#endif

inline void meta_tap_all(meta_strm meta_in[NUM_PORTS], meta_strm meta_out[NUM_PORTS], meta_strm meta_to_merge[NUM_PORTS]) {
#pragma HLS PIPELINE II = 1
    for (int i = 0; i < NUM_PORTS; i++) {
#pragma HLS UNROLL
        if (!meta_in[i].empty()) {
            metadata m = meta_in[i].read();
            meta_out[i].write(m);
            if (!meta_to_merge[i].full()) {
                meta_to_merge[i].write(m);
            }
        }
    }
}

inline void meta_merger(meta_strm meta_in[NUM_PORTS], meta_strm &meta_out) {
#pragma HLS PIPELINE II = 1
    static ap_uint<utils::req_bits(NUM_PORTS)> rr_idx = 0;
    bool found = false;
    for (int j = 0; j < NUM_PORTS; j++) {
#pragma HLS UNROLL
        ap_uint<utils::req_bits(NUM_PORTS)> i = (rr_idx + j) % NUM_PORTS;
        if (!found && !meta_in[i].empty()) {
            metadata m = meta_in[i].read();
            meta_out.write(m);
            found = true;
            rr_idx = (i + 1) % NUM_PORTS;
        }
    }
}

#if defined(SPAC_ENABLE_CMS) && defined(SPAC_ENABLE_HLL)
inline void meta_splitter(meta_strm &in, meta_strm &out1, meta_strm &out2) {
#pragma HLS PIPELINE II = 1
    if (!in.empty()) {
        metadata m = in.read();
        out1.write(m);
        out2.write(m);
    }
}
#endif

#ifdef SPAC_ENABLE_CMS
inline void cms_feeder(meta_strm &in, hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> &out) {
#pragma HLS PIPELINE II = 1
    if (!in.empty()) {
        metadata meta = in.read();
        sketch_pkt_t<spac_flow_id_t, cms_val_t> s_pkt;
        s_pkt.item = meta.flow_id;
        s_pkt.weight = meta.pkt_len;
        out.write(s_pkt);
    }
}

inline void cms_wrapper_opt(hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> &in, ap_uint<32> query_key, cms_val_t &query_val, bool reset) {
    static cms_val_t sketch_table[CFG_DEPTH][CFG_WIDTH];
#pragma HLS ARRAY_PARTITION variable = sketch_table complete dim = 1
#pragma HLS BIND_STORAGE   variable = sketch_table type = RAM_T2P impl = BRAM

    cm_sketch_opt<spac_flow_id_t, cms_val_t, CFG_DEPTH, CFG_WIDTH, CFG_PRIME,
                  CMS_ACC, CMS_BYPASS>(
        in, (spac_flow_id_t)query_key, query_val, reset, S_A, S_B, sketch_table);
}
#endif

#ifdef SPAC_ENABLE_HLL
inline void hll_feeder(meta_strm &in, hls::stream<spac_key_t> &out) {
#pragma HLS PIPELINE II = 1
    if (!in.empty()) {
        metadata meta = in.read();
        out.write(meta.src_key);
    }
}

inline void hll_wrapper_opt(hls::stream<spac_key_t> &in, ap_uint<32> query_key, ap_uint<8> &query_val, bool reset) {
    static ap_uint<8> buckets[1 << HLL_INDEX_BITS];
#if HLL_INDEX_BITS >= 10
#pragma HLS BIND_STORAGE variable = buckets type = RAM_T2P impl = BRAM
#endif

    hll_sketch_opt<spac_key_t, HLL_INDEX_BITS, HLL_BYPASS>(
        in, query_key.range(HLL_INDEX_BITS - 1, 0), query_val, reset, buckets);
}
#endif

#ifdef SPAC_ENABLE_CMS
inline void cms_wrapper_external(
    hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> &in,
    ap_uint<32> query_key,
    bool telemetry_reset,
    ap_uint<1> reset_ctrl,
    ap_uint<32> &query_val)
{
    static cms_val_t sketch_table[CFG_DEPTH][CFG_WIDTH];
#pragma HLS ARRAY_PARTITION variable = sketch_table complete dim = 1
#pragma HLS BIND_STORAGE variable = sketch_table type = RAM_T2P impl = BRAM

    bool reset = telemetry_reset || (bool)reset_ctrl;
    cm_sketch_opt<spac_flow_id_t, cms_val_t, CFG_DEPTH, CFG_WIDTH, CFG_PRIME,
                  CMS_ACC, CMS_BYPASS>(
        in, (spac_flow_id_t)query_key, query_val, reset, S_A, S_B, sketch_table);
}
#endif

#ifdef SPAC_ENABLE_HLL
inline void hll_wrapper_external(
    hls::stream<spac_key_t> &in,
    ap_uint<32> query_key,
    bool telemetry_reset,
    ap_uint<1> reset_ctrl,
    ap_uint<8> &query_val)
{
    static ap_uint<8> buckets[1 << HLL_INDEX_BITS];
#if HLL_INDEX_BITS >= 10
#pragma HLS BIND_STORAGE variable = buckets type = RAM_T2P impl = BRAM
#endif

    bool reset = telemetry_reset || (bool)reset_ctrl;
    hll_sketch_opt<spac_key_t, HLL_INDEX_BITS, HLL_BYPASS>(
        in, query_key.range(HLL_INDEX_BITS - 1, 0), query_val, reset, buckets);
}
#endif

inline void telemetry_query_mux(
    ap_uint<32> cms_qval,
    ap_uint<8> hll_qval,
    ap_uint<32> query_key,
    ap_uint<32> &query_val)
{
#pragma HLS PIPELINE II=1
    ap_uint<32> out = 0;
#if defined(SPAC_ENABLE_CMS) && defined(SPAC_ENABLE_HLL)
    out = (query_key[31] == 0) ? cms_qval : (ap_uint<32>)hll_qval;
#elif defined(SPAC_ENABLE_CMS)
    out = cms_qval;
#elif defined(SPAC_ENABLE_HLL)
    out = hll_qval;
#endif
    query_val = out;
}

inline void query_engine(
    ap_uint<32> query_key,
    ap_uint<32> &query_val_out,
#ifdef SPAC_ENABLE_CMS
    cms_val_t cms_res,
#endif
#ifdef SPAC_ENABLE_HLL
    ap_uint<8> hll_res
#endif
) {
#pragma HLS PIPELINE II = 1

#if defined(SPAC_ENABLE_CMS) && defined(SPAC_ENABLE_HLL)
    if (query_key[31] == 0) query_val_out = (ap_uint<32>)cms_res;
    else query_val_out = (ap_uint<32>)hll_res;
#elif defined(SPAC_ENABLE_CMS)
    query_val_out = (ap_uint<32>)cms_res;
#elif defined(SPAC_ENABLE_HLL)
    query_val_out = (ap_uint<32>)hll_res;
#else
    query_val_out = 0;
#endif
}

inline void telemetry_module_opt(
    meta_strm meta_in[NUM_PORTS],
    meta_strm meta_out[NUM_PORTS],
    ap_uint<32> query_key,
    ap_uint<32> &query_val,
    bool reset)
{
#pragma HLS DATAFLOW

    meta_strm meta_to_merge[NUM_PORTS];
#pragma HLS STREAM variable=meta_to_merge depth=16
#pragma HLS ARRAY_PARTITION variable=meta_to_merge complete dim=1

    meta_tap_all(meta_in, meta_out, meta_to_merge);

    meta_strm merged_meta("merged_meta");
#pragma HLS STREAM variable=merged_meta depth=16
    meta_merger(meta_to_merge, merged_meta);

#if defined(SPAC_ENABLE_CMS) && defined(SPAC_ENABLE_HLL)
    meta_strm meta_to_cms("meta_to_cms");
    meta_strm meta_to_hll("meta_to_hll");
#pragma HLS STREAM variable=meta_to_cms depth=16
#pragma HLS STREAM variable=meta_to_hll depth=16
    meta_splitter(merged_meta, meta_to_cms, meta_to_hll);
#endif

#ifdef SPAC_ENABLE_CMS
    hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> cms_pipe("cms_pipe");
#pragma HLS STREAM variable=cms_pipe depth=16
#if defined(SPAC_ENABLE_HLL)
    cms_feeder(meta_to_cms, cms_pipe);
#else
    cms_feeder(merged_meta, cms_pipe);
#endif
    cms_val_t cms_res;
    cms_wrapper_opt(cms_pipe, query_key, cms_res, reset);
#endif

#ifdef SPAC_ENABLE_HLL
    hls::stream<spac_key_t> hll_pipe("hll_pipe");
#pragma HLS STREAM variable=hll_pipe depth=16
#if defined(SPAC_ENABLE_CMS)
    hll_feeder(meta_to_hll, hll_pipe);
#else
    hll_feeder(merged_meta, hll_pipe);
#endif
    ap_uint<8> hll_res;
    hll_wrapper_opt(hll_pipe, query_key, hll_res, reset);
#endif

#if !defined(SPAC_ENABLE_CMS) && !defined(SPAC_ENABLE_HLL)
    if (!merged_meta.empty()) merged_meta.read();
#endif

    query_engine(query_key, query_val, 
#ifdef SPAC_ENABLE_CMS
        cms_res, 
#endif
#ifdef SPAC_ENABLE_HLL
        hll_res
#endif
    );
}

#endif
