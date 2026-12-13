#include <gtest/gtest.h>
#include "event/models/registry.hpp"
#include "event/models/digital/factory.hpp"

#include <cstdlib>
#include <cstring>
#include <string>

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
        "d_state", "d_ram", "d_fdiv", "d_pwm", "d_lut", "d_genlut"};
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
    EXPECT_FALSE(find_code_model("d_osc").implemented);
    EXPECT_FALSE(find_code_model("d_genlut").implemented);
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
