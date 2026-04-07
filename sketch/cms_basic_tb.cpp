#include <iostream>
#include "common.hpp"
#include "packet.hpp"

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
    std::cout << ">>> Starting Sketch Engine Testbench..." << std::endl;

    meta_strm rx_meta("rx_meta");
    meta_strm tx_meta("tx_meta");
    sketch_key_t q_key = 0;
    sketch_val_t q_val = 0;

    std::cout << "[Control] Issuing hardware reset..." << std::endl;
    sketch_top(rx_meta, tx_meta, q_key, q_val, true);

    std::cout << "[Data] Injecting metadata packets..." << std::endl;

    // metadata(src_key, dst_key, flow_id, dst_port, broadcast, valid, pkt_len)
    metadata pkt1(0, 0, 1, 0, 0, 1, 1); // flow_id = 1
    metadata pkt2(0, 0, 1, 0, 0, 1, 1); // flow_id = 1
    metadata pkt3(0, 0, 2, 0, 0, 1, 1); // flow_id = 2
    metadata pkt4(0, 0, 1, 0, 0, 1, 1); // flow_id = 1

    rx_meta.write(pkt1);
    rx_meta.write(pkt2);
    rx_meta.write(pkt3);
    rx_meta.write(pkt4);

    // Run more cycles to ensure DATAFLOW processes all packets through stages
    for (int i = 0; i < 16; i++)
    {
        sketch_top(rx_meta, tx_meta, q_key, q_val, false);
    }


    while (!tx_meta.empty())
    {
        metadata out_pkt = tx_meta.read();
    }

    int errors = 0;

    std::cout << "[Control] Querying Flow ID 1..." << std::endl;
    q_key = 1;
    sketch_top(rx_meta, tx_meta, q_key, q_val, false);
    std::cout << "Result: " << q_val << " (Expected: 3)" << std::endl;
    if (q_val != 3)
        errors++;

    std::cout << "[Control] Querying Flow ID 2..." << std::endl;
    q_key = 2;
    sketch_top(rx_meta, tx_meta, q_key, q_val, false);
    std::cout << "Result: " << q_val << " (Expected: 1)" << std::endl;
    if (q_val != 1)
        errors++;

    if (errors == 0)
    {
        std::cout << ">>> TEST PASSED!" << std::endl;
        return 0;
    }
    else
    {
        std::cout << ">>> TEST FAILED with " << errors << " errors!" << std::endl;
        return 1;
    }
}