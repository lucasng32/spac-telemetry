#include "cms.hpp"
#include "common.hpp"
#include "packet.hpp"

// configure to get freq of flow_id
using sketch_key_t = flow_id_t;
using sketch_val_t = ap_uint<32>;

const int CFG_DEPTH = 4;
const int CFG_WIDTH = 1024;
const int CFG_PRIME = 1031;

const int S_A[CFG_DEPTH] = {13, 17, 19, 23};
const int S_B[CFG_DEPTH] = {101, 202, 303, 404};

void meta_tap(
    meta_strm &meta_in,
    meta_strm &meta_out,
    hls::stream<sketch_pkt_t<sketch_key_t, sketch_val_t>> &sketch_stream)
{
#pragma HLS PIPELINE II = 1
    if (!meta_in.empty())
    {
        metadata meta = meta_in.read();
        meta_out.write(meta);

        sketch_pkt_t<sketch_key_t, sketch_val_t> s_pkt;
        s_pkt.item = meta.flow_id;
        s_pkt.weight = meta.pkt_len;

        sketch_stream.write(s_pkt);
    }
}

void sketch_top(
    meta_strm &switch_meta_in,
    meta_strm &switch_meta_out,
    sketch_key_t s_axi_query_key,
    sketch_val_t &s_axi_query_val,
    bool s_axi_reset)
{
#pragma HLS INTERFACE axis port = switch_meta_in
#pragma HLS INTERFACE axis port = switch_meta_out
#pragma HLS INTERFACE s_axilite port = s_axi_query_key bundle = ctrl
#pragma HLS INTERFACE s_axilite port = s_axi_query_val bundle = ctrl
#pragma HLS INTERFACE s_axilite port = s_axi_reset bundle = ctrl
#pragma HLS INTERFACE s_axilite port = return bundle = ctrl
#pragma HLS DATAFLOW

    hls::stream<sketch_pkt_t<sketch_key_t, sketch_val_t>> internal_sketch_pipe;
    meta_tap(switch_meta_in, switch_meta_out, internal_sketch_pipe);
    cm_sketch<sketch_key_t, sketch_val_t, CFG_DEPTH, CFG_WIDTH, CFG_PRIME>(
        internal_sketch_pipe,
        s_axi_query_key,
        s_axi_query_val,
        s_axi_reset,
        S_A, S_B);
}
