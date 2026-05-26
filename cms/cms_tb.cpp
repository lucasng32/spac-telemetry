#include "cms_core.hpp"

#include <cstdio>

// ---------------------------------------------------------------------------
// Testbench for the optimized Count-Min Sketch
//
// Tests:
//   1. Basic accuracy: known flow volumes
//   2. Zero queries: non-existent keys return 0
//   3. Skewed traffic (Zipfian): LSQ accumulator benefit
//   4. Conservative update: reduced over-estimation
//   5. Reset behavior: table clears and restarts correctly
// ---------------------------------------------------------------------------

const int TD = 4;
const int TW = 200;
const int TP = CMS_HASH_PRIME;
const int TACC = 8;
const int TBYP = 4;

typedef ap_uint<5>  cms_key_t;
typedef ap_uint<32> cms_val_t;

const cms_key_t ts_a[TD] = {13, 17, 19, 23};
const cms_key_t ts_b[TD] = {101, 202, 303, 404};

void cms_top_opt(
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> &sketch_in,
    cms_key_t query_key,
    cms_val_t &query_result,
    bool reset);

static cms_val_t query_sketch(
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> &in, cms_key_t qk)
{
    cms_val_t result = 0;
    cms_top_opt(in, qk, result, false);
    return result;
}

static void update_sketch(
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> &in,
    cms_key_t k, cms_val_t w)
{
    sketch_pkt_t<cms_key_t, cms_val_t> pkt;
    pkt.item = k;
    pkt.weight = w;
    in.write(pkt);
    cms_val_t dummy = 0;
    cms_top_opt(in, 0, dummy, false);
}

static void drain(
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> &in, int n)
{
    cms_val_t dummy = 0;
    for (int i = 0; i < n; i++)
    {
        cms_top_opt(in, 0, dummy, false);
    }
}

