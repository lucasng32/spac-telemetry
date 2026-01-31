#include "common.hpp"
#include "stdio.h"
#include "scheduler.hpp"
static axis_wordi voq[NUM_PORTS][NUM_PORTS][MAX_QUEUE_DEPTH];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> voq_head[NUM_PORTS][NUM_PORTS];
static ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> voq_tail[NUM_PORTS][NUM_PORTS];

// digest states
static digest_state_t digest_states[NUM_PORTS];
static ap_uint<utils::req_bits(NUM_PORTS)> digest_dp[NUM_PORTS];

static ap_uint<utils::req_bits(NUM_PORTS)> input_arb_ptr[NUM_PORTS];
static ap_uint<utils::req_bits(NUM_PORTS)> output_arb_ptr[NUM_PORTS];

static void enqueue_word(
    const int sp,
    ap_uint<NUM_PORTS> dst_mask,
    const axis_wordi &cur_word
) {
#pragma HLS INLINE
    for (int dp = 0; dp < NUM_PORTS; ++dp) {
    #pragma HLS UNROLL
        if (dst_mask[dp]) {
            int tail = voq_tail[sp][dp];
            voq[sp][dp][tail] = cur_word;
            voq_tail[sp][dp] = tail + 1;
        }
    }
}

static int rr_select(ap_uint<NUM_PORTS> active_mask, int start_ptr) {
    #pragma HLS INLINE
    if (active_mask == 0) return -1;

    // Create a mask that clears bits below start_ptr
    ap_uint<NUM_PORTS> upper_mask = (~(ap_uint<NUM_PORTS>)0) << start_ptr;
    ap_uint<NUM_PORTS> masked_requests = active_mask & upper_mask;

    // Check if we found anything in the upper part
    if (masked_requests != 0) {
        // Find LSB of upper part
        // Note: ct_zeros (count trailing zeros) is efficient in HW
        for(int i=0; i<NUM_PORTS; i++) {
            #pragma HLS UNROLL
            // Optimized priority encode
            if (masked_requests[i]) return i;
        }
    } else {
        // Wrap around: Find LSB of the original full mask
        for(int i=0; i<NUM_PORTS; i++) {
            #pragma HLS UNROLL
            if (active_mask[i]) return i;
        }
    }
    return -1;
}

