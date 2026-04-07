#ifndef SPAC_PACKET_HPP
#define SPAC_PACKET_HPP

#include <ap_int.h>
#include "spac_parameters.hpp"

constexpr int KEY_WIDTH = 5;
constexpr int FLOW_ID_WIDTH = 5;

typedef ap_uint<KEY_WIDTH> spac_key_t;
typedef ap_uint<FLOW_ID_WIDTH> spac_flow_id_t;

inline spac_key_t get_src_key(ap_uint<SPAC_DATA_WIDTH> data) {
    #pragma HLS INLINE
    spac_key_t key = 0;
    key |= (spac_key_t(data.range(4, 0)) << 0);
    return key;
}

inline spac_key_t get_dst_key(ap_uint<SPAC_DATA_WIDTH> data) {
    #pragma HLS INLINE
    spac_key_t key = 0;
    key |= (spac_key_t(data.range(9, 5)) << 0);
    return key;
}

inline void set_src_key(ap_uint<SPAC_DATA_WIDTH> &data, spac_key_t key) {
    #pragma HLS INLINE
    data.range(4, 0) = key.range(4, 0);
}

inline void set_dst_key(ap_uint<SPAC_DATA_WIDTH> &data, spac_key_t key) {
    #pragma HLS INLINE
    data.range(9, 5) = key.range(4, 0);
}

inline spac_flow_id_t get_flow_id(ap_uint<SPAC_DATA_WIDTH> data) {
    #pragma HLS INLINE
    return spac_flow_id_t(data.range(14, 10));
}

inline void set_flow_id(ap_uint<SPAC_DATA_WIDTH> &data, spac_flow_id_t flow_id) {
    #pragma HLS INLINE
    data.range(14, 10) = flow_id.range(4, 0);
}


#endif // SPAC_PACKET_HPP
