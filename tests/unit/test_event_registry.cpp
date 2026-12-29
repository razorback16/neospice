#include <gtest/gtest.h>
#include "event/models/registry.hpp"
#include "event/models/digital/factory.hpp"

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "devices/isource.hpp"
#include "devices/vsource.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "framework/comparator.hpp"
#include "framework/ngspice_runner.hpp"
#include "output/raw_writer.hpp"
#include "parser/netlist_parser.hpp"
#include "parser/xspice_a_card.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

using namespace neospice::event::models;

namespace {

const ParamSpec* param(const CodeModelSpec& s, const char* name) {
    for (int i = 0; i < s.num_params; ++i)
        if (std::strcmp(s.params[i].name, name) == 0) return &s.params[i];
    return nullptr;
}

// Compares a default with the literal text in the .ifs, through strtod.
void expect_default(const CodeModelSpec& s, const char* name, const char* ifs_text) {
    const ParamSpec* p = param(s, name);
    ASSERT_NE(p, nullptr) << name;
    ASSERT_EQ(p->num_defaults, 1) << name;
    EXPECT_EQ(p->defaults[0].type, DataType::Real);
    EXPECT_STREQ(p->defaults[0].literal, ifs_text);
    EXPECT_EQ(p->defaults[0].rvalue, std::strtod(ifs_text, nullptr)) << name;
    EXPECT_TRUE(p->null_allowed) << name;
}

}  // namespace

TEST(EventRegistry, UnknownAndCaseInsensitive) {
    EXPECT_EQ(find_code_model("nonexistent").spec, nullptr);
    EXPECT_EQ(find_code_model("").spec, nullptr);
    auto r = find_code_model("D_NAND");
    ASSERT_NE(r.spec, nullptr);
    EXPECT_STREQ(r.spec->spice_model_name, "d_nand");
    EXPECT_STREQ(r.spec->c_function_name, "cm_d_nand");
}

TEST(EventRegistry, AllInScopeModelsPresentAndTranslatedAsFactoryHas) {
    const char* names[] = {
        "adc_bridge", "dac_bridge", "bidi_bridge", "d_and", "d_or", "d_nand",
        "d_nor", "d_xor", "d_xnor", "d_buffer", "d_inverter", "d_tristate",
        "d_pullup", "d_pulldown", "d_open_c", "d_open_e", "d_dff", "d_jkff",
        "d_dlatch", "d_srlatch", "d_tff", "d_srff", "d_osc", "d_source",
        "d_state", "d_ram", "d_fdiv", "d_pwm", "d_lut", "d_genlut",
        "d_process", "d_cosim",
        // appended xtraevt models (icm/xtraevt/modpath.lst)
        "d_to_real", "real_delay", "real_gain", "real_to_v"};
    EXPECT_EQ(kCodeModelSpecCount, sizeof(names) / sizeof(names[0]));
    for (const char* n : names) {
        auto r = find_code_model(n);
        ASSERT_NE(r.spec, nullptr) << n;
        // implemented exactly when the digital factory has a translation.
        EXPECT_EQ(r.implemented, digital::make_model(n) != nullptr) << n;
    }
    EXPECT_TRUE(find_code_model("d_nand").implemented);
    EXPECT_TRUE(find_code_model("adc_bridge").implemented);
    EXPECT_TRUE(find_code_model("d_tff").implemented);
    EXPECT_TRUE(find_code_model("d_srff").implemented);
    EXPECT_TRUE(find_code_model("d_osc").implemented);
    EXPECT_TRUE(find_code_model("d_genlut").implemented);
}

