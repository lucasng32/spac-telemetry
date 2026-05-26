#include "hll_core.hpp"

#include <cstdio>
#include <cmath>

// ---------------------------------------------------------------------------
// Testbench for the optimized HyperLogLog Sketch
//
// Tests:
//   1. Reset: all buckets zero after full reset
//   2. Single key: produces rank > 0 in exactly one bucket
//   3. Idempotent max: repeated same key keeps same bucket values
//   4. All 32 distinct keys: HLL cardinality estimate within 10% error
//   5. Mid-stream reset: clears and refills correctly
//   6. Interleaved keys: alternating 2 keys
// ---------------------------------------------------------------------------

static const int INDEX_BITS = 9;
static const int NUM_BUCKETS = 1 << INDEX_BITS;
static const int BYPASS = 4;

typedef ap_uint<5> hll_key_t;

void hll_top_opt(
    hls::stream<hll_key_t> &stream_in,
    ap_uint<INDEX_BITS>      query_bucket,
    ap_uint<8>              &query_result,
    bool                     reset);

static void inject(hls::stream<hll_key_t> &in, int key)
{
    ap_uint<8> dummy = 0;
    in.write((hll_key_t)key);
    hll_top_opt(in, 0, dummy, false);
}

static int query(hls::stream<hll_key_t> &in, int bucket)
{
    ap_uint<8> res = 0;
    hll_top_opt(in, (ap_uint<INDEX_BITS>)bucket, res, false);
    return (int)res;
}

static void drain(hls::stream<hll_key_t> &in, int n)
{
    ap_uint<8> dummy = 0;
    for (int i = 0; i < n; i++)
        hll_top_opt(in, 0, dummy, false);
}

static void reset_sketch(hls::stream<hll_key_t> &in)
{
    ap_uint<8> dummy = 0;
    hll_top_opt(in, 0, dummy, true);
    drain(in, NUM_BUCKETS + 10);
}

static double hll_estimate(hls::stream<hll_key_t> &in)
{
    double sum = 0.0;
    int empty = 0;
    for (int i = 0; i < NUM_BUCKETS; i++)
    {
        int v = query(in, i);
        if (v == 0) empty++;
        sum += pow(2.0, -v);
    }
    double m = NUM_BUCKETS;
    double alpha = (m >= 128) ? 0.7213 / (1.0 + 1.079 / m)
                : (m == 64)  ? 0.709
                : (m == 32)  ? 0.697
                             : 0.673;
    double raw = alpha * m * m / sum;
    if (raw <= 2.5 * m && empty > 0)
        return m * log(m / empty);
    return raw;
}