void scheduler_nb1p_EDRRM(
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<1> reset_ctrl
) {
    #pragma HLS PIPELINE II=3
    #pragma HLS INLINE off
    #pragma HLS ARRAY_PARTITION variable=voq dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=voq dim=2 complete
    #pragma HLS ARRAY_PARTITION variable=voq_head dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=voq_head dim=2 complete
    #pragma HLS ARRAY_PARTITION variable=voq_tail dim=1 complete
    #pragma HLS ARRAY_PARTITION variable=voq_tail dim=2 complete
    #pragma HLS BIND_STORAGE variable=voq          impl=LUTRAM
    #pragma HLS ARRAY_PARTITION variable=digest_states   complete
    #pragma HLS ARRAY_PARTITION variable=digest_dp       complete
    #pragma HLS DEPENDENCE variable=voq intra false
    #pragma HLS DEPENDENCE variable=voq inter false
    #pragma HLS DEPENDENCE variable=voq_head intra false
    #pragma HLS DEPENDENCE variable=voq_head inter false
    #pragma HLS DEPENDENCE variable=voq_tail intra false
    #pragma HLS DEPENDENCE variable=voq_tail inter false
    #pragma HLS DEPENDENCE variable=digest_states intra false
    #pragma HLS DEPENDENCE variable=digest_states inter false

    #pragma HLS ARRAY_PARTITION variable=input_arb_ptr complete
    #pragma HLS ARRAY_PARTITION variable=output_arb_ptr complete

    static metadata IDLE_meta[NUM_PORTS];
    static axis_wordi IDLE_data[NUM_PORTS];
    static bool IDLE_meta_valid[NUM_PORTS];
    static bool IDLE_data_valid[NUM_PORTS];
    #pragma HLS ARRAY_PARTITION variable=IDLE_meta complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_data complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_meta_valid complete
    #pragma HLS ARRAY_PARTITION variable=IDLE_data_valid complete

    static ap_uint<32> reset_idx = 0; // Adjust bitwidth based on MAX_QUEUE_DEPTH, e.g., ap_uint<clog2(MAX_QUEUE_DEPTH)+1>

    if (reset_ctrl) {
        reset_idx = (reset_idx + 1) % MAX_QUEUE_DEPTH;
        for (int i = 0; i < NUM_PORTS; i++) {
            #pragma HLS UNROLL
            digest_states[i] = IDLE;
            IDLE_data_valid[i] = false;
            IDLE_meta_valid[i] = false;
            input_arb_ptr[i] = i;
            output_arb_ptr[i] = i;
            for (int j = 0; j < NUM_PORTS; j++) {
                #pragma HLS UNROLL
                voq_head[i][j] = voq_tail[i][j] = 0;
            }
        }
        return;
    }
    
    // digest
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        metadata cur_meta;
        axis_wordi cur_word;
        ap_uint<NUM_PORTS> mask;
        bool need_enqueue = false;
        switch (digest_states[sp]) {
            case IDLE:
                if (!IDLE_meta_valid[sp] && !meta_after_hash[sp].empty()) {
                    IDLE_meta_valid[sp] = 1;
                    meta_after_hash[sp].read(IDLE_meta[sp]);
                    printf("received meta from src port = %d\n", sp);
                } 
                if (!IDLE_data_valid[sp] && !data_after_rx[sp].empty()) {
                    IDLE_data_valid[sp] = 1;
                    data_after_rx[sp].read(IDLE_data[sp]);
                    printf("received data from src port = %d\n", sp);
                }
                if (IDLE_meta_valid[sp] && IDLE_data_valid[sp]) {
                        need_enqueue = true;
                        cur_meta = IDLE_meta[sp];
                        cur_word = IDLE_data[sp];
                        IDLE_data_valid[sp] = false;
                        IDLE_meta_valid[sp] = false;
                        if (cur_meta.broadcast) {
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_BROADCAST;
                            mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                        } else {
                            digest_dp[sp] = cur_meta.dst_port;
                            digest_states[sp] = cur_word.last ? IDLE : PROCESSING_UNICAST;
                            mask = ((ap_uint<NUM_PORTS>)1 << digest_dp[sp]);
                        }
                    }
                    break;
                case PROCESSING_UNICAST:
                    if (!data_after_rx[sp].empty()) {
                        need_enqueue = true;
                        data_after_rx[sp].read(cur_word);
                        if (cur_word.last) digest_states[sp] = IDLE;
                        mask = ((ap_uint<NUM_PORTS>)1 << digest_dp[sp]);
                    }
                    break;
                case PROCESSING_BROADCAST:
                    if (!data_after_rx[sp].empty()) {
                        need_enqueue = true;
                        data_after_rx[sp].read(cur_word);
                        if (cur_word.last) digest_states[sp] = IDLE;
                        mask = ~((ap_uint<NUM_PORTS>)1 << sp);
                    }
                    break;
            }
        if (need_enqueue) enqueue_word(sp, mask, cur_word);
    }

    ap_uint<NUM_PORTS> voq_status[NUM_PORTS]; 
    #pragma HLS ARRAY_PARTITION variable=voq_status complete
    
    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        voq_status[sp] = 0;
        for (int dp = 0; dp < NUM_PORTS; dp++) {
            #pragma HLS UNROLL
            if (!utils::is_empty(voq_head[sp][dp], voq_tail[sp][dp])) {
                voq_status[sp][dp] = 1;
            }
        }
    }

    // request
    int input_request_to[NUM_PORTS]; // -1 if none
    ap_uint<NUM_PORTS> requests_received[NUM_PORTS]; // requests_received[dp] has bits for inputs
    #pragma HLS ARRAY_PARTITION variable=input_request_to complete
    #pragma HLS ARRAY_PARTITION variable=requests_received complete

    // Initialize masks
    for(int i=0; i<NUM_PORTS; i++) {
        #pragma HLS UNROLL 
        requests_received[i] = 0; 
    }

    for (int sp = 0; sp < NUM_PORTS; sp++) {
    #pragma HLS UNROLL
        // Use optimized bitwise selector
        int req_dp = rr_select(voq_status[sp], input_arb_ptr[sp]);
        input_request_to[sp] = req_dp;
        
        // Build the reverse mapping (Output perspective) for the next step
        if (req_dp != -1) {
            requests_received[req_dp][sp] = 1;
        }
    }

    // grant
    int output_grants[NUM_PORTS]; // -1 if none, else sp index
    #pragma HLS ARRAY_PARTITION variable=output_grants complete

    for (int dp = 0; dp < NUM_PORTS; dp++) {
    #pragma HLS UNROLL
        // Select input from those who requested this output
        output_grants[dp] = rr_select(requests_received[dp], output_arb_ptr[dp]);
    }

    // update arbiter pointers
    for (int i = 0; i < NUM_PORTS; i++) {
        #pragma HLS UNROLL
        // --- INPUT ARBITER UPDATE LOGIC ---
        // Conditions:
        // A. Matched & Empty -> Move pointer to match + 1
        // B. Matched & Not Empty -> Stick pointer to match
        // C. Request Failed -> Move pointer to request + 1
        // D. No Request -> Keep pointer
        
        int req = input_request_to[i];
        int next_ptr = input_arb_ptr[i]; // Default: keep
        
        if (req != -1) {
            int granted_sp = output_grants[req];
            bool is_granted = (granted_sp == i);
            
            if (is_granted) {
                // We matched. Check if queue became empty *after* this service.
                // NOTE: We need to perform the transfer logic to know if it becomes empty.
                // To keep logic concise, we calculate 'will_be_empty' based on current counters.
                int head = voq_head[i][req];
                int tail = voq_tail[i][req];
                // If head+1 == tail, it becomes empty
                // (utils::is_empty usually checks head==tail)
                bool becomes_empty = ((head + 1) == tail) || ((head + 1 - MAX_QUEUE_DEPTH) == tail); 
                
                if (becomes_empty) {
                    next_ptr = (req == NUM_PORTS - 1) ? 0 : req + 1;
                } else {
                    next_ptr = req; // Sticky
                }
            } else {
                // Failed request (Escape logic)
                next_ptr = (req == NUM_PORTS - 1) ? 0 : req + 1;
            }
        }
        
        input_arb_ptr[i] = next_ptr;

        // --- OUTPUT ARBITER UPDATE & TX LOGIC ---
        // (Iterate over DPs to handle TX)
    }

    // Separate loop for TX to ensure cleaner HLS scheduling of memory ports
    for (int dp = 0; dp < NUM_PORTS; dp++) {
        #pragma HLS UNROLL
        int sp = output_grants[dp];
        if (sp != -1) {
            output_arb_ptr[dp] = sp; // Grant pointer always sticks to winner

            // Transmit
            int head = voq_head[sp][dp];
            tx[dp].write(voq[sp][dp][head]);
            voq_head[sp][dp] = head + 1;
        }
    }
    
}