TEST(EventRegistry, NandPortsAndDefaults) {
    const CodeModelSpec& s = *find_code_model("d_nand").spec;
    ASSERT_EQ(s.num_ports, 2);
    EXPECT_STREQ(s.ports[0].name, "in");
    EXPECT_EQ(s.ports[0].direction, Direction::In);
    EXPECT_TRUE(s.ports[0].is_array);
    EXPECT_TRUE(s.ports[0].has_lower_bound);
    EXPECT_EQ(s.ports[0].lower_bound, 2);
    EXPECT_FALSE(s.ports[0].has_upper_bound);
    EXPECT_EQ(s.ports[0].default_type, PortType::Digital);
    ASSERT_EQ(s.ports[0].num_allowed_types, 1);
    EXPECT_EQ(s.ports[0].allowed_types[0].type, PortType::Digital);
    EXPECT_FALSE(s.ports[0].null_allowed);
    EXPECT_EQ(s.ports[1].direction, Direction::Out);
    EXPECT_FALSE(s.ports[1].is_array);

    expect_default(s, "rise_delay", "1.0e-9");
    expect_default(s, "fall_delay", "1.0e-9");
    expect_default(s, "input_load", "1.0e-12");
    const ParamSpec* rd = param(s, "rise_delay");
    EXPECT_TRUE(rd->has_lower_limit);
    EXPECT_EQ(rd->lower_limit.rvalue, 1e-12);
    EXPECT_FALSE(rd->has_upper_limit);

    const ParamSpec* fam = param(s, "family");
    ASSERT_NE(fam, nullptr);
    EXPECT_EQ(fam->type, DataType::String);
    EXPECT_EQ(fam->num_defaults, 0);
    const ParamSpec* in = param(s, "inertial_delay");
    EXPECT_EQ(in->type, DataType::Boolean);
    EXPECT_FALSE(in->defaults[0].bvalue);

    ASSERT_EQ(s.num_static_vars, 1);
    EXPECT_STREQ(s.static_vars[0].name, "is_inertial");
    EXPECT_EQ(s.static_vars[0].type, DataType::Boolean);
}

TEST(EventRegistry, AdcBridgeDefaults) {
    const CodeModelSpec& s = *find_code_model("adc_bridge").spec;
    expect_default(s, "in_low", "0.1");
    expect_default(s, "in_high", "0.9");
    ASSERT_EQ(s.num_ports, 2);
    EXPECT_EQ(s.ports[0].default_type, PortType::Voltage);
    EXPECT_EQ(s.ports[1].default_type, PortType::Digital);
}

TEST(EventRegistry, DacBridgeDefaults) {
    const CodeModelSpec& s = *find_code_model("dac_bridge").spec;
    expect_default(s, "out_low", "0.0");
    expect_default(s, "out_high", "1.0");
    expect_default(s, "out_undef", "0.5");
    expect_default(s, "input_load", "1.0e-12");
    expect_default(s, "t_rise", "1.0e-9");
    expect_default(s, "t_fall", "1.0e-9");
    ASSERT_EQ(s.num_ports, 2);
    EXPECT_EQ(s.ports[1].default_type, PortType::Voltage);
    ASSERT_EQ(s.ports[1].num_allowed_types, 4);
    EXPECT_EQ(s.ports[1].allowed_types[0].type, PortType::Voltage);
    EXPECT_EQ(s.ports[1].allowed_types[1].type, PortType::DiffVoltage);
    EXPECT_EQ(s.ports[1].allowed_types[2].type, PortType::Current);
    EXPECT_EQ(s.ports[1].allowed_types[3].type, PortType::DiffCurrent);
    EXPECT_STREQ(s.ports[1].allowed_types[1].name, "vd");
}

TEST(EventRegistry, ArrayParametersWithDefaults) {
    const CodeModelSpec& s = *find_code_model("d_osc").spec;
    const ParamSpec* c = param(s, "cntl_array");
    ASSERT_NE(c, nullptr);
    EXPECT_TRUE(c->is_array);
    EXPECT_EQ(c->num_defaults, 2);
    EXPECT_STREQ(c->defaults[0].literal, "0.0");
    EXPECT_STREQ(c->defaults[1].literal, "1.0");
    EXPECT_TRUE(c->has_lower_bound);
    EXPECT_EQ(c->lower_bound, 2);
    const CodeModelSpec& src = *find_code_model("d_source").spec;
    EXPECT_STREQ(param(src, "input_file")->defaults[0].svalue, "source.txt");
    EXPECT_EQ(src.static_vars[0].type, DataType::Pointer);
}

