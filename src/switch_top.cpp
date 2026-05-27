#include "switch_top.hpp"
#include "common.hpp"
#include "rx_engine.hpp"
#include "hash_engine.hpp"
#include "scheduler.hpp"
#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
#include "telemetry_opt.hpp"
#endif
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
#pragma HLS INLINE
    if (HASH_MODULE_TYPE == HashModuleType::MultiBankHash)
    {
        multi_bank_hash(meta_input, meta_after_hash, reset_ctrl);
    }
    else if (HASH_MODULE_TYPE == HashModuleType::FullLookupTable)
    {
        full_lookup_table(meta_input, meta_after_hash, reset_ctrl);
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

    axis_strmi data_after_rx[NUM_PORTS];
    meta_strm meta_after_rx[NUM_PORTS];
    meta_strm meta_after_hash[NUM_PORTS];
#pragma HLS STREAM variable = data_after_rx depth = 64
#pragma HLS STREAM variable = meta_after_rx depth = 64
#pragma HLS STREAM variable = meta_after_hash depth = 64
#pragma HLS array_partition variable = data_after_rx complete dim = 1
#pragma HLS array_partition variable = meta_after_rx complete dim = 1
#pragma HLS array_partition variable = meta_after_hash complete dim = 1

    rx_wrapper(rx, data_after_rx, meta_after_rx, reset_ctrl);

#if defined(SPAC_ENABLE_TELEMETRY) && !defined(COSIM_NO_TELEMETRY)
    meta_strm meta_after_telemetry[NUM_PORTS];
#pragma HLS STREAM variable = meta_after_telemetry depth = 64
#pragma HLS array_partition variable = meta_after_telemetry complete dim = 1

    // --- Flat telemetry pipeline (no nested DATAFLOW) ---
    {
        meta_strm meta_to_merge[NUM_PORTS];
#pragma HLS STREAM variable = meta_to_merge depth = 16
#pragma HLS ARRAY_PARTITION variable = meta_to_merge complete dim = 1

        meta_tap_all(meta_after_rx, meta_after_telemetry, meta_to_merge);

        meta_strm merged_meta("merged_meta");
#pragma HLS STREAM variable = merged_meta depth = 16
        meta_merger(meta_to_merge, merged_meta);

#if defined(SPAC_ENABLE_CMS) && defined(SPAC_ENABLE_HLL)
        meta_strm meta_to_cms("meta_to_cms");
        meta_strm meta_to_hll("meta_to_hll");
#pragma HLS STREAM variable = meta_to_cms depth = 16
#pragma HLS STREAM variable = meta_to_hll depth = 16
        meta_splitter(merged_meta, meta_to_cms, meta_to_hll);
#endif

#ifdef SPAC_ENABLE_CMS
        hls::stream<sketch_pkt_t<spac_flow_id_t, cms_val_t>> cms_pipe("cms_pipe");
#pragma HLS STREAM variable = cms_pipe depth = 16
#if defined(SPAC_ENABLE_HLL)
        cms_feeder(meta_to_cms, cms_pipe);
#else
        cms_feeder(merged_meta, cms_pipe);
#endif
        cms_val_t cms_res;
        cms_wrapper_opt(cms_pipe, telemetry_query_key, cms_res, telemetry_reset || (bool)reset_ctrl);
#endif

#ifdef SPAC_ENABLE_HLL
        hls::stream<spac_key_t> hll_pipe("hll_pipe");
#pragma HLS STREAM variable = hll_pipe depth = 16
#if defined(SPAC_ENABLE_CMS)
        hll_feeder(meta_to_hll, hll_pipe);
#else
        hll_feeder(merged_meta, hll_pipe);
#endif
        ap_uint<8> hll_res;
        hll_wrapper_opt(hll_pipe, telemetry_query_key, hll_res, telemetry_reset || (bool)reset_ctrl);
#endif

        query_engine(telemetry_query_key, telemetry_query_val,
#ifdef SPAC_ENABLE_CMS
                     cms_res,
#endif
#ifdef SPAC_ENABLE_HLL
                     hll_res,
#endif
                     merged_meta
        );
    }

    hash_wrapper(meta_after_telemetry, meta_after_hash, reset_ctrl);
#else
    hash_wrapper(meta_after_rx, meta_after_hash, reset_ctrl);
#endif

    scheduler_wrapper(data_after_rx, meta_after_hash, tx, reset_ctrl);
}