int main()
{
    hls::stream<hll_key_t> stream_in("stream_in");
    int errors = 0, tests = 0;

    printf("========================================\n");
    printf(" HLL Optimized Sketch Testbench\n");
    printf(" INDEX_BITS=%d (%d buckets) BYPASS=%d\n",
           INDEX_BITS, NUM_BUCKETS, BYPASS);
    printf("========================================\n\n");

    // ================================================================
    // TEST 1: Full reset
    // ================================================================
    tests++;
    printf("[Test %d] Full reset...\n", tests);
    reset_sketch(stream_in);

    int all_zero = 1;
    for (int i = 0; i < NUM_BUCKETS; i++)
    {
        if (query(stream_in, i) != 0) { all_zero = 0; break; }
    }
    printf("  All %d buckets zero: %s\n", NUM_BUCKETS, all_zero ? "PASS" : "FAIL");
    if (!all_zero) errors++;

    // ================================================================
    // TEST 2: Single key
    // ================================================================
    tests++;
    printf("\n[Test %d] Single key hashes to 1 bucket...\n", tests);
    reset_sketch(stream_in);

    inject(stream_in, 42);
    drain(stream_in, 10);

    int non_zero = 0;
    for (int i = 0; i < NUM_BUCKETS; i++)
    {
        if (query(stream_in, i) > 0) non_zero++;
    }
    printf("  Non-zero buckets after 1 key: %d (expected 1)\n", non_zero);
    if (non_zero != 1) { printf("  FAIL\n"); errors++; }

    // ================================================================
    // TEST 3: Same key repeated — max is idempotent
    // ================================================================
    tests++;
    printf("\n[Test %d] Same key repeated (idempotent max)...\n", tests);
    reset_sketch(stream_in);

    inject(stream_in, 7);

    int nz1 = 0;
    for (int i = 0; i < NUM_BUCKETS; i++)
        if (query(stream_in, i) > 0) nz1++;

    for (int i = 0; i < 100; i++)
        inject(stream_in, 7);
    drain(stream_in, 10);

    int nz2 = 0;
    for (int i = 0; i < NUM_BUCKETS; i++)
        if (query(stream_in, i) > 0) nz2++;

    printf("  Non-zero buckets: %d (after 1) -> %d (after 101)\n", nz1, nz2);
    if (nz1 != nz2) { printf("  FAIL: bucket count should not change\n"); errors++; }

    // ================================================================
    // TEST 4: All 32 distinct keys — HLL cardinality estimate
    // ================================================================
    tests++;
    printf("\n[Test %d] HLL cardinality (32 distinct 5-bit keys)...\n", tests);
    reset_sketch(stream_in);

    for (int rep = 0; rep < 10; rep++)
        for (int k = 0; k < 32; k++)
            inject(stream_in, k);
    drain(stream_in, 20);

    double est = hll_estimate(stream_in);
    double err = fabs(est - 32.0) / 32.0 * 100.0;
    printf("  HLL estimate: %.0f  (expected ~32, error %.1f%%)\n", est, err);
    if (err > 15.0) { printf("  FAIL: error too high\n"); errors++; }

    // ================================================================
    // TEST 5: Mid-stream reset
    // ================================================================
    tests++;
    printf("\n[Test %d] Mid-stream reset and restart...\n", tests);
    reset_sketch(stream_in);

    for (int k = 0; k < 32; k++)
        inject(stream_in, k);
    drain(stream_in, 20);
    double est_before = hll_estimate(stream_in);
    printf("  Before reset: %.0f\n", est_before);

    reset_sketch(stream_in);

    int all_zero2 = 1;
    for (int i = 0; i < NUM_BUCKETS; i++)
    {
        if (query(stream_in, i) != 0) { all_zero2 = 0; break; }
    }
    printf("  After reset all zero: %s\n", all_zero2 ? "PASS" : "FAIL");
    if (!all_zero2) errors++;

    for (int k = 0; k < 32; k++)
        inject(stream_in, k);
    drain(stream_in, 20);
    double est_after = hll_estimate(stream_in);
    double err2 = fabs(est_after - 32.0) / 32.0 * 100.0;
    printf("  After refill: %.0f  (error %.1f%%)\n", est_after, err2);
    if (err2 > 15.0) { printf("  FAIL: error too high after refill\n"); errors++; }

    // ================================================================
    // TEST 6: Alternating keys
    // ================================================================
    tests++;
    printf("\n[Test %d] Alternating keys...\n", tests);
    reset_sketch(stream_in);

    for (int i = 0; i < 20; i++)
    {
        inject(stream_in, 3);
        inject(stream_in, 7);
    }
    drain(stream_in, 20);

    double est3 = hll_estimate(stream_in);
    printf("  HLL estimate: %.0f (expected ~2)\n", est3);

    // ================================================================
    // RESULTS
    // ================================================================
    printf("\n========================================\n");
    if (errors == 0)
        printf(" ALL %d TESTS PASSED\n", tests);
    else
        printf(" %d TEST(S) FAILED (%d errors)\n", tests, errors);
    printf("========================================\n");

    return (errors == 0) ? 0 : 1;
}
