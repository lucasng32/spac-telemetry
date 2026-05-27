#include "switch_top.hpp"
#include "common.hpp"
#include "rx_engine.hpp"
#include "hash_engine.hpp"
#include "scheduler.hpp"
#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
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

#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
void telemetry_wrapper(
    meta_strm meta_in[NUM_PORTS],
    meta_strm meta_out[NUM_PORTS],
    ap_uint<32> query_key,
    ap_uint<32> &query_val,
    bool reset,
    ap_uint<1> reset_ctrl)
{
#pragma HLS INLINE
    telemetry_module_opt(meta_in, meta_out, query_key, query_val, reset || (bool)reset_ctrl);
}
#endif

// 1-cycle data delay to match meta_tap_all latency in telemetry_module_opt
void data_delay_func(
    axis_strmi in[NUM_PORTS],
    axis_strmi out[NUM_PORTS])
{
#pragma HLS PIPELINE II = 1
    for (int i = 0; i < NUM_PORTS; i++) {
#pragma HLS UNROLL
        if (!in[i].empty()) {
            out[i].write(in[i].read());
        }
    }
}

void hash_wrapper(
    meta_strm meta_input[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS INLINE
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
#pragma HLS INLINE
    if (SCHEDULER_TYPE == SchedulerType::iSLIP)
    {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
            scheduler_nb1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
        else
            scheduler_1b1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
    }
    else if (SCHEDULER_TYPE == SchedulerType::EDRRM)
    {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
            scheduler_nb1p_EDRRM(data_after_rx, meta_after_hash, tx, reset_ctrl);
    }
    else
    {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
            scheduler_nb1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
        else
            scheduler_1b1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
    }
}

void switch_top(
    axis_strm rx[NUM_PORTS],
    axis_strm tx[NUM_PORTS],
    ap_uint<32> telemetry_query_key,
    ap_uint<32> &telemetry_query_val,
    bool telemetry_reset,
    ap_uint<1> reset_ctrl)
{
#pragma HLS DATAFLOW
#pragma HLS array_partition variable = rx complete dim = 1
#pragma HLS array_partition variable = tx complete dim = 1
#pragma HLS INTERFACE axis port = rx
#pragma HLS INTERFACE axis port = tx

    axis_strmi data_after_rx[NUM_PORTS];
    axis_strmi data_delayed[NUM_PORTS];
    meta_strm meta_after_rx[NUM_PORTS];
#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
    meta_strm meta_after_telemetry[NUM_PORTS];
#endif
    meta_strm meta_after_hash[NUM_PORTS];
#pragma HLS STREAM variable = data_after_rx depth = 64
#pragma HLS STREAM variable = data_delayed depth = 64
#pragma HLS STREAM variable = meta_after_rx depth = 64
#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
#pragma HLS STREAM variable = meta_after_telemetry depth = 64
#endif
#pragma HLS STREAM variable = meta_after_hash depth = 64
#pragma HLS array_partition variable = data_after_rx complete dim = 1
#pragma HLS array_partition variable = data_delayed complete dim = 1
#pragma HLS array_partition variable = meta_after_rx complete dim = 1
#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
#pragma HLS array_partition variable = meta_after_telemetry complete dim = 1
#endif
#pragma HLS array_partition variable = meta_after_hash complete dim = 1

    rx_wrapper(rx, data_after_rx, meta_after_rx, reset_ctrl);

    // 1-cycle delay on data to match telemetry latency on metadata path
    data_delay_func(data_after_rx, data_delayed);

#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
    telemetry_wrapper(meta_after_rx, meta_after_telemetry,
                      telemetry_query_key, telemetry_query_val,
                      telemetry_reset, reset_ctrl);
    hash_wrapper(meta_after_telemetry, meta_after_hash, reset_ctrl);
#else
    hash_wrapper(meta_after_rx, meta_after_hash, reset_ctrl);
#endif

    scheduler_wrapper(data_delayed, meta_after_hash, tx, reset_ctrl);
}
