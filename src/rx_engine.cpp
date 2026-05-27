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

    if (reset_ctrl)
    {
        rx_states[src_port] = HEADER;
        return;
    }

    spac_key_t src_key;
    spac_key_t dst_key;
    spac_flow_id_t flow_id;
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
            ap_uint<16> pkt_len = get_len(cur_word.data);
            meta_out.write(metadata(src_key, dst_key, flow_id, 0, 0, 1, pkt_len));
            printf("rx_engine[port %d]: src=0x%lx, dst=0x%lx, flow_id=%d, pkt_len=%d\n", 
                   (int)src_port, (unsigned long)src_key, (unsigned long)dst_key, (int)flow_id, (int)pkt_len);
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

void rx_engine_dual(
    ap_uint<utils::req_bits(NUM_PORTS)> src_port,
    axis_strm &data_in,
    axis_strmi &data_out,
    meta_strm &meta_out,
    meta_strm &meta_out2,
    ap_uint<1> reset_ctrl)
{
#pragma HLS INLINE
#pragma HLS array_partition variable = rx_states complete dim = 1

    if (reset_ctrl)
    {
        rx_states[src_port] = HEADER;
        return;
    }

    spac_key_t src_key;
    spac_key_t dst_key;
    spac_flow_id_t flow_id;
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
            ap_uint<16> pkt_len = get_len(cur_word.data);
            metadata m(src_key, dst_key, flow_id, 0, 0, 1, pkt_len);
            meta_out.write(m);
            meta_out2.write(m);
            printf("rx_engine[port %d]: src=0x%lx, dst=0x%lx, flow_id=%d, pkt_len=%d\n",
                   (int)src_port, (unsigned long)src_key, (unsigned long)dst_key, (int)flow_id, (int)pkt_len);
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