#include "rx_engine.hpp"
#include "common.hpp"

enum rxStateEnum
{
    HEADER,
    CONSUME
};
static rxStateEnum rx_states[NUM_PORTS];

void rx_engine(
    ap_uint<utils::req_bits(NUM_PORTS)> src_port,
    axis_strm &data_in,
    axis_strmi &data_out,
    meta_strm &meta_out,
    ap_uint<1> reset_ctrl)
{
#pragma HLS INLINE
#pragma HLS array_partition variable = rx_states complete dim = 1
#pragma HLS dependence variable = rx_states inter false

    if (reset_ctrl)
    {
        rx_states[src_port] = HEADER;
        return;
    }

    key_t src_key;
    key_t dst_key;
    flow_id_t flow_id;
    axis_word cur_word;
    switch (rx_states[src_port])
    {
    case HEADER:
        if (!data_in.empty())
        {
            data_in.read(cur_word);
            src_key = get_src_key(cur_word.data);
            dst_key = get_dst_key(cur_word.data);
            flow_id = get_flow_id(cur_word.data);
            meta_out.write(metadata(src_key, dst_key, flow_id, 0, 0, 1));
            data_out.write(axis_wordi::from_axis_word(cur_word));
            if (!cur_word.last)
                rx_states[src_port] = CONSUME;
        }
        break;

    case CONSUME:
        if (!data_in.empty())
        {
            data_in.read(cur_word);
            data_out.write(axis_wordi::from_axis_word(cur_word));
            if (cur_word.last)
                rx_states[src_port] = HEADER;
        }
        break;
    }
}