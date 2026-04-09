#include "spac_builder.hpp"

using namespace SPAC;

int main()
{
    // 1. Custom Protocol Definition
    NB::Layout pkt;
    auto src = pkt.add_field<uint8_t>("src", 5);
    auto dst = pkt.add_field<uint8_t>("dst", 5);
    auto seq = pkt.add_field<uint8_t>("seq", 5);
    auto len = pkt.add_field<uint16_t>("len", 16);

    // 2. Semantic Binding
    set_forwarding_keys({src}, {dst});
    set_flow_id(seq);
    compile_lib();

    SwitchConfig sw;
    sw.hash_policy = SPAC::Auto;
    sw.buffer_policy = SPAC::Auto;
    sw.scheduler = SPAC::Auto;
    sw.num_ports = 8;
    sw.topology_file = "simulator/examples/topology/dse_8nodes.csv";
    sw.trace_file = "simulator/examples/trace/burst_traffic.csv";

    sw.add_requirement(SPAC::RequirementType::Frequency, 0.01);
    sw.add_requirement(SPAC::RequirementType::Cardinality, 0.05);

    compile_parameters(sw);

    return 0;
}