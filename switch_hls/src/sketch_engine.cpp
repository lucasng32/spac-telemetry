#include "sketch_engine.hpp"

// Lightweight hash function for HLS
ap_uint<CMS_WIDTH_BITS> cms_hash(ap_uint<ADDR_LENGTH> key, int seed) {
    #pragma HLS INLINE
    ap_uint<32> h = key ^ (seed * 0x1E35A7BD);
    return h.range(CMS_WIDTH_BITS-1, 0);
}

void count_min_sketch(
    meta_strm &meta_in,
    meta_strm &meta_out,
    ap_uint<ADDR_LENGTH> q_key,
    ap_uint<32> &q_val,
    ap_uint<1> reset_ctrl
) {
    // AXI-Lite Control Plane Interface
    #pragma HLS INTERFACE s_axilite port=q_key bundle=control
    #pragma HLS INTERFACE s_axilite port=q_val bundle=control
    #pragma HLS INTERFACE s_axilite port=reset_ctrl bundle=control
    #pragma HLS INTERFACE s_axilite port=return bundle=control

    // Internal Counter Tables
    static ap_uint<32> counters[CMS_DEPTH][CMS_WIDTH];
    #pragma HLS ARRAY_PARTITION variable=counters dim=1 complete
    #pragma HLS BIND_STORAGE variable=counters type=RAM_1P impl=BRAM

    // Load-Store Queue (LSQ) to handle memory dependencies
    static ap_uint<CMS_WIDTH_BITS> lsq_addr[CMS_DEPTH][CMS_LSQ_DEPTH];
    static ap_uint<32> lsq_weight[CMS_DEPTH][CMS_LSQ_DEPTH];
    #pragma HLS ARRAY_PARTITION variable=lsq_addr complete dim=0
    #pragma HLS ARRAY_PARTITION variable=lsq_weight complete dim=0

    if (reset_ctrl) {
        // Clear LSQ on reset
        for(int d=0; d<CMS_DEPTH; d++) {
            for(int i=0; i<CMS_LSQ_DEPTH; i++) {
                lsq_addr[d][i] = 0xFFFFFFFF; // Invalid address
                lsq_weight[d][i] = 0;
            }
        }
        return;
    }

    // --- PACKET PROCESSING PATH (Update) ---
    if (!meta_in.empty()) {
        metadata m = meta_in.read();
        meta_out.write(m); // Continue pipeline to hash_engine

        update_rows: for (int d = 0; d < CMS_DEPTH; d++) {
            #pragma HLS UNROLL
            ap_uint<CMS_WIDTH_BITS> idx = cms_hash(m.dst_addr, d);
            
            // 1. Read existing value from BRAM
            ap_uint<32> val = counters[d][idx];
            
            // 2. Scan LSQ for matches (Forward Weight Accumulation)
            ap_uint<32> accumulated_weight = 0;
            for (int i = 0; i < CMS_LSQ_DEPTH; i++) {
                if (lsq_addr[d][i] == idx) {
                    accumulated_weight += lsq_weight[d][i];
                }
            }

            // 3. Write updated value back
            counters[d][idx] = val + accumulated_weight + m.pkt_len;

            // 4. Update LSQ (Shift Register)
            for (int i = CMS_LSQ_DEPTH - 1; i > 0; i--) {
                lsq_addr[d][i] = lsq_addr[d][i-1];
                lsq_weight[d][i] = lsq_weight[d][i-1];
            }
            lsq_addr[d][0] = idx;
            lsq_weight[d][0] = m.pkt_len;
        }
    }

    // --- CONTROL PLANE PATH (Retrieve) ---
    // Return the minimum count across all hash rows (Standard CMS query)
    ap_uint<32> min_count = 0xFFFFFFFF;
    for (int d = 0; d < CMS_DEPTH; d++) {
        #pragma HLS UNROLL
        ap_uint<32> current_row_val = counters[d][cms_hash(q_key, d)];
        if (current_row_val < min_count) min_count = current_row_val;
    }
    q_val = min_count;
}