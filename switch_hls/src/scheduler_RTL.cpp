#include "common.hpp"
#include "scheduler.hpp"
#include <stdio.h>

// Bit widths consistent with your pack/unpack
constexpr int DATA_W = 512;
constexpr int KEEP_W = DATA_W / 8;
constexpr int LAST_W = 1;
constexpr int ID_W   = 8;
constexpr int DEST_W = NUM_PORTS;   // one-hot vector (multi-bit for broadcast)
constexpr int USER_W = 17;
constexpr int W = DATA_W + KEEP_W + LAST_W + ID_W + DEST_W + USER_W;
constexpr int LAST_OFF = DATA_W + KEEP_W;

static digest_state_t digest_states[NUM_PORTS] = { IDLE, IDLE, IDLE, IDLE };
static ap_uint<utils::req_bits(NUM_PORTS)> digest_dp[NUM_PORTS] = {0,0,0,0};

// Pack word: produce a single-beat for an input port with a multi-bit tdest mask
static inline ap_uint<W> pack_word(const axis_wordi& w,
                                   ap_uint<ID_W>   id,
                                   ap_uint<DEST_W> dest_mask,
                                   ap_uint<USER_W> user) {
#pragma HLS INLINE
    ap_uint<W> p = 0;
    int off = 0;
    p.range(off+DATA_W-1, off) = w.data; off += DATA_W;
    p.range(off+KEEP_W-1, off) = ~ap_uint<KEEP_W>(0);      off += KEEP_W; // set keep if you carry it
    p[off] = w.last;                      off += LAST_W;
    p.range(off+ID_W-1, off)   = id;      off += ID_W;
    p.range(off+DEST_W-1, off) = dest_mask; off += DEST_W; // multi-bit mask OK
    p.range(off+USER_W-1, off) = 0;       // set user if needed
    return p;
}

static inline axis_wordi unpack_word(const ap_uint<W>& p,
                               ap_uint<ID_W>& id,
                               ap_uint<DEST_W>& dest_mask,
                               ap_uint<USER_W>& user) {
#pragma HLS INLINE
    axis_wordi w_out;
    int off = 0;
    w_out.data = p.range(off+DATA_W-1, off); off += DATA_W;
    /* w_out.keep = p.range(off+KEEP_W-1, off); */ off += KEEP_W;
    w_out.last = p[off];                      off += LAST_W;
    id         = p.range(off+ID_W-1, off);    off += ID_W;
    dest_mask  = p.range(off+DEST_W-1, off);  off += DEST_W;
    user       = p.range(off+USER_W-1, off);
    return w_out;
}

// Blackbox C function: per-input streams, per-output streams
void switch_iq_voq_bb_wrapper(
    hls::stream<ap_uint<W>>& s_in_0,
    hls::stream<ap_uint<W>>& s_in_1,
    hls::stream<ap_uint<W>>& s_in_2,
    hls::stream<ap_uint<W>>& s_in_3,
    hls::stream<ap_uint<W>>& m_out_0,
    hls::stream<ap_uint<W>>& m_out_1,
    hls::stream<ap_uint<W>>& m_out_2,
    hls::stream<ap_uint<W>>& m_out_3
); 

void generate_rtl_input(
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm  meta_after_hash[NUM_PORTS],
    hls::stream<ap_uint<W>>& s_in_0,
    hls::stream<ap_uint<W>>& s_in_1,
    hls::stream<ap_uint<W>>& s_in_2, 
    hls::stream<ap_uint<W>>& s_in_3,
    ap_uint<1> reset_ctrl
) {
#pragma HLS INLINE off
#pragma HLS PIPELINE II=1

    if (reset_ctrl) {
        for (int i = 0; i < NUM_PORTS; i++) {
        #pragma HLS UNROLL
            digest_states[i] = IDLE;
            digest_dp[i] = 0;
        }
        return;
    }

    // Produce one beat per input port per call (unicast/broadcast via dest mask)
    for (int sp = 0; sp < NUM_PORTS; ++sp) {
    #pragma HLS UNROLL
        metadata cur_meta;
        axis_wordi cur_word;
        ap_uint<NUM_PORTS> dest_mask = 0;
        bool need_enqueue = false;
        switch (digest_states[sp]) {
            case IDLE:
                if (!data_after_rx[sp].empty() && !meta_after_hash[sp].empty()) {
                        need_enqueue = true;
                        data_after_rx[sp].read(cur_word);
                        meta_after_hash[sp].read(cur_meta);
                        if (cur_meta.broadcast) {
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_BROADCAST;
                            dest_mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                        } else {
                            digest_dp[sp] = cur_meta.dst_port;
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_UNICAST;
                            dest_mask = ((ap_uint<NUM_PORTS>)1 << digest_dp[sp]);
                        }
                    }
                    break;
            case PROCESSING_UNICAST:
                if (!data_after_rx[sp].empty() ) {
                    data_after_rx[sp].read(cur_word);
                    need_enqueue = true;
                    if (cur_word.last) digest_states[sp] = IDLE;
                    dest_mask = ((ap_uint<NUM_PORTS>)1 << digest_dp[sp]);
                }
                break;
            case PROCESSING_BROADCAST:
                if (!data_after_rx[sp].empty() ) {
                    data_after_rx[sp].read(cur_word);
                    need_enqueue = true;
                    if (cur_word.last) digest_states[sp] = IDLE;
                    dest_mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                }
                break;
        }
        if (need_enqueue) {
            ap_uint<W> pkt = pack_word(cur_word, /*id=*/0, dest_mask, /*user=*/0);
            if (sp==0 && !s_in_0.full()) s_in_0.write(pkt);
            if (sp==1 && !s_in_1.full()) s_in_1.write(pkt);
            if (sp==2 && !s_in_2.full()) s_in_2.write(pkt);
            if (sp==3 && !s_in_3.full()) s_in_3.write(pkt);
        }
    }
        // if (!meta_after_hash[sp].empty() && !data_after_rx[sp].empty()) {
        //     metadata  m; 
        //     axis_wordi w; 

        //     meta_after_hash[sp].read(m);
        //     data_after_rx[sp].read(w);

        //     ap_uint<DEST_W> dest_mask = 0;
        //     if (m.broadcast) {
        //         dest_mask = (~ap_uint<DEST_W>(0));
        //         dest_mask[sp] = 0;
        //     } else {
        //         dest_mask[m.dst_port] = 1;
        //     }

        //     ap_uint<W> pkt = pack_word(w, /*id=*/0, dest_mask, /*user=*/0);

            // Route to the correct input stream
            // if      (sp==0 && !s_in_0.full()) s_in_0.write(pkt);
            // else if (sp==1 && !s_in_1.full()) s_in_1.write(pkt);
            // else if (sp==2 && !s_in_2.full()) s_in_2.write(pkt);
            // else if (sp==3 && !s_in_3.full()) s_in_3.write(pkt);
            // If full, skip; next call will retry naturally (non-blocking behavior)
        // }
    // }
}

