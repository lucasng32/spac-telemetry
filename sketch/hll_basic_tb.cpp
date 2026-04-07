#include <iostream>
#include <unordered_set>
#include <vector>
#include <cmath>
#include <random>

#define BUILD_HLL

#include "common.hpp"
#include "packet.hpp"

using sketch_key_t = spac_key_t;
using sketch_val_t = ap_uint<8>;
const int HLL_INDEX_BITS = 6; // 64 buckets
const int NUM_BUCKETS = 1 << HLL_INDEX_BITS;

void sketch_top(
    meta_strm &switch_meta_in,
    meta_strm &switch_meta_out,
    ap_uint<32> cpu_query_arg,
    sketch_val_t &cpu_query_res,
    bool cpu_reset);

int main()
{
    meta_strm rx_meta("rx_meta");
    meta_strm tx_meta("tx_meta");
    ap_uint<32> q_arg = 0;
    sketch_val_t q_res = 0;

    // reset
    for (int i = 0; i < NUM_BUCKETS; i++) {
        q_arg = i;
        sketch_top(rx_meta, tx_meta, q_arg, q_res, true);
    }

    // inject data stream
    const int TOTAL_PACKETS = 100;
    const int UNIQUE_IPS = 10;

    std::unordered_set<uint32_t> exact_unique_ips;
    std::default_random_engine gen(42);
    std::uniform_int_distribution<uint32_t> ip_dist(1, UNIQUE_IPS);

    std::cout << "Injecting " << TOTAL_PACKETS << " packets..." << std::endl;

    for (int i = 0; i < TOTAL_PACKETS; i++)
    {
        uint32_t src_ip = ip_dist(gen);
        exact_unique_ips.insert(src_ip);

        metadata pkt(src_ip, 0, 0, 0, 0, 1, 64);
        rx_meta.write(pkt);

        sketch_top(rx_meta, tx_meta, q_arg, q_res, false);
        while (!tx_meta.empty()) {
            tx_meta.read(); 
        }
    }

    // flush pipeline
    for (int i = 0; i < NUM_BUCKETS; i++) {
        sketch_top(rx_meta, tx_meta, q_arg, q_res, false);
    }

    // Query hardware buckets

    double harmonic_sum = 0.0;
    int empty_buckets = 0;

    for (int i = 0; i < NUM_BUCKETS; i++)
    {
        q_arg = i;
        sketch_top(rx_meta, tx_meta, q_arg, q_res, false);

        uint8_t bucket_val = q_res;

        if (bucket_val == 0)
        {
            empty_buckets++;
        }

        // Accumulate 2^(-M[j]) for the harmonic mean
        harmonic_sum += std::pow(2.0, -bucket_val);
    }

    // Calculate Final Cardinality
    double m = NUM_BUCKETS;
    // Calculate alpha_m for p >= 12 [cite: 103]
    double alpha_m = 0.7213 / (1.0 + 1.079 / m);

    // Raw Estimate: E = alpha_m * m^2 * (sum 2^-M[j])^-1
    double raw_estimate = alpha_m * (m * m) / harmonic_sum;
    double final_estimate = raw_estimate;

    // Small range correction (Linear Counting)
    if (raw_estimate <= 2.5 * m)
    {
        if (empty_buckets != 0)
        {
            final_estimate = m * std::log(m / empty_buckets);
        }
    }

    // Print Report

    double error_percent = std::abs(final_estimate - exact_unique_ips.size()) / (double)exact_unique_ips.size() * 100.0;

    std::cout << "Total Packets Injected : " << TOTAL_PACKETS << std::endl;
    std::cout << "Exact Unique IPs       : " << exact_unique_ips.size() << std::endl;
    std::cout << "Hardware HLL Estimate  : " << (int)final_estimate << std::endl;
    std::cout << "Estimation Error       : " << error_percent << "%" << std::endl;

    return 0;
}