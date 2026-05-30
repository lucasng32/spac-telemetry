#pragma once
#include "common.hpp"

// Top layer function, entry point
void switch_top(
    axis_strm rx[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<32> telemetry_query_key,
    hls::stream<ap_uint<32>> &telemetry_query_val,
    bool telemetry_reset,
    ap_uint<1> reset_ctrl
);

