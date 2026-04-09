#ifndef TELEMETRY_HPP
#define TELEMETRY_HPP

#include "common.hpp"
#include "packet.hpp"
#include "../sketch/cms.hpp"
#include "../sketch/hll.hpp"

#ifdef SPAC_ENABLE_CMS
const int CFG_DEPTH = CMS_DEPTH;
const int CFG_WIDTH = CMS_WIDTH;
const int CFG_PRIME = 1031;
const int S_A[4] = {13, 17, 19, 23};
const int S_B[4] = {101, 202, 303, 404};
typedef ap_uint<32> cms_val_t;
#endif

#ifdef SPAC_ENABLE_HLL
typedef ap_uint<8> hll_val_t;
#endif

// Process: Tap metadata from all ports
inline void meta_tap_all(meta_strm meta_in[NUM_PORTS], meta_strm meta_out[NUM_PORTS], meta_strm meta_to_merge[NUM_PORTS]) {
#pragma HLS PIPELINE II = 1
    for (int i = 0; i < NUM_PORTS; i++) {
#pragma HLS UNROLL
        if (!meta_in[i].empty()) {
            metadata m = meta_in[i].read();
            meta_out[i].write(m);
            meta_to_merge[i].write(m);
        }
    }
}

// Process: Merge tapped metadata
inline void meta_merger(meta_strm meta_in[NUM_PORTS], meta_strm &meta_out) {
#pragma HLS PIPELINE II = 1
    static ap_uint<utils::req_bits(NUM_PORTS)> rr_idx = 0;
    bool found = false;
    for (int j = 0; j < NUM_PORTS; j++) {
#pragma HLS UNROLL
        ap_uint<utils::req_bits(NUM_PORTS)> i = (rr_idx + j) % NUM_PORTS;
        if (!found && !meta_in[i].empty()) {
            metadata m = meta_in[i].read();
            printf("meta_merger: read from port %d, flow_id=%d, pkt_len=%d\n", (int)i, (int)m.flow_id, (int)m.pkt_len);
            meta_out.write(m);
            found = true;
            rr_idx = (i + 1) % NUM_PORTS;
        }
    }
}

// Process: Split metadata if both sketches are enabled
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

inline void cms_wrapper(hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> &in, ap_uint<32> query_key, cms_val_t &query_val, bool reset) {
    cm_sketch<spac_flow_id_t, cms_val_t, CFG_DEPTH, CFG_WIDTH, CFG_PRIME>(
        in, (spac_flow_id_t)query_key, query_val, reset, S_A, S_B);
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

inline void hll_wrapper(hls::stream<spac_key_t> &in, ap_uint<32> query_key, ap_uint<8> &query_val, bool reset) {
    hll_sketch<spac_key_t, HLL_INDEX_BITS>(
        in, query_key.range(HLL_INDEX_BITS - 1, 0), query_val, reset);
}
#endif

// Process: Query Engine / Mux
inline void query_engine(
    ap_uint<32> query_key,
    ap_uint<32> &query_val_out,
#ifdef SPAC_ENABLE_CMS
    cms_val_t cms_res,
#endif
#ifdef SPAC_ENABLE_HLL
    ap_uint<8> hll_res,
#endif
    meta_strm &drain_if_any
) {
#pragma HLS PIPELINE II = 1
#if !defined(SPAC_ENABLE_CMS) && !defined(SPAC_ENABLE_HLL)
    if (!drain_if_any.empty()) drain_if_any.read();
#endif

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

inline void telemetry_module(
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
#if defined(SPAC_ENABLE_HLL)
    meta_strm &cms_input = meta_to_cms;
#else
    meta_strm &cms_input = merged_meta;
#endif
    hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> cms_pipe("cms_pipe");
#pragma HLS STREAM variable=cms_pipe depth=16
    cms_feeder(cms_input, cms_pipe);
    cms_val_t cms_res;
    cms_wrapper(cms_pipe, query_key, cms_res, reset);
#endif

#ifdef SPAC_ENABLE_HLL
#if defined(SPAC_ENABLE_CMS)
    meta_strm &hll_input = meta_to_hll;
#else
    meta_strm &hll_input = merged_meta;
#endif
    hls::stream<spac_key_t> hll_pipe("hll_pipe");
#pragma HLS STREAM variable=hll_pipe depth=16
    hll_feeder(hll_input, hll_pipe);
    ap_uint<8> hll_res;
    hll_wrapper(hll_pipe, query_key, hll_res, reset);
#endif

    query_engine(query_key, query_val, 
#ifdef SPAC_ENABLE_CMS
        cms_res, 
#endif
#ifdef SPAC_ENABLE_HLL
        hll_res,
#endif
        merged_meta
    );
}

#endif
