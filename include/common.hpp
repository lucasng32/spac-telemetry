#pragma once
#include <ap_axi_sdata.h>
#include <hls_stream.h>
#include <ap_int.h>

#include "spac_parameters.hpp"
#include "packet.hpp"


// Queue Settings
constexpr int MAX_QUEUE_DEPTH = 1 << MAX_QUEUE_DEPTH_LOG; // Max queue size for VOQ, must be power of 2 for quick mod

#ifdef SPAC_DATA_WIDTH
constexpr int DATA_WIDTH = SPAC_DATA_WIDTH;
#else
constexpr int DATA_WIDTH = 512;
#endif

namespace utils
{
    constexpr int req_bits(int n)
    { // calculate require bits for representing n, minimum is 1
        return (n <= 2) ? 1 : req_bits(n >> 1) + 1;
    }
    inline bool is_full(ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &head, ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &tail)
    {
#pragma HLS INLINE
        return head == (tail + 1) % MAX_QUEUE_DEPTH;
    }
    inline bool is_empty(ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &head, ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &tail)
    {
#pragma HLS INLINE
        return head == tail;
    }
}

enum class HashModuleType
{
    MultiBankHash,
    FullLookupTable
};

enum class BufferType
{
    OneBufferPerPort, // "1b1p"
    NBuffersPerPort   // "nb1p"
};

enum class SchedulerType
{
    RoundRobin,
    iSLIP,
    EDRRM
};

constexpr HashModuleType HASH_MODULE_TYPE = SPAC_HASH_TYPE; // "MultiBankHash" or "FullLookupTable"
constexpr int HASH_BANKS_BITS = utils::req_bits(NUM_PORTS); // for MultiBankHash, Number of bits used in hash banks, 3 bits for 8 banks
constexpr int HASH_BANKS = NUM_PORTS;                       // for MultiBankHash, Number of banks in MultiBankHash
constexpr int HASH_BITS = 7;                                // for MultiBankHashm, Number of bits used in hash function for forwarding table

constexpr BufferType BUFFER_TYPE = SPAC_BUFFER_TYPE; // "1b1p" or "nb1p", 1 buffer per port or N buffers per port

constexpr SchedulerType SCHEDULER_TYPE = SPAC_SCHED_TYPE; // "RoundRobin" or "iSLIP", Round Robin or iSLIP scheduler

// AXI-Stream
typedef ap_axiu<DATA_WIDTH, 1, 0, 0> axis_word; // <data, user, unuse, unuse>
typedef hls::stream<axis_word> axis_strm;

struct axis_wordi
{
    ap_uint<DATA_WIDTH> data;
    ap_uint<1> last;

    axis_wordi() {}

    axis_wordi(ap_uint<DATA_WIDTH> data, ap_uint<1> last)
        : data(data), last(last) {}

    operator axis_word() const
    {
        axis_word out;
        out.data = data;
        out.keep = -1;
        out.last = last;
        out.user = 0;
        return out;
    }

    static axis_wordi from_axis_word(const axis_word &in)
    {
        return axis_wordi(in.data, in.last);
    }
};
typedef hls::stream<axis_wordi> axis_strmi;

// Meta data info, Extracted Info mations, src port omitted as it is iterated in top
struct metadata
{
    spac_key_t src_key;
    spac_key_t dst_key;
    spac_flow_id_t flow_id;
    ap_uint<utils::req_bits(NUM_PORTS)> dst_port; // Destination port
    ap_uint<1> broadcast;                         // Broadcast sign, use when dst port is unknown
    ap_uint<1> valid;                             // Valid sign, may use for checksum in the future
    ap_uint<16> pkt_len;                          // Packet length in bytes, may use for weighted sketch in the future
    metadata() {}
    metadata(spac_key_t src_key, spac_key_t dst_key, spac_flow_id_t fid, ap_uint<utils::req_bits(NUM_PORTS)> dp,
             ap_uint<1> bd, ap_uint<1> v, ap_uint<16> pkt_len = 0)
        : src_key(src_key), dst_key(dst_key), flow_id(fid), dst_port(dp), broadcast(bd), valid(v), pkt_len(pkt_len) {}
};

typedef hls::stream<metadata> meta_strm;
