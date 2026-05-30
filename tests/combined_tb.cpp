#include "switch_top.hpp"
#include "packet.hpp"
#include "common.hpp"
#include <cstdio>

// =========================================================================
// Packet inject helpers (from integrated_tb)
// =========================================================================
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

// =========================================================================
// Stream helpers
// =========================================================================
static void drain_tx(axis_strm (&tx)[NUM_PORTS]) {
    for (unsigned p = 0; p < NUM_PORTS; ++p)
        while (!tx[p].empty()) tx[p].read();
}

static ap_uint<32> read_query_val(hls::stream<ap_uint<32>> &qv) {
    ap_uint<32> v = 0;
    while (!qv.empty()) qv.read(v);
    return v;
}

// =========================================================================
int main()
{
    axis_strm rx[NUM_PORTS]; axis_strm tx[NUM_PORTS];
    hls::stream<ap_uint<32>> q_val("q_val");
#pragma HLS STREAM variable = rx depth = 128
#pragma HLS STREAM variable = tx depth = 128
#pragma HLS STREAM variable = q_val depth = 4096

    int errors = 0;
    ap_uint<1> rst = 1;

    // =====================================================================
    // RESET
    // =====================================================================
    printf("=== Reset ===\n");
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, true, rst);
    rst = 0;
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    // =====================================================================
    // SCHEDULING TEST 1 — Flooding
    // =====================================================================
    printf("=== Test 1: Flooding ===\n");
    inject(rx, 1, 0x1, 0x2, 0, 1);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    for (unsigned p = 0; p < NUM_PORTS; ++p) {
        if (p != 1 && tx[p].size() != 1) {
            printf("  FAIL: port %d got %d packets (expected 1)\n", p, (int)tx[p].size());
            errors++;
        }
        while (!tx[p].empty()) tx[p].read();
    }
    if (errors == 0) printf("  PASS\n");

    // =====================================================================
    // SCHEDULING TEST 2 — Learning + Unicast
    // =====================================================================
    printf("=== Test 2: Learning & Unicast ===\n");
    inject(rx, 2, 0x2, 0x1, 0, 1);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    for (unsigned p = 0; p < NUM_PORTS; ++p) {
        if (p == 1 && tx[p].size() != 1) {
            printf("  FAIL: port %d got %d packets (expected 1)\n", p, (int)tx[p].size());
            errors++;
        } else if (p != 1 && tx[p].size() != 0) {
            printf("  FAIL: port %d got %d packets (expected 0)\n", p, (int)tx[p].size());
            errors++;
        }
        while (!tx[p].empty()) tx[p].read();
    }
    if (errors == 0) printf("  PASS\n");

    // =====================================================================
    // SCHEDULING TEST 3 — Multi-beat packet
    // =====================================================================
    printf("=== Test 3: Multi-beat ===\n");
    inject(rx, 2, 0x2, 0x1, 0, 4);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    int got = (int)tx[1].size();
    if (got != 4) {
        printf("  FAIL: got %d beats (expected 4)\n", got);
        errors++;
    }
    while (!tx[1].empty()) tx[1].read();
    if (errors == 0) printf("  PASS (%d beats)\n", got);

    // =====================================================================
    // SCHEDULING TEST 4 — Two-packet ordering
    // =====================================================================
    printf("=== Test 4: Consecutive Ordering ===\n");
    inject(rx, 2, 0x2, 0x1, 1, 3);
    inject(rx, 2, 0x2, 0x1, 1, 2);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    axis_word tmp;
    int a_words = 0, b_words = 0;
    while (!tx[1].empty() && a_words < 3) { tx[1].read(tmp); a_words++; }
    while (!tx[1].empty()) { tx[1].read(tmp); b_words++; }

    if (a_words != 3 || b_words != 2) {
        printf("  FAIL: A=%d beats B=%d beats (expected 3+2)\n", a_words, b_words);
        errors++;
    }
    if (errors == 0) printf("  PASS\n");

    // =====================================================================
    // SCHEDULING TEST 5 — Broadcast
    // =====================================================================
    printf("=== Test 5: Broadcast ===\n");
    inject(rx, 0, 0x0, 0x7, 0, 3);
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, false, rst);

    for (unsigned p = 1; p < NUM_PORTS; ++p) {
        if (tx[p].size() != 3) {
            printf("  FAIL: port %d got %d (expected 3)\n", p, (int)tx[p].size());
            errors++;
        }
        while (!tx[p].empty()) tx[p].read();
    }
    if (errors == 0) printf("  PASS\n");

    // =====================================================================
    // RESET + STABILIZE again for telemetry tests
    // =====================================================================
    printf("=== Telemetry Setup ===\n");
    for (int i = 0; i < 128; i++) switch_top(rx, tx, 0, q_val, true, 1);
    for (int i = 0; i < 1024; i++) switch_top(rx, tx, 0, q_val, false, 0);
    drain_tx(tx);

    // =====================================================================
    // Inject traffic for CMS/HLL testing
    // =====================================================================
    printf("=== Injecting Traffic ===\n");
    inject(rx, 0, 0x1, 0x2, 5, 4);
    for (int i = 0; i < 50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    inject(rx, 1, 0x3, 0x4, 5, 2);
    for (int i = 0; i < 50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    inject(rx, 2, 0x5, 0x6, 5, 6);
    for (int i = 0; i < 50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    inject(rx, 0, 0x1, 0x3, 7, 1);
    for (int i = 0; i < 50; i++) switch_top(rx, tx, 0, q_val, false, 0);
    inject(rx, 1, 0x7, 0x8, 7, 3);
    for (int i = 0; i < 50; i++) switch_top(rx, tx, 0, q_val, false, 0);

    // Flush + drain TX
    for (int i = 0; i < 1000; i++) switch_top(rx, tx, 0, q_val, false, 0);
    drain_tx(tx);

    // =====================================================================
    // TELEMETRY TEST 1 — CMS query
    // =====================================================================
    printf("=== Test 6: CMS Query ===\n");

    for (int i = 0; i < 10; i++) switch_top(rx, tx, 5, q_val, false, 0);
    ap_uint<32> qv5 = read_query_val(q_val);
    printf("  Flow ID 5 Volume: %d\n", (int)qv5);
    if (qv5 != 12) { printf("  FAIL: expected 12\n"); errors++; }
    else printf("  PASS\n");

    for (int i = 0; i < 10; i++) switch_top(rx, tx, 7, q_val, false, 0);
    ap_uint<32> qv7 = read_query_val(q_val);
    printf("  Flow ID 7 Volume: %d\n", (int)qv7);
    if (qv7 != 4) { printf("  FAIL: expected 4\n"); errors++; }
    else printf("  PASS\n");

    // =====================================================================
    // TELEMETRY TEST 2 — HLL cardinality
    // =====================================================================
    printf("=== Test 7: HLL Cardinality ===\n");
    int non_zero = 0;
    for (int i = 0; i < 64; i++) {
        ap_uint<32> hll_key = (1U << 31) | i;
        for (int j = 0; j < 10; j++) switch_top(rx, tx, hll_key, q_val, false, 0);
        ap_uint<32> qv = read_query_val(q_val);
        if (qv > 0) non_zero++;
    }
    printf("  Non-zero HLL buckets (out of 64): %d\n", non_zero);
    if (non_zero == 0) { printf("  FAIL: HLL recorded no unique IPs\n"); errors++; }
    else printf("  PASS\n");

    // =====================================================================
    printf("\n========================================\n");
    if (errors == 0) {
        printf(">>> ALL TESTS PASSED <<<\n");
        return 0;
    } else {
        printf(">>> FAILED with %d errors <<<\n", errors);
        return 1;
    }
}


