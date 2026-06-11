// Self-contained synthesis harness to isolate the .where() packet-filter cost.
// Two tops, identical except one applies a metadata-field predicate in the
// CMS feeder (the hardware emitted by .where(dst, NEQ, k)). Synthesised on the
// same XCU26 / 10 ns clock as the rest of the telemetry pipeline.
#include <ap_int.h>
#include <hls_stream.h>
#include "cms/cms_core.hpp"   // cm_sketch_opt, sketch_pkt_t

struct meta_t { ap_uint<16> src; ap_uint<16> dst; ap_uint<16> flow; ap_uint<16> len; };
typedef hls::stream<meta_t> meta_s;
typedef ap_uint<16> skey_t;
typedef ap_uint<32> sval_t;

static const int D=4, W=256, P=1031, ACC=4, BYP=4;
static const int SA[4]={13,17,19,23};
static const int SB[4]={101,202,303,404};

// Feeder WITHOUT filter (baseline)
static void feeder(meta_s &in, hls::stream<sketch_pkt_t<skey_t,sval_t> > &out){
#pragma HLS PIPELINE II=1
    if(!in.empty()){ meta_t m=in.read();
        sketch_pkt_t<skey_t,sval_t> s; s.item=m.flow; s.weight=m.len; out.write(s); }
}
// Feeder WITH .where(dst, NEQ, 0x0102) filter
static void feeder_f(meta_s &in, hls::stream<sketch_pkt_t<skey_t,sval_t> > &out){
#pragma HLS PIPELINE II=1
    if(!in.empty()){ meta_t m=in.read();
        if((ap_uint<64>)m.dst != (ap_uint<64>)0x0102){
            sketch_pkt_t<skey_t,sval_t> s; s.item=m.flow; s.weight=m.len; out.write(s); } }
}

static void core(hls::stream<sketch_pkt_t<skey_t,sval_t> > &pipe, skey_t qk, sval_t &qv, bool rst){
    static sval_t tbl[D][W];
#pragma HLS ARRAY_PARTITION variable=tbl complete dim=1
#pragma HLS BIND_STORAGE variable=tbl type=RAM_T2P impl=BRAM
    cm_sketch_opt<skey_t,sval_t,D,W,P,ACC,BYP>(pipe,qk,qv,rst,SA,SB,tbl);
}

void cms_nofilter_top(meta_s &in, skey_t qk, sval_t &qv, bool rst){
#pragma HLS INTERFACE axis port=in
#pragma HLS INTERFACE s_axilite port=qk bundle=ctrl
#pragma HLS INTERFACE s_axilite port=qv bundle=ctrl
#pragma HLS INTERFACE s_axilite port=rst bundle=ctrl
#pragma HLS INTERFACE s_axilite port=return bundle=ctrl
#pragma HLS DATAFLOW
    hls::stream<sketch_pkt_t<skey_t,sval_t> > pipe;
#pragma HLS STREAM variable=pipe depth=16
    feeder(in,pipe);
    core(pipe,qk,qv,rst);
}

void cms_filter_top(meta_s &in, skey_t qk, sval_t &qv, bool rst){
#pragma HLS INTERFACE axis port=in
#pragma HLS INTERFACE s_axilite port=qk bundle=ctrl
#pragma HLS INTERFACE s_axilite port=qv bundle=ctrl
#pragma HLS INTERFACE s_axilite port=rst bundle=ctrl
#pragma HLS INTERFACE s_axilite port=return bundle=ctrl
#pragma HLS DATAFLOW
    hls::stream<sketch_pkt_t<skey_t,sval_t> > pipe;
#pragma HLS STREAM variable=pipe depth=16
    feeder_f(in,pipe);
    core(pipe,qk,qv,rst);
}