// ---------------------------------------------------------------------------
// The analog code models gain and summer (xspice/icm/analog). They are not
// event-kernel models: the digital ifspec set of this registry does not hold
// them. The parser reads their cards with the lowered analog set
// (parser/xspice_a_card.hpp) and builds MIF devices (devices/xspice_analog)
// at their analog.cm DEVices[] slots.
// ---------------------------------------------------------------------------

namespace {

std::string lower_name(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string circuits_path(const std::string& rel) {
    return std::string(TEST_CIRCUITS_DIR) + "/" + rel;
}

}  // namespace

TEST(AnalogCodeModels, GainAndSummerTablesAndTranslations) {
    EXPECT_EQ(find_code_model("gain").spec, nullptr);
    EXPECT_EQ(find_code_model("summer").spec, nullptr);

    const CodeModelSpec* g = neospice::xspice::find_lowered_code_model("GAIN");
    ASSERT_NE(g, nullptr);
    EXPECT_STREQ(g->c_function_name, "cm_gain");
    ASSERT_EQ(g->num_ports, 2);
    EXPECT_EQ(g->ports[0].num_allowed_types, 5);  // v vd i id vnam
    EXPECT_EQ(g->ports[1].num_allowed_types, 4);  // v vd i id
    ASSERT_EQ(g->num_params, 7);
    expect_default(*g, "in_offset", "0.0");
    expect_default(*g, "gain", "1.0");
    expect_default(*g, "out_offset", "0.0");

    const CodeModelSpec* s = neospice::xspice::find_lowered_code_model("summer");
    ASSERT_NE(s, nullptr);
    EXPECT_STREQ(s->c_function_name, "cm_summer");
    EXPECT_TRUE(s->ports[0].is_array);
    EXPECT_EQ(s->ports[0].lower_bound, 2);
    const ParamSpec* in_gain = param(*s, "in_gain");
    ASSERT_NE(in_gain, nullptr);
    EXPECT_TRUE(in_gain->is_array);
    EXPECT_TRUE(in_gain->has_conn_ref);
    EXPECT_EQ(in_gain->conn_ref, 0);
    expect_default(*s, "out_gain", "1.0");

    using neospice::NgspiceDeviceType;
    using neospice::XspiceHybridDevice;
    EXPECT_EQ(XspiceHybridDevice::device_type_for("Gain"), NgspiceDeviceType::xspice_gain);
    EXPECT_EQ(XspiceHybridDevice::device_type_for("summer"), NgspiceDeviceType::xspice_summer);
    EXPECT_NE(neospice::xspice_analog::make_model("GAIN"), nullptr);
    EXPECT_NE(neospice::xspice_analog::make_model("summer"), nullptr);
    EXPECT_NE(neospice::xspice_analog::make_model("spice2poly"), nullptr);
}

// cm_gain and cm_summer (cfunc.mod:114-129, 113-149) through a CallContext:
// output, partials and AC gains, with ngspice's expression order.
TEST(AnalogCodeModels, GainAndSummerCallBodies) {
    using namespace neospice::event;
    NodeTypeRegistry types;
    EventKernel kernel(types);
    auto make_inst = [](const EventModel& m, int inputs, std::vector<std::vector<double>> params) {
        MifInstance inst;
        inst.model = &m;
        MifConnData in, out;
        in.is_null = false;
        in.is_input = true;
        in.size = inputs;
        in.port.resize(static_cast<std::size_t>(inputs));
        out.is_null = false;
        out.is_output = true;
        out.size = 1;
        out.port.resize(1);
        out.port[0].partial.assign(2, std::vector<double>(static_cast<std::size_t>(inputs), 0.0));
        out.port[0].ac_gain.assign(
            2, std::vector<std::complex<double>>(static_cast<std::size_t>(inputs)));
        inst.conn = {in, out};
        for (const auto& p : params) {
            MifParamData pd;
            pd.is_null = false;
            pd.size = static_cast<int>(p.size());
            for (double v : p) {
                MifValue mv;
                mv.rvalue = v;
                pd.element.push_back(mv);
            }
            inst.param.push_back(pd);
        }
        return inst;
    };

    const auto gain = neospice::xspice_analog::make_gain();
    MifInstance g = make_inst(*gain, 1, {{0.1}, {2.5}, {-0.2}, {0}, {0}, {0}, {1}});
    g.conn[0].port[0].input_rvalue = 0.7;
    MifCircuitData dc;
    dc.anal_type = Analysis::Dc;
    CallContext cg(kernel, g, dc);
    gain->call(cg);
    EXPECT_EQ(g.conn[1].port[0].output_rvalue, -0.2 + 2.5 * (0.7 + 0.1));
    EXPECT_EQ(g.conn[1].port[0].partial[0][0], 2.5);
    MifCircuitData ac;
    ac.anal_type = Analysis::Ac;
    CallContext cga(kernel, g, ac);
    gain->call(cga);
    EXPECT_EQ(g.conn[1].port[0].ac_gain[0][0], std::complex<double>(2.5, 0.0));

    const auto summer = neospice::xspice_analog::make_summer();
    MifInstance s = make_inst(*summer, 3, {{0, 0.1, -0.3}, {1, -2, 0.5}, {1.5}, {0.05}});
    const double in[3] = {0.4, -1.25, 3.0};
    for (int i = 0; i < 3; ++i) s.conn[0].port[static_cast<std::size_t>(i)].input_rvalue = in[i];
    CallContext cs(kernel, s, dc);
    summer->call(cs);
    double acc = 0.0;
    acc = acc + 1.0 * (0.4 + 0.0);
    acc = acc + -2.0 * (-1.25 + 0.1);
    acc = acc + 0.5 * (3.0 + -0.3);
    EXPECT_EQ(s.conn[1].port[0].output_rvalue, acc * 1.5 + 0.05);
    EXPECT_EQ(s.conn[1].port[0].partial[0][1], -2.0 * 1.5);
    CallContext csa(kernel, s, ac);
    summer->call(csa);
    EXPECT_EQ(s.conn[1].port[0].ac_gain[0][2], std::complex<double>(0.5 * 1.5, 0.0));
}

// The load order ngspice 47 prints for this deck (the analog_call order of
// its event trace, instrumented CLI): a2 a3 a1 (gain, slot 56: models in
// reverse order of first use, instances in reverse card order), a4 (pwl,
// 64), a5 (summer, 68), a6 (adc_bridge, 77).
TEST(AnalogCodeModels, LoadSlotsFollowAnalogCmOrder) {
    const std::string deck =
        "load order of gain, pwl and summer\n"
        "v1 in 0 dc 0.5\nr1 in 0 1k\n"
        "a1 in o1 gm1\na2 in o2 gm2\na3 in o3 gm1\na4 in o4 pm\n"
        "a5 [in o1] o5 sm\na6 [in] [d] adc\n"
        ".model gm1 gain(gain=2)\n.model gm2 gain(gain=3)\n"
        ".model pm pwl(x_array=[-1 1] y_array=[-1 1])\n.model sm summer\n"
        ".model adc adc_bridge\n"
        "r2 o1 0 1k\nr3 o2 0 1k\nr4 o3 0 1k\nr5 o4 0 1k\nr6 o5 0 1k\n"
        ".tran 1u 2u\n.end\n";
    neospice::Simulator sim;
    neospice::Circuit ckt = sim.parse(deck);
    ckt.finalize_if_needed();
    std::vector<std::string> xs;
    for (const neospice::Device* dev : ckt.device_load_order()) {
        const std::string n = lower_name(dev->name());
        if (n[0] == 'a') xs.push_back(n);
    }
    EXPECT_EQ(xs, (std::vector<std::string>{"a2", "a3", "a1", "a4", "a5", "a6"}));
}

namespace {

// The analog vectors of ngspice 47's raw file for the gain_summer decks
// (`ngspice -b gain_summer_<a>.cir -r out.raw`, the checksum-pinned 47 CLI),
// after the scale column: the node equations, then the current equations in
// CKTsetup order (v2 and v1, then MIFsetup's branches of gain a3 and a1 and
// summer a6 and a5, mifsetup.c:301-358), labelled by outitf.c guess_type and
// fileInit_pass2 (:953-1041): a #branch name is cut to i(<name>), a current
// input's #ibranch name is a voltage.
const std::vector<std::string> kGainSummerRawVectors = {
    "v(in)\tvoltage",   "v(in2)\tvoltage",  "v(out1)\tvoltage",
    "v(out2)\tvoltage", "v(mid)\tvoltage",  "v(out3)\tvoltage",
    "v(out4)\tvoltage", "v(out5)\tvoltage", "v(mid2)\tvoltage",
    "v(out6)\tvoltage", "v(out6n)\tvoltage", "i(v2)\tcurrent",
    "i(v1)\tcurrent",   "v(a3#ibranch_0_0)\tvoltage", "i(a3)\tcurrent",
    "i(a1)\tcurrent",   "v(a6#ibranch_0_1)\tvoltage", "i(a5)\tcurrent"};

// The variable lines ("<label>\t<type>") after the scale of the raw file
// neospice writes for `result`.
template <class Result>
std::vector<std::string> raw_vectors(const Result& result, const std::string& stem) {
    const std::string path = ::testing::TempDir() + "/neospice_" + stem + ".raw";
    neospice::write_raw(path, result);
    std::ifstream in(path, std::ios::binary);
    std::string line;
    std::vector<std::string> out;
    bool vars = false;
    while (std::getline(in, line)) {
        if (line == "Binary:") break;
        if (line == "Variables:") {
            vars = true;
            continue;
        }
        if (!vars) continue;
        // "\t<index>\t<label>\t<type>[\tgrid=3]"
        std::vector<std::string> f;
        std::size_t p = 0;
        while (p <= line.size()) {
            const std::size_t q = line.find('\t', p);
            f.push_back(line.substr(p, q == std::string::npos ? std::string::npos : q - p));
            if (q == std::string::npos) break;
            p = q + 1;
        }
        if (f.size() >= 4 && f[1] != "0") out.push_back(f[2] + "\t" + f[3]);
    }
    std::remove(path.c_str());
    return out;
}

}  // namespace

TEST(AnalogCodeModels, GainSummerDcSweepMatchesNgspice47) {
    const auto path = circuits_path("mixed_signal/xspice_direct/gain_summer_dc.cir");
    neospice::NgspiceRunner ngspice;
    auto expected = ngspice.run_dc_sweep(path);
    ASSERT_FALSE(expected.sweep_values.empty()) << ngspice.diagnostics();
    neospice::Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<neospice::DCSweepResult>(run.analysis));
    const auto& actual = std::get<neospice::DCSweepResult>(run.analysis);
    // Every vector ngspice 47 publishes, under the same name.
    EXPECT_EQ(actual.signal_names(), expected.signal_names());
    const auto cmp = neospice::compare_dc_sweep(expected, actual, {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), 18u);
    EXPECT_EQ(raw_vectors(actual, "gain_summer_dc"), kGainSummerRawVectors);
}

