#include <string>
#include "layout.hpp"
#include "buildit/include/builder/builder_context.h"
#include "buildit/include/builder/dyn_var.h"
#include "buildit/include/blocks/c_code_generator.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <variant>

using builder::dyn_var;
using builder::static_var;

namespace SPAC
{

    struct AutoType
    {
    };
    static const AutoType Auto;

    enum class HashModuleType
    {
        MultiBankHash,
        FullLookupTable
    };
    enum class BufferType
    {
        OneBufferPerPort,
        NBuffersPerPort
    };
    enum class SchedulerType
    {
        RoundRobin,
        iSLIP,
        EDRRM
    };

    using HashPolicy = std::variant<HashModuleType, AutoType>;
    using BufferPolicy = std::variant<BufferType, AutoType>;
    using SchedulerPolicy = std::variant<SchedulerType, AutoType>;

    struct ContextStore
    {
        std::vector<NB::Field> src_fields;
        std::vector<NB::Field> dst_fields;
        NB::Field flow_id;
        bool flow_id_set = false;
        std::vector<NB::Field> all_fields;
    };
    static ContextStore ctx;

    void set_forwarding_keys(std::vector<NB::Field> src_fields, std::vector<NB::Field> dst_fields)
    {
        ctx.src_fields = src_fields;
        ctx.dst_fields = dst_fields;
    }

    void set_flow_id(NB::Field f)
    {
        ctx.flow_id = f;
        ctx.flow_id_set = true;
    }

    void register_field_internally(const std::string &name, int width, int offset, std::string type)
    {
        ctx.all_fields.push_back({name, width, offset, type});
    }

    struct PerfModel
    {
    };

    struct KernelConfig
    {
        std::string name;
        std::string source;
        PerfModel perf;

        void performance(PerfModel p) { this->perf = p; }
    };

    class SwitchConfig
    {
    public:
        HashPolicy hash_policy = Auto;
        BufferPolicy buffer_policy = Auto;
        SchedulerPolicy scheduler = Auto;
        std::vector<KernelConfig> kernels;

        KernelConfig &attach_kernel(std::string name, std::string src)
        {
            kernels.push_back({name, src, {}});
            return kernels.back();
        }
    };

    void compile_lib(std::string output_file = "packet.hpp")
    {
        std::cout << "[SPAC] Compiling library with " << ctx.all_fields.size() << " fields, "
                  << ctx.src_fields.size() << " src fields, " << ctx.dst_fields.size() << " dst fields, flow_id: " << (ctx.flow_id_set ? "set" : "not set") << std::endl;

        int key_width = 0;
        for (const auto &f : ctx.src_fields)
            key_width += f.width;

        int flow_id_width = ctx.flow_id_set ? ctx.flow_id.width : 1;

        std::ofstream out(output_file);
        out << "#ifndef SPAC_PACKET_HPP\n#define SPAC_PACKET_HPP\n\n";
        out << "#include <ap_int.h>\n\n";

        out << "constexpr int KEY_WIDTH = " << key_width << ";\n";
        out << "constexpr int FLOW_ID_WIDTH = " << flow_id_width << ";\n\n";

        out << "typedef ap_uint<KEY_WIDTH> key_t;\n";
        out << "typedef ap_uint<FLOW_ID_WIDTH> flow_id_t;\n\n";

        auto emit_key_getter = [&](std::string func_name, std::vector<NB::Field> &fields)
        {
            out << "inline key_t " << func_name << "(ap_uint<512> data) {\n";
            out << "    #pragma HLS INLINE\n";
            out << "    key_t key = 0;\n";
            int shift = 0;
            for (auto it = fields.rbegin(); it != fields.rend(); ++it)
            {
                out << "    key |= (key_t(data.range(" << (it->offset + it->width - 1)
                    << ", " << it->offset << ")) << " << shift << ");\n";
                shift += it->width;
            }
            out << "    return key;\n}\n\n";
        };

        auto emit_key_setter = [&](std::string func_name, std::vector<NB::Field> &fields, int total_width)
        {
            out << "inline void " << func_name << "(ap_uint<512> &data, key_t key) {\n";
            out << "    #pragma HLS INLINE\n";

            int current_shift = total_width;

            for (const auto &f : fields)
            {
                current_shift -= f.width;

                out << "    data.range(" << (f.offset + f.width - 1) << ", " << f.offset << ") = ";
                out << "key.range(" << (current_shift + f.width - 1) << ", " << current_shift << ");\n";
            }
            out << "}\n\n";
        };

        emit_key_getter("get_src_key", ctx.src_fields);
        emit_key_getter("get_dst_key", ctx.dst_fields);
        emit_key_setter("set_src_key", ctx.src_fields, key_width);
        emit_key_setter("set_dst_key", ctx.dst_fields, key_width);

        // Flow ID getters/setters (optional)

        out << "inline flow_id_t get_flow_id(ap_uint<512> data) {\n";
        out << "    #pragma HLS INLINE\n";
        if (ctx.flow_id_set)
        {
            NB::Field &f = ctx.flow_id;
            out << "    return flow_id_t(data.range("
                << (f.offset + f.width - 1) << ", " << f.offset << "));\n";
        }
        else
        {
            out << "    return 0;\n";
        }
        out << "}\n\n";

        out << "inline void set_flow_id(ap_uint<512> &data, flow_id_t flow_id) {\n";
        out << "    #pragma HLS INLINE\n";
        if (ctx.flow_id_set)
        {
            NB::Field &f = ctx.flow_id;
            out << "    data.range(" << (f.offset + f.width - 1) << ", " << f.offset << ") = flow_id.range(" << (f.width - 1) << ", 0);\n";
        }
        out << "}\n\n";

        out << "\n#endif // SPAC_PACKET_HPP\n";

        std::cout << "[SPAC] Generated " << output_file << std::endl;
    }

