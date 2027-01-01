// A study worker runs its samples on one circuit when the circuit can restart
// exactly (Circuit::restart). These tests compare such a circuit with a new one
// for each sample, bit for bit.
#include "api/neospice.hpp"
#include "parser/netlist_parser.hpp"
#include <gtest/gtest.h>
#include <algorithm>
#include <complex>
#include <map>
#include <string>
#include <vector>

using namespace neospice;

namespace {

// The numbers of a result, in a fixed order. Equality is exact; NaN equals NaN.
struct Numbers {
    std::vector<double> values;
    void add(double x) { values.push_back(x); }
    void add(std::complex<double> x) { add(x.real()), add(x.imag()); }
    template <class T> void add(const std::vector<T>& v) { for (const auto& x : v) add(x); }
    template <class K, class V> void add(const std::map<K, V>& m) { for (const auto& [k, v] : m) add(v); }

    void operator()(const std::monostate&) {}
    void operator()(const DCResult& r) { add(r.node_voltages_dense), add(r.branch_currents); add(r.status.iterations); }
    void operator()(const TransientResult& r) { add(r.time), add(r.voltages), add(r.currents); add(r.rejected_steps); }
    void operator()(const ACResult& r) { add(r.frequency), add(r.voltages), add(r.currents); }
    void operator()(const DCSweepResult& r) { add(r.sweep_values), add(r.voltages), add(r.currents); }
    void operator()(const NoiseResult& r) { add(r.output_noise_density), add(r.input_noise_density), add(r.device_noise); }
    void operator()(const TFResult& r) { add(r.transfer_function), add(r.input_impedance), add(r.output_impedance); }
    void operator()(const SensResult& r) { for (const auto& e : r.entries) add(e.sensitivity); }
    void operator()(const PZResult& r) { add(r.poles), add(r.zeros); }
};

bool same(const std::vector<double>& a, const std::vector<double>& b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](double x, double y) { return x == y || (x != x && y != y); });
}

struct Outcome {
    std::vector<double> numbers;
    std::string error;
    bool operator==(const Outcome& o) const { return same(numbers, o.numbers) && error == o.error; }
};

Outcome run(Circuit& circuit) {
    try {
        const auto result = Simulator().run(circuit);
        Numbers n;
        for (const auto& a : result.earlier_analyses) std::visit(n, a);
        std::visit(n, result.analysis);
        return {std::move(n.values), {}};
    } catch (const std::exception& e) {
        return {{}, e.what()};
    }
}

// A sample: a factor on the first elements of each kind, and a temperature step.
struct Sample {
    double factor, heat;
};

enum class Reuse { Same, Different, Refused, NotRun };

Reuse check(const std::string& deck) {
    PreparedNetlist prepared;
    std::vector<std::pair<std::string, double>> values;
    const auto build = [&] { return NetlistParser().parse_prepared(prepared); };
    try {
        prepared = NetlistParser().prepare_file(deck);
        Circuit circuit = build();
        if (circuit.analyses.empty() || !circuit.step_commands.empty()) return Reuse::NotRun;
        std::map<std::string, int> seen;
        for (const auto& name : circuit.device_names()) {
            const DeviceInfo info = circuit.device_info(name);
            if (info.value && std::string("RCLVI").find(info.type) != std::string::npos &&
                seen[info.type]++ < 2)
                values.emplace_back(name, *info.value);
        }
    } catch (const std::exception&) {
        return Reuse::NotRun;
    }
    const auto apply = [&](Circuit& circuit, const Sample& s) {
        for (const auto& [name, value] : values) circuit.set_param(name, value * s.factor);
        circuit.options.temp += s.heat;
    };
    const std::vector<Sample> samples{{1.07, 0}, {1, 0}, {1.07, 40}, {1, 0}, {1.07, 0}};
    Circuit reused = build();
    const auto start = reused.start_state();
    for (const Sample& s : samples) {
        if (!reused.restart(start)) return Reuse::Refused;
        apply(reused, s);
        Circuit fresh = build();
        apply(fresh, s);
        if (!(run(reused) == run(fresh))) return Reuse::Different;
    }
    return Reuse::Same;
}

void expect_reused(const std::string& name) {
    EXPECT_EQ(check(std::string(TEST_CIRCUITS_DIR) + "/" + name + ".cir"), Reuse::Same) << name;
}

double out(const SweepSample& s) {
    if (!s.result) throw std::runtime_error(s.error);
    return std::get<DCResult>(s.result->analysis).voltage("out");
}

} // namespace