TEST(AnalogCodeModels, GainSummerTransientMatchesNgspice47) {
    const auto path = circuits_path("mixed_signal/xspice_direct/gain_summer_tran.cir");
    neospice::NgspiceRunner ngspice;
    auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    neospice::Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<neospice::TransientResult>(run.analysis));
    const auto& actual = std::get<neospice::TransientResult>(run.analysis);
    ASSERT_EQ(actual.time, expected.time);
    EXPECT_EQ(actual.signal_names(), expected.signal_names());
    const auto cmp = neospice::compare_transient(expected, actual, {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), 18u);
    EXPECT_EQ(raw_vectors(actual, "gain_summer_tran"), kGainSummerRawVectors);
}

TEST(AnalogCodeModels, GainSummerAcMatchesNgspice47) {
    const auto path = circuits_path("mixed_signal/xspice_direct/gain_summer_ac.cir");
    neospice::NgspiceRunner ngspice;
    auto expected = ngspice.run_ac(path);
    ASSERT_TRUE(expected.status.converged) << ngspice.diagnostics();
    neospice::Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<neospice::ACResult>(run.analysis));
    const auto& actual = std::get<neospice::ACResult>(run.analysis);
    EXPECT_EQ(actual.signal_names(), expected.signal_names());
    const auto cmp = neospice::compare_ac(expected, actual, {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
    EXPECT_EQ(cmp.signals.size(), 18u);
    EXPECT_EQ(raw_vectors(actual, "gain_summer_ac"), kGainSummerRawVectors);
}

// An event hybrid whose only analog input is %vnam makes no branch, yet
// MIFsetup still finds the source's branch for it (CKTfndBranch,
// mifsetup.c:368-377), so the bridge reads i(v1). The golden
// (tran/goldens/vnam_input, ngspice 47 trace CLI) has v(o) from 0 to 1;
// reading 0 instead of i(v1) left d at 1 and v(o) at 1 throughout.
TEST(XspiceHybridSetup, VnamOnlyInputReadsTheSourceBranch) {
    const auto path = circuits_path("mixed_signal/tran/vnam_input.cir");
    neospice::Simulator sim;
    auto ckt = sim.load(path);
    ckt.finalize_if_needed();
    const neospice::Device* v1 = ckt.find_device_ptr("v1");
    ASSERT_NE(v1, nullptr);
    const neospice::XspiceHybridDevice* adc = nullptr;
    for (const neospice::Device* dev : ckt.device_load_order())
        if (lower_name(dev->name()) == "aadc")
            adc = dynamic_cast<const neospice::XspiceHybridDevice*>(dev);
    ASSERT_NE(adc, nullptr);
    EXPECT_TRUE(adc->adapter().branches().empty());
    EXPECT_EQ(adc->extra_vars(), 0);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<neospice::TransientResult>(run.analysis));
    const auto& vo = std::get<neospice::TransientResult>(run.analysis).voltage("o");
    ASSERT_FALSE(vo.empty());
    EXPECT_EQ(*std::min_element(vo.begin(), vo.end()), 0.0);
    EXPECT_EQ(*std::max_element(vo.begin(), vo.end()), 1.0);
}

