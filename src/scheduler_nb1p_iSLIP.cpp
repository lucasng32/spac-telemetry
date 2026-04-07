#include "common.hpp"
#include "stdio.h"
#include "scheduler.hpp"

// nb1p (Hybrid): Dedicated Pointer Queues + Source-Shared Data Buffer.
static axis_wordi data_buffer[NUM_PORTS][MAX_QUEUE_DEPTH];
static ap_uint<NUM_PORTS> bitmap_buffer[NUM_PORTS][MAX_QUEUE_DEPTH];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> voq[NUM_PORTS][NUM_PORTS][MAX_QUEUE_DEPTH];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> voq_head[NUM_PORTS][NUM_PORTS];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> voq_tail[NUM_PORTS][NUM_PORTS];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> free_addr[NUM_PORTS][MAX_QUEUE_DEPTH];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> free_addr_head[NUM_PORTS];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> free_addr_tail[NUM_PORTS];

// digest states
static digest_state_t digest_states[NUM_PORTS];
static ap_uint<utils::req_bits(NUM_PORTS)> digest_dp[NUM_PORTS];

// tx states
static ap_uint<utils::req_bits(NUM_PORTS)> tx_serving_sp[NUM_PORTS];
static ap_uint<utils::req_bits(NUM_PORTS)> tx_next_sp[NUM_PORTS];
static ap_uint<utils::req_bits(NUM_PORTS)> sp_next_dp[NUM_PORTS];
static ap_uint<1> tx_busy[NUM_PORTS];
static ap_uint<1> sp_busy[NUM_PORTS];

static void enqueue_word(
    const int sp,
    ap_uint<NUM_PORTS> dst_mask,
    const axis_wordi &cur_word
) {
#pragma HLS INLINE
    auto data_addr = free_addr[sp][free_addr_head[sp]];
    free_addr_head[sp] += 1;
    auto &data = data_buffer[sp][data_addr];
    auto &bitmap = bitmap_buffer[sp][data_addr];
    data   = cur_word;
    bitmap = dst_mask;
    for (int dp = 0; dp < NUM_PORTS; ++dp) {
    #pragma HLS UNROLL
        if (dst_mask[dp]) {
            int tail = voq_tail[sp][dp];
            voq[sp][dp][tail] = data_addr;
            voq_tail[sp][dp] = tail + 1;
        }
    }
}

