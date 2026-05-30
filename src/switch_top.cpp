#include "switch_top.hpp"
#include "common.hpp"
#include "rx_engine.hpp"
#include "hash_engine.hpp"
#include "scheduler.hpp"
#ifdef SPAC_ENABLE_TELEMETRY
#include "telemetry_opt.hpp"
#endif

void rx_wrapper(
    axis_strm rx[NUM_PORTS],
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm meta_after_rx[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS PIPELINE II = 1
#pragma HLS INLINE off
    for (int sp = 0; sp < NUM_PORTS; sp++)
    {
#pragma HLS UNROLL
        rx_engine(sp, rx[sp], data_after_rx[sp], meta_after_rx[sp], reset_ctrl);
    }
}

void hash_wrapper(
    meta_strm meta_input[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS PIPELINE II=1
#pragma HLS INLINE off
    if (HASH_MODULE_TYPE == HashModuleType::MultiBankHash)
        multi_bank_hash(meta_input, meta_after_hash, reset_ctrl);
    else
        full_lookup_table(meta_input, meta_after_hash, reset_ctrl);
}

void scheduler_wrapper(
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS PIPELINE II=1
#pragma HLS INLINE off
    if (SCHEDULER_TYPE == SchedulerType::iSLIP) {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
            scheduler_nb1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
        else
            scheduler_1b1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
    } else if (SCHEDULER_TYPE == SchedulerType::EDRRM) {
        scheduler_nb1p_EDRRM(data_after_rx, meta_after_hash, tx, reset_ctrl);
    } else {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
            scheduler_nb1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
        else
            scheduler_1b1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
    }
}

#ifdef SPAC_ENABLE_TELEMETRY
void meta_fork_top(
    meta_strm in[NUM_PORTS],
    meta_strm out_fwd[NUM_PORTS],
    meta_strm out_tap[NUM_PORTS])
{
#pragma HLS PIPELINE II=1
#pragma HLS INLINE off
    for (int i = 0; i < NUM_PORTS; i++) {
#pragma HLS UNROLL
        if (!in[i].empty()) {
            metadata m = in[i].read();
            out_fwd[i].write(m);
            out_tap[i].write(m);
        }
    }
}

void meta_drain_dummy(meta_strm in[NUM_PORTS])
{
#pragma HLS PIPELINE II=1
#pragma HLS INLINE off
    for (int i = 0; i < NUM_PORTS; i++) {
#pragma HLS UNROLL
        if (!in[i].empty()) {
            metadata m = in[i].read();
            (void)m;
        }
    }
}
#endif

void switch_top(
    axis_strm rx[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<32> telemetry_query_key,
    hls::stream<ap_uint<32>> &telemetry_query_val,
    bool telemetry_reset,
    ap_uint<1> reset_ctrl)
{
#pragma HLS DATAFLOW
#pragma HLS array_partition variable = rx complete dim = 1
#pragma HLS array_partition variable = tx complete dim = 1
#pragma HLS INTERFACE axis port = rx
#pragma HLS INTERFACE axis port = tx
#pragma HLS INTERFACE s_axilite port = telemetry_query_key bundle = ctrl
#pragma HLS INTERFACE ap_fifo port = telemetry_query_val
#pragma HLS INTERFACE s_axilite port = telemetry_reset bundle = ctrl
#pragma HLS INTERFACE s_axilite port = reset_ctrl bundle = ctrl
#pragma HLS INTERFACE s_axilite port = return bundle = ctrl

    axis_strmi data_after_rx[NUM_PORTS];
    meta_strm meta_after_rx[NUM_PORTS];
#ifndef COSIM_NO_TELEMETRY
    meta_strm meta_after_telemetry[NUM_PORTS];
    meta_strm meta_telem_tap[NUM_PORTS];
    meta_strm meta_telem_sink[NUM_PORTS];
#endif
    meta_strm meta_after_hash[NUM_PORTS];
#pragma HLS STREAM variable = data_after_rx depth = 64
#pragma HLS STREAM variable = meta_after_rx depth = 64
#ifndef COSIM_NO_TELEMETRY
#pragma HLS STREAM variable = meta_after_telemetry depth = 64
#pragma HLS STREAM variable = meta_telem_tap depth = 128
#pragma HLS STREAM variable = meta_telem_sink depth = 128
#endif
#pragma HLS STREAM variable = meta_after_hash depth = 64
#pragma HLS array_partition variable = data_after_rx complete dim = 1
#pragma HLS array_partition variable = meta_after_rx complete dim = 1
#ifndef COSIM_NO_TELEMETRY
#pragma HLS array_partition variable = meta_after_telemetry complete dim = 1
#pragma HLS array_partition variable = meta_telem_tap complete dim = 1
#pragma HLS array_partition variable = meta_telem_sink complete dim = 1
#endif
#pragma HLS array_partition variable = meta_after_hash complete dim = 1

    rx_wrapper(rx, data_after_rx, meta_after_rx, reset_ctrl);

#ifndef COSIM_NO_TELEMETRY
    meta_fork_top(meta_after_rx, meta_after_telemetry, meta_telem_tap);

    telemetry_module_opt(meta_telem_tap, meta_telem_sink,
                         telemetry_query_key, telemetry_query_val,
                         telemetry_reset || (bool)reset_ctrl);
    meta_drain_dummy(meta_telem_sink);

    hash_wrapper(meta_after_telemetry, meta_after_hash, reset_ctrl);
#else
    hash_wrapper(meta_after_rx, meta_after_hash, reset_ctrl);
#endif

    scheduler_wrapper(data_after_rx, meta_after_hash, tx, reset_ctrl);
}
