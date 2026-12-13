// Translated digital gate models: d_buffer, d_inverter, d_and, d_nand, d_or, d_nor, d_xor, d_xnor.
// Model-level replay (tests/framework/model_replay.hpp): the real kernel runs
// the real translated models on the instance and node structure of each
// ngspice 47 trace golden; the bridges run scripted. Every kernel record
// and the final node histories must equal the golden's.
#include <gtest/gtest.h>

#include "framework/model_replay.hpp"

using namespace neospice::test::model_replay;

// d_nand: one input undriven at the first pass (0u), vector input
TEST(EventModelsGates, Dc_startup_undriven_input) {
    replay({"mixed_signal/dc/goldens/startup_undriven_input.trace.jsonl.gz",
            {
            adc("a1", "hi", "h"),
            model("a2", "d_nand", {{d("h"),d("u")},{d("y")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a3", "y", "ay")}});
}


// d_buffer: two drivers in contention on one node
TEST(EventModelsGates, Dc_startup_contention) {
    replay({"mixed_signal/dc/goldens/startup_contention.trace.jsonl.gz",
            {
            adc("a1", "hi", "h"),
            adc("a2", "lo", "l"),
            model("a3", "d_buffer", {{d("h")},{d("y")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a4", "d_buffer", {{d("l")},{d("y")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a5", "y", "ay")}});
}


// d_buffer: inverted ports (~), driven and undriven
TEST(EventModelsGates, Dc_startup_inverted_input) {
    replay({"mixed_signal/dc/goldens/startup_inverted_input.trace.jsonl.gz",
            {
            adc("a1", "hi", "h"),
            model("a2", "d_buffer", {{d("h", true)},{d("y1")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a3", "d_buffer", {{d("u", true)},{d("y2")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a4", "y1", "ay1"),
            dac("a5", "y2", "ay2")}});
}


// d_nand: cross-coupled latch from 0u, several first-pass alternations
TEST(EventModelsGates, Dc_startup_feedback_gates) {
    replay({"mixed_signal/dc/goldens/startup_feedback_gates.trace.jsonl.gz",
            {
            adc("a1", "sb", "s"),
            adc("a2", "rb", "r"),
            model("a3", "d_nand", {{d("s"),d("qb")},{d("q")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a4", "d_nand", {{d("r"),d("q")},{d("qb")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a5", "q", "aq"),
            dac("a6", "qb", "aqb")}});
}


// d_inverter in a hybrid loop with .options noopalter
TEST(EventModelsGates, Dc_noopalter) {
    replay({"mixed_signal/dc/goldens/noopalter.trace.jsonl.gz",
            {
            adc("a1", "vv", "fb"),
            model("a2", "d_inverter", {{d("fb")},{d("q")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a3", "q", "aq")}});
}


// d_inverter in a hybrid loop that hits maxopalter
TEST(EventModelsGates, Dc_maxopalter_reached) {
    replay({"mixed_signal/dc/goldens/maxopalter_reached.trace.jsonl.gz",
            {
            adc("a1", "vv", "fb"),
            model("a2", "d_inverter", {{d("fb")},{d("q")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a3", "q", "aq")}, 2});
}


// d_buffer in a non-inverting loop with maxopalter=2
TEST(EventModelsGates, Dc_maxopalter_not_reached) {
    replay({"mixed_signal/dc/goldens/maxopalter_not_reached.trace.jsonl.gz",
            {
            adc("a1", "vv", "fb"),
            model("a2", "d_buffer", {{d("fb")},{d("q")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            dac("a3", "q", "aq")}, 2});
}


// d_nand with three inputs, one undriven node
TEST(EventModelsGates, Dc_dhi_plain_nand3) {
    replay({"mixed_signal/dc/goldens/dhi_plain_nand3.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_nand", {{d("a"),d("b"),d("x1.$d_hi")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"a", "b"}))}, {}, {}}}});
}


// d_nand with an input node tied twice
TEST(EventModelsGates, Dc_dhi_tied_nand3) {
    replay({"mixed_signal/dc/goldens/dhi_tied_nand3.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_nand", {{d("a"),d("b"),d("a")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"a", "b"}))}, {}, {}}}});
}


// d_and and d_nor from a translated AOI
TEST(EventModelsGates, Dc_dhi_aoi_repeated) {
    replay({"mixed_signal/dc/goldens/dhi_aoi_repeated.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_and", {{d("a"),d("b")},{d("x1.con_u1_0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_and", {{d("a"),d("b")},{d("x1.con_u1_1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_out", "d_nor", {{d("x1.con_u1_0"),d("x1.con_u1_1")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"a", "b"}))}, {}, {}}}});
}


// d_and and d_or from a translated AO
TEST(EventModelsGates, Dc_dhilo_compound_ao) {
    replay({"mixed_signal/dc/goldens/dhilo_compound_ao.trace.jsonl.gz",
            {
            model("a.x1.au1_1", "d_and", {{d("b"),d("x1.hilo_drive___0")},{d("x1.con_u1_1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_out", "d_or", {{d("a"),d("x1.con_u1_1")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(3)), conn("out", false, true, digital({"b", "a", "0"}))}, {}, {}}}});
}


// d_or and d_and from a translated OA
TEST(EventModelsGates, Dc_dhilo_compound_oa) {
    replay({"mixed_signal/dc/goldens/dhilo_compound_oa.trace.jsonl.gz",
            {
            model("a.x1.au1_1", "d_or", {{d("b"),d("x1.hilo_drive___1")},{d("x1.con_u1_1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_out", "d_and", {{d("a"),d("x1.con_u1_1")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(3)), conn("out", false, true, digital({"b", "a", "0"}))}, {}, {}}}});
}


// d_nand gate array with a shared input
TEST(EventModelsGates, Dc_dhi_array_nanda) {
    replay({"mixed_signal/dc/goldens/dhi_array_nanda.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_nand", {{d("a"),d("b")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_nand", {{d("x1.$d_hi"),d("b")},{d("z")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y", "z"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"a", "b"}))}, {}, {}}}});
}


// d_nand with a $D_LO input
TEST(EventModelsGates, Dc_dlo_plain_nand3) {
    replay({"mixed_signal/dc/goldens/dlo_plain_nand3.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_nand", {{d("a"),d("b"),d("x1.$d_lo")},{d("y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"a", "b"}))}, {}, {}}}});
}


// d_inverter
TEST(EventModelsGates, Tran_MC54F04_ca0b1a69) {
    replay({"mixed_signal/tran_reference/goldens/MC54F04_ca0b1a69.trace.jsonl.gz",
            {
            model("a.x1.ainv", "d_inverter", {{d("in_p")},{d("out_net")}}, {{"rise_delay", 0x1.353cd652bb167p-28}, {"fall_delay", 0x1.12e0be826d695p-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(1)), conn("out", false, true, digital({"in_p"}))}, {}, {}}}});
}


// d_buffer and d_nand
TEST(EventModelsGates, Tran_54ALS37A_4021ddcc) {
    replay({"mixed_signal/tran_reference/goldens/54ALS37A_4021ddcc.trace.jsonl.gz",
            {
            model("a.x1.anor", "d_nand", {{d("net_in1"),d("net_in2")},{d("x1.outi")}}, {}),
            model("a.x1.abuf", "d_buffer", {{d("x1.outi")},{d("out_net")}}, {{"rise_delay", 0x1.466ae23ae1ed1p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_and
TEST(EventModelsGates, Tran_MC54F08_9fe9dedd) {
    replay({"mixed_signal/tran_reference/goldens/MC54F08_9fe9dedd.trace.jsonl.gz",
            {
            model("a.x1.aand", "d_and", {{d("net_in1"),d("net_in2")},{d("out_net")}}, {{"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.49da7e361ce4cp-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_nand
TEST(EventModelsGates, Tran_54hct00_9b064b7b) {
    replay({"mixed_signal/tran_reference/goldens/54hct00_9b064b7b.trace.jsonl.gz",
            {
            model("a.x1.anand", "d_nand", {{d("net_in1"),d("net_in2")},{d("out_net")}}, {{"rise_delay", 0x1.240eca6a943fep-26}, {"fall_delay", 0x1.240eca6a943fep-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_or
TEST(EventModelsGates, Tran_MC54F32_6b8b8933) {
    replay({"mixed_signal/tran_reference/goldens/MC54F32_6b8b8933.trace.jsonl.gz",
            {
            model("a.x1.aor", "d_or", {{d("net_in1"),d("net_in2")},{d("out_net")}}, {{"rise_delay", 0x1.6c3696066a91fp-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_nor
TEST(EventModelsGates, Tran_MC54F02_30e13f22) {
    replay({"mixed_signal/tran_reference/goldens/MC54F02_30e13f22.trace.jsonl.gz",
            {
            model("a.x1.anor", "d_nor", {{d("net_in1"),d("net_in2")},{d("out_net")}}, {{"rise_delay", 0x1.353cd652bb167p-28}, {"fall_delay", 0x1.12e0be826d695p-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_xor
TEST(EventModelsGates, Tran_MC54F86_c8b647f5) {
    replay({"mixed_signal/tran_reference/goldens/MC54F86_c8b647f5.trace.jsonl.gz",
            {
            model("a.x1.axor", "d_xor", {{d("net_in1"),d("net_in2")},{d("out_net")}}, {{"rise_delay", 0x1.49da7e361ce4cp-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_buffer and d_xnor
TEST(EventModelsGates, Tran_74ALS811_0f27cb9b) {
    replay({"mixed_signal/tran_reference/goldens/74ALS811_0f27cb9b.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_xnor", {{d("net_1a"),d("net_1b")},{d("x1.1y_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_4011", "d_buffer", {{d("x1.1y_o")},{d("net_1y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.e1094d643f784p-27}, {"fall_delay", 0x1.e1094d643f784p-27}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_1y"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_1a", "net_1b"}))}, {}, {}}}});
}


// d_and and d_or with vector inputs
TEST(EventModelsGates, Tran_74H52_88faf60b) {
    replay({"mixed_signal/tran_reference/goldens/74H52_88faf60b.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_and", {{d("in_p"),d("in_m")},{d("x1.con_u1_0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_and", {{d("net_c"),d("net_d"),d("net_e")},{d("x1.con_u1_1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_2", "d_and", {{d("net_f"),d("net_g")},{d("x1.con_u1_2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_3", "d_and", {{d("net_h"),d("net_i")},{d("x1.con_u1_3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_out", "d_or", {{d("x1.con_u1_0"),d("x1.con_u1_1"),d("x1.con_u1_2"),d("x1.con_u1_3"),d("net_x")},{d("out_net")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.6c3696066a91fp-27}, {"fall_delay", 0x1.3c1c0e493105ep-27}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(10)), conn("out", false, true, digital({"in_p", "in_m", "net_c", "net_d", "net_e", "net_f", "net_g", "net_h", "net_i", "net_x"}))}, {}, {}}}});
}


// d_and, d_buffer, d_nand, d_nor, d_xor in one circuit
TEST(EventModelsGates, Tran_7483A_355e649d) {
    replay({"mixed_signal/tran_reference/goldens/7483A_355e649d.trace.jsonl.gz",
            {
            model("a.x1.a_282", "d_buffer", {{d("net_c0", true)},{d("x1.c0bar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_283", "d_nor", {{d("net_a1"),d("net_b1")},{d("x1.nor1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_284", "d_nand", {{d("net_a1"),d("net_b1")},{d("x1.nand1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_285", "d_nor", {{d("net_a2"),d("net_b2")},{d("x1.nor2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_286", "d_nand", {{d("net_a2"),d("net_b2")},{d("x1.nand2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_287", "d_nor", {{d("net_a3"),d("net_b3")},{d("x1.nor3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_288", "d_nand", {{d("net_a3"),d("net_b3")},{d("x1.nand3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_289", "d_nor", {{d("net_a4"),d("net_b4")},{d("x1.nor4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_290", "d_nand", {{d("net_a4"),d("net_b4")},{d("x1.nand4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_291", "d_and", {{d("x1.nor3"),d("x1.nand4")},{d("x1.tmp__455")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_292", "d_and", {{d("x1.nor2"),d("x1.nand4"),d("x1.nand3")},{d("x1.tmp__458")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_293", "d_and", {{d("x1.nor1"),d("x1.nand4"),d("x1.nand3"),d("x1.nand2")},{d("x1.tmp__462")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_294", "d_and", {{d("x1.nand4"),d("x1.nand3"),d("x1.nand2"),d("x1.nand1"),d("x1.c0bar")},{d("x1.tmp__467")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_295", "d_nor", {{d("x1.nor4"),d("x1.tmp__455"),d("x1.tmp__458"),d("x1.tmp__462"),d("x1.tmp__467")},{d("x1.c4_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_296", "d_and", {{d("x1.nand4"),d("x1.nor4", true)},{d("x1.tmp__470")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_297", "d_and", {{d("x1.nor2"),d("x1.nand3")},{d("x1.tmp__471")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_298", "d_and", {{d("x1.nor1"),d("x1.nand3"),d("x1.nand2")},{d("x1.tmp__474")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_299", "d_and", {{d("x1.nand3"),d("x1.nand2"),d("x1.nand1"),d("x1.c0bar")},{d("x1.tmp__478")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_300", "d_nor", {{d("x1.nor3"),d("x1.tmp__471"),d("x1.tmp__474"),d("x1.tmp__478")},{d("x1.tmp__480")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_301", "d_xor", {{d("x1.tmp__470"),d("x1.tmp__480")},{d("x1.s4_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_302", "d_and", {{d("x1.nand3"),d("x1.nor3", true)},{d("x1.tmp__482")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_303", "d_and", {{d("x1.nor1"),d("x1.nand2")},{d("x1.tmp__483")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_304", "d_and", {{d("x1.nand2"),d("x1.nand1"),d("x1.c0bar")},{d("x1.tmp__486")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_305", "d_nor", {{d("x1.nor2"),d("x1.tmp__483"),d("x1.tmp__486")},{d("x1.tmp__488")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_306", "d_xor", {{d("x1.tmp__482"),d("x1.tmp__488")},{d("x1.s3_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_307", "d_and", {{d("x1.nand2"),d("x1.nor2", true)},{d("x1.tmp__490")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_308", "d_and", {{d("x1.nand1"),d("x1.c0bar")},{d("x1.tmp__491")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_309", "d_nor", {{d("x1.nor1"),d("x1.tmp__491")},{d("x1.tmp__493")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_310", "d_xor", {{d("x1.tmp__490"),d("x1.tmp__493")},{d("x1.s2_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_311", "d_and", {{d("x1.nand1"),d("x1.nor1", true)},{d("x1.tmp__495")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_312", "d_xor", {{d("x1.tmp__495"),d("net_c0")},{d("x1.s1_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_313", "d_buffer", {{d("x1.s1_o")},{d("net_s1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            model("a.x1.a_314", "d_buffer", {{d("x1.s2_o")},{d("net_s2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            model("a.x1.a_315", "d_buffer", {{d("x1.s3_o")},{d("net_s3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            model("a.x1.a_316", "d_buffer", {{d("x1.s4_o")},{d("net_s4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            model("a.x1.a_317", "d_buffer", {{d("x1.c4_o")},{d("net_c4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.353cd652bb168p-27}, {"fall_delay", 0x1.353cd652bb168p-27}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_s1", "net_s2", "net_s3", "net_s4", "net_c4"})), conn("out", false, true, analog(5))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(9)), conn("out", false, true, digital({"net_c0", "net_a1", "net_b1", "net_a2", "net_b2", "net_a3", "net_b3", "net_a4", "net_b4"}))}, {}, {}}}});
}

