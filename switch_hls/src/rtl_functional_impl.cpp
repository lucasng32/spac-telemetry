#include "common.hpp"
#include "scheduler.hpp"
#include <cstdio>

constexpr int DATA_W = 512;
constexpr int KEEP_W = DATA_W / 8;
constexpr int LAST_W = 1;
constexpr int ID_W   = 8;
constexpr int DEST_W = NUM_PORTS;
constexpr int USER_W = 17;
constexpr int W = DATA_W + KEEP_W + LAST_W + ID_W + DEST_W + USER_W;
constexpr int LAST_OFF = DATA_W + KEEP_W;

void switch_iq_voq_bb_wrapper(
    hls::stream<ap_uint<W>>& s_in_0,
    hls::stream<ap_uint<W>>& s_in_1,
    hls::stream<ap_uint<W>>& s_in_2,
    hls::stream<ap_uint<W>>& s_in_3,
    hls::stream<ap_uint<W>>& m_out_0,
    hls::stream<ap_uint<W>>& m_out_1,
    hls::stream<ap_uint<W>>& m_out_2,
    hls::stream<ap_uint<W>>& m_out_3
) {
#pragma HLS INLINE off
#pragma HLS PIPELINE II=4
    // Per-input-per-output VOQs (behavioral model of axis_fifo fan-out)
    static hls::stream<ap_uint<W>> voq[NUM_PORTS][NUM_PORTS];
        // Output arbitration: per dp round-robin with packet lock
    static bool dp_busy[NUM_PORTS] = {false};
    static int  dp_serving_sp[NUM_PORTS] = {0};
    static int  rr_next_sp[NUM_PORTS] = {0};
#pragma HLS ARRAY_PARTITION variable=voq complete dim=1
#pragma HLS ARRAY_PARTITION variable=voq complete dim=2
#pragma HLS STREAM variable=voq depth=64
#pragma HLS ARRAY_PARTITION variable=dp_busy complete
#pragma HLS ARRAY_PARTITION variable=dp_serving_sp complete
#pragma HLS ARRAY_PARTITION variable=rr_next_sp complete


    // if (reset_ctrl) {
    //     for (int i = 0; i < NUM_PORTS; i++) {
    //     #pragma HLS UNROLL
    //         dp_busy[i] = false;
    //         dp_serving_sp[i] = 0;
    //         rr_next_sp[i] = 0;
    //     }
    //     return;
    // }
    // Input fan-out: for each input port, if a packet is available, enqueue into VOQs for selected destinations

    for (int sp=0; sp<NUM_PORTS; ++sp) {
    #pragma HLS UNROLL
        hls::stream<ap_uint<W>>* sin =
            (sp==0 ? &s_in_0 :
            (sp==1 ? &s_in_1 :
            (sp==2 ? &s_in_2 : &s_in_3)));

        ap_uint<W> pkt;
        if (sin->read_nb(pkt)) {
            // Extract dest mask bits from the packet {after DATA+KEEP+LAST+ID}
            ap_uint<DEST_W> dest_mask = pkt.range(DATA_W + KEEP_W + LAST_W + ID_W + DEST_W - 1,
                                                    DATA_W + KEEP_W + LAST_W + ID_W);
            // Fan-out to VOQs
            for (int dp=0; dp<NUM_PORTS; ++dp) {
            #pragma HLS UNROLL
                if (dest_mask[dp]) {
                    voq[sp][dp].write_nb(pkt);
                }
            }
        }
    }



    for (int dp=0; dp<NUM_PORTS; ++dp) {
    #pragma HLS UNROLL
        hls::stream<ap_uint<W>>* mout =
            (dp==0 ? &m_out_0 :
            (dp==1 ? &m_out_1 :
            (dp==2 ? &m_out_2 : &m_out_3)));

        if (dp_busy[dp]) {
            int sp = dp_serving_sp[dp];
            ap_uint<W> pkt;
            if (!voq[sp][dp].empty()) {
                voq[sp][dp].read(pkt);
                mout->write(pkt);
                bool last = pkt[LAST_OFF];
                if (last) {
                    dp_busy[dp] = false;
                }
            }
        } else {
            // Round-robin search for a non-empty VOQ
            int sp = rr_next_sp[dp];
            ap_uint<W> pkt;
            if (!voq[sp][dp].empty()) {
                voq[sp][dp].read(pkt);
                mout->write(pkt);
                bool last = pkt[LAST_OFF];
                if (!last) {
                    dp_busy[dp] = true;
                    dp_serving_sp[dp] = sp;
                }
            }
        }
        rr_next_sp[dp] = (rr_next_sp[dp] + 1) % NUM_PORTS;
    }
}