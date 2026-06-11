#include <string>
#include "layout.hpp"
#include <iostream>
#include <fstream>
#include <vector>
#include <variant>
#include <sstream>
#include <limits>
#include <cmath>
#include <map>
#include <stdexcept>
#include <algorithm>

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

    enum class ConditionOp
    {
        GT,
        GTE,
        LT,
        LTE,
        EQ,
        NEQ
    };

    // Which metadata-resident field a .where() predicate reads. The DSL binds a
    // protocol field by name and the compiler resolves it to one of the fields
    // the rx_engine already extracts into the metadata side-channel.
    enum class FilterSource
    {
        SrcKey,
        DstKey,
        FlowId
    };

    // A declarative packet-level filter (the DSL analogue of OTTL's `where`
    // clause and the `Where Not p.DstIP = ...` predicate in the Sketchy query).
    // Only packets satisfying the predicate are admitted to the sketch.
    struct WhereClause
    {
        bool active = false;
        std::string field_name;
        FilterSource source = FilterSource::DstKey;
        ConditionOp op = ConditionOp::EQ;
        int value = 0;
    };

    enum class SwitchActionType
    {
        SetField
    };

    enum class EndpointActionType
    {
        ThrottleTx
    };

    struct Condition
    {
        ConditionOp op = ConditionOp::GT;
        int threshold = 0;
    };

    struct SwitchAction
    {
        SwitchActionType type = SwitchActionType::SetField;
        std::string field_name;
        int value = 0;
    };

    struct EndpointAction
    {
        EndpointActionType type = EndpointActionType::ThrottleTx;
        double throttle_pct = 50.0;
    };

    struct TelemetryConfig
    {
        TelemetryType type;
        std::map<std::string, int> params;
        std::string key_name;
        int key_width = 0;
        int acc = 4;
        int bypass = 4;

        bool has_condition = false;
        Condition condition;
        bool has_switch_action = false;
        SwitchAction switch_action;
        bool has_endpoint_action = false;
        EndpointAction endpoint_action;
        WhereClause where_clause;
    };

    struct TelemetryTask
    {
        TelemetryType type;
        NB::Field bound_field;
        bool field_bound = false;
        double error_bound = 0.01;
        double confidence = 0.05;
        int acc = -1;
        int bypass = -1;
        std::vector<NB::Field> composite_fields;
        bool is_composite = false;

        bool has_condition = false;
        Condition condition;
        bool has_switch_action = false;
        SwitchAction switch_action;
        bool has_endpoint_action = false;
        EndpointAction endpoint_action;
        WhereClause where_clause;

        TelemetryTask &tracking(NB::Field f)
        {
            bound_field = f;
            field_bound = true;
            return *this;
        }

        TelemetryTask &tracking(std::vector<NB::Field> fields)
        {
            composite_fields = fields;
            is_composite = true;
            field_bound = true;
            int total_width = 0;
            std::string comp_name = "__composite__";
            for (const auto &f : fields)
            {
                total_width += f.width;
                comp_name += "_" + f.name;
            }
            bound_field = {comp_name, total_width, 0, ""};
            return *this;
        }

        TelemetryTask &with_error(double e)
        {
            error_bound = e;
            return *this;
        }

        TelemetryTask &with_confidence(double c)
        {
            confidence = c;
            return *this;
        }

        TelemetryTask &with_acc(int a)
        {
            acc = a;
            return *this;
        }

        TelemetryTask &with_bypass(int b)
        {
            bypass = b;
            return *this;
        }

        TelemetryTask &with_condition(ConditionOp op, int threshold)
        {
            has_condition = true;
            condition.op = op;
            condition.threshold = threshold;
            return *this;
        }

        TelemetryTask &with_switch_action(const std::string &field, int value)
        {
            has_switch_action = true;
            switch_action.type = SwitchActionType::SetField;
            switch_action.field_name = field;
            switch_action.value = value;
            return *this;
        }

        TelemetryTask &with_endpoint_action(double throttle_pct)
        {
            has_endpoint_action = true;
            endpoint_action.type = EndpointActionType::ThrottleTx;
            endpoint_action.throttle_pct = throttle_pct;
            return *this;
        }

        // Declarative packet filter: admit a packet to the sketch only if the
        // named protocol field satisfies (field op value). This is the DSL
        // analogue of the `Where Not p.DstIP = 1.2.3.4` predicate. The field is
        // bound by name; the compiler resolves it to the matching metadata slot
        // (src/dst forwarding key or flow id) during resolve_telemetry().
        TelemetryTask &where(NB::Field f, ConditionOp op, int value)
        {
            where_clause.active = true;
            where_clause.field_name = f.name;
            where_clause.op = op;
            where_clause.value = value;
            return *this;
        }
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
        NB::Field bound_field;
        bool field_bound = false;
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
        std::map<std::string, NB::Field> field_by_name;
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
        NB::Field f = {name, width, offset, type};
        ctx.all_fields.push_back(f);
        ctx.field_by_name[name] = f;
    }

    NB::Field get_field(const std::string &name)
    {
        auto it = ctx.field_by_name.find(name);
        if (it != ctx.field_by_name.end())
            return it->second;
        throw std::runtime_error("[SPAC] Field not found: " + name);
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
        std::vector<TelemetryTask> telemetry_tasks;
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

        TelemetryTask &add_telemetry_task(TelemetryType type)
        {
            TelemetryTask task;
            task.type = type;
            telemetry_tasks.push_back(task);
            return telemetry_tasks.back();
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

    int resolve_cms_acc(double target_clock_mhz = 100.0)
    {
        return (target_clock_mhz >= 178.0) ? 4 : 8;
    }

    void resolve_telemetry(SwitchConfig &sw, double target_clock_mhz = 100.0)
    {
        bool have_tasks = !sw.telemetry_tasks.empty();

        if (have_tasks)
        {
            sw.telemetry.clear();
            for (auto &task : sw.telemetry_tasks)
            {
                TelemetryConfig cfg;
                cfg.type = task.type;

                if (task.field_bound)
                    cfg.key_name = task.bound_field.name;
                cfg.key_width = task.field_bound ? task.bound_field.width : 0;

                if (task.type == TelemetryType::CMS)
                {
                    int width = (int)std::ceil(std::exp(1.0) / task.error_bound);
                    if (width < 64)
                        width = 64;
                    int depth = (int)std::ceil(std::log(1.0 / task.confidence));
                    if (depth < 2)
                        depth = 2;
                    int acc = (task.acc >= 0) ? task.acc : resolve_cms_acc(target_clock_mhz);
                    int bypass = (task.bypass >= 0) ? task.bypass : 4;

                    cfg.params["width"] = width;
                    cfg.params["depth"] = depth;
                    cfg.acc = acc;
                    cfg.bypass = bypass;
                }
                else if (task.type == TelemetryType::HLL)
                {
                    int m = (int)std::pow(1.04 / task.error_bound, 2);
                    int index_bits = (int)std::ceil(std::log2(m));
                    if (index_bits < 4)
                        index_bits = 4;
                    int bypass = (task.bypass >= 0) ? task.bypass : 4;

                    cfg.params["index_bits"] = index_bits;
                    cfg.bypass = bypass;
                }
                cfg.has_condition = task.has_condition;
                cfg.condition = task.condition;
                cfg.has_switch_action = task.has_switch_action;
                cfg.switch_action = task.switch_action;
                cfg.has_endpoint_action = task.has_endpoint_action;
                cfg.endpoint_action = task.endpoint_action;

                // Resolve the .where() predicate's field to a metadata-resident
                // slot. The rx_engine extracts src/dst forwarding keys and the
                // flow id into the metadata side-channel, so a packet filter can
                // read those without widening the metadata struct.
                if (task.where_clause.active)
                {
                    WhereClause wc = task.where_clause;
                    bool is_src = false, is_dst = false;
                    for (const auto &f : ctx.src_fields)
                        if (f.name == wc.field_name)
                            is_src = true;
                    for (const auto &f : ctx.dst_fields)
                        if (f.name == wc.field_name)
                            is_dst = true;
                    bool is_flow = ctx.flow_id_set && ctx.flow_id.name == wc.field_name;

                    if (is_dst)
                        wc.source = FilterSource::DstKey;
                    else if (is_src)
                        wc.source = FilterSource::SrcKey;
                    else if (is_flow)
                        wc.source = FilterSource::FlowId;
                    else
                        throw std::runtime_error(
                            "[SPAC] .where() field '" + wc.field_name +
                            "' is not a forwarding key or flow id; only "
                            "metadata-resident fields can be filtered on.");
                    cfg.where_clause = wc;
                }

                sw.telemetry.push_back(cfg);
            }
        }
        else
        {
            for (const auto &req : sw.requirements)
            {
                if (req.type == RequirementType::Frequency)
                {
                    int width = (int)(2.0 / req.error_bound);
                    if (width < 64)
                        width = 64;
                    TelemetryConfig cfg;
                    cfg.type = TelemetryType::CMS;
                    cfg.params = {{"width", width}, {"depth", 4}};
                    cfg.acc = resolve_cms_acc(target_clock_mhz);
                    cfg.bypass = 4;
                    if (req.field_bound)
                    {
                        cfg.key_name = req.bound_field.name;
                        cfg.key_width = req.bound_field.width;
                    }
                    else if (ctx.flow_id_set)
                    {
                        cfg.key_name = ctx.flow_id.name;
                        cfg.key_width = ctx.flow_id.width;
                    }
                    sw.telemetry.push_back(cfg);
                }
                else if (req.type == RequirementType::Cardinality)
                {
                    int m = (int)std::pow(1.04 / req.error_bound, 2);
                    int index_bits = (int)std::ceil(std::log2(m));
                    if (index_bits < 4)
                        index_bits = 4;
                    TelemetryConfig cfg;
                    cfg.type = TelemetryType::HLL;
                    cfg.params = {{"index_bits", index_bits}};
                    cfg.bypass = 4;
                    if (req.field_bound)
                    {
                        cfg.key_name = req.bound_field.name;
                        cfg.key_width = req.bound_field.width;
                    }
                    sw.telemetry.push_back(cfg);
                }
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

        if (!sw.telemetry.empty())
        {
            std::stringstream json;
            json << " --telemetry-configs '[";
            for (size_t i = 0; i < sw.telemetry.size(); i++)
            {
                const auto &t = sw.telemetry[i];
                if (i > 0)
                    json << ",";
                json << "{\"type\":\"" << (t.type == TelemetryType::CMS ? "CMS" : "HLL") << "\"";
                for (const auto &p : t.params)
                    json << ",\"" << p.first << "\":" << p.second;
                json << ",\"acc\":" << t.acc << ",\"bypass\":" << t.bypass;
                if (!t.key_name.empty())
                    json << ",\"key_name\":\"" << t.key_name << "\""
                         << ",\"key_width\":" << t.key_width;
                if (t.has_condition)
                    json << ",\"condition_threshold\":" << t.condition.threshold;
                if (t.has_endpoint_action)
                    json << ",\"ecn_delay_ns\":" << (int)t.endpoint_action.throttle_pct;
                json << "}";
            }
            json << "]'";
            cmd += json.str();
        }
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

    // Emit the packet-filter (.where()) macros for a sketch. Source and op are
    // emitted as integer codes so the HLS feeder can branch at compile time
    // without depending on the DSL enum definitions. Codes:
    //   source: 0 = src_key, 1 = dst_key, 2 = flow_id
    //   op:     0 = GT, 1 = GTE, 2 = LT, 3 = LTE, 4 = EQ, 5 = NEQ
    inline void emit_filter_defines(std::ofstream &out, const std::string &prefix,
                                    const WhereClause &wc)
    {
        int src_code = 0;
        switch (wc.source)
        {
        case FilterSource::SrcKey: src_code = 0; break;
        case FilterSource::DstKey: src_code = 1; break;
        case FilterSource::FlowId: src_code = 2; break;
        }
        int op_code = 0;
        switch (wc.op)
        {
        case ConditionOp::GT: op_code = 0; break;
        case ConditionOp::GTE: op_code = 1; break;
        case ConditionOp::LT: op_code = 2; break;
        case ConditionOp::LTE: op_code = 3; break;
        case ConditionOp::EQ: op_code = 4; break;
        case ConditionOp::NEQ: op_code = 5; break;
        }
        out << "#define " << prefix << "_HAS_FILTER 1\n";
        out << "#define " << prefix << "_FILTER_FIELD \"" << wc.field_name << "\"\n";
        out << "#define " << prefix << "_FILTER_SOURCE " << src_code << "\n";
        out << "#define " << prefix << "_FILTER_OP " << op_code << "\n";
        out << "#define " << prefix << "_FILTER_VALUE " << wc.value << "\n";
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
                out << "#define CMS_ACC " << t.acc << "\n";
                out << "#define CMS_BYPASS " << t.bypass << "\n";
                if (!t.key_name.empty())
                {
                    out << "#define CMS_KEY_NAME \"" << t.key_name << "\"\n";
                    out << "#define CMS_KEY_WIDTH " << t.key_width << "\n";
                }
                if (t.has_condition)
                {
                    std::string op_str;
                    switch (t.condition.op)
                    {
                    case ConditionOp::GT: op_str = "GT"; break;
                    case ConditionOp::GTE: op_str = "GTE"; break;
                    case ConditionOp::LT: op_str = "LT"; break;
                    case ConditionOp::LTE: op_str = "LTE"; break;
                    case ConditionOp::EQ: op_str = "EQ"; break;
                    case ConditionOp::NEQ: op_str = "NEQ"; break;
                    }
                    out << "#define CMS_CONDITION_OP " << op_str << "\n";
                    out << "#define CMS_CONDITION_THRESHOLD " << t.condition.threshold << "\n";
                }
                if (t.where_clause.active)
                {
                    emit_filter_defines(out, "CMS", t.where_clause);
                }
                if (t.has_switch_action)
                {
                    out << "#define SWITCH_ACTION_FIELD \"" << t.switch_action.field_name << "\"\n";
                    out << "#define SWITCH_ACTION_VALUE " << t.switch_action.value << "\n";
                }
                if (t.has_endpoint_action)
                {
                    out << "#define ENDPOINT_ACTION_THROTTLE_PCT " << t.endpoint_action.throttle_pct << "\n";
                }
            }
            if (t.type == TelemetryType::HLL)
            {
                enable_hll = true;
                out << "#define SPAC_ENABLE_HLL 1\n";
                int index_bits = t.params.count("index_bits") ? t.params.at("index_bits") : 6;
                out << "#define HLL_INDEX_BITS " << index_bits << "\n";
                out << "#define HLL_BYPASS " << t.bypass << "\n";
                if (!t.key_name.empty())
                {
                    out << "#define HLL_KEY_NAME \"" << t.key_name << "\"\n";
                    out << "#define HLL_KEY_WIDTH " << t.key_width << "\n";
                }
                if (t.where_clause.active)
                {
                    emit_filter_defines(out, "HLL", t.where_clause);
                }
            }
        }
        if (enable_cms || enable_hll)
        {
            out << "#define SPAC_ENABLE_TELEMETRY 1\n";
        }

        std::cout << "[SPAC] Generated " << filename << " based on configuration.\n";
    }

    struct TelemetryResources
    {
        int bram = 0, dsp = 0, lut = 0, ff = 0;
        int fmax_mhz = 200, ii = 2, latency = 6;
    };

    TelemetryResources estimate_telemetry_resources(const TelemetryConfig &cfg)
    {
        TelemetryResources r;

        if (cfg.type == TelemetryType::CMS)
        {
            int D = cfg.params.count("depth") ? cfg.params.at("depth") : 4;
            int W = cfg.params.count("width") ? cfg.params.at("width") : 256;
            int ACC = cfg.acc;
            int KW = cfg.key_width > 0 ? cfg.key_width : 5;

            if (KW >= 32)
            {
                if (D <= 2 && W <= 64)
                    r = {4, 0, 4008, 1350, 150, 2, 3};
                else if (D <= 4 && W <= 256 && ACC <= 4)
                    r = {8, 0, 7624, 2085, 150, 2, 3};
                else if (D <= 4 && W <= 256 && ACC <= 8)
                    r = {8, 0, 8298, 2469, 146, 2, 3};
                else
                    r = {32, 0, 14424, 3745, 97, 2, 3};
            }
            else
            {
                int base_lut, base_ff, base_bram;
                if (D <= 2)
                {
                    if (W <= 64)
                    {
                        base_bram = 3;
                        base_lut = ACC <= 4 ? 2582 : 3215;
                        base_ff = ACC <= 4 ? 1603 : 1880;
                    }
                    else if (W <= 256)
                    {
                        base_bram = 3;
                        base_lut = ACC <= 4 ? 2642 : 3275;
                        base_ff = ACC <= 4 ? 1651 : 1928;
                    }
                    else
                    {
                        base_bram = 6;
                        base_lut = ACC <= 4 ? 2666 : 3299;
                        base_ff = ACC <= 4 ? 1685 : 1962;
                    }
                    r.dsp = 2;
                    r.fmax_mhz = ACC <= 4 ? 178 : 149;
                }
                else if (D <= 4)
                {
                    if (W <= 64)
                    {
                        base_bram = 5;
                        base_lut = ACC <= 4 ? 4621 : 5254;
                        base_ff = ACC <= 4 ? 2773 : 3050;
                    }
                    else if (W <= 256)
                    {
                        base_bram = 5;
                        if (ACC <= 2)
                        {
                            base_lut = 4401;
                            base_ff = 2717;
                            r.fmax_mhz = 184;
                        }
                        else if (ACC <= 4)
                        {
                            base_lut = 4713;
                            base_ff = 2857;
                            r.fmax_mhz = 178;
                        }
                        else
                        {
                            base_lut = 5346;
                            base_ff = 3134;
                            r.fmax_mhz = 149;
                        }
                    }
                    else
                    {
                        base_bram = 10;
                        base_lut = ACC <= 4 ? 4769 : 5402;
                        base_ff = ACC <= 4 ? 2932 : 3209;
                        r.fmax_mhz = ACC <= 4 ? 178 : 149;
                    }
                    r.dsp = 6;
                }
                else
                {
                    if (W <= 64)
                    {
                        base_bram = 12;
                        base_lut = ACC <= 4 ? 8079 : 8969;
                        base_ff = ACC <= 4 ? 4466 : 4869;
                    }
                    else if (W <= 256)
                    {
                        base_bram = 12;
                        base_lut = ACC <= 4 ? 8307 : 9197;
                        base_ff = ACC <= 4 ? 4610 : 5029;
                    }
                    else
                    {
                        base_bram = 24;
                        base_lut = ACC <= 4 ? 8395 : 9285;
                        base_ff = ACC <= 4 ? 4721 : 5155;
                    }
                    r.dsp = 8;
                    r.fmax_mhz = 102;
                }
                r.bram = base_bram;
                r.lut = base_lut;
                r.ff = base_ff;
            }
            r.ii = 2;
            r.latency = (KW >= 32) ? 3 : 6;
        }
        else if (cfg.type == TelemetryType::HLL)
        {
            int IB = cfg.params.count("index_bits") ? cfg.params.at("index_bits") : 9;
            int BYP = cfg.bypass;

            if (IB <= 6)
            {
                r = {0, 16, 5068, 646, 51, 1, 1};
                return r;
            }

            if (IB <= 8)
                r.bram = 0;
            else if (IB <= 11)
                r.bram = 2;
            else
                r.bram = 4;

            r.dsp = 16;
            if (BYP == 2)
            {
                r.lut = 1587;
                r.ff = 607;
            }
            else if (BYP == 8)
            {
                r.lut = 2582;
                r.ff = 1010;
            }
            else
            {
                r.lut = 2034;
                r.ff = 790;
            }
            r.fmax_mhz = 136;
            r.ii = 2;
            r.latency = 5;
        }

        return r;
    }
}