// Each device type that restart() accepts, with the analyses its decks have.
TEST(StudyReuse, RestartedCircuitGivesTheBitsOfANewOne) {
    for (const char* deck : {
             "resistor_model", "resistor_temp", "resistor_divider_noise", "rc_ac", "rc_lowpass",
             "rlc_underdamped", "coupled_inductor_ac", "coupled_inductor_transient",
             "multiplicity47_cl_tran_uic", "dctran47_gear_exact", "tf_resistive_divider",
             "sens_divider", "pulse47_isrc", "pwl47_repeat_delay", "exp_source", "sffm_source",
             "am_source", "dc_sweep_temperature", "dc_nested", "cccs_poly", "ccvs_poly",
             "asrc_ddt", "asrc_idt", "asrc_temper", "asrc_ac_gain", "asrc_node_named_as_param",
             "switch_hysteresis", "noise47_switch", "diode_iv", "diode_transient", "diode_noise",
             "diode_soft_recovery_tran", "diode_breakdown_temperature", "bjt_temperature_models",
             "bjt_quasi_saturation_tran", "bjt_ac_excess_phase", "bjt_ce_noise", "vbic_ac",
             "vbic_transient", "vbic_selfheat_dc", "jfet_temp", "jfet_n2_tran", "jfet2_njf_tran",
             "jfet2_ps_dispersion_ac", "mes_tran", "mes_noise_hot", "mos1_nmos_transient",
             "mos1_instance_temperature", "mos2_nmos_ac", "mos2_temperature_multiplier",
             "mos3_nmos_transient", "mos3_noise_nlev3", "mos9_nmos_ac", "vdmos_transient_charge",
             "vdmos_instance_temperature", "vdmos_thermal_selfheat", "bsim3_cmos_inverter",
             "bsim3_acnqs_ac", "bsim3_acm12_tran", "bsim4_mult_tran", "bsim4_ketac_ac",
             "bsim4v5_inverter_tran", "bsim4v5_nqs_ac", "bsim4v6_uic_tran", "bsim4v6_wpe_op",
             "bsim4v7_lod_mulu0_op", "nmos_noise_tnoi2", "nmos_rbodymod", "uic_getic_bjt",
             "uic_getic_bsim4v7", "ths4131_diff_amp", "opa1632_test"})
        expect_reused(deck);
}

// Model cards that change at each temperature update, and devices that are not
// on the list, must be refused.
TEST(StudyReuse, OtherCircuitsAreRefused) {
    for (const char* deck : {"bsim3v32_v32_sidewall_ac", "noise47_hisim2_ign_temp",
                             "zcard47_level_selection", "ltra47_rlc_rc_bias"})
        EXPECT_EQ(check(std::string(TEST_CIRCUITS_DIR) + "/" + deck + ".cir"), Reuse::Refused) << deck;
    for (const char* card : {"q1 c b 0 0 vm temp=30", "q1 c b 0 0 vm temp=30 dtemp=5"}) {
        Circuit circuit = Simulator().parse("VBIC\nv1 c 0 2\nv2 b 0 0.7\n" + std::string(card) +
                                            "\n.model vm npn level=4\n.op\n.end\n");
        const auto start = circuit.start_state();
        EXPECT_EQ(circuit.restart(start), std::string(card).find("dtemp") == std::string::npos) << card;
    }
}

// A sample that sets other devices, other parameters or another temperature
// than the one before it must not see that one's values.
TEST(StudyReuse, SamplesDoNotSeeEachOther) {
    const std::string text = "Divider\n.param k=1\nV1 in 0 {6*k}\nR1 in out 1k tc1=0.01\n"
                             "R2 out 0 2k\nB1 x 0 V=V(out)*2\nRx x 0 1k\n.op\n.end\n";
    std::vector<SweepPoint> points(9);
    points[1].device_values["r1"] = 4000;
    points[2].device_values["r1"] = 5000;
    points[3].device_values["r2"] = 1000;
    points[4].device_values["r2"] = 3000, points[4].temperature_celsius = 77;
    points[5].device_values["r2"] = 3000;
    points[6].device_values["nothing"] = 1;  // fails
    points[7].parameters["k"] = 2;
    const auto batch = Simulator().run_sweep(text, points, {.workers = 1});
    for (std::size_t i = 0; i < points.size(); ++i) {
        const auto alone = Simulator().run_sweep(text, {points[i]}, {.workers = 1});
        EXPECT_EQ(batch.samples[i].error, alone.samples[0].error) << i;
        if (i != 6) {
            EXPECT_EQ(out(batch.samples[i]), out(alone.samples[0])) << i;
        }
    }
    EXPECT_FALSE(batch.samples[6].error.empty());
    EXPECT_NEAR(out(batch.samples[0]), 4, 1e-9);
    EXPECT_NEAR(out(batch.samples[3]), 3, 1e-9);
    EXPECT_NEAR(out(batch.samples[7]), 8, 1e-9);
    EXPECT_NEAR(out(batch.samples[8]), 4, 1e-9);
}

// Random element values are drawn while the circuit is built, so each sample
// needs a new one, also when it changes only a device value.
TEST(StudyReuse, RandomElementValuesDifferBetweenSamples) {
    const std::string text = "Random\n.param r={agauss(1000,20,1)}\nV1 in 0 6\nR1 in out {r}\n"
                             "R2 out 0 1k\n.op\n.end\n";
    std::vector<SweepPoint> points(8);
    for (auto& p : points) p.device_values["r2"] = 1000;
    const auto one = Simulator().run_sweep(text, points, {.workers = 1, .seed = 5});
    const auto four = Simulator().run_sweep(text, points, {.workers = 4, .seed = 5});
    for (std::size_t i = 0; i < points.size(); ++i) EXPECT_EQ(out(one.samples[i]), out(four.samples[i]));
    EXPECT_NE(out(one.samples[0]), out(one.samples[1]));
}