    void compile_parameters(const SwitchConfig &sw, std::string filename = "spac_parameters.hpp")
    {
        std::ofstream out(filename);
        out << "#pragma once\n\n";

        // 1. Scheduler
        std::string sched_str;
        if (std::holds_alternative<AutoType>(sw.scheduler))
        {
            sched_str = "SchedulerType::RoundRobin"; // Default for Auto
            out << "// Scheduler: Auto\n";
        }
        else
        {
            auto val = std::get<SchedulerType>(sw.scheduler);
            switch (val)
            {
            case SchedulerType::iSLIP:
                sched_str = "SchedulerType::iSLIP";
                break;
            case SchedulerType::EDRRM:
                sched_str = "SchedulerType::EDRRM";
                break;
            default:
                sched_str = "SchedulerType::RoundRobin";
            }
        }
        out << "#define SPAC_SCHED_TYPE " << sched_str << "\n";

        // 2. Buffer Policy (Using std::holds_alternative and std::get)
        std::string buf_str;
        if (std::holds_alternative<AutoType>(sw.buffer_policy))
        {
            buf_str = "BufferType::NBuffersPerPort"; // Default for Auto
            out << "// Buffer Policy: Auto\n";
        }
        else
        {
            // Extract the manual value
            auto val = std::get<BufferType>(sw.buffer_policy);
            switch (val)
            {
            case BufferType::OneBufferPerPort:
                buf_str = "BufferType::OneBufferPerPort";
                break;
            default:
                buf_str = "BufferType::NBuffersPerPort";
            }
        }
        out << "#define SPAC_BUFFER_TYPE " << buf_str << "\n";

        // 3. Hash Policy (Using std::holds_alternative)
        std::string hash_str;
        if (std::holds_alternative<AutoType>(sw.hash_policy))
        {
            hash_str = "HashModuleType::FullLookupTable"; // Default for Auto
            out << "// Hash Policy: Auto\n";
        }
        else
        {
            auto val = std::get<HashModuleType>(sw.hash_policy);
            if (val == HashModuleType::MultiBankHash)
                hash_str = "HashModuleType::MultiBankHash";
            else
                hash_str = "HashModuleType::FullLookupTable";
        }
        out << "#define SPAC_HASH_TYPE " << hash_str << "\n";

        std::cout << "[SPAC] Generated " << filename << " based on configuration.\n";
    }
}