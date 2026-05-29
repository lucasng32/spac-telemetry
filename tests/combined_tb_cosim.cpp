#include "switch_top.hpp"
#include "packet.hpp"
#include "common.hpp"
#include <cstdio>

static axis_word make_header(spac_key_t src, spac_key_t dst, spac_flow_id_t fid, int words) {
    axis_word w; w.data = 0;
    set_src_key(w.data, src); set_dst_key(w.data, dst);
    set_flow_id(w.data, fid); set_len(w.data, words);
    w.last = (words == 1) ? 1 : 0;
    return w;
}
static axis_word make_payload(bool last) {
    axis_word w; w.data = 0xdeadbeef; w.last = last ? 1 : 0;
    return w;
}
static void inject(axis_strm (&rx)[NUM_PORTS], unsigned p, spac_key_t src,
                   spac_key_t dst, spac_flow_id_t fid, int total_words) {
    if (total_words <= 0) total_words = 1;
    rx[p].write(make_header(src, dst, fid, total_words));
    for (int i = 1; i < total_words; ++i)
        rx[p].write(make_payload(i == total_words - 1));
}
static void drain_tx(axis_strm (&tx)[NUM_PORTS]) {
    for (unsigned p = 0; p < NUM_PORTS; ++p)
        while (!tx[p].empty()) tx[p].read();
}

int main()
{
    axis_strm rx[NUM_PORTS]; axis_strm tx[NUM_PORTS];
    ap_uint<32> q_val = 0;
#pragma HLS STREAM variable = rx depth = 128
#pragma HLS STREAM variable = tx depth = 128

    int errors = 0;
    ap_uint<1> rst = 1;

    printf("=== Reset ===\n");
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, true, rst);
    rst = 0;
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    printf("=== Test 1: Flooding ===\n");
    inject(rx, 1, 0x1, 0x2, 0, 1);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);
    for (unsigned p = 0; p < NUM_PORTS; ++p) {
        if (p != 1 && tx[p].size() != 1) {
            printf("  FAIL: port %d got %d\n", p, (int)tx[p].size()); errors++;
        }
    }
    drain_tx(tx);
    if (errors == 0) printf("  PASS\n");

    printf("=== Test 2: Unicast ===\n");
    inject(rx, 2, 0x2, 0x1, 0, 1);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);
    if (tx[1].size() != 1) { printf("  FAIL\n"); errors++; }
    drain_tx(tx);
    if (errors == 0) printf("  PASS\n");

    printf("=== Test 3: Multi-beat ===\n");
    inject(rx, 2, 0x2, 0x1, 0, 4);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);
    int got = (int)tx[1].size();
    if (got != 4) { printf("  FAIL: got %d (expected 4)\n", got); errors++; }
    drain_tx(tx);
    if (errors == 0) printf("  PASS (%d beats)\n", got);

    printf("=== Test 4: Consecutive Ordering ===\n");
    inject(rx, 2, 0x2, 0x1, 1, 3);
    inject(rx, 2, 0x2, 0x1, 1, 2);
    for (int i = 0; i < 96; i++) switch_top(rx, tx, 0, q_val, false, rst);
    axis_word tmp; int a_words = 0, b_words = 0;
    while (!tx[1].empty() && a_words < 3) { tx[1].read(tmp); a_words++; }
    while (!tx[1].empty()) { tx[1].read(tmp); b_words++; }
    if (a_words != 3 || b_words != 2) { printf("  FAIL: A=%d B=%d\n", a_words, b_words); errors++; }
    if (errors == 0) printf("  PASS\n");

    printf("=== Test 5: Broadcast ===\n");
    inject(rx, 0, 0x0, 0x7, 0, 3);
    for (int i = 0; i < 96; i++) switch_top(rx, tx, 0, q_val, false, rst);
    for (unsigned p = 1; p < NUM_PORTS; ++p) {
        if (tx[p].size() != 3) { printf("  FAIL: port %d got %d\n", p, (int)tx[p].size()); errors++; }
    }
    drain_tx(tx);
    if (errors == 0) printf("  PASS\n");

    printf("\n========================================\n");
    if (errors == 0) {
        printf(">>> ALL TESTS PASSED <<<\n");
        return 0;
    } else {
        printf(">>> FAILED with %d errors <<<\n", errors);
        return 1;
    }
}
