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
