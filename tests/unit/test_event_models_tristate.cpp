// Translated tristate and open-collector models: d_tristate, d_pullup, d_pulldown, d_open_c, d_open_e.
// Model-level replay (tests/framework/model_replay.hpp): the real kernel runs
// the real translated models on the instance and node structure of each
// ngspice 47 trace golden; the bridges run scripted. Every kernel record
// and the final node histories must equal the golden's.
#include <gtest/gtest.h>

#include "framework/model_replay.hpp"

using namespace neospice::test::model_replay;

// d_inverter and d_tristate
TEST(EventModelsTristate, Tran_54hc125_a3cec391) {
    replay({"mixed_signal/tran_reference/goldens/54hc125_a3cec391.trace.jsonl.gz",
            {
            model("a.x1.atri", "d_tristate", {{d("in_p")},{d("x1.g")},{d("out_net")}}, {{"delay", 0x1.19799812dea11p-40}}),
            model("a.x1.ainv", "d_inverter", {{d("net_gbar")},{d("x1.g")}}, {{"rise_delay", 0x1.cfdb417c18a1bp-26}, {"fall_delay", 0x1.cfdb417c18a1bp-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"in_p", "net_gbar"}))}, {}, {}}}});
}


// d_inverter and d_tristate
TEST(EventModelsTristate, Tran_54hct125_dba2c88e) {
    replay({"mixed_signal/tran_reference/goldens/54hct125_dba2c88e.trace.jsonl.gz",
            {
            model("a.x1.atri", "d_tristate", {{d("in_p")},{d("x1.g")},{d("out_net")}}, {{"delay", 0x1.12e0be826d695p-29}}),
            model("a.x1.ainv", "d_inverter", {{d("net_gbar")},{d("x1.g")}}, {{"rise_delay", 0x1.12e0be826d695p-25}, {"fall_delay", 0x1.12e0be826d695p-25}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"in_p", "net_gbar"}))}, {}, {}}}});
}


// d_buffer and d_tristate
TEST(EventModelsTristate, Tran_54hc126_4e5dac5f) {
    replay({"mixed_signal/tran_reference/goldens/54hc126_4e5dac5f.trace.jsonl.gz",
            {
            model("a.x1.atri", "d_tristate", {{d("in_p")},{d("x1.gi")},{d("out_net")}}, {{"delay", 0x1.19799812dea11p-40}}),
            model("a.x1.abuf", "d_buffer", {{d("net_g")},{d("x1.gi")}}, {{"rise_delay", 0x1.79f505f35670dp-26}, {"fall_delay", 0x1.79f505f35670dp-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"in_p", "net_g"}))}, {}, {}}}});
}


// d_tristate
TEST(EventModelsTristate, Tran_74426_37d85a19) {
    replay({"mixed_signal/tran_reference/goldens/74426_37d85a19.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_tristate", {{d("in_p")},{d("net_g")},{d("out_net")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.12e0be826d695p-27}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"in_p", "net_g"}))}, {}, {}}}});
}


// 12-input d_nand and d_tristate: output events splice later ones
TEST(EventModelsTristate, Tran_74S134_c5716168) {
    replay({"mixed_signal/tran_reference/goldens/74S134_c5716168.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_inverter", {{d("net_ocbar")},{d("x1.oc")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2", "d_nand", {{d("in_p"),d("in_m"),d("net_c"),d("net_d"),d("net_e"),d("net_f"),d("net_g"),d("net_h"),d("net_i"),d("net_j"),d("net_k"),d("net_l")},{d("x1.con_au2_y")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_tri", "d_tristate", {{d("x1.con_au2_y")},{d("x1.oc")},{d("out_net")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.12e0be826d695p-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(13)), conn("out", false, true, digital({"net_ocbar", "in_p", "in_m", "net_c", "net_d", "net_e", "net_f", "net_g", "net_h", "net_i", "net_j", "net_k", "net_l"}))}, {}, {}}}});
}


