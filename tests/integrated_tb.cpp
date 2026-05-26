#include "switch_top.hpp"
#include "packet.hpp"
#include "common.hpp"
#include <cstdio>
#include <cstring>
#include <map>

// Create a header beat for a packet of `words` total beats.
static axis_word make_header_total(spac_key_t src, spac_key_t dst, spac_flow_id_t fid, int words) {
    axis_word w;
    w.data = 0;
    set_src_key(w.data, src);
    set_dst_key(w.data, dst);
    set_flow_id(w.data, fid);
    // Payload length is total words including header
    set_len(w.data, words);
    w.last = (words == 1) ? 1 : 0;
    return w;
}

// Create a payload beat.
static axis_word make_payload_beat(bool last) {
    axis_word w;
    w.data = 0xdeadbeef;
    w.last = last ? 1 : 0;
    return w;
}

static void inject_packet(axis_strm (&rx)[NUM_PORTS], unsigned p, spac_key_t src, spac_key_t dst, spac_flow_id_t fid, int total_words) {
    if (total_words <= 0) total_words = 1;
    axis_word hdr = make_header_total(src, dst, fid, total_words);
    rx[p].write(hdr);
    for (int i = 1; i < total_words; ++i) {
        bool last = (i == total_words - 1);
        rx[p].write(make_payload_beat(last));
    }
}

int main() {
    axis_strm rx[NUM_PORTS];
    axis_strm tx[NUM_PORTS];
#pragma HLS STREAM variable = rx depth = 128
#pragma HLS STREAM variable = tx depth = 128

    ap_uint<32> q_key = 0;
    ap_uint<32> q_val = 0;
    ap_uint<1> reset_ctrl = 1;

    // Reset EVERYTHING
    printf("=== System Reset ===\n");
    for (int i=0; i<128; i++) {
        switch_top(rx, tx, 0, q_val, true, 1);
    }
    reset_ctrl = 0;
    for (int i=0; i<1024; i++) {
        switch_top(rx, tx, 0, q_val, false, 0);
    }

    printf("=== Test 1: Injecting Traffic ===\n");
    // Interleave injection and execution to allow DATAFLOW to move data
    
    // Flow ID 5: 3 packets (4, 2, 6 words = 12 total beats)
    inject_packet(rx, 0, 0x1, 0x2, 5, 4);
    for(int i=0; i<50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    
    inject_packet(rx, 1, 0x3, 0x4, 5, 2);
    for(int i=0; i<50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    
    inject_packet(rx, 2, 0x5, 0x6, 5, 6);
    for(int i=0; i<50; i++) switch_top(rx, tx, 0, q_val, false, 0);

    // Flow ID 7: 2 packets (1, 3 words = 4 total beats)
    inject_packet(rx, 0, 0x1, 0x3, 7, 1);
    for(int i=0; i<50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    
    inject_packet(rx, 1, 0x7, 0x8, 7, 3);
    for(int i=0; i<50; i++) switch_top(rx, tx, 0, q_val, false, 0);

    // Final flush
    for (int i=0; i<1000; i++) {
        switch_top(rx, tx, 0, q_val, false, 0);
        // Drain TX
        for (int p = 0; p < NUM_PORTS; ++p) {
            while (!tx[p].empty()) tx[p].read();
        }
    }

    printf("=== Test 2: Querying CMS (Frequency) ===\n");
    int errors = 0;
    
    q_key = 5;
    for (int i=0; i<10; i++) switch_top(rx, tx, q_key, q_val, false, 0);
    printf("Flow ID 5 Volume: %d\n", (int)q_val);
    if (q_val != 12) {
        printf("ERROR: Expected 12, got %d\n", (int)q_val);
        errors++;
    }

    q_key = 7;
    for (int i=0; i<10; i++) switch_top(rx, tx, q_key, q_val, false, 0);
    printf("Flow ID 7 Volume: %d\n", (int)q_val);
    if (q_val != 4) {
        printf("ERROR: Expected 4, got %d\n", (int)q_val);
        errors++;
    }

    printf("=== Test 3: Querying HLL (Cardinality) ===\n");
    int non_zero_buckets = 0;
    for (int i = 0; i < 64; i++) { 
        q_key = (1U << 31) | i; 
        for (int j=0; j<10; j++) switch_top(rx, tx, q_key, q_val, false, 0);
        if (q_val > 0) non_zero_buckets++;
    }
    printf("Non-zero HLL buckets checked (out of 64): %d\n", non_zero_buckets);
    if (non_zero_buckets == 0) {
        printf("ERROR: HLL did not record any unique IPs\n");
        errors++;
    }

    if (errors == 0) {
        printf("\n>>> INTEGRATED TESTS PASSED <<<\n");
        return 0;
    } else {
        printf("\n>>> INTEGRATED TESTS FAILED with %d errors <<<\n", errors);
        return 1;
    }
}
