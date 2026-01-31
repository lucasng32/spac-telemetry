#include <builder/dyn_var.h>
#include <builder/static_var.h>
#include <iostream>
#include <vector>
#include <string>
#include <cstdint>

using builder::dyn_var;
using builder::static_var;

// ==========================================
// SPAC DSL Framework Implementation
// ==========================================

namespace NB {
    struct Field {
        std::string name;
        int width;
        int offset;
    };

    struct Layout {
        std::vector<Field> fields;
        int current_offset = 0;

        template <typename T>
        Field add_field(const std::string& name) {
            int w = sizeof(T) * 8;
            Field f = {name, w, current_offset};
            fields.push_back(f);
            current_offset += w;
            return f;
        }
    };
}

enum class SchedulerType { iSLIP, RR, Auto };

namespace SPAC {
    // Policies
    enum PolicyEnum { Auto, Manual };
    
    // Semantic Binding Context
    struct BindingContext {
        NB::Field routing_src;
        NB::Field routing_dst;
        NB::Field flow_id;
    };
    static BindingContext global_ctx;

    void set_routing_key(NB::Field src, NB::Field dst) {
        global_ctx.routing_src = src;
        global_ctx.routing_dst = dst;
    }

    void set_flow_id(NB::Field seq) {
        global_ctx.flow_id = seq;
    }

    // Generates packet.hpp based on the layout (Mock implementation)
    void compile_lib(NB::Field seq) {
        std::cout << "// [SPAC Compiler] Generating packet.hpp for flow_id: " << seq.name << std::endl;
        std::cout << "struct PacketHeader {" << std::endl;
        std::cout << "    // Generated parsing logic would go here" << std::endl;
        std::cout << "};" << std::endl;
    }

    // Helper to visualize the layout
    void generate_packet_hpp(const NB::Layout& pkt, std::ostream& os) {
        os << "// [GENERATED] packet.hpp content:\n";
        os << "struct Packet {\n";
        os << "    ap_uint<" << pkt.current_offset << "> data;\n";
        for(const auto& f : pkt.fields) {
            os << "    ap_uint<" << f.width << "> " << f.name 
               << "() { return data(" << (f.offset + f.width - 1) << ", " << f.offset << "); }\n";
        }
        os << "};\n";
    }

    struct SwitchConfig {
        PolicyEnum hash_policy = Auto;
        PolicyEnum buffer_policy = Auto;
        SchedulerType scheduler = Auto;

        KernelBuilder attach_kernel(const std::string& name, const std::string& path) {
            std::cout << "// [SPAC Config] Attaching kernel '" << name << "' from " << path << std::endl;
            return KernelBuilder();
        }
    };
}

// ==========================================
// User Network Specification
// ==========================================
int main() {
    // 1. Custom Protocol Definition
    NB::Layout pkt;
    auto src = pkt.add_field<uint8_t>("src");
    auto dst = pkt.add_field<uint8_t>("dst");
    auto seq = pkt.add_field<uint8_t>("seq");

    // 2. Semantic Binding
    SPAC::set_routing_key(src, dst);
    SPAC::set_flow_id(seq);
    SPAC::compile_lib(seq);
    
    // (Optional) Print the actual generated header content
    SPAC::generate_packet_hpp(pkt, std::cout);

    // 3. Switch Architecture
    SPAC::SwitchConfig sw;
    
    // Register vs. BRAM vs. CAM
    sw.hash_policy = SPAC::Auto;
    
    // Distributed vs. Shared Mem
    sw.buffer_policy = SPAC::Auto;
    
    // Manual override to iSLIP
    sw.scheduler = SchedulerType::iSLIP;
    
    // InNetwork Computing
    sw.attach_kernel("agg_top", "src/agg_kernel.cpp")
      .performance(SPAC::PerfModel(10, 20));

    return 0;
}