// d_nand and d_open_c
TEST(EventModelsTristate, Tran_54ALS03B_be86344e) {
    replay({"mixed_signal/tran_reference/goldens/54ALS03B_be86344e.trace.jsonl.gz",
            {
            model("a.x1.anand", "d_nand", {{d("net_in1"),d("net_in2")},{d("x1.outi")}}, {{"rise_delay", 0x1.534d6b28ff0e0p-25}, {"fall_delay", 0x1.bead3593f1cb2p-27}}),
            model("a.x1.aopenc", "d_open_c", {{d("x1.outi")},{d("out_net")}}, {{"open_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_inverter and d_open_c
TEST(EventModelsTristate, Tran_54ALS05A_b44ae4f7) {
    replay({"mixed_signal/tran_reference/goldens/54ALS05A_b44ae4f7.trace.jsonl.gz",
            {
            model("a.x1.ainv", "d_inverter", {{d("in_p")},{d("x1.outi")}}, {{"rise_delay", 0x1.cb8fbe820eec1p-25}, {"fall_delay", 0x1.e1094d643f785p-27}}),
            model("a.x1.aopenc", "d_open_c", {{d("x1.outi")},{d("out_net")}}, {{"open_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(1)), conn("out", false, true, digital({"in_p"}))}, {}, {}}}});
}


// d_and and d_open_c
TEST(EventModelsTristate, Tran_54ALS09_ca5027fd) {
    replay({"mixed_signal/tran_reference/goldens/54ALS09_ca5027fd.trace.jsonl.gz",
            {
            model("a.x1.aand", "d_and", {{d("net_in1"),d("net_in2")},{d("x1.outi")}}, {{"rise_delay", 0x1.7e4088ed60267p-25}, {"fall_delay", 0x1.e1094d643f785p-27}}),
            model("a.x1.aopenc", "d_open_c", {{d("x1.outi")},{d("out_net")}}, {{"open_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_nand and d_open_c
TEST(EventModelsTristate, Tran_54hc03_a6b69036) {
    replay({"mixed_signal/tran_reference/goldens/54hc03_a6b69036.trace.jsonl.gz",
            {
            model("a.x1.anand", "d_nand", {{d("net_in1"),d("net_in2")},{d("x1.outi")}}, {{"rise_delay", 0x1.79f505f35670dp-26}, {"fall_delay", 0x1.353cd652bb168p-26}}),
            model("a.x1.aopenc", "d_open_c", {{d("x1.outi")},{d("out_net")}}, {{"open_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"net_in1", "net_in2"}))}, {}, {}}}});
}


// d_inverter and d_open_c
TEST(EventModelsTristate, Tran_54hc05_5ba2427f) {
    replay({"mixed_signal/tran_reference/goldens/54hc05_5ba2427f.trace.jsonl.gz",
            {
            model("a.x1.ainv", "d_inverter", {{d("in_p")},{d("x1.outi")}}, {{"rise_delay", 0x1.68c6fa0b2f9a4p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            model("a.x1.aopenc", "d_open_c", {{d("x1.outi")},{d("out_net")}}, {{"open_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net"})), conn("out", false, true, analog(1))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(1)), conn("out", false, true, digital({"in_p"}))}, {}, {}}}});
}


// two d_pulldown drivers with d_xor, d_buffer, d_inverter and a bidi_bridge: several drivers per node
TEST(EventModelsTristate, Tran_10107_d119938d) {
    replay({"mixed_signal/tran_reference/goldens/10107_d119938d.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_pulldown", {{d("net_ain1")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_pulldown", {{d("net_ain2")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au2", "d_xor", {{d("net_ain1"),d("net_ain2")},{d("x1.aout_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.80d43de9cc604p-29}, {"fall_delay", 0x1.80d43de9cc604p-29}}),
            model("a.x1.au3", "d_buffer", {{d("x1.aout_o")},{d("net_aout")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4", "d_inverter", {{d("x1.aout_o")},{d("net_aoutbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_aout", "net_aoutbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_bidi4", "", {conn("a", true, true, analog(2)), conn("d", true, true, digital({"net_ain1", "net_ain2"})), conn("dir", true, false, {})}, {}, {}}}});
}


// d_pulldown with a bidi_bridge
TEST(EventModelsTristate, Tran_10212_1ca75a5d) {
    replay({"mixed_signal/tran_reference/goldens/10212_1ca75a5d.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_pulldown", {{d("net_ain1")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_pulldown", {{d("net_ain2")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_2", "d_pulldown", {{d("net_ain3")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au2", "d_nor", {{d("net_ain1"),d("net_ain2"),d("net_ain3")},{d("x1.aout_o")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41dfp-30}, {"fall_delay", 0x1.9c511dc3a41dfp-30}}),
            model("a.x1.au3_0", "d_buffer", {{d("x1.aout_o")},{d("net_aout2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_1", "d_buffer", {{d("x1.aout_o")},{d("net_aout3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4", "d_inverter", {{d("x1.aout_o")},{d("net_aout1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_aout2", "net_aout3", "net_aout1"})), conn("out", false, true, analog(3))}, {}, {}},
            {"auto_bidi4", "", {conn("a", true, true, analog(3)), conn("d", true, true, digital({"net_ain1", "net_ain2", "net_ain3"})), conn("dir", true, false, {})}, {}, {}}}});
}


// d_open_e (plain and inertial) with d_pulldown and d_pullup
TEST(EventModelsTristate, Models_open_e_basic) {
    replay({"mixed_signal/models/goldens/open_e_basic.trace.jsonl.gz",
            {
            adc("a1", "a_in", "a"),
            adc("a2", "b_in", "b"),
            model("a3", "d_open_e", {{d("a")},{d("y1")}}, {{"rise_delay", 0x1.12e0be826d695p-29}, {"open_delay", 0x1.9c511dc3a41e0p-29}}),
            model("a4", "d_open_e", {{d("b")},{d("y2")}}, {{"rise_delay", 0x1.5798ee2308c3ap-28}, {"open_delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a5", "d_pulldown", {{d("y1")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a6", "d_pullup", {{d("y2")}}, {{"load", 0x1.19799812dea11p-40}}),
            dac("a7", "y1", "ay1"),
            dac("a8", "y2", "ay2")}});
}


// inertial delay of the gate, open-collector, open-emitter and tristate models under random pulse trains
TEST(EventModelsTristate, Models_inertial_random) {
    replay({"mixed_signal/models/goldens/inertial_random.trace.jsonl.gz",
            {
            adc("a0", "p0", "d0"),
            adc("a1", "p1", "d1"),
            adc("a2", "p2", "d2"),
            adc("a3", "p3", "d3"),
            adc("a4", "p4", "d4"),
            model("a100", "d_buffer", {{d("d0")},{d("y100")}}, {{"rise_delay", 0x1.473dfd6cf0140p-28}, {"fall_delay", 0x1.e245f62f54b2bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a101", "d_buffer", {{d("d1")},{d("y101")}}, {{"rise_delay", 0x1.9e72795a48ad4p-28}, {"fall_delay", 0x1.f939c075de9a2p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a102", "d_inverter", {{d("d3")},{d("y102")}}, {{"rise_delay", 0x1.dada016cd553fp-29}, {"fall_delay", 0x1.9446d49b9a21fp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a103", "d_inverter", {{d("d4")},{d("y103")}}, {{"rise_delay", 0x1.7192c6cbc68f4p-28}, {"fall_delay", 0x1.5e0e9880779f9p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a104", "d_and", {{d("d2"),d("d1"),d("d4")},{d("y104")}}, {{"rise_delay", 0x1.3621891e4a6b5p-28}, {"fall_delay", 0x1.f7d9e877c703dp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a105", "d_and", {{d("d4"),d("d0"),d("d3"),d("d2")},{d("y105")}}, {{"rise_delay", 0x1.1808287b45dcep-28}, {"fall_delay", 0x1.637c60df54cadp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a106", "d_nand", {{d("d0"),d("d2"),d("d3"),d("d1")},{d("y106")}}, {{"rise_delay", 0x1.096505c2caa92p-27}, {"fall_delay", 0x1.281cbacb59d4dp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a107", "d_nand", {{d("d3"),d("d0")},{d("y107")}}, {{"rise_delay", 0x1.ce23737e7b25dp-28}, {"fall_delay", 0x1.cbbbb981d1dedp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a108", "d_or", {{d("d2"),d("d0"),d("d4"),d("d1")},{d("y108")}}, {{"rise_delay", 0x1.67325b40947a3p-28}, {"fall_delay", 0x1.f729fc78bb38bp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a109", "d_or", {{d("d4"),d("d1")},{d("y109")}}, {{"rise_delay", 0x1.b6a2ec6be7cf2p-28}, {"fall_delay", 0x1.ea3ea7bddd80cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a110", "d_nor", {{d("d2"),d("d4"),d("d1")},{d("y110")}}, {{"rise_delay", 0x1.0510b6fc005c8p-28}, {"fall_delay", 0x1.f1f0fae661973p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a111", "d_nor", {{d("d3"),d("d4"),d("d0")},{d("y111")}}, {{"rise_delay", 0x1.0ee465bb29024p-27}, {"fall_delay", 0x1.000c7c362a44cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a112", "d_xor", {{d("d4"),d("d0"),d("d2")},{d("y112")}}, {{"rise_delay", 0x1.0ab3462761118p-27}, {"fall_delay", 0x1.0510b6fc005c8p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a113", "d_xor", {{d("d1"),d("d3"),d("d2"),d("d0")},{d("y113")}}, {{"rise_delay", 0x1.6c1366d368361p-28}, {"fall_delay", 0x1.d9e3b707c4d13p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a114", "d_xnor", {{d("d3"),d("d2"),d("d1"),d("d4")},{d("y114")}}, {{"rise_delay", 0x1.59ba49b9ad52fp-28}, {"fall_delay", 0x1.6ce68205765d1p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a115", "d_xnor", {{d("d3"),d("d0")},{d("y115")}}, {{"rise_delay", 0x1.ac1f51adb35e4p-28}, {"fall_delay", 0x1.bdc882c862763p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a116", "d_open_c", {{d("d0")},{d("y116")}}, {{"open_delay", 0x1.ebf675bb7afcap-28}, {"fall_delay", 0x1.97fccefcd9d15p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a117", "d_pullup", {{d("y116")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a118", "d_open_c", {{d("d4")},{d("y118")}}, {{"open_delay", 0x1.7cb4b5ef859d5p-28}, {"fall_delay", 0x1.488c3dd1867c6p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a119", "d_pulldown", {{d("y118")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a120", "d_open_e", {{d("d2")},{d("y120")}}, {{"rise_delay", 0x1.db31f76c5b399p-28}, {"open_delay", 0x1.9163f56c68999p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a121", "d_pullup", {{d("y120")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a122", "d_open_e", {{d("d2")},{d("y122")}}, {{"rise_delay", 0x1.e1b939634b436p-28}, {"open_delay", 0x1.e7d6edc13439cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a123", "d_pulldown", {{d("y122")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a124", "d_tristate", {{d("d0")},{d("d1")},{d("y124")}}, {{"delay", 0x1.2268940677f1fp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a125", "d_tristate", {{d("d0")},{d("d2")},{d("y125")}}, {{"delay", 0x1.e3da94f9efd2cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a126", "d_tristate", {{d("d0")},{d("d3")},{d("y126")}}, {{"delay", 0x1.208d96d5d81a4p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a127", "d_tristate", {{d("d0")},{d("d4")},{d("y127")}}, {{"delay", 0x1.8f65c908c6661p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a128", "d_tristate", {{d("d1")},{d("d0")},{d("y128")}}, {{"delay", 0x1.4918fa9d8febbp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a129", "d_tristate", {{d("d1")},{d("d2")},{d("y129")}}, {{"delay", 0x1.04a72962f9490p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a130", "d_tristate", {{d("d1")},{d("d3")},{d("y130")}}, {{"delay", 0x1.d9109bd5b6aa3p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a131", "d_tristate", {{d("d1")},{d("d4")},{d("y131")}}, {{"delay", 0x1.0483fa2ff6ed3p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a132", "d_tristate", {{d("d2")},{d("d0")},{d("y132")}}, {{"delay", 0x1.39e91b190b48ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a133", "d_tristate", {{d("d2")},{d("d1")},{d("y133")}}, {{"delay", 0x1.fc7495a496081p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a134", "d_tristate", {{d("d2")},{d("d3")},{d("y134")}}, {{"delay", 0x1.451ca1d64b84bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a135", "d_tristate", {{d("d2")},{d("d4")},{d("y135")}}, {{"delay", 0x1.b01baa74f7c54p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a136", "d_tristate", {{d("d3")},{d("d0")},{d("y136")}}, {{"delay", 0x1.122806b6a1073p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a137", "d_tristate", {{d("d3")},{d("d1")},{d("y137")}}, {{"delay", 0x1.d76a65719a5c4p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a138", "d_tristate", {{d("d3")},{d("d2")},{d("y138")}}, {{"delay", 0x1.c2865f2833d65p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a139", "d_tristate", {{d("d3")},{d("d4")},{d("y139")}}, {{"delay", 0x1.638df878d5f8bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a140", "d_tristate", {{d("d4")},{d("d0")},{d("y140")}}, {{"delay", 0x1.4f7d0d617d99cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a141", "d_tristate", {{d("d4")},{d("d1")},{d("y141")}}, {{"delay", 0x1.332d125597b50p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a142", "d_tristate", {{d("d4")},{d("d2")},{d("y142")}}, {{"delay", 0x1.e69a44f61eff5p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a143", "d_tristate", {{d("d4")},{d("d3")},{d("y143")}}, {{"delay", 0x1.65af540f7a881p-28}, {"inertial_delay", 0x1.0000000000000p+0}})}});
}


// inertial delay of every gate model, d_open_c, d_open_e and d_tristate (all combinations of state and strength changes), d_pullup, d_pulldown
TEST(EventModelsTristate, Models_inertial_gates) {
    replay({"mixed_signal/models/goldens/inertial_gates.trace.jsonl.gz",
            {
            adc("a1", "a_in", "a"),
            adc("a2", "b_in", "b"),
            adc("a3", "e_in", "e"),
            adc("a4", "f_in", "f"),
            model("a10", "d_buffer", {{d("a")},{d("y_buf")}}, {{"rise_delay", 0x1.9c511dc3a41e0p-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a11", "d_inverter", {{d("b")},{d("y_inv")}}, {{"rise_delay", 0x1.12e0be826d695p-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a12", "d_and", {{d("a"),d("b")},{d("y_and")}}, {{"rise_delay", 0x1.9c511dc3a41e0p-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a13", "d_nand", {{d("a"),d("b"),d("f")},{d("y_nand")}}, {{"rise_delay", 0x1.9c511dc3a41e0p-29}, {"fall_delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a14", "d_or", {{d("a"),d("b")},{d("y_or")}}, {{"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.12e0be826d695p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a15", "d_nor", {{d("a"),d("f"),d("b")},{d("y_nor")}}, {{"rise_delay", 0x1.12e0be826d695p-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a16", "d_xor", {{d("a"),d("b")},{d("y_xor")}}, {{"rise_delay", 0x1.9c511dc3a41e0p-28}, {"fall_delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a17", "d_xnor", {{d("b"),d("f")},{d("y_xnor")}}, {{"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.9c511dc3a41e0p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a18", "d_open_c", {{d("a")},{d("y_oc")}}, {{"open_delay", 0x1.9c511dc3a41e0p-28}, {"fall_delay", 0x1.12e0be826d695p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a19", "d_open_e", {{d("b")},{d("y_oe")}}, {{"rise_delay", 0x1.12e0be826d695p-28}, {"open_delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a20", "d_tristate", {{d("a")},{d("e")},{d("y_tri1")}}, {{"delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a21", "d_tristate", {{d("b")},{d("e")},{d("y_tri2")}}, {{"delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a22", "d_tristate", {{d("a")},{d("b")},{d("y_tri3")}}, {{"delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a23", "d_tristate", {{d("f")},{d("a")},{d("y_tri4")}}, {{"delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a24", "d_tristate", {{d("b")},{d("f")},{d("y_tri5")}}, {{"delay", 0x1.9c511dc3a41e0p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a30", "d_pullup", {{d("y_oc")}}, {{"load", 0x1.19799812dea11p-39}}),
            model("a31", "d_pulldown", {{d("y_oe")}}, {{"load", 0x1.19799812dea11p-39}})}});
}

// BEGIN inertial_unknown
// inertial delay of d_and and d_nand and the d_tristate reversion cases under fast three-level pulse trains
TEST(EventModelsTristate, Models_inertial_unknown) {
    replay({"mixed_signal/models/goldens/inertial_unknown.trace.jsonl.gz",
            {
            adc("ab_p0", "p0", "d0"),
            adc("ab_p1", "p1", "d1"),
            adc("ab_p2", "p2", "d2"),
            adc("ab_p3", "p3", "d3"),
            adc("ab_p4", "p4", "d4"),
            adc("ab_p5", "p5", "d5"),
            model("a100", "d_and", {{d("d1"),d("d2")},{d("y100")}}, {{"rise_delay", 0x1.a5f005b64939fp-28}, {"fall_delay", 0x1.1d2f92741e507p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a101", "d_and", {{d("d1"),d("d3"),d("d2")},{d("y101")}}, {{"rise_delay", 0x1.6976e60a3b655p-28}, {"fall_delay", 0x1.e059616533ad1p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a102", "d_and", {{d("d4"),d("d5")},{d("y102")}}, {{"rise_delay", 0x1.8bd2fdda89128p-29}, {"fall_delay", 0x1.6ef6460299be7p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a103", "d_and", {{d("d1"),d("d5")},{d("y103")}}, {{"rise_delay", 0x1.c4dc818b5bef6p-28}, {"fall_delay", 0x1.ad7f29abcaf48p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a104", "d_and", {{d("d1"),d("d2"),d("d0")},{d("y104")}}, {{"rise_delay", 0x1.3d7be647489c2p-28}, {"fall_delay", 0x1.99916dc774f15p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a105", "d_and", {{d("d1"),d("d2"),d("d4"),d("d3")},{d("y105")}}, {{"rise_delay", 0x1.0b519a8cebaebp-27}, {"fall_delay", 0x1.6976e60a3b655p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a106", "d_and", {{d("d4"),d("d3")},{d("y106")}}, {{"rise_delay", 0x1.7e148ded9d33ap-28}, {"fall_delay", 0x1.311d4e5874539p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a107", "d_and", {{d("d3"),d("d5"),d("d0"),d("d4")},{d("y107")}}, {{"rise_delay", 0x1.56e90223fcf87p-28}, {"fall_delay", 0x1.4d4a1a3157dc7p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a108", "d_and", {{d("d5"),d("d1")},{d("y108")}}, {{"rise_delay", 0x1.0e114a891adb4p-27}, {"fall_delay", 0x1.ba8dad99ab083p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a109", "d_and", {{d("d2"),d("d4"),d("d5"),d("d3")},{d("y109")}}, {{"rise_delay", 0x1.e2692562570e8p-29}, {"fall_delay", 0x1.9a4159c680bc8p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a110", "d_and", {{d("d4"),d("d3"),d("d5"),d("d2")},{d("y110")}}, {{"rise_delay", 0x1.ba8dad99ab083p-28}, {"fall_delay", 0x1.015abc9ac0ad2p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a111", "d_and", {{d("d1"),d("d5")},{d("y111")}}, {{"rise_delay", 0x1.8ff285d4cfd55p-28}, {"fall_delay", 0x1.68170e0c23cf0p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a112", "d_and", {{d("d3"),d("d0")},{d("y112")}}, {{"rise_delay", 0x1.2f0d8a5b50f22p-28}, {"fall_delay", 0x1.dada016cd553fp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a113", "d_and", {{d("d2"),d("d3")},{d("y113")}}, {{"rise_delay", 0x1.7e148ded9d33ap-29}, {"fall_delay", 0x1.1700467cb42c2p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a114", "d_and", {{d("d3"),d("d4"),d("d1"),d("d0")},{d("y114")}}, {{"rise_delay", 0x1.c6ec45887f50dp-28}, {"fall_delay", 0x1.05224e95818a7p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a115", "d_and", {{d("d0"),d("d5")},{d("y115")}}, {{"rise_delay", 0x1.accf3dacbf296p-29}, {"fall_delay", 0x1.c2ccbd8e388dfp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a116", "d_and", {{d("d0"),d("d2")},{d("y116")}}, {{"rise_delay", 0x1.33dcfe54a3802p-29}, {"fall_delay", 0x1.d8ca3d6fb1f28p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a117", "d_and", {{d("d4"),d("d5")},{d("y117")}}, {{"rise_delay", 0x1.8d32d5d8a0a8cp-29}, {"fall_delay", 0x1.0f71228732719p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a118", "d_and", {{d("d1"),d("d5"),d("d4")},{d("y118")}}, {{"rise_delay", 0x1.10790485c4224p-27}, {"fall_delay", 0x1.d8ca3d6fb1f28p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a119", "d_and", {{d("d0"),d("d4"),d("d3"),d("d1")},{d("y119")}}, {{"rise_delay", 0x1.aabf79af9bc7fp-28}, {"fall_delay", 0x1.5fd7fe1796495p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a120", "d_and", {{d("d1"),d("d4")},{d("y120")}}, {{"rise_delay", 0x1.d76a65719a5c4p-29}, {"fall_delay", 0x1.1a6fe277ef23ep-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a121", "d_and", {{d("d4"),d("d0"),d("d3"),d("d5")},{d("y121")}}, {{"rise_delay", 0x1.cdcb7d7ef5404p-29}, {"fall_delay", 0x1.12e0be826d694p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a122", "d_and", {{d("d0"),d("d1"),d("d3"),d("d5")},{d("y122")}}, {{"rise_delay", 0x1.0b519a8cebaebp-27}, {"fall_delay", 0x1.936221d00acd1p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a123", "d_and", {{d("d1"),d("d0")},{d("y123")}}, {{"rise_delay", 0x1.4ea9f22f6f72cp-28}, {"fall_delay", 0x1.cd1b917fe9751p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a124", "d_nand", {{d("d4"),d("d3"),d("d5")},{d("y124")}}, {{"rise_delay", 0x1.424b5a409b2a2p-28}, {"fall_delay", 0x1.0941d68fc84d4p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a125", "d_nand", {{d("d4"),d("d3"),d("d2")},{d("y125")}}, {{"rise_delay", 0x1.f4f70948957b6p-28}, {"fall_delay", 0x1.6137d615addfap-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a126", "d_nand", {{d("d5"),d("d0"),d("d2"),d("d4")},{d("y126")}}, {{"rise_delay", 0x1.07e1fe91b0b70p-28}, {"fall_delay", 0x1.24beb669a00b0p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a127", "d_nand", {{d("d2"),d("d5")},{d("y127")}}, {{"rise_delay", 0x1.0e114a891adb4p-27}, {"fall_delay", 0x1.d1eb05793c031p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a128", "d_nand", {{d("d2"),d("d4")},{d("y128")}}, {{"rise_delay", 0x1.773555f727443p-29}, {"fall_delay", 0x1.471ace39edb83p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a129", "d_nand", {{d("d0"),d("d2")},{d("y129")}}, {{"rise_delay", 0x1.7d64a1ee91688p-28}, {"fall_delay", 0x1.b03ed9a7fa211p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a130", "d_nand", {{d("d2"),d("d0"),d("d5"),d("d1")},{d("y130")}}, {{"rise_delay", 0x1.9621d1cc39f9ap-28}, {"fall_delay", 0x1.d08b2d7b246cdp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a131", "d_nand", {{d("d1"),d("d3")},{d("y131")}}, {{"rise_delay", 0x1.b2fe89a4294dap-28}, {"fall_delay", 0x1.a7ffc9b36c9b6p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a132", "d_nand", {{d("d1"),d("d4"),d("d3")},{d("y132")}}, {{"rise_delay", 0x1.1700467cb42c2p-28}, {"fall_delay", 0x1.fde6053c2ecc4p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a133", "d_nand", {{d("d1"),d("d0"),d("d4")},{d("y133")}}, {{"rise_delay", 0x1.1700467cb42c2p-28}, {"fall_delay", 0x1.4dfa063063a79p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a134", "d_nand", {{d("d5"),d("d1")},{d("y134")}}, {{"rise_delay", 0x1.920249d1f336cp-28}, {"fall_delay", 0x1.1e8f6a7235e6bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a135", "d_nand", {{d("d4"),d("d0"),d("d1"),d("d2")},{d("y135")}}, {{"rise_delay", 0x1.79f505f35670cp-28}, {"fall_delay", 0x1.1a6fe277ef23ep-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a136", "d_nand", {{d("d2"),d("d5")},{d("y136")}}, {{"rise_delay", 0x1.0102c69b3ac79p-27}, {"fall_delay", 0x1.8bd2fdda89128p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a137", "d_nand", {{d("d3"),d("d1")},{d("y137")}}, {{"rise_delay", 0x1.2f0d8a5b50f22p-28}, {"fall_delay", 0x1.f1876d4d5a83bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a138", "d_nand", {{d("d4"),d("d2")},{d("y138")}}, {{"rise_delay", 0x1.31cd3a57801ecp-28}, {"fall_delay", 0x1.09f1c28ed4187p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a139", "d_nand", {{d("d2"),d("d3"),d("d0")},{d("y139")}}, {{"rise_delay", 0x1.07321292a4ebdp-28}, {"fall_delay", 0x1.fb26553fff9fbp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a140", "d_nand", {{d("d5"),d("d3")},{d("y140")}}, {{"rise_delay", 0x1.84f3c5e413231p-29}, {"fall_delay", 0x1.dce9c569f8b56p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a141", "d_nand", {{d("d3"),d("d4")},{d("y141")}}, {{"rise_delay", 0x1.ef77a95037224p-28}, {"fall_delay", 0x1.07321292a4ebdp-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a142", "d_nand", {{d("d0"),d("d3"),d("d5"),d("d4")},{d("y142")}}, {{"rise_delay", 0x1.b7cdfd9d7bdbap-29}, {"fall_delay", 0x1.7b54ddf16e071p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a143", "d_nand", {{d("d0"),d("d1"),d("d4"),d("d2")},{d("y143")}}, {{"rise_delay", 0x1.03c2769769f42p-27}, {"fall_delay", 0x1.8d32d5d8a0a8cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a144", "d_nand", {{d("d5"),d("d2")},{d("y144")}}, {{"rise_delay", 0x1.7d64a1ee91688p-28}, {"fall_delay", 0x1.dfa9756627e1fp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a145", "d_nand", {{d("d4"),d("d3")},{d("y145")}}, {{"rise_delay", 0x1.c6ec45887f50dp-29}, {"fall_delay", 0x1.f9169142dc3e4p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a146", "d_nand", {{d("d5"),d("d0"),d("d1"),d("d3")},{d("y146")}}, {{"rise_delay", 0x1.3d7be647489c2p-29}, {"fall_delay", 0x1.e2692562570e8p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a147", "d_nand", {{d("d0"),d("d4")},{d("y147")}}, {{"rise_delay", 0x1.1700467cb42c2p-28}, {"fall_delay", 0x1.eaa83556e4944p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a148", "d_tristate", {{d("d3")},{d("d4")},{d("y148")}}, {{"delay", 0x1.bc9d7196ce69ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a149", "d_tristate", {{d("d5")},{d("d0")},{d("y149")}}, {{"delay", 0x1.01b2b29a4692bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a150", "d_tristate", {{d("d5")},{d("d2")},{d("y150")}}, {{"delay", 0x1.92b235d0ff01fp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a151", "d_tristate", {{d("d0")},{d("d5")},{d("y151")}}, {{"delay", 0x1.0102c69b3ac79p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a152", "d_tristate", {{d("d0")},{d("d4")},{d("y152")}}, {{"delay", 0x1.10790485c4224p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a153", "d_tristate", {{d("d1")},{d("d3")},{d("y153")}}, {{"delay", 0x1.395c5e4d01d95p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a154", "d_tristate", {{d("d5")},{d("d3")},{d("y154")}}, {{"delay", 0x1.ba8dad99ab083p-30}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a155", "d_tristate", {{d("d4")},{d("d3")},{d("y155")}}, {{"delay", 0x1.f706cd45b8dcdp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a156", "d_tristate", {{d("d3")},{d("d2")},{d("y156")}}, {{"delay", 0x1.bdfd4994e5fffp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a157", "d_tristate", {{d("d2")},{d("d4")},{d("y157")}}, {{"delay", 0x1.f027954f42ed6p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a158", "d_tristate", {{d("d1")},{d("d4")},{d("y158")}}, {{"delay", 0x1.de499d68104bbp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a159", "d_tristate", {{d("d3")},{d("d2")},{d("y159")}}, {{"delay", 0x1.f706cd45b8dcdp-30}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a160", "d_tristate", {{d("d5")},{d("d2")},{d("y160")}}, {{"delay", 0x1.487aa638054e7p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a161", "d_tristate", {{d("d5")},{d("d4")},{d("y161")}}, {{"delay", 0x1.22aef26c7ca99p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a162", "d_tristate", {{d("d4")},{d("d2")},{d("y162")}}, {{"delay", 0x1.8d32d5d8a0a8cp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a163", "d_tristate", {{d("d0")},{d("d1")},{d("y163")}}, {{"delay", 0x1.de499d68104bbp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a164", "d_tristate", {{d("d3")},{d("d2")},{d("y164")}}, {{"delay", 0x1.6137d615addfap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a165", "d_tristate", {{d("d0")},{d("d4")},{d("y165")}}, {{"delay", 0x1.10210e863e3cbp-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a166", "d_tristate", {{d("d2")},{d("d3")},{d("y166")}}, {{"delay", 0x1.cf2b557d0cd68p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a167", "d_tristate", {{d("d5")},{d("d4")},{d("y167")}}, {{"delay", 0x1.cb0bcd82c613ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a168", "d_tristate", {{d("d5")},{d("d2")},{d("y168")}}, {{"delay", 0x1.da2a156dc988dp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a169", "d_tristate", {{d("d4")},{d("d5")},{d("y169")}}, {{"delay", 0x1.ecb7f95407f5bp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a170", "d_tristate", {{d("d5")},{d("d4")},{d("y170")}}, {{"delay", 0x1.2b9dee6015fa7p-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a171", "d_tristate", {{d("d4")},{d("d3")},{d("y171")}}, {{"delay", 0x1.ab6f65aea7931p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a172", "d_tristate", {{d("d5")},{d("d0")},{d("y172")}}, {{"delay", 0x1.b66e259f64456p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a173", "d_tristate", {{d("d4")},{d("d3")},{d("y173")}}, {{"delay", 0x1.7ec479eca8fecp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a174", "d_tristate", {{d("d2")},{d("d1")},{d("y174")}}, {{"delay", 0x1.0b519a8cebaebp-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a175", "d_tristate", {{d("d4")},{d("d2")},{d("y175")}}, {{"delay", 0x1.9af145c58c87ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a176", "d_tristate", {{d("d3")},{d("d2")},{d("y176")}}, {{"delay", 0x1.0af9a48d65c92p-27}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a177", "d_tristate", {{d("d3")},{d("d2")},{d("y177")}}, {{"delay", 0x1.accf3dacbf296p-30}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a178", "d_tristate", {{d("d4")},{d("d3")},{d("y178")}}, {{"delay", 0x1.a5f005b64939fp-29}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a179", "d_tristate", {{d("d5")},{d("d1")},{d("y179")}}, {{"delay", 0x1.89c339dd65b11p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a180", "d_tristate", {{d("d4")},{d("d3")},{d("y180")}}, {{"delay", 0x1.98e181c869263p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a181", "d_tristate", {{d("d4")},{d("d5")},{d("y181")}}, {{"delay", 0x1.aa0f8db08ffccp-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a182", "d_tristate", {{d("d1")},{d("d0")},{d("y182")}}, {{"delay", 0x1.f0d7814e4eb88p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a183", "d_tristate", {{d("d4")},{d("d1")},{d("y183")}}, {{"delay", 0x1.18601e7acbc27p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a184", "d_tristate", {{d("d3")},{d("d1")},{d("y184")}}, {{"delay", 0x1.6fa63201a589ap-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a185", "d_tristate", {{d("d5")},{d("d3")},{d("y185")}}, {{"delay", 0x1.fe95f13b3a976p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a186", "d_tristate", {{d("d0")},{d("d3")},{d("y186")}}, {{"delay", 0x1.209f2e6f59482p-28}, {"inertial_delay", 0x1.0000000000000p+0}}),
            model("a187", "d_tristate", {{d("d2")},{d("d0")},{d("y187")}}, {{"delay", 0x1.db89ed6be11f1p-29}, {"inertial_delay", 0x1.0000000000000p+0}})}});
}
// END inertial_unknown
