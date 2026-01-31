#pragma once
#include <ap_axi_sdata.h>
#include <hls_stream.h>
#include <ap_int.h>


// Queue Settings
constexpr int MAX_QUEUE_DEPTH_LOG = 3;
constexpr int MAX_QUEUE_DEPTH = 1 << MAX_QUEUE_DEPTH_LOG; // Max queue size for VOQ, must be power of 2 for quick mod

namespace utils {
    constexpr int req_bits(int n) { // calculate require bits for representing n, minimum is 1
        return (n <= 2) ? 1 : req_bits(n >> 1) + 1;
    }
    inline bool is_full(ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &head, ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &tail) {
    #pragma HLS INLINE  
        return head == (tail + 1) % MAX_QUEUE_DEPTH;
    }
    inline bool is_empty(ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &head, ap_uint<utils::req_bits(MAX_QUEUE_DEPTH)> &tail) {
    #pragma HLS INLINE  
        return head == tail;
    }
}

// 4a: 42-byte header, 
// 4b: 16-byte header, 48-bit address,
// 4c:  2-byte header, 4-bit address,
// for convenience, order is always SRC, DST, LEN, LEN field is num words

#define LAYOUT_4C

#if defined(LAYOUT_4A)
    constexpr int PAYLOAD_LENGTH_BITS = 16*8; // 16 bytes payload
    constexpr int HEADER_LENGTH_BITS = 42*8;   // 42 bytes header
    constexpr int ADDR_LENGTH_BITS = 48;
    constexpr int LENGTH_FIELD_BITS = 16; 
#elif defined(LAYOUT_4B)
    constexpr int PAYLOAD_LENGTH_BITS = 16*8; // 16 bytes payload
    constexpr int HEADER_LENGTH_BITS = 16*8;   // 16 bytes header
    constexpr int ADDR_LENGTH_BITS = 48; 
    constexpr int LENGTH_FIELD_BITS = 16; 
#elif defined(LAYOUT_4C)
    constexpr int PAYLOAD_LENGTH_BITS = 16*8; // 16 bytes payload
    constexpr int HEADER_LENGTH_BITS = 14;   // 2 bytes header
    constexpr int ADDR_LENGTH_BITS = 3;
    constexpr int LENGTH_FIELD_BITS = 8; 
#else //default
    constexpr int ADDR_LENGTH_BITS = 4;
    constexpr int LENGTH_FIELD_BITS = 32; 
#endif

#if defined(LAYOUT_4A) || defined(LAYOUT_4B) || defined(LAYOUT_4C)
    constexpr int DATA_WIDTH = PAYLOAD_LENGTH_BITS + HEADER_LENGTH_BITS;
#else
    constexpr int DATA_WIDTH = 512;
#endif

constexpr int PACKET_TOTAL_LENGTH = LENGTH_FIELD_BITS; 
constexpr int ADDR_LENGTH = ADDR_LENGTH_BITS;
constexpr int DST_ADDR_START = 0;
constexpr int SRC_ADDR_START = DST_ADDR_START + ADDR_LENGTH;
constexpr int LEN_START      = SRC_ADDR_START + ADDR_LENGTH; 

// Global Settings for each module
constexpr int NUM_PORTS = 8;      // Alveo U45N support 8 ports in breakout mode

enum class HashModuleType {
    MultiBankHash,
    FullLookupTable
};

enum class BufferType {
    OneBufferPerPort,  // "1b1p"
    NBuffersPerPort    // "nb1p"
};

enum class SchedulerType {
    RoundRobin,
    iSLIP,
    EDRRM
};

constexpr HashModuleType HASH_MODULE_TYPE = HashModuleType::FullLookupTable; // "MultiBankHash" or "FullLookupTable"
constexpr int HASH_BANKS_BITS = utils::req_bits(NUM_PORTS);  // for MultiBankHash, Number of bits used in hash banks, 3 bits for 8 banks
constexpr int HASH_BANKS = NUM_PORTS; // for MultiBankHash, Number of banks in MultiBankHash
constexpr int HASH_BITS = 7;     // for MultiBankHashm, Number of bits used in hash function for forwarding table

constexpr BufferType BUFFER_TYPE = BufferType::NBuffersPerPort; // "1b1p" or "nb1p", 1 buffer per port or N buffers per port

constexpr SchedulerType SCHEDULER_TYPE = SchedulerType::EDRRM; // "RoundRobin" or "iSLIP", Round Robin or iSLIP scheduler

// AXI-Stream
typedef ap_axiu<DATA_WIDTH,1,0,0> axis_word; // <data, user, unuse, unuse>
typedef hls::stream<axis_word> axis_strm;

struct axis_wordi {
    ap_uint<DATA_WIDTH> data;
    ap_uint<1>   last;

    axis_wordi() {}

    axis_wordi(ap_uint<DATA_WIDTH> data, ap_uint<1> last)
        : data(data), last(last) {}

    operator axis_word() const {
        axis_word out;
        out.data = data;
        out.keep = -1; 
        out.last = last;
        out.user = 0;
        return out;
    }

    static axis_wordi from_axis_word(const axis_word &in) {
        return axis_wordi(in.data, in.last);
    }
};
typedef hls::stream<axis_wordi> axis_strmi;


// Meta data info, Extracted Info mations, src port omitted as it is iterated in top
struct metadata {
    ap_uint<ADDR_LENGTH> src_addr;   // Source address
    ap_uint<ADDR_LENGTH> dst_addr;  // Destine address
    ap_uint<utils::req_bits(NUM_PORTS)> dst_port;  // Destine port
    ap_uint<PACKET_TOTAL_LENGTH> pkt_len;   // Packet total Length（32 bits align with NetBlocks, maybe too much）
    ap_uint<1> broadcast;  // Broadcast sign, use when dst port is unknown
    ap_uint<1> valid;      // Valid sign, may use for checksum in the future
    metadata() {}
    metadata(ap_uint<ADDR_LENGTH> sa, ap_uint<ADDR_LENGTH> da, ap_uint<utils::req_bits(NUM_PORTS)> dp, 
    ap_uint<PACKET_TOTAL_LENGTH> pl, ap_uint<1> bd, ap_uint<1> v)
     : src_addr(sa), dst_addr(da), dst_port(dp), pkt_len(pl), broadcast(bd), valid(v) {}
};

typedef hls::stream<metadata> meta_strm;
