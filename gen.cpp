#include "spac_builder.hpp"
#include <cassert>
#include <iostream>
#include <fstream>
#include <string>

using namespace SPAC;

int test_assertions = 0;
int test_failures = 0;

void check(bool condition, const std::string &name)
{
    test_assertions++;
    if (!condition)
    {
        test_failures++;
        std::cerr << "  FAIL: " << name << std::endl;
    }
    else
    {
        std::cout << "  PASS: " << name << std::endl;
    }
}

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

    // ================================================================
    // Stage 2 Tests: Field-Aware DSL API
    // ================================================================

    std::cout << "\n=== Test 1: Field-name lookup ===\n";
    {
        auto f = get_field("src");
        check(f.name == "src", "get_field by name returns correct field");
        check(f.width == 5, "get_field returns correct width");
        check(f.offset == 0, "get_field returns correct offset");

        auto f2 = get_field("len");
        check(f2.name == "len", "get_field 'len' returns correct field");
        check(f2.width == 16, "get_field 'len' returns correct width");

        bool threw = false;
        try { get_field("nonexistent"); }
        catch (const std::runtime_error &) { threw = true; }
        check(threw, "get_field on unknown name throws runtime_error");
    }

    std::cout << "\n=== Test 2: Style C — Backward compatible add_requirement ===\n";
    {
        SwitchConfig sw;
        sw.add_requirement(RequirementType::Frequency, 0.01);

        resolve_telemetry(sw);
        check(sw.telemetry.size() == 1, "Style C produces one telemetry config");
        check(sw.telemetry[0].type == TelemetryType::CMS, "Style C produces CMS config");
        check(sw.telemetry[0].params["width"] >= 64, "Style C CMS width is reasonable");
        check(sw.telemetry[0].params["depth"] == 4, "Style C CMS depth defaults to 4");
        check(sw.telemetry[0].acc >= 4, "Style C CMS_ACC is derived");
        check(sw.telemetry[0].bypass == 4, "Style C CMS_BYPASS is 4");
        check(sw.telemetry[0].key_name == "seq", "Style C defaults key_name to flow_id field");
        check(sw.telemetry[0].key_width == seq.width, "Style C key_width matches flow_id width");
    }

    std::cout << "\n=== Test 3: Style A — Field-aware add_telemetry_task [CMS] ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.01)
            .with_confidence(0.05);

        resolve_telemetry(sw);
        check(sw.telemetry.size() == 1, "Style A produces one telemetry config");
        check(sw.telemetry[0].type == TelemetryType::CMS, "Style A produces CMS config");
        check(sw.telemetry[0].key_name == "seq", "Style A key_name matches tracked field");
        check(sw.telemetry[0].key_width == 5, "Style A key_width is 5");
        check(sw.telemetry[0].acc == 8, "Style A ACC=8 for default 100MHz clock (<178)");
        check(sw.telemetry[0].bypass == 4, "Style A BYPASS is 4");

        int width = sw.telemetry[0].params["width"];
        int depth = sw.telemetry[0].params["depth"];
        check(width >= 64, "Style A CMS width >= 64");
        check(depth >= 2, "Style A CMS depth >= 2");
    }

    std::cout << "\n=== Test 4: Style A — CMS with higher target clock => ACC=4 ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.01);

        resolve_telemetry(sw, 200.0);
        check(sw.telemetry[0].acc == 4, "ACC=4 when target clock >= 178 MHz");
    }

    std::cout << "\n=== Test 5: Style A — Field-aware add_telemetry_task [HLL] ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::HLL)
            .tracking(get_field("src"))
            .with_error(0.05);

        resolve_telemetry(sw);
        check(sw.telemetry.size() == 1, "Style A HLL produces one config");
        check(sw.telemetry[0].type == TelemetryType::HLL, "Style A produces HLL config");
        check(sw.telemetry[0].key_name == "src", "Style A HLL key_name is 'src'");
        check(sw.telemetry[0].key_width == 5, "Style A HLL key_width is 5");
        check(sw.telemetry[0].bypass == 4, "Style A HLL BYPASS is 4");

        int ib = sw.telemetry[0].params["index_bits"];
        check(ib >= 4, "Style A HLL index_bits >= 4");
    }

    std::cout << "\n=== Test 6: Composite key — CMS tracking (src, dst) pairs ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(std::vector<NB::Field>{src, dst})
            .with_error(0.01);

        resolve_telemetry(sw);
        check(sw.telemetry[0].key_width == 10, "Composite key width = 5+5 = 10");
        check(sw.telemetry[0].key_name.find("composite") != std::string::npos,
              "Composite key name contains 'composite'");
        check(sw.telemetry[0].key_name.find("src") != std::string::npos,
              "Composite key name contains 'src'");
        check(sw.telemetry[0].key_name.find("dst") != std::string::npos,
              "Composite key name contains 'dst'");
    }

    std::cout << "\n=== Test 7: Multiple tasks — CMS + HLL on different fields ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.01);
        sw.add_telemetry_task(TelemetryType::HLL)
            .tracking(src)
            .with_error(0.05);

        resolve_telemetry(sw);
        check(sw.telemetry.size() == 2, "Two telemetry configs");
        check(sw.telemetry[0].type == TelemetryType::CMS, "First is CMS");
        check(sw.telemetry[1].type == TelemetryType::HLL, "Second is HLL");
        check(sw.telemetry[0].key_name == "seq", "CMS key is 'seq'");
        check(sw.telemetry[1].key_name == "src", "HLL key is 'src'");
    }

    std::cout << "\n=== Test 8: Style B — Explicit ACC/BYPASS control ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.005)
            .with_confidence(0.01)
            .with_acc(8)
            .with_bypass(8);

        resolve_telemetry(sw);
        check(sw.telemetry[0].acc == 8, "Explicit ACC=8");
        check(sw.telemetry[0].bypass == 8, "Explicit BYPASS=8");
        check(sw.telemetry[0].params["width"] >= 64, "Explicit width derived from epsilon=0.005");
    }

    // ================================================================
    // Test 9: Resource Estimator
    // ================================================================
    std::cout << "\n=== Test 9: C++ estimate_telemetry_resources ===\n";
    {
        // CMS: D=4, W=256, ACC=4, KEY_BITS=5
        TelemetryConfig cms_cfg;
        cms_cfg.type = TelemetryType::CMS;
        cms_cfg.params["depth"] = 4;
        cms_cfg.params["width"] = 256;
        cms_cfg.acc = 4;
        cms_cfg.key_width = 5;

        auto res = estimate_telemetry_resources(cms_cfg);
        check(res.bram == 5, "CMS D=4,W=256 BRAM=5");
        check(res.dsp >= 2 && res.dsp <= 6, "CMS DSP in plausible range");
        check(res.lut >= 4000 && res.lut <= 9000, "CMS LUT in plausible range");
        check(res.ii == 2, "CMS II=2");
        check(res.latency == 6, "CMS latency=6 at KEY_BITS=5");
        check(res.fmax_mhz >= 140, "CMS Fmax reasonable");

        // CMS: D=4, W=256, ACC=4, KEY_BITS=32
        cms_cfg.key_width = 32;
        auto res32 = estimate_telemetry_resources(cms_cfg);
        check(res32.latency == 3, "CMS latency=3 at KEY_BITS=32");
        check(res32.bram == 8, "CMS D=4,W=256,KEY32 BRAM=8");

        // HLL: INDEX_BITS=9, BYPASS=4
        TelemetryConfig hll_cfg;
        hll_cfg.type = TelemetryType::HLL;
        hll_cfg.params["index_bits"] = 9;
        hll_cfg.bypass = 4;

        auto hres = estimate_telemetry_resources(hll_cfg);
        check(hres.bram == 2, "HLL IB=9 BRAM=2");
        check(hres.dsp == 16, "HLL DSP=16");
        check(hres.ii == 2, "HLL II=2");
        check(hres.latency == 5, "HLL latency=5");

        // HLL: INDEX_BITS=6
        hll_cfg.params["index_bits"] = 6;
        auto hres6 = estimate_telemetry_resources(hll_cfg);
        check(hres6.ii == 1, "HLL IB=6 II=1");
        check(hres6.latency == 1, "HLL IB=6 latency=1");
    }

    // ================================================================
    // Test 10: compile_parameters emits new defines
    // ================================================================
    std::cout << "\n=== Test 10: compile_parameters output ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.01);
        sw.add_telemetry_task(TelemetryType::HLL)
            .tracking(src)
            .with_error(0.05);
        sw.hash_policy = HashModuleType::FullLookupTable;
        sw.buffer_policy = BufferType::NBuffersPerPort;
        sw.scheduler = SchedulerType::RoundRobin;

        // Use compile_parameters without DSE (all policies manually specified)
        compile_parameters(sw, "spac_parameters_test.hpp");

        std::ifstream f("spac_parameters_test.hpp");
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        f.close();

        check(content.find("CMS_ACC") != std::string::npos, "CMS_ACC emitted");
        check(content.find("CMS_BYPASS") != std::string::npos, "CMS_BYPASS emitted");
        check(content.find("CMS_KEY_NAME") != std::string::npos, "CMS_KEY_NAME emitted");
        check(content.find("CMS_KEY_WIDTH") != std::string::npos, "CMS_KEY_WIDTH emitted");
        check(content.find("HLL_BYPASS") != std::string::npos, "HLL_BYPASS emitted");
        check(content.find("HLL_KEY_NAME") != std::string::npos, "HLL_KEY_NAME emitted");
        check(content.find("HLL_KEY_WIDTH") != std::string::npos, "HLL_KEY_WIDTH emitted");

        std::cout << "[SPAC] Generated spac_parameters_test.hpp\n";
    }

    // ================================================================
    // Test 11: Condition and Action DSL extensions
    // ================================================================
    std::cout << "\n=== Test 11: Condition and Action DSL ===\n";
    {
        SwitchConfig sw;
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(get_field("seq"))
            .with_error(0.01)
            .with_confidence(0.05)
            .with_condition(ConditionOp::GT, 5000)
            .with_switch_action("ecn_flag", 1)
            .with_endpoint_action(50.0);

        sw.add_telemetry_task(TelemetryType::HLL)
            .tracking(get_field("src"))
            .with_error(0.05)
            .with_condition(ConditionOp::GTE, 16)
            .with_switch_action("ina_enable", 1);

        resolve_telemetry(sw);
        check(sw.telemetry.size() == 2, "Two telemetry configs with condition/action");

        // Check CMS condition/action propagation
        const auto &cms = sw.telemetry[0];
        check(cms.type == TelemetryType::CMS, "First config is CMS");
        check(cms.has_condition, "CMS has condition");
        check(cms.condition.op == ConditionOp::GT, "CMS condition op == GT");
        check(cms.condition.threshold == 5000, "CMS condition threshold == 5000");
        check(cms.has_switch_action, "CMS has switch action");
        check(cms.switch_action.field_name == "ecn_flag", "CMS switch action field = ecn_flag");
        check(cms.switch_action.value == 1, "CMS switch action value == 1");
        check(cms.has_endpoint_action, "CMS has endpoint action");
        check(cms.endpoint_action.throttle_pct == 50.0, "CMS endpoint action throttle == 50%");

        // Check HLL condition/action propagation
        const auto &hll = sw.telemetry[1];
        check(hll.type == TelemetryType::HLL, "Second config is HLL");
        check(hll.has_condition, "HLL has condition");
        check(hll.condition.op == ConditionOp::GTE, "HLL condition op == GTE");
        check(hll.condition.threshold == 16, "HLL condition threshold == 16");
        check(hll.has_switch_action, "HLL has switch action");
        check(!hll.has_endpoint_action, "HLL does not have endpoint action");

        // Test compile_parameters emits condition/action defines
        // Must set all policies manually to avoid DSE
        sw.hash_policy = HashModuleType::FullLookupTable;
        sw.buffer_policy = BufferType::NBuffersPerPort;
        sw.scheduler = SchedulerType::RoundRobin;
        compile_parameters(sw, "spac_conditions_test.hpp");
        std::ifstream f("spac_conditions_test.hpp");
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        f.close();

        check(content.find("CMS_CONDITION_OP") != std::string::npos, "CMS_CONDITION_OP emitted");
        check(content.find("CMS_CONDITION_THRESHOLD") != std::string::npos, "CMS_CONDITION_THRESHOLD emitted");
        check(content.find("SWITCH_ACTION_FIELD") != std::string::npos, "SWITCH_ACTION_FIELD emitted");
        check(content.find("SWITCH_ACTION_VALUE") != std::string::npos, "SWITCH_ACTION_VALUE emitted");
        check(content.find("ENDPOINT_ACTION_THROTTLE_PCT") != std::string::npos, "ENDPOINT_ACTION_THROTTLE_PCT emitted");

        // Test serialization into DSE telemetry-configs JSON
        sw.hash_policy = SPAC::Auto;
        sw.buffer_policy = SPAC::Auto;
        sw.scheduler = SPAC::Auto;
        sw.num_ports = 8;
        sw.topology_file = "simulator/examples/topology/dse_8nodes.csv";
        sw.trace_file = "simulator/examples/trace/burst_traffic.csv";
        compile_parameters(sw, "spac_conditions_dse.hpp");
    }

    // ================================================================
    // Test 12: .where() packet filter DSL extension
    // ================================================================
    std::cout << "\n=== Test 12: .where() packet filter ===\n";
    {
        SwitchConfig sw;
        // Sketchy query analogue:
        //   Select HeavyHitter(flow_id, 0.05) Where Not dst = 7
        sw.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.05)
            .where(dst, ConditionOp::NEQ, 7);

        resolve_telemetry(sw);
        const auto &cms = sw.telemetry[0];
        check(cms.where_clause.active, "where: clause is active");
        check(cms.where_clause.field_name == "dst", "where: field name is 'dst'");
        check(cms.where_clause.source == FilterSource::DstKey,
              "where: 'dst' resolves to DstKey metadata slot");
        check(cms.where_clause.op == ConditionOp::NEQ, "where: op is NEQ");
        check(cms.where_clause.value == 7, "where: value is 7");

        // src field resolves to SrcKey slot
        SwitchConfig sw2;
        sw2.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.05)
            .where(src, ConditionOp::EQ, 3);
        resolve_telemetry(sw2);
        check(sw2.telemetry[0].where_clause.source == FilterSource::SrcKey,
              "where: 'src' resolves to SrcKey slot");

        // flow-id field resolves to FlowId slot
        SwitchConfig sw3;
        sw3.add_telemetry_task(TelemetryType::CMS)
            .tracking(seq)
            .with_error(0.05)
            .where(seq, ConditionOp::GT, 100);
        resolve_telemetry(sw3);
        check(sw3.telemetry[0].where_clause.source == FilterSource::FlowId,
              "where: flow-id field 'seq' resolves to FlowId slot");

        // unknown field throws
        bool threw = false;
        try {
            SwitchConfig sw4;
            sw4.add_telemetry_task(TelemetryType::CMS)
                .tracking(seq)
                .where(NB::Field{"bogus", 8, 0, ""}, ConditionOp::EQ, 1);
            resolve_telemetry(sw4);
        } catch (const std::runtime_error &) { threw = true; }
        check(threw, "where: non-metadata field raises runtime_error");

        // emitted macros
        sw.hash_policy = HashModuleType::FullLookupTable;
        sw.buffer_policy = BufferType::NBuffersPerPort;
        sw.scheduler = SchedulerType::RoundRobin;
        compile_parameters(sw, "spac_parameters_test.hpp");
        std::ifstream f("spac_parameters_test.hpp");
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        f.close();
        check(content.find("CMS_HAS_FILTER 1") != std::string::npos, "where: CMS_HAS_FILTER emitted");
        check(content.find("CMS_FILTER_SOURCE 1") != std::string::npos, "where: CMS_FILTER_SOURCE=1 (dst_key) emitted");
        check(content.find("CMS_FILTER_OP 5") != std::string::npos, "where: CMS_FILTER_OP=5 (NEQ) emitted");
        check(content.find("CMS_FILTER_VALUE 7") != std::string::npos, "where: CMS_FILTER_VALUE=7 emitted");
        check(content.find("CMS_FILTER_FIELD \"dst\"") != std::string::npos, "where: CMS_FILTER_FIELD emitted");
    }

    // ================================================================
    // Test 13: filter predicate operator truth table
    // (mirrors spac_filter::apply in telemetry_opt.hpp; locks op semantics)
    // ================================================================
    std::cout << "\n=== Test 13: filter operator truth table ===\n";
    {
        auto apply = [](long v, int op, long val) -> bool {
            switch (op) {
            case 0: return v >  val;  // GT
            case 1: return v >= val;  // GTE
            case 2: return v <  val;  // LT
            case 3: return v <= val;  // LTE
            case 4: return v == val;  // EQ
            case 5: return v != val;  // NEQ
            default: return true;
            }
        };
        check(apply(10, 0, 5) && !apply(5, 0, 5), "GT (op 0)");
        check(apply(5, 1, 5) && !apply(4, 1, 5), "GTE (op 1)");
        check(apply(4, 2, 5) && !apply(5, 2, 5), "LT (op 2)");
        check(apply(5, 3, 5) && !apply(6, 3, 5), "LTE (op 3)");
        check(apply(5, 4, 5) && !apply(6, 4, 5), "EQ (op 4)");
        check(apply(6, 5, 5) && !apply(5, 5, 5), "NEQ (op 5)");
    }

    // ================================================================
    // Final: Run the full DSE pipeline (original behavior)
    // ================================================================
    std::cout << "\n=== Running full DSE pipeline (Style C, backward compat) ===\n";
    {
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
    }

    // ================================================================
    std::cout << "\n========================================\n";
    std::cout << "Test results: " << (test_assertions - test_failures) << "/"
              << test_assertions << " passed";
    if (test_failures > 0)
        std::cout << ", " << test_failures << " FAILED";
    std::cout << std::endl;

    return test_failures > 0 ? 1 : 0;
}