void scheduler_nb1p_iSLIP(
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<1> reset_ctrl
) {
    #pragma HLS PIPELINE II=3
    #pragma HLS INLINE off
    
    #pragma HLS ARRAY_PARTITION variable=data_buffer dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=bitmap_buffer dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=voq dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=voq dim=2 complete
    #pragma HLS ARRAY_PARTITION variable=voq_head dim=0 complete
    #pragma HLS ARRAY_PARTITION variable=voq_tail dim=0 complete
    #pragma HLS ARRAY_PARTITION variable=free_addr dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=free_addr_head dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=free_addr_tail dim=1 complete
    #pragma HLS BIND_STORAGE variable=data_buffer type=RAM_T2P impl=BRAM
    
    #pragma HLS ARRAY_PARTITION variable=digest_states complete
    #pragma HLS ARRAY_PARTITION variable=digest_dp complete
    #pragma HLS ARRAY_PARTITION variable=tx_busy complete
    #pragma HLS ARRAY_PARTITION variable=sp_busy complete
    #pragma HLS ARRAY_PARTITION variable=tx_serving_sp complete
    #pragma HLS ARRAY_PARTITION variable=tx_next_sp complete
    #pragma HLS ARRAY_PARTITION variable=sp_next_dp complete

    static metadata IDLE_meta[NUM_PORTS];
    static axis_wordi IDLE_data[NUM_PORTS];
    static bool IDLE_meta_valid[NUM_PORTS];
    static bool IDLE_data_valid[NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=IDLE_meta complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_data complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_meta_valid complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_data_valid complete

    static ap_uint<32> reset_idx = 0;

    if (reset_ctrl) {
        for (int i = 0; i < NUM_PORTS; i++) {
            #pragma HLS UNROLL
            bitmap_buffer[i][reset_idx] = 0;
            free_addr[i][reset_idx] = reset_idx;
        }
        reset_idx = (reset_idx + 1) % MAX_QUEUE_DEPTH;
        for (int i = 0; i < NUM_PORTS; i++) {
        #pragma HLS UNROLL
            digest_states[i] = IDLE;
            IDLE_data_valid[i] = false;
            IDLE_meta_valid[i] = false;
            tx_busy[i] = 0;
            sp_busy[i] = 0;
            tx_next_sp[i] = 0;
            sp_next_dp[i] = 0;
            tx_serving_sp[i] = 0;
            free_addr_head[i] = 0;
            free_addr_tail[i] = MAX_QUEUE_DEPTH - 1;
            for (int j = 0; j < NUM_PORTS; j++) {
            #pragma HLS UNROLL
                voq_head[i][j] = voq_tail[i][j] = 0;
            }
        }
        return;
    }

    bool free_list_empty[NUM_PORTS];
    bool voq_empty[NUM_PORTS][NUM_PORTS];
    bool voq_full[NUM_PORTS][NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=free_list_empty complete
    #pragma HLS ARRAY_PARTITION variable=voq_empty dim=0 complete
    #pragma HLS ARRAY_PARTITION variable=voq_full dim=0 complete
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        free_list_empty[sp] = utils::is_empty(free_addr_head[sp], free_addr_tail[sp]);
        for (int dp = 0; dp < NUM_PORTS; dp++) {
        #pragma HLS UNROLL
            voq_empty[sp][dp] = utils::is_empty(voq_head[sp][dp], voq_tail[sp][dp]);
            voq_full[sp][dp]  = utils::is_full(voq_head[sp][dp], voq_tail[sp][dp]);
        }
    }

    // digest
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        metadata cur_meta;
        axis_wordi cur_word;
        ap_uint<NUM_PORTS> mask = 0;
        bool need_enqueue = false;

        if (free_list_empty[sp]) continue;

        switch (digest_states[sp]) {
            case IDLE:
                if (!IDLE_meta_valid[sp] && !meta_after_hash[sp].empty()) {
                    IDLE_meta_valid[sp] = 1;
                    meta_after_hash[sp].read(IDLE_meta[sp]);
                } 
                if (!IDLE_data_valid[sp] && !data_after_rx[sp].empty()) {
                    IDLE_data_valid[sp] = 1;
                    data_after_rx[sp].read(IDLE_data[sp]);
                }
                if (IDLE_meta_valid[sp] && IDLE_data_valid[sp]) {
                    ap_uint<NUM_PORTS> temp_mask;
                    if (IDLE_meta[sp].broadcast) {
                        temp_mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                    } else {
                        temp_mask = ((ap_uint<NUM_PORTS>)1 << IDLE_meta[sp].dst_port);
                    }

                    bool full = false;
                    for (int dp = 0; dp < NUM_PORTS; dp++) {
                    #pragma HLS UNROLL
                        if (temp_mask[dp] && voq_full[sp][dp]) full = true;
                    }

                    if (!full) {
                        need_enqueue = true;
                        cur_meta = IDLE_meta[sp];
                        cur_word = IDLE_data[sp];
                        IDLE_data_valid[sp] = false;
                        IDLE_meta_valid[sp] = false;
                        mask = temp_mask;
                        if (cur_meta.broadcast) {
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_BROADCAST;
                        } else {
                            digest_dp[sp] = cur_meta.dst_port;
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_UNICAST;
                        }
                    }
                }
                break;
            case PROCESSING_UNICAST:
                if (!data_after_rx[sp].empty()) {
                    mask = ((ap_uint<NUM_PORTS>)1 << digest_dp[sp]);
                    if (!voq_full[sp][digest_dp[sp]]) {
                        need_enqueue = true;
                        data_after_rx[sp].read(cur_word);
                        if (cur_word.last) digest_states[sp] = IDLE;
                    }
                }
                break;
            case PROCESSING_BROADCAST:
                if (!data_after_rx[sp].empty()) {
                    mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                    bool b_full = false;
                    for (int dp = 0; dp < NUM_PORTS; dp++) {
                    #pragma HLS UNROLL
                        if (mask[dp] && voq_full[sp][dp]) b_full = true;
                    }
                    if (!b_full) {
                        need_enqueue = true;
                        data_after_rx[sp].read(cur_word);
                        if (cur_word.last) digest_states[sp] = IDLE;
                    }
                }
                break;
        }
        if (need_enqueue) enqueue_word(sp, mask, cur_word);
    }

    // iSLIP: grant (per-dp) -> accept (per-sp)
    int grant[NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=grant complete
    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        grant[dp] = -1;
    }

    // Grant stage
    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        if (tx_busy[dp]) {
            int sp = tx_serving_sp[dp];
            if (!voq_empty[sp][dp]) {
                grant[dp] = sp; 
            } else {
                grant[dp] = -1;
            }
        } else {
            int sv = tx_next_sp[dp];
            int found_sv = -1;
            for (int step = 0; step < NUM_PORTS; step++) {
            #pragma HLS UNROLL
                if (!sp_busy[sv] && !voq_empty[sv][dp]) {
                    found_sv = sv;
                    break;
                }
                sv = (sv + 1) % NUM_PORTS;
            }
            if (found_sv != -1) {
                grant[dp] = found_sv;
            } else {
                grant[dp] = -1;
            }
            tx_next_sp[dp] = (sv + 1) % NUM_PORTS;
        }
    }

    int accept[NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=accept complete
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        accept[sp] = -1;
    }

    // Preserve ongoing transmissions
    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        if (tx_busy[dp]) {
            int sp = tx_serving_sp[dp];
            if (!voq_empty[sp][dp]) {
                accept[sp] = dp;
            }
        }
    }

    // Accept stage
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        if (!sp_busy[sp]) {
            int dv = sp_next_dp[sp];
            int found_dv = -1;
            for (int step = 0; step < NUM_PORTS; step++) {
            #pragma HLS UNROLL
                if (grant[dv] == sp) {
                    found_dv = dv;
                    break;
                }
                dv = (dv + 1) % NUM_PORTS;
            }
            if (found_dv != -1) {
                accept[sp] = found_dv;
            }
            sp_next_dp[sp] = (dv + 1) % NUM_PORTS;
        }
    }

    // Prepare tx
    int tx_send_sp[NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=tx_send_sp complete
    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        tx_send_sp[dp] = -1;
    }

    axis_wordi tx_send_data[NUM_PORTS];
    bool continue_serving_dp[NUM_PORTS] = {0};
    #pragma HLS ARRAY_PARTITION variable=continue_serving_dp complete
    #pragma HLS ARRAY_PARTITION variable=tx_send_data complete

    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        if (accept[sp] == -1) continue;
        int dp = accept[sp];

        if (grant[dp] != sp && !(tx_busy[dp] && tx_serving_sp[dp] == sp)) continue;

        int addr_choices[NUM_PORTS];
        #pragma HLS ARRAY_PARTITION variable=addr_choices complete
        for (int i = 0; i < NUM_PORTS; i++) {
        #pragma HLS UNROLL
            addr_choices[i] = voq[sp][i][voq_head[sp][i]];
        }

        int data_addr = addr_choices[dp];
        voq_head[sp][dp] = voq_head[sp][dp] + 1;

        axis_wordi data = data_buffer[sp][data_addr];
        sp_busy[sp] = data.last ? ap_uint<1>(0) : ap_uint<1>(1);
        if (!data.last) continue_serving_dp[dp] = 1;

        bitmap_buffer[sp][data_addr] ^= ((ap_uint<NUM_PORTS>)1 << dp);
        if (bitmap_buffer[sp][data_addr] == 0) {
            int tail = free_addr_tail[sp];
            free_addr[sp][tail] = data_addr;
            free_addr_tail[sp] = tail + 1;
        }

        tx_send_sp[dp] = sp;
        tx_send_data[dp] = data;
    }

    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        if (tx_send_sp[dp] != -1) {
            tx[dp].write(tx_send_data[dp]);
            tx_busy[dp] = continue_serving_dp[dp] ? ap_uint<1>(1) : ap_uint<1>(0);
            if (continue_serving_dp[dp]) {
                tx_serving_sp[dp] = tx_send_sp[dp];
            }
        }
    }
}