// MIF_INP2A's port-type check (mif_inp2.c) for a digital port on gain:
// ngspice 47 prints "Port type d is invalid" (examples/xspice bad_io_type).
TEST(AnalogCodeModels, DigitalPortOnGainIsRejected) {
    neospice::NetlistParser p;
    try {
        p.parse("t\nv1 1 0 1\nr1 1 0 1k\na1 1 %d 2 g\n.model g gain(gain=10)\nr2 2 0 1k\n"
                ".tran 1u 10u\n.end\n");
        FAIL() << "expected an error";
    } catch (const std::exception& e) {
        EXPECT_NE(std::string(e.what()).find("Port type d is invalid"), std::string::npos)
            << e.what();
    }
}

// ---------------------------------------------------------------------------
// Source PWL vectors written with inner parentheses, `PWL( (t v) (t v) )`
// (ngspice examples/xspice digital_models1). INPgetValue reads the vector
// with INPevaluate/INPgetUTok, which skip '(' and ')' (inpgtok.c:41-57), so
// the inner parentheses only separate numbers.
// ---------------------------------------------------------------------------

TEST(SourcePwlSyntax, InnerParenthesesReadAsTheFlatVector) {
    neospice::NetlistParser p;
    neospice::Circuit ckt = p.parse(
        "t\n"
        "v1 a 0 DC PWL( (0 0.0) (2 0.0) (2.0000000001 1.0) (3 1.0) )\n"
        "v2 b 0 DC PWL(0 0.0 2 0.0 2.0000000001 1.0 3 1.0)\n"
        "v3 c 0 PWL( (0 0.0) (1.0 0.0)\n+ (1.0000000001 1.0) (2 1.0) )\n"
        "v4 d 0 pwl(0 0 1.0 0 1.0000000001 1.0 2 1.0)\n"
        "i1 0 e DC PWL( (0 0) (0.5 1m) (1.5 -2m) (4 3m) )\n"
        "i2 0 f pwl(0 0 0.5 1m 1.5 -2m 4 3m)\n"
        "i3 0 g pwl((0 0)(1 1m)(2 0)) r=0\n"
        "i4 0 h pwl(0 0 1 1m 2 0) r=0\n"
        "r1 a 0 1\nr2 b 0 1\nr3 c 0 1\nr4 d 0 1\nr5 e 0 1\nr6 f 0 1\nr7 g 0 1\nr8 h 0 1\n"
        ".tran 10m 4\n.end\n");
    auto vs = [&](const char* n) {
        auto* d = dynamic_cast<neospice::VSource*>(ckt.find_device_ptr(n));
        EXPECT_NE(d, nullptr) << n;
        d->resolve_defaults(10e-3, 4.0);
        return d;
    };
    auto is = [&](const char* n) {
        auto* d = dynamic_cast<neospice::ISource*>(ckt.find_device_ptr(n));
        EXPECT_NE(d, nullptr) << n;
        d->resolve_defaults(10e-3, 4.0);
        return d;
    };
    const neospice::VSource* v1 = vs("v1");
    const neospice::VSource* v2 = vs("v2");
    const neospice::VSource* v3 = vs("v3");
    const neospice::VSource* v4 = vs("v4");
    const neospice::ISource* i1 = is("i1");
    const neospice::ISource* i2 = is("i2");
    const neospice::ISource* i3 = is("i3");
    const neospice::ISource* i4 = is("i4");
    // "DC PWL(": INPevaluate fails on PWL, so DC reads 0 (inpgval.c:33-35).
    EXPECT_TRUE(v1->dc_given());
    EXPECT_EQ(v1->dc_value(), 0.0);
    EXPECT_EQ(v1->get_breakpoints(0.0, 4.0), v2->get_breakpoints(0.0, 4.0));
    EXPECT_EQ(v3->get_breakpoints(0.0, 4.0), v4->get_breakpoints(0.0, 4.0));
    EXPECT_EQ(i1->get_breakpoints(0.0, 4.0), i2->get_breakpoints(0.0, 4.0));
    EXPECT_EQ(i3->get_breakpoints(0.0, 4.0), i4->get_breakpoints(0.0, 4.0));
    for (double t = 0.0; t <= 4.0; t += 0.0625) {
        EXPECT_EQ(v1->value_at(t), v2->value_at(t)) << t;
        EXPECT_EQ(v3->value_at(t), v4->value_at(t)) << t;
        EXPECT_EQ(i1->value_at(t), i2->value_at(t)) << t;
        EXPECT_EQ(i3->value_at(t), i4->value_at(t)) << t;
    }
    EXPECT_EQ(v1->value_at(2.5), 1.0);
    EXPECT_EQ(i3->value_at(2.5), 1e-3 * 0.5);
}

TEST(SourcePwlSyntax, InnerParenthesesTransientMatchesNgspice47) {
    const auto path = circuits_path("mixed_signal/sources/source_pwl_nested.cir");
    neospice::NgspiceRunner ngspice;
    const auto expected = ngspice.run_transient(path);
    ASSERT_FALSE(expected.time.empty()) << ngspice.diagnostics();
    neospice::Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    ASSERT_TRUE(std::holds_alternative<neospice::TransientResult>(run.analysis));
    const auto& actual = std::get<neospice::TransientResult>(run.analysis);
    ASSERT_EQ(actual.time, expected.time);
    const auto cmp = neospice::compare_transient(expected, actual, {1e-12, 1e-18});
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}
