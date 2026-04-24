#include <string>
#include "layout.hpp"
#include "buildit/include/builder/builder_context.h"
#include "buildit/include/builder/dyn_var.h"
#include "buildit/include/blocks/c_code_generator.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <variant>
#include <sstream>
#include <limits>
#include <cmath>
#include <map>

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

    enum class TelemetryType
    {
        CMS,
        HLL
    };

    struct TelemetryConfig
    {
        TelemetryType type;
        std::map<std::string, int> params;
    };

    enum class RequirementType
    {
        Frequency,
        Cardinality
    };

    struct Requirement
    {
        RequirementType type;
        double error_bound;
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
        std::vector<TelemetryConfig> telemetry;
        std::vector<Requirement> requirements;

        int num_ports = 4;
        std::string topology_file;
        std::string trace_file;
        int max_queue_depth_log = 3;
        int data_width = 512;

        KernelConfig &attach_kernel(std::string name, std::string src)
        {
            kernels.push_back({name, src, {}});
            return kernels.back();
        }

        void add_telemetry(TelemetryType type, std::map<std::string, int> params = {})
        {
            telemetry.push_back({type, params});
        }

        void add_requirement(RequirementType type, double error_bound)
        {
            requirements.push_back({type, error_bound});
        }
    };

    std::vector<std::string> split_csv(const std::string &line)
    {
        std::vector<std::string> result;
        std::stringstream ss(line);
        std::string item;
        while (std::getline(ss, item, ','))
        {
            result.push_back(item);
        }
        return result;
    }

    void resolve_telemetry(SwitchConfig &sw)
    {
        for (const auto &req : sw.requirements)
        {
            if (req.type == RequirementType::Frequency)
            {
                // Simple heuristic for CMS: width = 2/epsilon, depth = log(1/delta)
                // For simplicity, let's fix delta=0.05, depth=4
                int width = (int)(2.0 / req.error_bound);
                if (width < 64)
                    width = 64;
                sw.add_telemetry(TelemetryType::CMS, {{"width", width}, {"depth", 4}});
            }
            else if (req.type == RequirementType::Cardinality)
            {
                // Simple heuristic for HLL: error ~ 1.04/sqrt(m)
                // m = (1.04 / error)^2
                int m = (int)std::pow(1.04 / req.error_bound, 2);
                int index_bits = (int)std::ceil(std::log2(m));
                if (index_bits < 4)
                    index_bits = 4;
                sw.add_telemetry(TelemetryType::HLL, {{"index_bits", index_bits}});
            }
        }
    }

    void resolve_auto_dse(SwitchConfig &sw)
    {
        resolve_telemetry(sw);
        std::cout << "running DSE!" << std::endl;
        bool have_auto = std::holds_alternative<AutoType>(sw.hash_policy) || std::holds_alternative<AutoType>(sw.buffer_policy) || std::holds_alternative<AutoType>(sw.scheduler);
        if (!have_auto)
            return;
        std::string dse_output_file = "dse_auto_results.csv";
        std::string cmd = "python3 dse_scanner.py -t " + sw.topology_file + " -r " + sw.trace_file + " -o " + dse_output_file;
        std::cout << cmd << std::endl;
        if (system(cmd.c_str()) != 0)
        {
            std::cerr << "Error: DSE scanner failed to execute." << std::endl;
            return;
        }
        std::ifstream infile(dse_output_file);
        if (!infile.is_open())
        {
            std::cerr << "Error: Failed to open DSE output file." << std::endl;
            return;
        }
        std::string line;
        std::getline(infile, line);
        auto headers = split_csv(line);

        int hash_idx = -1, buffer_idx = -1, sched_idx = -1;
        int ports_idx = -1, width_idx = -1, qdepth_idx = -1;
        int drops_idx = -1, latency_idx = -1, overflow_idx = -1;
        int voq_sizes_idx = -1;
        for (size_t i = 0; i < headers.size(); i++)
        {
            if (headers[i] == "hash_module_type")
                hash_idx = i;
            else if (headers[i] == "buffer_type")
                buffer_idx = i;
            else if (headers[i] == "scheduler_type")
                sched_idx = i;
            else if (headers[i] == "num_ports")
                ports_idx = i;
            else if (headers[i] == "axis_data_width")
                width_idx = i;
            else if (headers[i] == "queue_depth_log")
                qdepth_idx = i;
            else if (headers[i] == "packets_dropped")
                drops_idx = i;
            else if (headers[i] == "avg_latency_ns")
                latency_idx = i;
            else if (headers[i] == "voq_overflow")
                overflow_idx = i;
            else if (headers[i] == "voq_sizes_str")
                voq_sizes_idx = i;
        }
        std::string best_hash, best_buffer, best_sched, best_voq_sizes;
        int best_width = 512, best_qdepth = 3;
        float min_latency = std::numeric_limits<float>::max();
        bool found_valid = false;
        while (std::getline(infile, line))
        {
            auto cols = split_csv(line);
            int drops = std::stoi(cols[drops_idx]);
            float latency = std::stof(cols[latency_idx]);
            std::string overflow = cols[overflow_idx];

            if (drops == 0 && overflow == "False" && latency <= min_latency)
            {
                min_latency = latency;
                best_hash = cols[hash_idx];
                best_buffer = cols[buffer_idx];
                best_sched = cols[sched_idx];
                best_qdepth = std::stoi(cols[qdepth_idx]);
                best_width = std::stoi(cols[width_idx]);
                if (voq_sizes_idx != -1)
                    best_voq_sizes = cols[voq_sizes_idx];
                found_valid = true;
            }
        }
        if (found_valid)
        {
            sw.data_width = best_width;

            // If we have optimized VOQ sizes (Phase 2), calculate the tightest log depth
            if (!best_voq_sizes.empty() && best_voq_sizes.front() == '"')
            {
                // Remove quotes if present
                best_voq_sizes = best_voq_sizes.substr(1, best_voq_sizes.size() - 2);
            }

            if (!best_voq_sizes.empty())
            {
                std::stringstream ss(best_voq_sizes);
                std::string s;
                int max_bytes = 0;
                while (std::getline(ss, s, ','))
                {
                    if (!s.empty())
                        max_bytes = std::max(max_bytes, std::stoi(s));
                }

                if (max_bytes > 0)
                {
                    int word_bytes = best_width / 8;
                    int max_words = (max_bytes + word_bytes - 1) / word_bytes;
                    // Find next power of 2 log
                    int log_depth = 0;
                    while ((1 << log_depth) < max_words)
                        log_depth++;
                    // Hardware minimum depth is usually 4 or 5 for HLS pipelines
                    if (log_depth < 4)
                        log_depth = 4;
                    best_qdepth = log_depth;
                    std::cout << "[SPAC-DSE] Calculated optimized MAX_QUEUE_DEPTH_LOG: " << log_depth
                              << " (Max VOQ: " << max_bytes << " bytes, " << max_words << " words)\n";
                }
            }

            sw.max_queue_depth_log = best_qdepth;

            if (std::holds_alternative<AutoType>(sw.hash_policy))
            {
                sw.hash_policy = (best_hash.find("MultiBank") != std::string::npos) ? HashModuleType::MultiBankHash : HashModuleType::FullLookupTable;
            }
            if (std::holds_alternative<AutoType>(sw.buffer_policy))
            {
                sw.buffer_policy = (best_buffer.find("NBuffers") != std::string::npos) ? BufferType::NBuffersPerPort : BufferType::OneBufferPerPort;
            }
            if (std::holds_alternative<AutoType>(sw.scheduler))
            {
                if (best_sched.find("iSLIP") != std::string::npos)
                    sw.scheduler = SchedulerType::iSLIP;
                else if (best_sched.find("EDRRM") != std::string::npos)
                    sw.scheduler = SchedulerType::EDRRM;
                else
                    sw.scheduler = SchedulerType::RoundRobin;
            }
        }
        else
        {
            std::cout << "[SPAC-DSE] No zero-drop config found. Falling back to defaults.\n";
        }
    }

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
        out << "#include <ap_int.h>\n";
        out << "#include \"spac_parameters.hpp\"\n\n";

        out << "constexpr int KEY_WIDTH = " << key_width << ";\n";
        out << "constexpr int FLOW_ID_WIDTH = " << flow_id_width << ";\n\n";

        out << "typedef ap_uint<KEY_WIDTH> spac_key_t;\n";
        out << "typedef ap_uint<FLOW_ID_WIDTH> spac_flow_id_t;\n\n";

        auto emit_key_getter = [&](std::string func_name, std::vector<NB::Field> &fields)
        {
            out << "inline spac_key_t " << func_name << "(ap_uint<SPAC_DATA_WIDTH> data) {\n";
            out << "    #pragma HLS INLINE\n";
            out << "    spac_key_t key = 0;\n";
            int shift = 0;
            for (auto it = fields.rbegin(); it != fields.rend(); ++it)
            {
                out << "    key |= (spac_key_t(data.range(" << (it->offset + it->width - 1)
                    << ", " << it->offset << ")) << " << shift << ");\n";
                shift += it->width;
            }
            out << "    return key;\n}\n\n";
        };

        auto emit_key_setter = [&](std::string func_name, std::vector<NB::Field> &fields, int total_width)
        {
            out << "inline void " << func_name << "(ap_uint<SPAC_DATA_WIDTH> &data, spac_key_t key) {\n";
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

        // Generic getters/setters for all fields
        for (const auto &f : ctx.all_fields)
        {
            out << "inline ap_uint<" << f.width << "> get_" << f.name << "(ap_uint<SPAC_DATA_WIDTH> data) {\n";
            out << "    #pragma HLS INLINE\n";
            out << "    return ap_uint<" << f.width << ">(data.range(" << (f.offset + f.width - 1) << ", " << f.offset << "));\n";
            out << "}\n\n";

            out << "inline void set_" << f.name << "(ap_uint<SPAC_DATA_WIDTH> &data, ap_uint<" << f.width << "> val) {\n";
            out << "    #pragma HLS INLINE\n";
            out << "    data.range(" << (f.offset + f.width - 1) << ", " << f.offset << ") = val.range(" << (f.width - 1) << ", 0);\n";
            out << "}\n\n";
        }

        // Flow ID getters/setters (optional)

        out << "inline spac_flow_id_t get_flow_id(ap_uint<SPAC_DATA_WIDTH> data) {\n";
        out << "    #pragma HLS INLINE\n";
        if (ctx.flow_id_set)
        {
            NB::Field &f = ctx.flow_id;
            out << "    return spac_flow_id_t(data.range("
                << (f.offset + f.width - 1) << ", " << f.offset << "));\n";
        }
        else
        {
            out << "    return 0;\n";
        }
        out << "}\n\n";

        out << "inline void set_flow_id(ap_uint<SPAC_DATA_WIDTH> &data, spac_flow_id_t flow_id) {\n";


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

    void compile_parameters(SwitchConfig sw, std::string filename = "spac_parameters.hpp")
    {
        resolve_auto_dse(sw);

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

        out << "#define MAX_QUEUE_DEPTH_LOG " << std::to_string(sw.max_queue_depth_log) << "\n";
        out << "#define SPAC_DATA_WIDTH " << std::to_string(sw.data_width) << "\n";
        out << "#define NUM_PORTS " << std::to_string(sw.num_ports) << "\n";

        // 4. Telemetry
        bool enable_cms = false;
        bool enable_hll = false;
        for (const auto &t : sw.telemetry)
        {
            if (t.type == TelemetryType::CMS)
            {
                enable_cms = true;
                out << "#define SPAC_ENABLE_CMS 1\n";
                int width = t.params.count("width") ? t.params.at("width") : 1024;
                int depth = t.params.count("depth") ? t.params.at("depth") : 4;
                out << "#define CMS_WIDTH " << width << "\n";
                out << "#define CMS_DEPTH " << depth << "\n";
            }
            if (t.type == TelemetryType::HLL)
            {
                enable_hll = true;
                out << "#define SPAC_ENABLE_HLL 1\n";
                int index_bits = t.params.count("index_bits") ? t.params.at("index_bits") : 6;
                out << "#define HLL_INDEX_BITS " << index_bits << "\n";
            }
        }
        if (enable_cms || enable_hll)
        {
            out << "#define SPAC_ENABLE_TELEMETRY 1\n";
        }

        std::cout << "[SPAC] Generated " << filename << " based on configuration.\n";
    }
}