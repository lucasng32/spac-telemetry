#include "spac_builder.hpp"

int main() {
    // 1. Custom Protocol Definition
    NB::Layout pkt;
    auto src = pkt.add_field<uint8_t>("src");
    auto dst = pkt.add_field<uint8_t>("dst");
    auto seq = pkt.add_field<uint8_t>("seq");

    // 2. Semantic Binding
    SPAC::set_routing_key(src, dst);
    SPAC::set_flow_id(seq);
    SPAC::compile_lib("packet_parser.cpp");

    return 0;
}