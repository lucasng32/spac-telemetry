#include <iostream>
#include "common.hpp"
#include "packet.hpp"
#include "fstream"

typedef spac_flow_id_t sketch_key_t;
typedef ap_uint<32> sketch_val_t;

void sketch_top(
    meta_strm &switch_meta_in,
    meta_strm &switch_meta_out,
    sketch_key_t s_axi_query_key,
    sketch_val_t &s_axi_query_val,
    bool s_axi_reset);

int main()
{
    meta_strm rx_meta("rx_meta");
    meta_strm tx_meta("tx_meta");
    sketch_key_t q_key = 0;
    sketch_val_t q_val = 0;
    sketch_top(rx_meta, tx_meta, q_key, q_val, true);

    std::ifstream infile("C:\\Users\\lucas\\Downloads\\spac\\simulator\\examples\\trace\\final_random_request_trace.csv");
    if (!infile.is_open())
    {
        std::cerr << "Error: Could not open trace file!" << std::endl;
        return 1;
    }
    std::string line;
    std::getline(infile, line);

    int packet_count = 0;
    std::unordered_map<uint32_t, uint32_t> ground_truth;

    while (std::getline(infile, line))
    {
        std::stringstream ss(line);
        std::string token;

        std::getline(ss, token, ',');
        std::string time_str = token;
        std::getline(ss, token, ',');
        uint32_t src_addr = std::stoul(token);
        std::getline(ss, token, ',');
        uint32_t dst_addr = std::stoul(token);
        std::getline(ss, token, ',');
        uint32_t header_size = std::stoul(token);
        std::getline(ss, token, ',');
        uint32_t body_size = std::stoul(token);
        std::getline(ss, token, ',');
        uint32_t trace_id = std::stoul(token);

        uint32_t total_bytes = header_size + body_size;
        ground_truth[src_addr] += total_bytes;

        // use src_addr as flow id
        metadata pkt(src_addr, dst_addr, src_addr, 0, 0, 1, total_bytes);
        std::cout << "Packet " << packet_count++ << ": Trace ID = " << trace_id
                  << ", Src = " << src_addr << ", Dst = " << dst_addr
                  << ", Bytes = " << total_bytes << std::endl;
        rx_meta.write(pkt);

        sketch_top(rx_meta, tx_meta, q_key, q_val, false);
        tx_meta.read();
    }
    infile.close();

    std::cout << "\n[Verify] Comparing Hardware vs. Exact Software Counts..." << std::endl;

    int mismatches = 0;
    for (const auto &pair : ground_truth)
    {
        uint32_t current_trace = pair.first;
        uint32_t exact_bytes = pair.second;

        // Query the hardware sketch
        q_key = current_trace;
        sketch_top(rx_meta, tx_meta, q_key, q_val, false);
        uint32_t hw_bytes = q_val;

        if (hw_bytes != exact_bytes)
        {
            std::cout << "Trace ID " << current_trace << ": Exact = " << exact_bytes
                      << " bytes, Sketch = " << hw_bytes << " bytes" << std::endl;
            mismatches++;
        }
    }

    std::cout << "Total Unique Traces: " << ground_truth.size() << std::endl;
    std::cout << "Sketch Overestimates (Collisions): " << mismatches << std::endl;

    return 0;
}