void get_rtl_output(
    axis_strm  tx[NUM_PORTS],
    hls::stream<ap_uint<W>>& m_out_0, 
    hls::stream<ap_uint<W>>& m_out_1, 
    hls::stream<ap_uint<W>>& m_out_2, 
    hls::stream<ap_uint<W>>& m_out_3 
) {
#pragma HLS INLINE off
#pragma HLS PIPELINE II=1


    for (int dp = 0; dp < NUM_PORTS; ++dp) {
    #pragma HLS UNROLL
        ap_uint<W> pkt; 
        axis_wordi w; ap_uint<ID_W> id; ap_uint<DEST_W> dest; ap_uint<USER_W> user;
        if (dp == 0 && !m_out_0.empty() && !tx[dp].full()) {
            m_out_0.read(pkt);
            w = unpack_word(pkt, id, dest, user);
            tx[dp].write(w);
        } 
        if (dp == 1 && !m_out_1.empty() && !tx[dp].full()) {
            m_out_1.read(pkt);
            w = unpack_word(pkt, id, dest, user);
            tx[dp].write(w);
        }
        if (dp == 2 && !m_out_2.empty() && !tx[dp].full()) {
            m_out_2.read(pkt);
            w = unpack_word(pkt, id, dest, user);
            tx[dp].write(w);
        }
        if (dp == 3 && !m_out_3.empty() && !tx[dp].full()) {
            m_out_3.read(pkt);
            w = unpack_word(pkt, id, dest, user);
            tx[dp].write(w);
        }
    }
}

void scheduler_RTL(
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm  meta_after_hash[NUM_PORTS],
    axis_strm  tx[NUM_PORTS],
    ap_uint<1> reset_ctrl
) {
#pragma HLS INLINE off
#pragma HLS DATAFLOW
#pragma HLS ARRAY_PARTITION variable=digest_states   complete
#pragma HLS ARRAY_PARTITION variable=digest_dp       complete
#pragma HLS DEPENDENCE variable=digest_states intra false
#pragma HLS DEPENDENCE variable=tx inter false
#pragma HLS DEPENDENCE variable=tx intra false

    // Per-input intermediate streams (local, not static)
    hls::stream<ap_uint<W>> s_in_0; 
    hls::stream<ap_uint<W>> s_in_1; 
    hls::stream<ap_uint<W>> s_in_2; 
    hls::stream<ap_uint<W>> s_in_3; 

    // Per-output streams
    hls::stream<ap_uint<W>> m_out_0; 
    hls::stream<ap_uint<W>> m_out_1; 
    hls::stream<ap_uint<W>> m_out_2; 
    hls::stream<ap_uint<W>> m_out_3; 

    #pragma HLS STREAM variable=s_in_0 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=s_in_1 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=s_in_2 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=s_in_3 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=m_out_0 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=m_out_1 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=m_out_2 depth=MAX_QUEUE_DEPTH
    #pragma HLS STREAM variable=m_out_3 depth=MAX_QUEUE_DEPTH

    generate_rtl_input(data_after_rx, meta_after_hash, s_in_0, s_in_1, s_in_2, s_in_3, reset_ctrl);

    // Call RTL blackbox (ap_ctrl_none)
    switch_iq_voq_bb_wrapper(
        s_in_0, s_in_1, s_in_2, s_in_3,
        m_out_0, m_out_1, m_out_2, m_out_3
        // ,reset_ctrl
    );

    get_rtl_output(tx, m_out_0, m_out_1, m_out_2, m_out_3);
}