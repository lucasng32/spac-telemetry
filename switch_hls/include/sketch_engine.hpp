#pragma once
#include "common.hpp"

// Sketch Dimensions
// d (Depth): Number of hash functions/rows
// w (Width): Number of counters per row (must be power of 2 for efficiency)
constexpr int CMS_DEPTH = 4;
constexpr int CMS_WIDTH_BITS = 10; 
constexpr int CMS_WIDTH = (1 << CMS_WIDTH_BITS);

// LSQ Depth (m): Number of cycles to look back to break RAW dependencies
// Based on your PDF, 8 is usually safe for BRAM/URAM latencies
constexpr int CMS_LSQ_DEPTH = 8;

void count_min_sketch(
    meta_strm &meta_in,           // Input from rx_engine
    meta_strm &meta_out,          // Pass-through to hash_engine
    ap_uint<ADDR_LENGTH> q_key,   // AXI: Key to query
    ap_uint<32> &q_val,           // AXI: Frequency result
    ap_uint<1> reset_ctrl         // AXI: Reset signal
);