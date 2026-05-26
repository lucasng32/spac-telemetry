#include "switch_top.hpp"
#include "common.hpp"
#include "rx_engine.hpp"
#include "hash_engine.hpp"
#include "scheduler.hpp"
#include "telemetry_opt.hpp"
#include <pthread.h>
#include <stdio.h>

void rx_wrapper(
    axis_strm rx[NUM_PORTS],
    axis_strmi data_after_rx[NUM_PORTS],
    meta_strm meta_after_rx[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS PIPELINE II = 1
#pragma HLS INLINE off
    for (int sp = 0; sp < NUM_PORTS; sp++)
    { // src port
#pragma HLS UNROLL
        rx_engine(sp, rx[sp], data_after_rx[sp], meta_after_rx[sp], reset_ctrl);
    }
}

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

void hash_wrapper( // hash can not parallelized
    meta_strm meta_after_rx[NUM_PORTS],
    meta_strm meta_after_hash[NUM_PORTS],
    ap_uint<1> reset_ctrl)
{
#pragma HLS INLINE
    if (HASH_MODULE_TYPE == HashModuleType::MultiBankHash)
    {
        multi_bank_hash(meta_after_rx, meta_after_hash, reset_ctrl);
    }
    else if (HASH_MODULE_TYPE == HashModuleType::FullLookupTable)
    {
        full_lookup_table(meta_after_rx, meta_after_hash, reset_ctrl);
    }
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
        {
            scheduler_nb1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
        }
        else if (BUFFER_TYPE == BufferType::OneBufferPerPort)
        {
            scheduler_1b1p_iSLIP(data_after_rx, meta_after_hash, tx, reset_ctrl);
        }
    }
    else if (SCHEDULER_TYPE == SchedulerType::RoundRobin)
    {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
        {
            scheduler_nb1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
        }
        else if (BUFFER_TYPE == BufferType::OneBufferPerPort)
        {
            scheduler_1b1p_RoundRobin(data_after_rx, meta_after_hash, tx, reset_ctrl);
        }
    }
    else if (SCHEDULER_TYPE == SchedulerType::EDRRM)
    {
        if (BUFFER_TYPE == BufferType::NBuffersPerPort)
        {
            scheduler_nb1p_EDRRM(data_after_rx, meta_after_hash, tx, reset_ctrl);
        }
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
#pragma HLS INTERFACE s_axilite port = telemetry_query_key bundle = ctrl
#pragma HLS INTERFACE s_axilite port = telemetry_query_val bundle = ctrl
#pragma HLS INTERFACE s_axilite port = telemetry_reset bundle = ctrl
#pragma HLS INTERFACE s_axilite port = reset_ctrl bundle = ctrl
#pragma HLS INTERFACE s_axilite port = return bundle = ctrl

    axis_strmi data_after_rx[NUM_PORTS];
    meta_strm meta_after_rx[NUM_PORTS];
    meta_strm meta_after_telemetry[NUM_PORTS];
    meta_strm meta_after_hash[NUM_PORTS];
#pragma HLS STREAM variable = data_after_rx depth = 64
#pragma HLS STREAM variable = meta_after_rx depth = 64
#pragma HLS STREAM variable = meta_after_telemetry depth = 64
#pragma HLS STREAM variable = meta_after_hash depth = 64
#pragma HLS array_partition variable = data_after_rx complete dim = 1
#pragma HLS array_partition variable = meta_after_rx complete dim = 1
#pragma HLS array_partition variable = meta_after_telemetry complete dim = 1
#pragma HLS array_partition variable = meta_after_hash complete dim = 1

    // receive engine, put total_len, src addr, dst addr, src port in meta info
    rx_wrapper(rx, data_after_rx, meta_after_rx, reset_ctrl);

    // telemetry engine
    telemetry_wrapper(meta_after_rx, meta_after_telemetry, telemetry_query_key, telemetry_query_val, telemetry_reset, reset_ctrl);

    // hash engine, save (src addr, src port) mapping, query dst port based on dst, not unroll as share fwd_table
    hash_wrapper(meta_after_telemetry, meta_after_hash, reset_ctrl);

    // voq write, schedule and send data
    scheduler_wrapper(data_after_rx, meta_after_hash, tx, reset_ctrl);
}