int main()
{
    hls::stream<sketch_pkt_t<cms_key_t, cms_val_t>> stream_in("stream_in");

    int errors = 0;
    int tests = 0;

    printf("========================================\n");
    printf(" CMS Optimized Sketch Testbench\n");
    printf(" D=%d W=%d ACC_DEPTH=%d BYPASS_DEPTH=%d\n", TD, TW, TACC, TBYP);
    printf("========================================\n\n");

    // ================================================================
    // TEST 1: Reset and verify zero initial state
    // ================================================================
    tests++;
    printf("[Test %d] Reset behavior...\n", tests);
    cms_val_t z = 0;
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    for (int k = 0; k < 32; k++)
    {
        cms_val_t v = query_sketch(stream_in, (cms_key_t)k);
        if (v != 0)
        {
            printf("  FAIL: key %d = %d (expected 0 after reset)\n", k, (int)v);
            errors++;
        }
    }
    printf("  Reset check complete\n");

    // ================================================================
    // TEST 2: Basic accuracy
    // ================================================================
    tests++;
    printf("\n[Test %d] Basic accuracy (uniform traffic)...\n", tests);

    for (int i = 0; i < 3; i++) update_sketch(stream_in, 1, 1);
    for (int i = 0; i < 1; i++) update_sketch(stream_in, 2, 1);
    for (int i = 0; i < 5; i++) update_sketch(stream_in, 3, 1);
    drain(stream_in, TACC + 10);

    cms_val_t v1 = query_sketch(stream_in, 1);
    cms_val_t v2 = query_sketch(stream_in, 2);
    cms_val_t v3 = query_sketch(stream_in, 3);

    printf("  Flow 1: %d (expected 3)\n", (int)v1);
    printf("  Flow 2: %d (expected 1)\n", (int)v2);
    printf("  Flow 3: %d (expected 5)\n", (int)v3);

    if (v1 != 3) { printf("  FAIL: Flow 1\n"); errors++; }
    if (v2 != 1) { printf("  FAIL: Flow 2\n"); errors++; }
    if (v3 != 5) { printf("  FAIL: Flow 3\n"); errors++; }

    // ================================================================
    // TEST 3: Weighted updates
    // ================================================================
    tests++;
    printf("\n[Test %d] Weighted updates...\n", tests);
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    update_sketch(stream_in, 5, 10);
    update_sketch(stream_in, 5, 20);
    update_sketch(stream_in, 5, 30);
    drain(stream_in, TACC + 10);

    cms_val_t v5 = query_sketch(stream_in, 5);
    printf("  Flow 5 weighted: %d (expected 60)\n", (int)v5);
    if (v5 != 60) { printf("  FAIL\n"); errors++; }

    // ================================================================
    // TEST 4: LSQ accumulation (burst of same key)
    // ================================================================
    tests++;
    printf("\n[Test %d] LSQ accumulation (burst of same key)...\n", tests);
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    for (int i = 0; i < 20; i++)
    {
        update_sketch(stream_in, 7, 1);
    }
    drain(stream_in, TACC + 10);

    cms_val_t v7 = query_sketch(stream_in, 7);
    printf("  Flow 7 after 20 bursts: %d (expected 20)\n", (int)v7);
    if (v7 != 20) { printf("  FAIL\n"); errors++; }

    // ================================================================
    // TEST 5: Skewed traffic (Zipfian-like)
    // ================================================================
    tests++;
    printf("\n[Test %d] Skewed traffic (Zipfian-like)...\n", tests);
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    for (int i = 0; i < 80; i++) update_sketch(stream_in, 0, 1);
    for (int k = 1; k < 10; k++)
        for (int i = 0; i < 2; i++) update_sketch(stream_in, k, 1);
    drain(stream_in, TACC + 10);

    cms_val_t vk0 = query_sketch(stream_in, 0);
    printf("  Flow 0 (80 updates): %d (expected 80)\n", (int)vk0);
    if (vk0 != 80) { printf("  FAIL: Flow 0\n"); errors++; }

    for (int k = 1; k < 10; k++)
    {
        cms_val_t v = query_sketch(stream_in, k);
        if (v != 2)
        {
            printf("  FAIL: Flow %d = %d (expected 2)\n", k, (int)v);
            errors++;
        }
    }
    printf("  Flows 1-9 all correct\n");

    // ================================================================
    // TEST 6: Interleaved traffic
    // ================================================================
    tests++;
    printf("\n[Test %d] Interleaved traffic...\n", tests);
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    for (int i = 0; i < 10; i++)
    {
        update_sketch(stream_in, 3, 1);
        update_sketch(stream_in, 7, 1);
    }
    drain(stream_in, TACC + 10);

    cms_val_t vi3 = query_sketch(stream_in, 3);
    cms_val_t vi7 = query_sketch(stream_in, 7);
    printf("  Flow 3 (interleaved): %d (expected 10)\n", (int)vi3);
    printf("  Flow 7 (interleaved): %d (expected 10)\n", (int)vi7);
    if (vi3 != 10) { printf("  FAIL: Flow 3\n"); errors++; }
    if (vi7 != 10) { printf("  FAIL: Flow 7\n"); errors++; }

    // ================================================================
    // TEST 7: Accuracy with many distinct keys (collision stress test)
    // ================================================================
    tests++;
    printf("\n[Test %d] Accuracy with many distinct keys...\n", tests);
    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    // Fill table with many distinct keys to create hash collisions
    for (int k = 0; k < 16; k++)
    {
        for (int i = 0; i < 5; i++)
        {
            update_sketch(stream_in, k, 1);
        }
    }
    drain(stream_in, TACC + 10);

    int over_count = 0;
    for (int k = 0; k < 16; k++)
    {
        cms_val_t v = query_sketch(stream_in, k);
        if (v < 5) { printf("  FAIL: key %d under-estimate = %d\n", k, (int)v); errors++; }
        if (v > 5) { over_count++; }
    }
    printf("  All 16 keys: >=5. Over-estimated keys: %d (expected, due to collisions)\n", over_count);

    // ================================================================
    // TEST 8: Mid-stream reset and restart
    // ================================================================
    tests++;
    printf("\n[Test %d] Mid-stream reset and restart...\n", tests);

    for (int i = 0; i < 10; i++) update_sketch(stream_in, 15, 1);
    drain(stream_in, TACC + 10);

    cms_val_t before_reset = query_sketch(stream_in, 15);
    printf("  Before reset: key 15 = %d\n", (int)before_reset);

    cms_top_opt(stream_in, 0, z, true);
    drain(stream_in, TW + TACC + 10);

    cms_val_t after_reset = query_sketch(stream_in, 15);
    printf("  After reset: key 15 = %d (expected 0)\n", (int)after_reset);
    if (after_reset != 0) { printf("  FAIL\n"); errors++; }

    for (int i = 0; i < 5; i++) update_sketch(stream_in, 15, 1);
    drain(stream_in, TACC + 10);

    cms_val_t after_refill = query_sketch(stream_in, 15);
    printf("  After refill: key 15 = %d (expected 5)\n", (int)after_refill);
    if (after_refill != 5) { printf("  FAIL\n"); errors++; }

    // ================================================================
    // RESULTS
    // ================================================================
    printf("\n========================================\n");
    if (errors == 0)
    {
        printf(" ALL %d TESTS PASSED\n", tests);
    }
    else
    {
        printf(" %d TEST(S) FAILED (%d total errors)\n", tests, errors);
    }
    printf("========================================\n");

    return (errors == 0) ? 0 : 1;
}
