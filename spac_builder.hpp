#include <string>
#include "layout.hpp"
#include "buildit/include/builder/builder_context.h"
#include "buildit/include/builder/dyn_var.h"
#include "buildit/include/blocks/c_code_generator.h"
#include <iostream>
#include <fstream>
#include <vector>

using builder::dyn_var;
using builder::static_var;

// ==========================================
// SPAC DSL Framework Implementation
// ==========================================

namespace SPAC {

    enum class Policy { Auto, Distributed, Shared, Manual };
    enum class SchedulerType { iSLIP, RoundRobin, EDRRM };
    const Policy Auto = Policy::Auto;

    struct ContextStore {
        std::vector<NB::Field> routing_keys;
        NB::Field flow_id;
        bool flow_id_set = false;
    };
    static ContextStore ctx;

    template <typename... Args>
    void set_routing_key(Args... args) {
        ctx.routing_keys = {args...}; 
    }

    void set_flow_id(NB::Field f) {
        ctx.flow_id = f;
        ctx.flow_id_set = true;
    }

    struct PerfModel {};

    struct KernelConfig {
        std::string name;
        std::string source;
        PerfModel perf;
        
        void performance(PerfModel p) { this->perf = p; }
    };

    class SwitchConfig {
    public:
        Policy hash_policy = Policy::Auto;
        Policy buffer_policy = Policy::Auto;
        SchedulerType scheduler;
        std::vector<KernelConfig> kernels;

        KernelConfig& attach_kernel(std::string name, std::string src) {
            kernels.push_back({name, src, {}});
            return kernels.back();
        }
    };

    void compile_lib(std::string output_file = "packet_parser.cpp") {
        builder::builder_context b_ctx;

        auto parser_logic = [&](builder::dyn_var<int> raw_flit) {
    
            // 1. Use a vector to store the chain of intermediate expressions.
            //    This avoids re-assigning a single variable.
            std::vector<builder::dyn_var<int>> stages;

            for (auto it = ctx.routing_keys.rbegin(); it != ctx.routing_keys.rend(); ++it) {
                NB::Field& f = *it;
                
                // Extraction Logic
                unsigned long long mask_val = (1ULL << f.width) - 1;
                builder::dyn_var<int> part = (raw_flit >> f.offset) & (int)mask_val;
                
                // 2. Build the DAG (Directed Acyclic Graph)
                if (stages.empty()) {
                    // First element in the chain
                    stages.push_back(part);
                } else {
                    // Chain: New Var = (Previous Var << width) | Part
                    builder::dyn_var<int> prev = stages.back();
                    builder::dyn_var<int> next = (prev << f.width) | part;
                    stages.push_back(next);
                }
            }
            
            // 3. Return the final link in the chain
            if (stages.empty()) {
                return builder::dyn_var<int>(0);
            }
            return stages.back();
        };

        builder::dyn_var<int> input_arg; 
        
        auto ast = b_ctx.extract_function_ast(parser_logic, "get_routing_key", input_arg);

        std::ofstream out(output_file);
        out << "#include <ap_int.h>\n\n";

        block::c_code_generator::generate_code(ast, out, 0); 
        
        std::cout << "[SPAC] Generated " << output_file << std::endl;
    }
}