#include "spac_builder.hpp"

using namespace SPAC;

int main()
{
    // 1. Custom Protocol Definition
    NB::Layout pkt;
    auto src = pkt.add_field<uint8_t>("src", 2);
    auto dst = pkt.add_field<uint8_t>("dst", 2);
    auto seq = pkt.add_field<uint8_t>("seq", 2);

    // 2. Semantic Binding
    set_forwarding_keys({src}, {dst});
    set_flow_id(seq);
    compile_lib();

    SwitchConfig sw;
    sw.hash_policy = HashModuleType::MultiBankHash;
    sw.buffer_policy = BufferType::NBuffersPerPort;
    sw.scheduler = SchedulerType::iSLIP;

    compile_parameters(sw);

    return 0;
}