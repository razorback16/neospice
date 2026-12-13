// Translated sequential models: d_dff, d_jkff, d_dlatch, d_srlatch, d_tff, d_srff.
// Model-level replay (tests/framework/model_replay.hpp): the real kernel runs
// the real translated models on the instance and node structure of each
// ngspice 47 trace golden; the bridges run scripted. Every kernel record
// and the final node histories must equal the golden's.
#include <gtest/gtest.h>

#include "framework/model_replay.hpp"

using namespace neospice::test::model_replay;

// d_dff at the operating point, set and reset NULL
TEST(EventModelsSeq, Dc_dhilo_dff_pre_hi_clr_hi) {
    replay({"mixed_signal/dc/goldens/dhilo_dff_pre_hi_clr_hi.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_dff", {{d("x1.hilo_drive___1")},{d("clk")},{},{},{d("q")},{d("qb")}}, {{"clk_delay", 0x1.5798ee2308c3ap-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"q", "qb"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"clk", "0"}))}, {}, {}}}});
}


// d_dff at the operating point, set and reset NULL
TEST(EventModelsSeq, Dc_dhilo_dff_pre_lo_clr_hi) {
    replay({"mixed_signal/dc/goldens/dhilo_dff_pre_lo_clr_hi.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_dff", {{d("x1.hilo_drive___1")},{d("clk")},{d("x1.$d_lo", true)},{},{d("q")},{d("qb")}}, {{"clk_delay", 0x1.5798ee2308c3ap-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"q", "qb"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(2)), conn("out", false, true, digital({"clk", "0"}))}, {}, {}}}});
}


// d_dff with set and reset
TEST(EventModelsSeq, Tran_54act74_fc466e38) {
    replay({"mixed_signal/tran_reference/goldens/54act74_fc466e38.trace.jsonl.gz",
            {
            model("a.x1.adff", "d_dff", {{d("net_d")},{d("net_clk")},{d("net_prebar")},{d("net_clrbar")},{d("out_net")},{d("net_qbar")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.b0eec5a705ec4p-28}, {"fall_delay", 0x1.d34add7753997p-28}, {"ic", 0x1.0000000000000p+0}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net", "net_qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(4)), conn("out", false, true, digital({"net_d", "net_clk", "net_prebar", "net_clrbar"}))}, {}, {}}}});
}


// d_dff with d_pullup
TEST(EventModelsSeq, Tran_54act174_cad0f75f) {
    replay({"mixed_signal/tran_reference/goldens/54act174_cad0f75f.trace.jsonl.gz",
            {
            model("a.x1.adff1", "d_dff", {{d("net_d1")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q1")},{d("x1.q1b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.adff2", "d_dff", {{d("net_d2")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q2")},{d("x1.q2b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.adff3", "d_dff", {{d("net_d3")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q3")},{d("x1.q3b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.adff4", "d_dff", {{d("net_d4")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q4")},{d("x1.q4b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.adff5", "d_dff", {{d("net_d5")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q5")},{d("x1.q5b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.adff6", "d_dff", {{d("net_d6")},{d("net_clk")},{d("x1.pre")},{d("net_clrb")},{d("net_q6")},{d("x1.q6b")}}, {{"rise_delay", 0x1.e1094d643f785p-28}, {"fall_delay", 0x1.f5a6f547a1469p-28}}),
            model("a.x1.aone", "d_pullup", {{d("x1.pre")}}, {}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_q1", "net_q2", "net_q3", "net_q4", "net_q5", "net_q6"})), conn("out", false, true, analog(6))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(8)), conn("out", false, true, digital({"net_d1", "net_clk", "net_clrb", "net_d2", "net_d3", "net_d4", "net_d5", "net_d6"}))}, {}, {}}}});
}


// d_dff
TEST(EventModelsSeq, Tran_CD4013B_e0d27164) {
    replay({"mixed_signal/tran_reference/goldens/CD4013B_e0d27164.trace.jsonl.gz",
            {
            model("a.x1.auf0_0", "d_inverter", {{d("net_sa")},{d("x1.prebar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.auf0_1", "d_inverter", {{d("net_ra")},{d("x1.clrbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.auf1_0", "d_dff", {{d("net_da")},{d("net_ca")},{d("x1.prebar", true)},{d("x1.clrbar", true)},{d("x1.q_a")},{d("x1.q_abar")}}, {{"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.a_44", "d_buffer", {{d("x1.q_a")},{d("net_qa")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.77cf447651960p-23}, {"fall_delay", 0x1.77cf447651960p-23}}),
            model("a.x1.a_45", "d_buffer", {{d("x1.q_abar")},{d("net_qabar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.77cf447651960p-23}, {"fall_delay", 0x1.77cf447651960p-23}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_qa", "net_qabar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(4)), conn("out", false, true, digital({"net_sa", "net_ra", "net_da", "net_ca"}))}, {}, {}}}});
}


// d_dff and d_nand
TEST(EventModelsSeq, Tran_74F379_30642885) {
    replay({"mixed_signal/tran_reference/goldens/74F379_30642885.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_dff", {{d("net_d0")},{d("x1.clkin")},{},{},{d("x1.q0_o")},{d("x1.q0bar_o")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_dff", {{d("net_d1")},{d("x1.clkin")},{},{},{d("x1.q1_o")},{d("x1.q1bar_o")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_2", "d_dff", {{d("net_d2")},{d("x1.clkin")},{},{},{d("x1.q2_o")},{d("x1.q2bar_o")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_3", "d_dff", {{d("net_d3")},{d("x1.clkin")},{},{},{d("x1.q3_o")},{d("x1.q3bar_o")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2", "d_inverter", {{d("net_cp")},{d("x1.clkbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_0", "d_nor", {{d("net_ebar"),d("x1.noren2")},{d("x1.noren1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_1", "d_nor", {{d("x1.clkbar"),d("x1.noren1")},{d("x1.noren2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4", "d_and", {{d("x1.noren1"),d("net_cp")},{d("x1.clkin")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_4328", "d_buffer", {{d("x1.q0_o")},{d("net_q0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4329", "d_buffer", {{d("x1.q1_o")},{d("net_q1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4330", "d_buffer", {{d("x1.q2_o")},{d("net_q2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4331", "d_buffer", {{d("x1.q3_o")},{d("net_q3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4332", "d_buffer", {{d("x1.q0bar_o")},{d("net_q0bar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4333", "d_buffer", {{d("x1.q1bar_o")},{d("net_q1bar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4334", "d_buffer", {{d("x1.q2bar_o")},{d("net_q2bar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            model("a.x1.a_4335", "d_buffer", {{d("x1.q3bar_o")},{d("net_q3bar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-28}, {"fall_delay", 0x1.5798ee2308c3ap-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_q0", "net_q1", "net_q2", "net_q3", "net_q0bar", "net_q1bar", "net_q2bar", "net_q3bar"})), conn("out", false, true, analog(8))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(6)), conn("out", false, true, digital({"net_d0", "net_d1", "net_d2", "net_d3", "net_cp", "net_ebar"}))}, {}, {}}}});
}


// d_jkff
TEST(EventModelsSeq, Tran_54act109_c72a6b74) {
    replay({"mixed_signal/tran_reference/goldens/54act109_c72a6b74.trace.jsonl.gz",
            {
            model("a.x1.ajk", "d_jkff", {{d("net_j")},{d("x1.k")},{d("net_clk")},{d("x1.pre")},{d("x1.clr")},{d("out_net")},{d("net_qbar")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.01b2b29a4692cp-27}, {"fall_delay", 0x1.bead3593f1cb2p-28}}),
            model("a.x1.ainv1", "d_inverter", {{d("net_prebar")},{d("x1.pre")}}, {}),
            model("a.x1.ainv2", "d_inverter", {{d("net_clrbar")},{d("x1.clr")}}, {}),
            model("a.x1.ainv3", "d_inverter", {{d("net_kbar")},{d("x1.k")}}, {}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net", "net_qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(5)), conn("out", false, true, digital({"net_j", "net_clk", "net_prebar", "net_clrbar", "net_kbar"}))}, {}, {}}}});
}


// d_jkff
TEST(EventModelsSeq, Tran_MC54F109_c89107cd) {
    replay({"mixed_signal/tran_reference/goldens/MC54F109_c89107cd.trace.jsonl.gz",
            {
            model("a.x1.ajk", "d_jkff", {{d("net_j")},{d("x1.k")},{d("net_clk")},{d("x1.pre")},{d("x1.clr")},{d("out_net")},{d("net_qbar")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.b7cdfd9d7bdbbp-28}, {"fall_delay", 0x1.01b2b29a4692cp-27}}),
            model("a.x1.ainv1", "d_inverter", {{d("net_prebar")},{d("x1.pre")}}, {}),
            model("a.x1.ainv2", "d_inverter", {{d("net_clrbar")},{d("x1.clr")}}, {}),
            model("a.x1.ainv3", "d_inverter", {{d("net_kbar")},{d("x1.k")}}, {}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net", "net_qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(5)), conn("out", false, true, digital({"net_j", "net_clk", "net_prebar", "net_clrbar", "net_kbar"}))}, {}, {}}}});
}


// d_jkff
TEST(EventModelsSeq, Tran_74110_b5de3d3a) {
    replay({"mixed_signal/tran_reference/goldens/74110_b5de3d3a.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_and", {{d("net_j1"),d("net_j2"),d("net_j3")},{d("x1.j")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_and", {{d("net_k1"),d("net_k2"),d("net_k3")},{d("x1.k")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2", "d_inverter", {{d("net_clk")},{d("x1.clkbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_0", "d_jkff", {{d("x1.j")},{d("x1.k")},{d("x1.clkbar", true)},{d("net_prebar", true)},{d("net_clrbar", true)},{d("x1.mq")},{d("x1.mqbar")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4_0", "d_jkff", {{d("x1.mq")},{d("x1.mqbar")},{d("net_clk", true)},{d("net_prebar", true)},{d("net_clrbar", true)},{d("x1.q_o")},{d("x1.qbar_o")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_1200", "d_buffer", {{d("x1.q_o")},{d("out_net")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            model("a.x1.a_1201", "d_buffer", {{d("x1.qbar_o")},{d("net_qbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.9c511dc3a41e0p-27}, {"fall_delay", 0x1.9c511dc3a41e0p-27}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"out_net", "net_qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(9)), conn("out", false, true, digital({"net_j1", "net_j2", "net_j3", "net_k1", "net_k2", "net_k3", "net_clk", "net_prebar", "net_clrbar"}))}, {}, {}}}});
}


// d_jkff
TEST(EventModelsSeq, Tran_7490A_5b294b74) {
    replay({"mixed_signal/tran_reference/goldens/7490A_5b294b74.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_jkff", {{d("x1.hilo_drive___1")},{d("x1.hilo_drive___1")},{d("net_cka", true)},{d("x1.nand9", true)},{d("x1.nand0", true)},{d("x1.qa_o")},{}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_0", "d_jkff", {{d("x1.qdbar")},{d("x1.hilo_drive___1")},{d("net_ckb", true)},{},{d("x1.nandc", true)},{d("x1.qb_o")},{}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_0", "d_jkff", {{d("x1.hilo_drive___1")},{d("x1.hilo_drive___1")},{d("x1.qb_o", true)},{},{d("x1.nandc", true)},{d("x1.qc_o")},{}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4_0", "d_jkff", {{d("x1.andq")},{d("x1.qd_o")},{d("net_ckb", true)},{d("x1.nand9", true)},{d("x1.nand0", true)},{d("x1.qd_o")},{d("x1.qdbar")}}, {{"clk_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_353", "d_nand", {{d("net_r01"),d("net_r02")},{d("x1.nand0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_354", "d_nand", {{d("net_r91"),d("net_r92")},{d("x1.nand9")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_355", "d_and", {{d("x1.nand0"),d("x1.nand9")},{d("x1.nandc")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_356", "d_and", {{d("x1.qb_o"),d("x1.qc_o")},{d("x1.andq")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_357", "d_buffer", {{d("x1.qa_o")},{d("net_qa")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-27}, {"fall_delay", 0x1.5798ee2308c3ap-27}}),
            model("a.x1.a_358", "d_buffer", {{d("x1.qb_o")},{d("out_net")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-27}, {"fall_delay", 0x1.5798ee2308c3ap-27}}),
            model("a.x1.a_359", "d_buffer", {{d("x1.qc_o")},{d("net_qc")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.68c6fa0b2f9a4p-26}, {"fall_delay", 0x1.68c6fa0b2f9a4p-26}}),
            model("a.x1.a_360", "d_buffer", {{d("x1.qd_o")},{d("net_qd")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5798ee2308c3ap-26}, {"fall_delay", 0x1.5798ee2308c3ap-26}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_qa", "out_net", "net_qc", "net_qd"})), conn("out", false, true, analog(4))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(7)), conn("out", false, true, digital({"net_cka", "net_ckb", "net_r01", "net_r02", "net_r91", "net_r92", "0"}))}, {}, {}}}});
}


// d_dlatch, d_tristate: eight latches on one enable
TEST(EventModelsSeq, Tran_74S373_22604585) {
    replay({"mixed_signal/tran_reference/goldens/74S373_22604585.trace.jsonl.gz",
            {
            model("a.x1.au1", "d_buffer", {{d("net_c")},{d("x1.gate")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_0", "d_dlatch", {{d("net_1d")},{d("x1.gate")},{},{},{d("x1.nco_u2_0")},{d("x1.1qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_1", "d_dlatch", {{d("net_2d")},{d("x1.gate")},{},{},{d("x1.nco_u2_1")},{d("x1.2qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_2", "d_dlatch", {{d("net_3d")},{d("x1.gate")},{},{},{d("x1.nco_u2_2")},{d("x1.3qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_3", "d_dlatch", {{d("net_4d")},{d("x1.gate")},{},{},{d("x1.nco_u2_3")},{d("x1.4qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_4", "d_dlatch", {{d("net_5d")},{d("x1.gate")},{},{},{d("x1.nco_u2_4")},{d("x1.5qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_5", "d_dlatch", {{d("net_6d")},{d("x1.gate")},{},{},{d("x1.nco_u2_5")},{d("x1.6qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_6", "d_dlatch", {{d("net_7d")},{d("x1.gate")},{},{},{d("x1.nco_u2_6")},{d("x1.7qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au2_7", "d_dlatch", {{d("net_8d")},{d("x1.gate")},{},{},{d("x1.nco_u2_7")},{d("x1.8qb")}}, {{"data_delay", 0x1.e1094d643f785p-28}, {"enable_delay", 0x1.e1094d643f785p-28}, {"rise_delay", 0x1.12e0be826d695p-30}, {"fall_delay", 0x1.12e0be826d695p-30}}),
            model("a.x1.au3", "d_inverter", {{d("net_ocbar")},{d("x1.oc")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au4_0", "d_tristate", {{d("x1.1qb", true)},{d("x1.oc")},{d("net_1q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_1", "d_tristate", {{d("x1.2qb", true)},{d("x1.oc")},{d("net_2q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_2", "d_tristate", {{d("x1.3qb", true)},{d("x1.oc")},{d("net_3q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_3", "d_tristate", {{d("x1.4qb", true)},{d("x1.oc")},{d("net_4q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_4", "d_tristate", {{d("x1.5qb", true)},{d("x1.oc")},{d("net_5q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_5", "d_tristate", {{d("x1.6qb", true)},{d("x1.oc")},{d("net_6q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_6", "d_tristate", {{d("x1.7qb", true)},{d("x1.oc")},{d("net_7q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            model("a.x1.au4_7", "d_tristate", {{d("x1.8qb", true)},{d("x1.oc")},{d("net_8q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.9c511dc3a41e0p-28}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_1q", "net_2q", "net_3q", "net_4q", "net_5q", "net_6q", "net_7q", "net_8q"})), conn("out", false, true, analog(8))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(10)), conn("out", false, true, digital({"net_c", "net_1d", "net_2d", "net_3d", "net_4d", "net_5d", "net_6d", "net_7d", "net_8d", "net_ocbar"}))}, {}, {}}}});
}


// d_dlatch with a bidi_bridge
TEST(EventModelsSeq, Tran_100175_01105c44) {
    replay({"mixed_signal/tran_reference/goldens/100175_01105c44.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_pulldown", {{d("net_e1")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_pulldown", {{d("net_e2")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_2", "d_pulldown", {{d("net_c")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_3", "d_pulldown", {{d("net_d0")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_4", "d_pulldown", {{d("net_d1")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_5", "d_pulldown", {{d("net_d2")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_6", "d_pulldown", {{d("net_d3")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_7", "d_pulldown", {{d("net_d4")}}, {{"load", 0x1.19799812dea11p-40}}),
            model("a.x1.a_534", "d_buffer", {{d("net_c", true)},{d("x1.clrbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_535", "d_nor", {{d("net_e1"),d("net_e2")},{d("x1.clk")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_0", "d_dlatch", {{d("net_d0")},{d("x1.clk")},{},{d("x1.clrbar", true)},{d("x1.q0_o")},{d("x1.ncn_u3_0")}}, {{"data_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_1", "d_dlatch", {{d("net_d1")},{d("x1.clk")},{},{d("x1.clrbar", true)},{d("x1.q1_o")},{d("x1.ncn_u3_1")}}, {{"data_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_2", "d_dlatch", {{d("net_d2")},{d("x1.clk")},{},{d("x1.clrbar", true)},{d("x1.q2_o")},{d("x1.ncn_u3_2")}}, {{"data_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_3", "d_dlatch", {{d("net_d3")},{d("x1.clk")},{},{d("x1.clrbar", true)},{d("x1.q3_o")},{d("x1.ncn_u3_3")}}, {{"data_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au3_4", "d_dlatch", {{d("net_d4")},{d("x1.clk")},{},{d("x1.clrbar", true)},{d("x1.q4_o")},{d("x1.ncn_u3_4")}}, {{"data_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_536", "d_buffer", {{d("x1.q0_o")},{d("net_q0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.07e1fe91b0b70p-29}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            model("a.x1.a_537", "d_buffer", {{d("x1.q1_o")},{d("net_q1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.07e1fe91b0b70p-29}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            model("a.x1.a_538", "d_buffer", {{d("x1.q2_o")},{d("net_q2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.07e1fe91b0b70p-29}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            model("a.x1.a_539", "d_buffer", {{d("x1.q3_o")},{d("net_q3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.07e1fe91b0b70p-29}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            model("a.x1.a_540", "d_buffer", {{d("x1.q4_o")},{d("net_q4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.07e1fe91b0b70p-29}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_q0", "net_q1", "net_q2", "net_q3", "net_q4"})), conn("out", false, true, analog(5))}, {}, {}},
            {"auto_bidi4", "", {conn("a", true, true, analog(8)), conn("d", true, true, digital({"net_e1", "net_e2", "net_c", "net_d0", "net_d1", "net_d2", "net_d3", "net_d4"})), conn("dir", true, false, {})}, {}, {}}}});
}


// d_srlatch with NULL set and reset, d_tristate
TEST(EventModelsSeq, Tran_CD4043B_5899b736) {
    replay({"mixed_signal/tran_reference/goldens/CD4043B_5899b736.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_srlatch", {{d("net_s1")},{d("net_r1")},{d("x1.hilo_drive___1")},{},{},{d("x1.q1_o")},{d("x1.ncn_u1_0")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_1", "d_srlatch", {{d("net_s2")},{d("net_r2")},{d("x1.hilo_drive___1")},{},{},{d("x1.q2_o")},{d("x1.ncn_u1_1")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_2", "d_srlatch", {{d("net_s3")},{d("net_r3")},{d("x1.hilo_drive___1")},{},{},{d("x1.q3_o")},{d("x1.ncn_u1_2")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au1_3", "d_srlatch", {{d("net_s4")},{d("net_r4")},{d("x1.hilo_drive___1")},{},{},{d("x1.q4_o")},{d("x1.ncn_u1_3")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_467", "d_tristate", {{d("x1.q1_o")},{d("net_en")},{d("net_q1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.ad7f29abcaf49p-24}}),
            model("a.x1.a_468", "d_tristate", {{d("x1.q2_o")},{d("net_en")},{d("net_q2")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.ad7f29abcaf49p-24}}),
            model("a.x1.a_469", "d_tristate", {{d("x1.q3_o")},{d("net_en")},{d("net_q3")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.ad7f29abcaf49p-24}}),
            model("a.x1.a_470", "d_tristate", {{d("x1.q4_o")},{d("net_en")},{d("net_q4")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"delay", 0x1.ad7f29abcaf49p-24}}),
            model("a.x1.a.x8100000.a2", "d_inverter", {{d("0")},{d("x1.hilo_drive___1")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a.x8100001.a1", "d_buffer", {{d("0")},{d("x1.hilo_drive___0")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_q1", "net_q2", "net_q3", "net_q4"})), conn("out", false, true, analog(4))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(10)), conn("out", false, true, digital({"net_s1", "net_r1", "net_s2", "net_r2", "net_s3", "net_r3", "net_s4", "net_r4", "net_en", "0"}))}, {}, {}}}});
}


// d_srlatch with an inverted reset
TEST(EventModelsSeq, Tran_74107_2b0cf29b) {
    replay({"mixed_signal/tran_reference/goldens/74107_2b0cf29b.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_srlatch", {{d("x1.mj")},{d("x1.mk")},{d("net_1clk")},{},{d("net_1clrbar", true)},{d("x1.sj")},{d("x1.sk")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_0", "d_srlatch", {{d("x1.sj")},{d("x1.sk")},{d("x1.clkbar")},{},{d("net_1clrbar", true)},{d("x1.1q_o")},{d("x1.1qbar_o")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_456", "d_buffer", {{d("net_1clk", true)},{d("x1.clkbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_457", "d_buffer", {{d("net_1j", true)},{d("x1.jbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_458", "d_buffer", {{d("net_1k", true)},{d("x1.kbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_459", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1qbar_o")},{d("x1.tmp__712")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_460", "d_and", {{d("net_1j"),d("x1.kbar")},{d("x1.tmp__713")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_461", "d_or", {{d("x1.tmp__712"),d("x1.tmp__713")},{d("x1.mj")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_462", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1q_o")},{d("x1.tmp__716")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_463", "d_and", {{d("x1.jbar"),d("net_1k")},{d("x1.tmp__717")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_464", "d_or", {{d("x1.tmp__716"),d("x1.tmp__717")},{d("x1.mk")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_465", "d_buffer", {{d("x1.1q_o")},{d("net_1q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            model("a.x1.a_466", "d_buffer", {{d("x1.1qbar_o")},{d("net_1qbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_1q", "net_1qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(4)), conn("out", false, true, digital({"net_1clk", "net_1clrbar", "net_1j", "net_1k"}))}, {}, {}}}});
}


// every sequential model with distinct delays, NULL ports and inverted inputs under random pulse trains
TEST(EventModelsSeq, Models_seq_random) {
    replay({"mixed_signal/models/goldens/seq_random.trace.jsonl.gz",
            {
            adc("ab_clk", "clk", "d_clk"),
            adc("ab_dat", "dat", "d_dat"),
            adc("ab_jj", "jj", "d_jj"),
            adc("ab_kk", "kk", "d_kk"),
            adc("ab_en", "en", "d_en"),
            adc("ab_ss", "ss", "d_ss"),
            adc("ab_rr", "rr", "d_rr"),
            adc("ab_set", "set", "d_set"),
            adc("ab_rst", "rst", "d_rst"),
            model("a100", "d_dff", {{d("d_dat")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q100")},{d("qn100")}}, {{"clk_delay", 0x1.71b5f5fec8eb1p-28}, {"set_delay", 0x1.7b54ddf16e071p-30}, {"reset_delay", 0x1.18601e7acbc27p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.e7e8855ab567bp-29}, {"fall_delay", 0x1.0b519a8cebaebp-28}}),
            model("a101", "d_dff", {{d("d_dat")},{d("d_clk")},{},{d("d_rst", true)},{d("q101")},{d("qn101")}}, {{"clk_delay", 0x1.33dcfe54a3802p-28}, {"set_delay", 0x1.214f1a6e65135p-28}, {"reset_delay", 0x1.fc862d3e1735fp-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.5f2812188a7e3p-28}, {"fall_delay", 0x1.e9485d58ccfdfp-29}}),
            model("a102", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set")},{},{d("q102")},{d("qn102")}}, {{"clk_delay", 0x1.4b3a5634347b0p-29}, {"set_delay", 0x1.a4902db831a3ap-29}, {"reset_delay", 0x1.87b375e0424fap-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.82e401e6efc1ap-28}, {"fall_delay", 0x1.ed67e55313c0dp-29}}),
            model("a103", "d_dff", {{d("d_dat")},{d("d_clk")},{},{},{d("q103")},{d("qn103")}}, {{"clk_delay", 0x1.0e114a891adb4p-28}, {"set_delay", 0x1.01b2b29a4692bp-28}, {"reset_delay", 0x1.94120dcf16983p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.f1876d4d5a83bp-30}, {"fall_delay", 0x1.1f3f567141b1ep-28}}),
            model("a104", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn104")}}, {{"clk_delay", 0x1.4b3a5634347b0p-29}, {"set_delay", 0x1.26ce7a66c36c7p-28}, {"reset_delay", 0x1.471ace39edb83p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.2b9dee6015fa7p-30}, {"fall_delay", 0x1.8e92add6b83f1p-30}}),
            model("a105", "d_dff", {{d("d_dat", true)},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q105")},{}}, {{"clk_delay", 0x1.1f3f567141b1ep-28}, {"set_delay", 0x1.6976e60a3b655p-28}, {"reset_delay", 0x1.4c9a2e324c115p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.94120dcf16983p-29}, {"fall_delay", 0x1.58f8c6212059ep-28}}),
            model("a106", "d_dff", {{d("d_dat", true)},{d("d_clk", true)},{d("d_set", true)},{d("d_rst")},{d("q106")},{d("qn106")}}, {{"clk_delay", 0x1.5c68621c5b51ap-28}, {"set_delay", 0x1.86539de22ab95p-29}, {"reset_delay", 0x1.c2ccbd8e388dfp-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.52c97a29b6359p-28}, {"fall_delay", 0x1.8b2311db7d475p-28}}),
            model("a107", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q107")},{d("qn107")}}, {{"clk_delay", 0x1.45baf63bd621ep-29}, {"set_delay", 0x1.70561e00b154cp-29}, {"reset_delay", 0x1.7ec479eca8fecp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.1ddf7e732a1b9p-29}, {"fall_delay", 0x1.61e7c214b9aacp-28}}),
            model("a108", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{d("d_set", true)},{d("d_rst", true)},{d("q108")},{d("qn108")}}, {{"clk_delay", 0x1.277e6665cf379p-29}, {"set_delay", 0x1.369cae50d2accp-30}, {"reset_delay", 0x1.37fc864eea430p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.d34add7753996p-29}, {"fall_delay", 0x1.8bd2fdda89128p-28}}),
            model("a109", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{},{d("d_rst")},{d("q109")},{d("qn109")}}, {{"clk_delay", 0x1.01b2b29a4692bp-28}, {"set_delay", 0x1.f866a543d0732p-29}, {"reset_delay", 0x1.773555f727443p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.89c339dd65b11p-28}, {"fall_delay", 0x1.920249d1f336cp-28}}),
            model("a110", "d_jkff", {{d("d_jj", true)},{d("d_kk")},{d("d_clk")},{d("d_set")},{},{d("q110")},{d("qn110")}}, {{"clk_delay", 0x1.2fbd765a5cbd5p-28}, {"set_delay", 0x1.05224e95818a7p-29}, {"reset_delay", 0x1.59a8b2202c250p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.369cae50d2accp-28}, {"fall_delay", 0x1.54d93e26d9970p-30}}),
            model("a111", "d_jkff", {{d("d_jj", true)},{d("d_kk")},{d("d_clk")},{},{},{d("q111")},{d("qn111")}}, {{"clk_delay", 0x1.7c04c9f079d23p-28}, {"set_delay", 0x1.b24e9da51d828p-30}, {"reset_delay", 0x1.6a26d20947307p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.a4902db831a3ap-30}, {"fall_delay", 0x1.92b235d0ff01fp-29}}),
            model("a112", "d_jkff", {{d("d_jj")},{d("d_kk", true)},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn112")}}, {{"clk_delay", 0x1.6ef6460299be7p-28}, {"set_delay", 0x1.1e8f6a7235e6bp-28}, {"reset_delay", 0x1.5b088a1e43bb5p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.7ec479eca8fecp-28}, {"fall_delay", 0x1.53796628c200cp-28}}),
            model("a113", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q113")},{}}, {{"clk_delay", 0x1.82e401e6efc1ap-28}, {"set_delay", 0x1.91525dd2e76bap-28}, {"reset_delay", 0x1.419b6e418f5f0p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.fc862d3e1735fp-29}, {"fall_delay", 0x1.b7cdfd9d7bdbap-29}}),
            model("a114", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q114")},{d("qn114")}}, {{"clk_delay", 0x1.de499d68104bbp-30}, {"set_delay", 0x1.395c5e4d01d95p-29}, {"reset_delay", 0x1.a1d07dbc02771p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.1d2f92741e507p-28}, {"fall_delay", 0x1.7b54ddf16e071p-28}}),
            model("a115", "d_jkff", {{d("d_jj", true)},{d("d_kk")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q115")},{d("qn115")}}, {{"clk_delay", 0x1.d34add7753996p-29}, {"set_delay", 0x1.5bb8761d4f867p-29}, {"reset_delay", 0x1.db89ed6be11f1p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.dfa9756627e1fp-29}, {"fall_delay", 0x1.12e0be826d694p-28}}),
            model("a116", "d_dlatch", {{d("d_dat", true)},{d("d_en", true)},{d("d_set")},{d("d_rst")},{d("q116")},{d("qn116")}}, {{"data_delay", 0x1.f866a543d0732p-29}, {"enable_delay", 0x1.6297ae13c575ep-30}, {"set_delay", 0x1.6976e60a3b655p-29}, {"reset_delay", 0x1.31cd3a57801ecp-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.22aef26c7ca99p-28}, {"fall_delay", 0x1.5bb8761d4f867p-28}}),
            model("a117", "d_dlatch", {{d("d_dat")},{d("d_en")},{},{d("d_rst")},{d("q117")},{d("qn117")}}, {{"data_delay", 0x1.75d57df90fadep-28}, {"enable_delay", 0x1.348cea53af4b5p-28}, {"set_delay", 0x1.24beb669a00b0p-29}, {"reset_delay", 0x1.1f3f567141b1ep-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.61e7c214b9aacp-28}, {"fall_delay", 0x1.5798ee2308c3ap-30}}),
            model("a118", "d_dlatch", {{d("d_dat", true)},{d("d_en", true)},{d("d_set")},{},{d("q118")},{d("qn118")}}, {{"data_delay", 0x1.ab6f65aea7931p-29}, {"enable_delay", 0x1.18601e7acbc27p-30}, {"set_delay", 0x1.2e5d9e5c45270p-30}, {"reset_delay", 0x1.5bb8761d4f867p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.18601e7acbc27p-28}, {"fall_delay", 0x1.86539de22ab95p-30}}),
            model("a119", "d_dlatch", {{d("d_dat", true)},{d("d_en")},{},{},{d("q119")},{d("qn119")}}, {{"data_delay", 0x1.33dcfe54a3802p-30}, {"enable_delay", 0x1.6c3696066a91ep-29}, {"set_delay", 0x1.d34add7753996p-30}, {"reset_delay", 0x1.353cd652bb167p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.4d4a1a3157dc7p-28}, {"fall_delay", 0x1.2f0d8a5b50f22p-28}}),
            model("a120", "d_dlatch", {{d("d_dat", true)},{d("d_en", true)},{d("d_set")},{d("d_rst", true)},{},{d("qn120")}}, {{"data_delay", 0x1.33dcfe54a3802p-29}, {"enable_delay", 0x1.f5a6f547a1468p-29}, {"set_delay", 0x1.823415e7e3f68p-29}, {"reset_delay", 0x1.7e148ded9d33ap-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.82e401e6efc1ap-28}, {"fall_delay", 0x1.89134dde59e5ep-29}}),
            model("a121", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set", true)},{d("d_rst")},{d("q121")},{}}, {{"data_delay", 0x1.ec080d54fc2a8p-29}, {"enable_delay", 0x1.66b7360e0c38cp-29}, {"set_delay", 0x1.8a7325dc717c3p-28}, {"reset_delay", 0x1.7b54ddf16e071p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.58f8c6212059ep-28}, {"fall_delay", 0x1.214f1a6e65135p-28}}),
            model("a122", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q122")},{d("qn122")}}, {{"data_delay", 0x1.068226939920bp-28}, {"enable_delay", 0x1.f9c67d41e8096p-29}, {"set_delay", 0x1.983195c95d5b1p-29}, {"reset_delay", 0x1.794519f44aa5ap-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.1ddf7e732a1b9p-28}, {"fall_delay", 0x1.01b2b29a4692bp-28}}),
            model("a123", "d_dlatch", {{d("d_dat", true)},{d("d_en")},{d("d_set", true)},{d("d_rst", true)},{d("q123")},{d("qn123")}}, {{"data_delay", 0x1.b3ae75a33518dp-29}, {"enable_delay", 0x1.0052da9c2efc7p-28}, {"set_delay", 0x1.353cd652bb167p-29}, {"reset_delay", 0x1.42fb463fa6f55p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.f5a6f547a1468p-29}, {"fall_delay", 0x1.cf2b557d0cd68p-29}}),
            model("a124", "d_srlatch", {{d("d_ss")},{d("d_rr", true)},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q124")},{d("qn124")}}, {{"sr_delay", 0x1.19bff678e358bp-28}, {"enable_delay", 0x1.bbed8597c29e8p-29}, {"set_delay", 0x1.c84c1d8696e71p-30}, {"reset_delay", 0x1.78952df53eda7p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.0c01868bf779dp-28}, {"fall_delay", 0x1.2cfdc65e2d90bp-28}}),
            model("a125", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{},{d("d_rst")},{d("q125")},{d("qn125")}}, {{"sr_delay", 0x1.eec7bd512b572p-30}, {"enable_delay", 0x1.68c6fa0b2f9a3p-28}, {"set_delay", 0x1.8ff285d4cfd55p-29}, {"reset_delay", 0x1.b7cdfd9d7bdbap-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.b50e4da14caf1p-30}, {"fall_delay", 0x1.1390aa8179347p-28}}),
            model("a126", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set")},{},{d("q126")},{d("qn126")}}, {{"sr_delay", 0x1.80d43de9cc603p-28}, {"enable_delay", 0x1.214f1a6e65135p-28}, {"set_delay", 0x1.8e92add6b83f1p-29}, {"reset_delay", 0x1.05d23a948d559p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.73c5b9fbec4c7p-28}, {"fall_delay", 0x1.c58c6d8a67ba8p-29}}),
            model("a127", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{},{},{d("q127")},{d("qn127")}}, {{"sr_delay", 0x1.5d184e1b671ccp-30}, {"enable_delay", 0x1.cc6ba580dda9fp-29}, {"set_delay", 0x1.471ace39edb83p-30}, {"reset_delay", 0x1.369cae50d2accp-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d694p-30}, {"fall_delay", 0x1.4c9a2e324c115p-30}}),
            model("a128", "d_srlatch", {{d("d_ss", true)},{d("d_rr", true)},{d("d_en")},{d("d_set")},{d("d_rst")},{},{d("qn128")}}, {{"sr_delay", 0x1.5848da22148ecp-28}, {"enable_delay", 0x1.5e7826197eb30p-28}, {"set_delay", 0x1.327d26568be9ep-29}, {"reset_delay", 0x1.5a589e1f37f03p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.2e5d9e5c45270p-29}, {"fall_delay", 0x1.05d23a948d559p-28}}),
            model("a129", "d_srlatch", {{d("d_ss")},{d("d_rr", true)},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q129")},{}}, {{"sr_delay", 0x1.37fc864eea430p-29}, {"enable_delay", 0x1.1bcfba7606ba2p-28}, {"set_delay", 0x1.794519f44aa5ap-28}, {"reset_delay", 0x1.7f7465ebb4c9ep-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.18601e7acbc27p-28}, {"fall_delay", 0x1.a5f005b64939fp-29}}),
            model("a130", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set")},{d("d_rst", true)},{d("q130")},{d("qn130")}}, {{"sr_delay", 0x1.5fd7fe1796495p-30}, {"enable_delay", 0x1.2c4dda5f21c59p-28}, {"set_delay", 0x1.773555f727443p-28}, {"reset_delay", 0x1.ff45dd3a46629p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.214f1a6e65135p-28}, {"fall_delay", 0x1.d8ca3d6fb1f28p-29}}),
            model("a131", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set", true)},{d("d_rst")},{d("q131")},{d("qn131")}}, {{"sr_delay", 0x1.91525dd2e76bap-29}, {"enable_delay", 0x1.63479a12d1410p-28}, {"set_delay", 0x1.0102c69b3ac79p-29}, {"reset_delay", 0x1.3abc364b196f9p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.9c511dc3a41dfp-30}, {"fall_delay", 0x1.70561e00b154cp-29}})}});
}


// d_srlatch
TEST(EventModelsSeq, Tran_7473_666aec69) {
    replay({"mixed_signal/tran_reference/goldens/7473_666aec69.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_srlatch", {{d("x1.mj")},{d("x1.mk")},{d("net_1clk")},{},{d("net_1clrbar", true)},{d("x1.sj")},{d("x1.sk")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_0", "d_srlatch", {{d("x1.sj")},{d("x1.sk")},{d("x1.clkbar")},{},{d("net_1clrbar", true)},{d("x1.1q_o")},{d("x1.1qbar_o")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_233", "d_buffer", {{d("net_1clk", true)},{d("x1.clkbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_234", "d_buffer", {{d("net_1j", true)},{d("x1.jbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_235", "d_buffer", {{d("net_1k", true)},{d("x1.kbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_236", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1qbar_o")},{d("x1.tmp__389")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_237", "d_and", {{d("net_1j"),d("x1.kbar")},{d("x1.tmp__390")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_238", "d_or", {{d("x1.tmp__389"),d("x1.tmp__390")},{d("x1.mj")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_239", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1q_o")},{d("x1.tmp__393")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_240", "d_and", {{d("x1.jbar"),d("net_1k")},{d("x1.tmp__394")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_241", "d_or", {{d("x1.tmp__393"),d("x1.tmp__394")},{d("x1.mk")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_242", "d_buffer", {{d("x1.1q_o")},{d("net_1q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            model("a.x1.a_243", "d_buffer", {{d("x1.1qbar_o")},{d("net_1qbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_1q", "net_1qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(4)), conn("out", false, true, digital({"net_1clk", "net_1clrbar", "net_1j", "net_1k"}))}, {}, {}}}});
}


// d_srlatch
TEST(EventModelsSeq, Tran_7476_6ff14c1e) {
    replay({"mixed_signal/tran_reference/goldens/7476_6ff14c1e.trace.jsonl.gz",
            {
            model("a.x1.au1_0", "d_srlatch", {{d("x1.mj")},{d("x1.mk")},{d("net_1clk")},{d("net_1prebar", true)},{d("net_1clrbar", true)},{d("x1.sj")},{d("x1.sk")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.au2_0", "d_srlatch", {{d("x1.sj")},{d("x1.sk")},{d("x1.clkbar")},{d("net_1prebar", true)},{d("net_1clrbar", true)},{d("x1.1q_o")},{d("x1.1qbar_o")}}, {{"sr_delay", 0x1.19799812dea11p-40}, {"enable_delay", 0x1.19799812dea11p-40}, {"set_delay", 0x1.19799812dea11p-40}, {"reset_delay", 0x1.19799812dea11p-40}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_248", "d_buffer", {{d("net_1clk", true)},{d("x1.clkbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_249", "d_buffer", {{d("net_1j", true)},{d("x1.jbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_250", "d_buffer", {{d("net_1k", true)},{d("x1.kbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_251", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1qbar_o")},{d("x1.tmp__400")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_252", "d_and", {{d("net_1j"),d("x1.kbar")},{d("x1.tmp__401")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_253", "d_or", {{d("x1.tmp__400"),d("x1.tmp__401")},{d("x1.mj")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_254", "d_and", {{d("net_1j"),d("net_1k"),d("x1.1q_o")},{d("x1.tmp__404")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_255", "d_and", {{d("x1.jbar"),d("net_1k")},{d("x1.tmp__405")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_256", "d_or", {{d("x1.tmp__404"),d("x1.tmp__405")},{d("x1.mk")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.19799812dea11p-40}, {"fall_delay", 0x1.19799812dea11p-40}}),
            model("a.x1.a_257", "d_buffer", {{d("x1.1q_o")},{d("net_1q")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            model("a.x1.a_258", "d_buffer", {{d("x1.1qbar_o")},{d("net_1qbar")}}, {{"inertial_delay", 0x1.0000000000000p+0}, {"rise_delay", 0x1.12e0be826d695p-26}, {"fall_delay", 0x1.12e0be826d695p-26}}),
            {"auto_dac3", "", {conn("in", true, false, digital({"net_1q", "net_1qbar"})), conn("out", false, true, analog(2))}, {}, {}},
            {"auto_adc4", "", {conn("in", true, false, analog(5)), conn("out", false, true, digital({"net_1clk", "net_1prebar", "net_1clrbar", "net_1j", "net_1k"}))}, {}, {}}}});
}

// BEGIN seq_unknown
// sequential models with three-level stimulus: unknown-valued inputs, the unknown-output cases and tied set and reset
TEST(EventModelsSeq, Models_seq_unknown) {
    replay({"mixed_signal/models/goldens/seq_unknown.trace.jsonl.gz",
            {
            adc("ab_clk", "clk", "d_clk"),
            adc("ab_dat", "dat", "d_dat"),
            adc("ab_jj", "jj", "d_jj"),
            adc("ab_kk", "kk", "d_kk"),
            adc("ab_en", "en", "d_en"),
            adc("ab_ss", "ss", "d_ss"),
            adc("ab_rr", "rr", "d_rr"),
            adc("ab_set", "set", "d_set"),
            adc("ab_rst", "rst", "d_rst"),
            adc("ab_sr", "sr", "d_sr"),
            adc("ab_hi", "hi", "d_hi"),
            adc("ab_rb", "rb", "d_rb"),
            adc("ab_lo", "lo", "d_lo"),
            adc("ab_sp", "sp", "d_sp"),
            adc("ab_dp", "dp", "d_dp"),
            adc("ab_rq", "rq", "d_rq"),
            model("a100", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set", true)},{d("d_rst")},{d("q100")},{d("qn100")}}, {{"clk_delay", 0x1.710609ffbd1fep-28}, {"set_delay", 0x1.10210e863e3cbp-28}, {"reset_delay", 0x1.65575e0ff4a27p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d76a65719a5c4p-29}, {"fall_delay", 0x1.5d184e1b671ccp-29}}),
            model("a101", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set", true)},{d("d_rst")},{d("q101")},{d("qn101")}}, {{"clk_delay", 0x1.f706cd45b8dcdp-29}, {"set_delay", 0x1.5d184e1b671ccp-28}, {"reset_delay", 0x1.35ecc251c6e19p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.85a3b1e31eee3p-28}, {"fall_delay", 0x1.5fd7fe1796495p-30}}),
            model("a102", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q102")},{d("qn102")}}, {{"clk_delay", 0x1.1c7fa67512854p-29}, {"set_delay", 0x1.1bcfba7606ba2p-28}, {"reset_delay", 0x1.96d1bdcb45c4cp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.f706cd45b8dcdp-30}, {"fall_delay", 0x1.bbed8597c29e8p-29}}),
            model("a103", "d_dff", {{d("d_dat", true)},{d("d_clk")},{d("d_set")},{d("d_rst", true)},{d("q103")},{d("qn103")}}, {{"clk_delay", 0x1.4c9a2e324c115p-29}, {"set_delay", 0x1.445b1e3dbe8b9p-30}, {"reset_delay", 0x1.1bcfba7606ba2p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.2aee02610a2f5p-28}, {"fall_delay", 0x1.15a06e7e9c95ep-28}}),
            model("a104", "d_dff", {{d("d_dat")},{d("d_clk")},{},{},{d("q104")},{d("qn104")}}, {{"clk_delay", 0x1.86539de22ab95p-30}, {"set_delay", 0x1.2e5d9e5c45270p-28}, {"reset_delay", 0x1.2b9dee6015fa7p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.65575e0ff4a27p-28}, {"fall_delay", 0x1.82e401e6efc1ap-28}}),
            model("a105", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set", true)},{d("d_rst", true)},{d("q105")},{d("qn105")}}, {{"clk_delay", 0x1.07e1fe91b0b70p-29}, {"set_delay", 0x1.56e90223fcf87p-28}, {"reset_delay", 0x1.9af145c58c87ap-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.de499d68104bbp-29}, {"fall_delay", 0x1.49da7e361ce4cp-29}}),
            model("a106", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_set")},{d("d_rst", true)},{d("q106")},{}}, {{"clk_delay", 0x1.94120dcf16983p-30}, {"set_delay", 0x1.327d26568be9ep-29}, {"reset_delay", 0x1.07e1fe91b0b70p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.353cd652bb167p-29}, {"fall_delay", 0x1.7f7465ebb4c9ep-28}}),
            model("a107", "d_dff", {{d("d_dat")},{d("d_clk", true)},{d("d_sr")},{d("d_sr")},{d("q107")},{d("qn107")}}, {{"clk_delay", 0x1.4f59de2e7b3dep-29}, {"set_delay", 0x1.03c2769769f42p-29}, {"reset_delay", 0x1.369cae50d2accp-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d08b2d7b246cdp-29}, {"fall_delay", 0x1.f2e7454b7219fp-29}}),
            model("a108", "d_dff", {{d("d_dat", true)},{d("d_clk", true)},{d("d_sr")},{d("d_sr")},{d("q108")},{d("qn108")}}, {{"clk_delay", 0x1.b7cdfd9d7bdbap-29}, {"set_delay", 0x1.54295227cdcbep-28}, {"reset_delay", 0x1.70561e00b154cp-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.d34add7753996p-30}, {"fall_delay", 0x1.5b088a1e43bb5p-28}}),
            model("a109", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_sr", true)},{d("d_sr")},{d("q109")},{d("qn109")}}, {{"clk_delay", 0x1.4bea423340463p-28}, {"set_delay", 0x1.05224e95818a7p-29}, {"reset_delay", 0x1.6ce68205765d1p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.e1094d643f784p-30}, {"fall_delay", 0x1.6ef6460299be7p-29}}),
            model("a110", "d_jkff", {{d("d_jj", true)},{d("d_kk")},{d("d_clk", true)},{d("d_set")},{},{d("q110")},{d("qn110")}}, {{"clk_delay", 0x1.5fd7fe1796495p-28}, {"set_delay", 0x1.4f59de2e7b3dep-28}, {"reset_delay", 0x1.240eca6a943fep-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.ec080d54fc2a8p-29}, {"fall_delay", 0x1.261e8e67b7a15p-28}}),
            model("a111", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q111")},{d("qn111")}}, {{"clk_delay", 0x1.348cea53af4b5p-28}, {"set_delay", 0x1.42fb463fa6f55p-29}, {"reset_delay", 0x1.7315cdfce0815p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.cdcb7d7ef5404p-29}, {"fall_delay", 0x1.8393ede5fb8ccp-28}}),
            model("a112", "d_jkff", {{d("d_jj")},{d("d_kk", true)},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q112")},{d("qn112")}}, {{"clk_delay", 0x1.ed67e55313c0dp-29}, {"set_delay", 0x1.ba8dad99ab083p-30}, {"reset_delay", 0x1.53796628c200cp-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d08b2d7b246cdp-30}, {"fall_delay", 0x1.10210e863e3cbp-28}}),
            model("a113", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk", true)},{d("d_set", true)},{d("d_rst", true)},{d("q113")},{d("qn113")}}, {{"clk_delay", 0x1.52c97a29b6359p-28}, {"set_delay", 0x1.b0eec5a705ec3p-29}, {"reset_delay", 0x1.818429e8d82b5p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.6d966e0482283p-30}, {"fall_delay", 0x1.75d57df90fadep-30}}),
            model("a114", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q114")},{d("qn114")}}, {{"clk_delay", 0x1.8ff285d4cfd55p-28}, {"set_delay", 0x1.5798ee2308c3ap-28}, {"reset_delay", 0x1.d8ca3d6fb1f28p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.1230d283619e2p-28}, {"fall_delay", 0x1.89c339dd65b11p-28}}),
            model("a115", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{},{d("d_rst")},{},{d("qn115")}}, {{"clk_delay", 0x1.8393ede5fb8ccp-30}, {"set_delay", 0x1.ab6f65aea7931p-29}, {"reset_delay", 0x1.920249d1f336cp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.3b6c224a253acp-28}, {"fall_delay", 0x1.03c2769769f42p-29}}),
            model("a116", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{},{d("d_rst")},{d("q116")},{d("qn116")}}, {{"clk_delay", 0x1.fb26553fff9fbp-29}, {"set_delay", 0x1.0d615e8a0f102p-29}, {"reset_delay", 0x1.09f1c28ed4187p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.5a589e1f37f03p-30}, {"fall_delay", 0x1.403b964377c8cp-28}}),
            model("a117", "d_jkff", {{d("d_jj", true)},{d("d_kk")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q117")},{d("qn117")}}, {{"clk_delay", 0x1.5a589e1f37f03p-29}, {"set_delay", 0x1.af8eeda8ee55fp-29}, {"reset_delay", 0x1.773555f727443p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.3e2bd24654675p-28}, {"fall_delay", 0x1.0cb1728b03450p-28}}),
            model("a118", "d_jkff", {{d("d_jj")},{d("d_kk")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q118")},{d("qn118")}}, {{"clk_delay", 0x1.1f3f567141b1ep-28}, {"set_delay", 0x1.70561e00b154cp-29}, {"reset_delay", 0x1.4d4a1a3157dc7p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.7b54ddf16e071p-28}, {"fall_delay", 0x1.f9c67d41e8096p-29}}),
            model("a119", "d_jkff", {{d("d_jj")},{d("d_kk", true)},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q119")},{d("qn119")}}, {{"clk_delay", 0x1.5e7826197eb30p-28}, {"set_delay", 0x1.58f8c6212059ep-28}, {"reset_delay", 0x1.209f2e6f59482p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.1f3f567141b1ep-29}, {"fall_delay", 0x1.dce9c569f8b56p-29}}),
            model("a120", "d_dlatch", {{d("d_dat", true)},{d("d_en", true)},{d("d_set")},{d("d_rst")},{d("q120")},{d("qn120")}}, {{"data_delay", 0x1.9571e5cd2e2e8p-28}, {"enable_delay", 0x1.1c7fa67512854p-29}, {"set_delay", 0x1.eec7bd512b572p-30}, {"reset_delay", 0x1.3a0c4a4c0da47p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.5169a22b9e9f5p-28}, {"fall_delay", 0x1.3abc364b196f9p-28}}),
            model("a121", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set")},{d("d_rst", true)},{d("q121")},{}}, {{"data_delay", 0x1.2cfdc65e2d90bp-29}, {"enable_delay", 0x1.6ce68205765d1p-28}, {"set_delay", 0x1.823415e7e3f68p-29}, {"reset_delay", 0x1.0aa1ae8ddfe39p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.6297ae13c575ep-30}, {"fall_delay", 0x1.2c4dda5f21c59p-28}}),
            model("a122", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q122")},{d("qn122")}}, {{"data_delay", 0x1.235ede6b8874bp-29}, {"enable_delay", 0x1.2f0d8a5b50f22p-28}, {"set_delay", 0x1.6b86aa075ec6cp-28}, {"reset_delay", 0x1.d34add7753996p-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.f1876d4d5a83bp-30}, {"fall_delay", 0x1.5a589e1f37f03p-29}}),
            model("a123", "d_dlatch", {{d("d_dat", true)},{d("d_en", true)},{d("d_set")},{d("d_rst")},{d("q123")},{d("qn123")}}, {{"data_delay", 0x1.823415e7e3f68p-28}, {"enable_delay", 0x1.4c9a2e324c115p-28}, {"set_delay", 0x1.a1d07dbc02771p-29}, {"reset_delay", 0x1.f9c67d41e8096p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.18601e7acbc27p-30}, {"fall_delay", 0x1.e3c8fd606ea4dp-30}}),
            model("a124", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set", true)},{d("d_rst", true)},{d("q124")},{d("qn124")}}, {{"data_delay", 0x1.2fbd765a5cbd5p-29}, {"enable_delay", 0x1.de499d68104bbp-29}, {"set_delay", 0x1.311d4e5874539p-29}, {"reset_delay", 0x1.920249d1f336cp-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.c58c6d8a67ba8p-29}, {"fall_delay", 0x1.0941d68fc84d4p-28}}),
            model("a125", "d_dlatch", {{d("d_dat", true)},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q125")},{d("qn125")}}, {{"data_delay", 0x1.91525dd2e76bap-30}, {"enable_delay", 0x1.64a77210e8d75p-28}, {"set_delay", 0x1.db89ed6be11f1p-30}, {"reset_delay", 0x1.54d93e26d9970p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.0d615e8a0f102p-29}, {"fall_delay", 0x1.12e0be826d694p-29}}),
            model("a126", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_set")},{d("d_rst", true)},{d("q126")},{d("qn126")}}, {{"data_delay", 0x1.dce9c569f8b56p-29}, {"enable_delay", 0x1.261e8e67b7a15p-29}, {"set_delay", 0x1.c58c6d8a67ba8p-30}, {"reset_delay", 0x1.65575e0ff4a27p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.24beb669a00b0p-29}, {"fall_delay", 0x1.37fc864eea430p-29}}),
            model("a127", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_sr")},{d("d_sr")},{d("q127")},{d("qn127")}}, {{"data_delay", 0x1.1440968084ff9p-28}, {"enable_delay", 0x1.2c4dda5f21c59p-28}, {"set_delay", 0x1.e1094d643f784p-29}, {"reset_delay", 0x1.9ba131c49852cp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.0102c69b3ac79p-29}, {"fall_delay", 0x1.40eb82428393ep-28}}),
            model("a128", "d_dlatch", {{d("d_dat")},{d("d_en")},{d("d_sr")},{d("d_sr")},{d("q128")},{}}, {{"data_delay", 0x1.cdcb7d7ef5404p-29}, {"enable_delay", 0x1.9f10cdbfd34a8p-30}, {"set_delay", 0x1.ec080d54fc2a8p-29}, {"reset_delay", 0x1.89c339dd65b11p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.b50e4da14caf1p-30}, {"fall_delay", 0x1.91525dd2e76bap-28}}),
            model("a129", "d_dlatch", {{d("d_dat")},{d("d_en", true)},{d("d_sr")},{d("d_sr")},{d("q129")},{}}, {{"data_delay", 0x1.5fd7fe1796495p-28}, {"enable_delay", 0x1.794519f44aa5ap-28}, {"set_delay", 0x1.f706cd45b8dcdp-29}, {"reset_delay", 0x1.8e92add6b83f1p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.16505a7da8610p-28}, {"fall_delay", 0x1.6976e60a3b655p-29}}),
            model("a130", "d_srlatch", {{d("d_ss", true)},{d("d_rr")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q130")},{d("qn130")}}, {{"sr_delay", 0x1.80d43de9cc603p-30}, {"enable_delay", 0x1.c42c958c50243p-29}, {"set_delay", 0x1.53796628c200cp-29}, {"reset_delay", 0x1.0c01868bf779dp-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.209f2e6f59482p-28}, {"fall_delay", 0x1.07e1fe91b0b70p-29}}),
            model("a131", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{},{},{d("q131")},{d("qn131")}}, {{"sr_delay", 0x1.445b1e3dbe8b9p-29}, {"enable_delay", 0x1.8b2311db7d475p-28}, {"set_delay", 0x1.710609ffbd1fep-28}, {"reset_delay", 0x1.2aee02610a2f5p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.a33055ba1a0d6p-29}, {"fall_delay", 0x1.6d966e0482283p-28}}),
            model("a132", "d_srlatch", {{d("d_ss")},{d("d_rr", true)},{d("d_en")},{d("d_set")},{d("d_rst", true)},{d("q132")},{}}, {{"sr_delay", 0x1.56391624f12d5p-29}, {"enable_delay", 0x1.fc862d3e1735fp-30}, {"set_delay", 0x1.9621d1cc39f9ap-28}, {"reset_delay", 0x1.6976e60a3b655p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.6ef6460299be7p-29}, {"fall_delay", 0x1.98e181c869263p-28}}),
            model("a133", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q133")},{d("qn133")}}, {{"sr_delay", 0x1.ae2f15aad6bfap-29}, {"enable_delay", 0x1.5bb8761d4f867p-29}, {"set_delay", 0x1.2b9dee6015fa7p-30}, {"reset_delay", 0x1.6e465a038df35p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.75d57df90fadep-30}, {"fall_delay", 0x1.4c9a2e324c115p-29}}),
            model("a134", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q134")},{d("qn134")}}, {{"sr_delay", 0x1.b24e9da51d828p-30}, {"enable_delay", 0x1.d08b2d7b246cdp-30}, {"set_delay", 0x1.9f10cdbfd34a8p-29}, {"reset_delay", 0x1.7e148ded9d33ap-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.cc6ba580dda9fp-29}, {"fall_delay", 0x1.01b2b29a4692bp-28}}),
            model("a135", "d_srlatch", {{d("d_ss", true)},{d("d_rr")},{d("d_en")},{},{d("d_rst")},{d("q135")},{d("qn135")}}, {{"sr_delay", 0x1.1b1fce76faef0p-30}, {"enable_delay", 0x1.f866a543d0732p-29}, {"set_delay", 0x1.256ea268abd62p-28}, {"reset_delay", 0x1.4f59de2e7b3dep-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.78952df53eda7p-30}, {"fall_delay", 0x1.3abc364b196f9p-29}}),
            model("a136", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_set")},{d("d_rst")},{d("q136")},{d("qn136")}}, {{"sr_delay", 0x1.09f1c28ed4187p-28}, {"enable_delay", 0x1.96d1bdcb45c4cp-29}, {"set_delay", 0x1.311d4e5874539p-28}, {"reset_delay", 0x1.24beb669a00b0p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.79f505f35670cp-29}, {"fall_delay", 0x1.3e2bd24654675p-28}}),
            model("a137", "d_srlatch", {{d("d_ss", true)},{d("d_rr")},{d("d_en")},{d("d_sr")},{d("d_sr")},{d("q137")},{}}, {{"sr_delay", 0x1.5a589e1f37f03p-28}, {"enable_delay", 0x1.b50e4da14caf1p-29}, {"set_delay", 0x1.773555f727443p-28}, {"reset_delay", 0x1.33dcfe54a3802p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.5fd7fe1796495p-30}, {"fall_delay", 0x1.1e8f6a7235e6bp-28}}),
            model("a138", "d_srlatch", {{d("d_ss")},{d("d_rr", true)},{d("d_en", true)},{d("d_sr")},{d("d_sr")},{d("q138")},{d("qn138")}}, {{"sr_delay", 0x1.311d4e5874539p-28}, {"enable_delay", 0x1.311d4e5874539p-29}, {"set_delay", 0x1.f706cd45b8dcdp-29}, {"reset_delay", 0x1.9a4159c680bc8p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.1390aa8179347p-28}, {"fall_delay", 0x1.5169a22b9e9f5p-28}}),
            model("a139", "d_srlatch", {{d("d_ss")},{d("d_rr", true)},{d("d_en")},{d("d_sr", true)},{d("d_sr", true)},{d("q139")},{d("qn139")}}, {{"sr_delay", 0x1.68c6fa0b2f9a3p-28}, {"enable_delay", 0x1.03128a985e290p-28}, {"set_delay", 0x1.52c97a29b6359p-28}, {"reset_delay", 0x1.7c04c9f079d23p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.261e8e67b7a15p-30}, {"fall_delay", 0x1.353cd652bb167p-29}}),
            model("a140", "d_dlatch", {{d("d_dp")},{d("d_hi")},{d("d_sp")},{d("d_rq")},{d("q140")},{d("qn140")}}, {{"data_delay", 0x1.78952df53eda7p-30}, {"enable_delay", 0x1.24beb669a00b0p-29}, {"set_delay", 0x1.94120dcf16983p-29}, {"reset_delay", 0x1.7f7465ebb4c9ep-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.1f3f567141b1ep-29}, {"fall_delay", 0x1.db89ed6be11f1p-29}}),
            model("a141", "d_dlatch", {{d("d_dp")},{d("d_hi")},{d("d_sp")},{d("d_rq")},{d("q141")},{d("qn141")}}, {{"data_delay", 0x1.ae2f15aad6bfap-29}, {"enable_delay", 0x1.8bd2fdda89128p-28}, {"set_delay", 0x1.2cfdc65e2d90bp-28}, {"reset_delay", 0x1.a4902db831a3ap-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.8bd2fdda89128p-30}, {"fall_delay", 0x1.403b964377c8cp-29}}),
            model("a142", "d_dff", {{d("d_dat", true)},{d("d_clk")},{d("d_hi")},{d("d_rb")},{d("q142")},{d("qn142")}}, {{"clk_delay", 0x1.54d93e26d9970p-29}, {"set_delay", 0x1.03c2769769f42p-29}, {"reset_delay", 0x1.3edbbe4560327p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.e688ad5c9dd16p-30}, {"fall_delay", 0x1.1180e68455d30p-28}}),
            model("a143", "d_dff", {{d("d_dat")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q143")},{d("qn143")}}, {{"clk_delay", 0x1.3c1c0e493105ep-28}, {"set_delay", 0x1.0d615e8a0f102p-29}, {"reset_delay", 0x1.1230d283619e2p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.0ec1368826a67p-28}, {"fall_delay", 0x1.94c1f9ce22635p-28}}),
            model("a144", "d_jkff", {{d("d_jj")},{d("d_kk", true)},{d("d_clk", true)},{d("d_hi")},{d("d_rb")},{d("q144")},{d("qn144")}}, {{"clk_delay", 0x1.38ac724df60e2p-28}, {"set_delay", 0x1.59a8b2202c250p-28}, {"reset_delay", 0x1.56391624f12d5p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.5fd7fe1796495p-28}, {"fall_delay", 0x1.84f3c5e413231p-28}}),
            model("a145", "d_jkff", {{d("d_jj")},{d("d_kk", true)},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q145")},{d("qn145")}}, {{"clk_delay", 0x1.37fc864eea430p-29}, {"set_delay", 0x1.98e181c869263p-28}, {"reset_delay", 0x1.99916dc774f15p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.e1094d643f784p-29}, {"fall_delay", 0x1.bead3593f1cb1p-29}}),
            model("a146", "d_dlatch", {{d("d_dat", true)},{d("d_lo")},{d("d_hi")},{d("d_rb")},{d("q146")},{d("qn146")}}, {{"data_delay", 0x1.7e148ded9d33ap-29}, {"enable_delay", 0x1.8bd2fdda89128p-30}, {"set_delay", 0x1.d76a65719a5c4p-29}, {"reset_delay", 0x1.af8eeda8ee55fp-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.15a06e7e9c95ep-28}, {"fall_delay", 0x1.fb26553fff9fbp-29}}),
            model("a147", "d_dlatch", {{d("d_dat")},{d("d_lo")},{d("d_rb")},{d("d_hi")},{d("q147")},{d("qn147")}}, {{"data_delay", 0x1.5e7826197eb30p-28}, {"enable_delay", 0x1.18601e7acbc27p-28}, {"set_delay", 0x1.55892a25e5623p-28}, {"reset_delay", 0x1.9af145c58c87ap-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.5bb8761d4f867p-28}, {"fall_delay", 0x1.19bff678e358bp-28}}),
            model("a148", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_hi")},{d("d_rb")},{d("q148")},{d("qn148")}}, {{"sr_delay", 0x1.7aa4f1f2623bep-28}, {"enable_delay", 0x1.261e8e67b7a15p-30}, {"set_delay", 0x1.85a3b1e31eee3p-28}, {"reset_delay", 0x1.d76a65719a5c4p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.e3c8fd606ea4dp-29}, {"fall_delay", 0x1.2a3e1661fe642p-29}}),
            model("a149", "d_srlatch", {{d("d_ss")},{d("d_rr")},{d("d_en")},{d("d_rb")},{d("d_hi")},{d("q149")},{d("qn149")}}, {{"sr_delay", 0x1.1ddf7e732a1b9p-30}, {"enable_delay", 0x1.7475a5faf817ap-29}, {"set_delay", 0x1.eec7bd512b572p-30}, {"reset_delay", 0x1.99916dc774f15p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.91525dd2e76bap-30}, {"fall_delay", 0x1.3c1c0e493105ep-28}})}});
}
// END seq_unknown

// BEGIN tff_srff_unknown
// d_tff and d_srff with three-level stimulus: unknown-valued toggle, S, R, clock, set and reset, tied set and reset, the unknown-output cases
TEST(EventModelsSeq, Models_tff_srff_unknown) {
    replay({"mixed_signal/models/goldens/tff_srff_unknown.trace.jsonl.gz",
            {
            adc("ab_clk", "clk", "d_clk"),
            adc("ab_tt", "tt", "d_tt"),
            adc("ab_ss", "ss", "d_ss"),
            adc("ab_rr", "rr", "d_rr"),
            adc("ab_set", "set", "d_set"),
            adc("ab_rst", "rst", "d_rst"),
            adc("ab_sr", "sr", "d_sr"),
            adc("ab_hi", "hi", "d_hi"),
            adc("ab_rb", "rb", "d_rb"),
            model("a100", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q100")},{d("qn100")}}, {{"clk_delay", 0x1.e3c8fd606ea4dp-30}, {"set_delay", 0x1.07321292a4ebdp-28}, {"reset_delay", 0x1.66b7360e0c38cp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.50b9b62c92d43p-28}, {"fall_delay", 0x1.1a6fe277ef23ep-28}}),
            model("a101", "d_tff", {{d("d_tt")},{d("d_clk", true)},{d("d_set")},{},{d("q101")},{d("qn101")}}, {{"clk_delay", 0x1.8c82e9d994ddap-28}, {"set_delay", 0x1.8de2c1d7ac73ep-28}, {"reset_delay", 0x1.24beb669a00b0p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.7315cdfce0815p-30}, {"fall_delay", 0x1.0c01868bf779dp-28}}),
            model("a102", "d_tff", {{d("d_tt", true)},{d("d_clk")},{d("d_set")},{d("d_rst", true)},{d("q102")},{d("qn102")}}, {{"clk_delay", 0x1.e688ad5c9dd16p-30}, {"set_delay", 0x1.2a3e1661fe642p-28}, {"reset_delay", 0x1.3c1c0e493105ep-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.a070a5bdeae0cp-29}, {"fall_delay", 0x1.a8afb5b278668p-29}}),
            model("a103", "d_tff", {{d("d_tt", true)},{d("d_clk", true)},{},{d("d_rst")},{d("q103")},{d("qn103")}}, {{"clk_delay", 0x1.3b6c224a253acp-28}, {"set_delay", 0x1.9af145c58c87ap-29}, {"reset_delay", 0x1.466ae23ae1ed0p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.03c2769769f42p-29}, {"fall_delay", 0x1.56391624f12d5p-29}}),
            model("a104", "d_tff", {{d("d_tt", true)},{d("d_clk")},{},{d("d_rst")},{d("q104")},{d("qn104")}}, {{"clk_delay", 0x1.1a6fe277ef23ep-28}, {"set_delay", 0x1.a1d07dbc02771p-30}, {"reset_delay", 0x1.89134dde59e5ep-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.ba8dad99ab083p-29}, {"fall_delay", 0x1.19100a79d78d9p-28}}),
            model("a105", "d_tff", {{d("d_tt", true)},{d("d_clk")},{},{d("d_rst", true)},{d("q105")},{d("qn105")}}, {{"clk_delay", 0x1.0e114a891adb4p-28}, {"set_delay", 0x1.445b1e3dbe8b9p-28}, {"reset_delay", 0x1.e3c8fd606ea4dp-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.99916dc774f15p-29}, {"fall_delay", 0x1.7e148ded9d33ap-28}}),
            model("a106", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set", true)},{d("d_rst")},{d("q106")},{d("qn106")}}, {{"clk_delay", 0x1.5a589e1f37f03p-28}, {"set_delay", 0x1.9781a9ca518ffp-28}, {"reset_delay", 0x1.05d23a948d559p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.28de3e63e6cdep-28}, {"fall_delay", 0x1.ff45dd3a46629p-29}}),
            model("a107", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set", true)},{d("d_rst")},{d("q107")},{d("qn107")}}, {{"clk_delay", 0x1.ab6f65aea7931p-29}, {"set_delay", 0x1.445b1e3dbe8b9p-29}, {"reset_delay", 0x1.99916dc774f15p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.6297ae13c575ep-28}, {"fall_delay", 0x1.c58c6d8a67ba8p-30}}),
            model("a108", "d_tff", {{d("d_tt")},{d("d_clk", true)},{d("d_set")},{},{d("q108")},{d("qn108")}}, {{"clk_delay", 0x1.2dadb25d395bep-28}, {"set_delay", 0x1.4c9a2e324c115p-30}, {"reset_delay", 0x1.ab6f65aea7931p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.b92dd59b9371fp-29}, {"fall_delay", 0x1.8d32d5d8a0a8cp-28}}),
            model("a109", "d_tff", {{d("d_tt")},{d("d_clk", true)},{d("d_set", true)},{d("d_rst")},{d("q109")},{d("qn109")}}, {{"clk_delay", 0x1.4f59de2e7b3dep-30}, {"set_delay", 0x1.16505a7da8610p-28}, {"reset_delay", 0x1.773555f727443p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.6a26d20947307p-28}, {"fall_delay", 0x1.870389e136848p-28}}),
            model("a110", "d_tff", {{d("d_tt", true)},{d("d_clk")},{d("d_sr")},{d("d_sr")},{},{d("qn110")}}, {{"clk_delay", 0x1.e9485d58ccfdfp-29}, {"set_delay", 0x1.0941d68fc84d4p-28}, {"reset_delay", 0x1.58f8c6212059ep-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.419b6e418f5f0p-29}, {"fall_delay", 0x1.7b54ddf16e071p-29}}),
            model("a111", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sr")},{d("d_sr", true)},{d("q111")},{d("qn111")}}, {{"clk_delay", 0x1.63f78611dd0c3p-29}, {"set_delay", 0x1.e1094d643f784p-30}, {"reset_delay", 0x1.0f71228732719p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.68c6fa0b2f9a3p-28}, {"fall_delay", 0x1.487aa638054e7p-29}}),
            model("a112", "d_tff", {{d("d_tt")},{d("d_clk", true)},{d("d_sr")},{d("d_sr")},{d("q112")},{d("qn112")}}, {{"clk_delay", 0x1.09f1c28ed4187p-28}, {"set_delay", 0x1.261e8e67b7a15p-30}, {"reset_delay", 0x1.7aa4f1f2623bep-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.70561e00b154cp-29}, {"fall_delay", 0x1.86539de22ab95p-29}}),
            model("a113", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q113")},{d("qn113")}}, {{"clk_delay", 0x1.e1094d643f784p-29}, {"set_delay", 0x1.5b088a1e43bb5p-28}, {"reset_delay", 0x1.18601e7acbc27p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.eec7bd512b572p-30}, {"fall_delay", 0x1.6976e60a3b655p-29}}),
            model("a114", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{},{},{d("qn114")}}, {{"clk_delay", 0x1.7475a5faf817ap-29}, {"set_delay", 0x1.3c1c0e493105ep-29}, {"reset_delay", 0x1.86539de22ab95p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.38ac724df60e2p-28}, {"fall_delay", 0x1.4c9a2e324c115p-28}}),
            model("a115", "d_srff", {{d("d_ss", true)},{d("d_rr", true)},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q115")},{d("qn115")}}, {{"clk_delay", 0x1.419b6e418f5f0p-29}, {"set_delay", 0x1.86539de22ab95p-30}, {"reset_delay", 0x1.4b3a5634347b0p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.3e2bd24654675p-28}, {"fall_delay", 0x1.3d7be647489c2p-29}}),
            model("a116", "d_srff", {{d("d_ss")},{d("d_rr", true)},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q116")},{d("qn116")}}, {{"clk_delay", 0x1.82e401e6efc1ap-28}, {"set_delay", 0x1.6c3696066a91ep-28}, {"reset_delay", 0x1.cb0bcd82c613ap-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.b92dd59b9371fp-29}, {"fall_delay", 0x1.8393ede5fb8ccp-29}}),
            model("a117", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk", true)},{d("d_set", true)},{d("d_rst")},{d("q117")},{}}, {{"clk_delay", 0x1.0ec1368826a67p-28}, {"set_delay", 0x1.936221d00acd1p-28}, {"reset_delay", 0x1.e528d55e863b1p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.3ccbfa483cd10p-28}, {"fall_delay", 0x1.c42c958c50243p-29}}),
            model("a118", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q118")},{d("qn118")}}, {{"clk_delay", 0x1.794519f44aa5ap-28}, {"set_delay", 0x1.49da7e361ce4cp-30}, {"reset_delay", 0x1.277e6665cf379p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.75d57df90fadep-28}, {"fall_delay", 0x1.f1876d4d5a83bp-29}}),
            model("a119", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk", true)},{d("d_set")},{d("d_rst")},{d("q119")},{d("qn119")}}, {{"clk_delay", 0x1.068226939920bp-29}, {"set_delay", 0x1.2fbd765a5cbd5p-28}, {"reset_delay", 0x1.54d93e26d9970p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.84f3c5e413231p-28}, {"fall_delay", 0x1.ae2f15aad6bfap-29}}),
            model("a120", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set", true)},{},{},{d("qn120")}}, {{"clk_delay", 0x1.22aef26c7ca99p-28}, {"set_delay", 0x1.10210e863e3cbp-29}, {"reset_delay", 0x1.eaa83556e4944p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.dce9c569f8b56p-29}, {"fall_delay", 0x1.66074a0f006dap-28}}),
            model("a121", "d_srff", {{d("d_ss")},{d("d_rr", true)},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q121")},{d("qn121")}}, {{"clk_delay", 0x1.5e7826197eb30p-28}, {"set_delay", 0x1.58f8c6212059ep-29}, {"reset_delay", 0x1.4b3a5634347b0p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.99916dc774f15p-29}, {"fall_delay", 0x1.fc862d3e1735fp-29}}),
            model("a122", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk")},{d("d_set", true)},{d("d_rst")},{d("q122")},{d("qn122")}}, {{"clk_delay", 0x1.983195c95d5b1p-28}, {"set_delay", 0x1.d8ca3d6fb1f28p-30}, {"reset_delay", 0x1.6ce68205765d1p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.5d184e1b671ccp-30}, {"fall_delay", 0x1.accf3dacbf296p-30}}),
            model("a123", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn123")}}, {{"clk_delay", 0x1.52c97a29b6359p-28}, {"set_delay", 0x1.6fa63201a589ap-28}, {"reset_delay", 0x1.18601e7acbc27p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.8393ede5fb8ccp-30}, {"fall_delay", 0x1.b7cdfd9d7bdbap-30}}),
            model("a124", "d_srff", {{d("d_ss")},{d("d_rr", true)},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q124")},{d("qn124")}}, {{"clk_delay", 0x1.353cd652bb167p-28}, {"set_delay", 0x1.068226939920bp-29}, {"reset_delay", 0x1.4bea423340463p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.e3c8fd606ea4dp-29}, {"fall_delay", 0x1.09f1c28ed4187p-28}}),
            model("a125", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q125")},{d("qn125")}}, {{"clk_delay", 0x1.a1d07dbc02771p-29}, {"set_delay", 0x1.28de3e63e6cdep-29}, {"reset_delay", 0x1.4c9a2e324c115p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.2e5d9e5c45270p-29}, {"fall_delay", 0x1.235ede6b8874bp-29}}),
            model("a126", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk", true)},{d("d_sr")},{d("d_sr")},{d("q126")},{d("qn126")}}, {{"clk_delay", 0x1.369cae50d2accp-28}, {"set_delay", 0x1.5d184e1b671ccp-29}, {"reset_delay", 0x1.dfa9756627e1fp-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.2cfdc65e2d90bp-28}, {"fall_delay", 0x1.3edbbe4560327p-30}}),
            model("a127", "d_srff", {{d("d_ss")},{d("d_rr", true)},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q127")},{d("qn127")}}, {{"clk_delay", 0x1.5b088a1e43bb5p-28}, {"set_delay", 0x1.282e5264db02bp-28}, {"reset_delay", 0x1.b0eec5a705ec3p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.66074a0f006dap-28}, {"fall_delay", 0x1.471ace39edb83p-28}}),
            model("a128", "d_tff", {{d("d_tt")},{d("d_clk", true)},{d("d_hi")},{d("d_rb")},{d("q128")},{d("qn128")}}, {{"clk_delay", 0x1.209f2e6f59482p-29}, {"set_delay", 0x1.14f0827f90cabp-28}, {"reset_delay", 0x1.21ff066d70de7p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.936221d00acd1p-28}, {"fall_delay", 0x1.82e401e6efc1ap-28}}),
            model("a129", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q129")},{d("qn129")}}, {{"clk_delay", 0x1.5d184e1b671ccp-30}, {"set_delay", 0x1.1180e68455d30p-28}, {"reset_delay", 0x1.eaa83556e4944p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.f4471d4989b04p-30}, {"fall_delay", 0x1.52198e2aaa6a7p-29}}),
            model("a130", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk", true)},{d("d_hi")},{d("d_rb")},{d("q130")},{d("qn130")}}, {{"clk_delay", 0x1.2b9dee6015fa7p-28}, {"set_delay", 0x1.ab6f65aea7931p-29}, {"reset_delay", 0x1.3abc364b196f9p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.311d4e5874539p-30}, {"fall_delay", 0x1.5fd7fe1796495p-30}}),
            model("a131", "d_srff", {{d("d_ss", true)},{d("d_rr")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q131")},{d("qn131")}}, {{"clk_delay", 0x1.1700467cb42c2p-28}, {"set_delay", 0x1.05224e95818a7p-28}, {"reset_delay", 0x1.cb0bcd82c613ap-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.403b964377c8cp-29}, {"fall_delay", 0x1.0cb1728b03450p-28}})}});
}
// END tff_srff_unknown

// BEGIN tff_srff_directed
// d_tff and d_srff under the scripted set, reset, clock and data sequence (generate_coverage_decks.py TSR_SCRIPT)
TEST(EventModelsSeq, Models_tff_srff_directed) {
    replay({"mixed_signal/models/goldens/tff_srff_directed.trace.jsonl.gz",
            {
            adc("ab_clk", "clk", "d_clk"),
            adc("ab_tt", "tt", "d_tt"),
            adc("ab_ss", "ss", "d_ss"),
            adc("ab_rr", "rr", "d_rr"),
            adc("ab_set", "set", "d_set"),
            adc("ab_rst", "rst", "d_rst"),
            adc("ab_sr", "sr", "d_sr"),
            adc("ab_hi", "hi", "d_hi"),
            adc("ab_rb", "rb", "d_rb"),
            adc("ab_sset", "sset", "d_sset"),
            adc("ab_srst", "srst", "d_srst"),
            model("a100", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q100")},{d("qn100")}}, {{"clk_delay", 0x1.80d43de9cc603p-30}, {"set_delay", 0x1.e688ad5c9dd16p-29}, {"reset_delay", 0x1.c42c958c50243p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.e688ad5c9dd16p-30}, {"fall_delay", 0x1.56391624f12d5p-29}}),
            model("a101", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn101")}}, {{"clk_delay", 0x1.42fb463fa6f55p-29}, {"set_delay", 0x1.9571e5cd2e2e8p-29}, {"reset_delay", 0x1.cf2b557d0cd68p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.5fd7fe1796495p-30}, {"fall_delay", 0x1.2b9dee6015fa7p-30}}),
            model("a102", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q102")},{}}, {{"clk_delay", 0x1.e2692562570e8p-29}, {"set_delay", 0x1.3c1c0e493105ep-29}, {"reset_delay", 0x1.c42c958c50243p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.15a06e7e9c95ep-30}, {"fall_delay", 0x1.419b6e418f5f0p-29}}),
            model("a103", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q103")},{d("qn103")}}, {{"clk_delay", 0x1.b24e9da51d828p-29}, {"set_delay", 0x1.d08b2d7b246cdp-30}, {"reset_delay", 0x1.07e1fe91b0b70p-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.fc862d3e1735fp-29}, {"fall_delay", 0x1.2b9dee6015fa7p-30}}),
            model("a104", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn104")}}, {{"clk_delay", 0x1.28de3e63e6cdep-30}, {"set_delay", 0x1.68170e0c23cf0p-29}, {"reset_delay", 0x1.068226939920bp-28}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.261e8e67b7a15p-29}, {"fall_delay", 0x1.c58c6d8a67ba8p-30}}),
            model("a105", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q105")},{}}, {{"clk_delay", 0x1.37fc864eea430p-29}, {"set_delay", 0x1.2b9dee6015fa7p-30}, {"reset_delay", 0x1.cb0bcd82c613ap-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.3d7be647489c2p-29}, {"fall_delay", 0x1.56391624f12d5p-29}}),
            model("a106", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q106")},{d("qn106")}}, {{"clk_delay", 0x1.d34add7753996p-30}, {"set_delay", 0x1.d08b2d7b246cdp-30}, {"reset_delay", 0x1.c84c1d8696e71p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.471ace39edb83p-29}, {"fall_delay", 0x1.0102c69b3ac79p-29}}),
            model("a107", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn107")}}, {{"clk_delay", 0x1.235ede6b8874bp-30}, {"set_delay", 0x1.e2692562570e8p-29}, {"reset_delay", 0x1.6ef6460299be7p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.92b235d0ff01fp-29}, {"fall_delay", 0x1.accf3dacbf296p-30}}),
            model("a108", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q108")},{}}, {{"clk_delay", 0x1.1180e68455d30p-28}, {"set_delay", 0x1.ec080d54fc2a8p-29}, {"reset_delay", 0x1.75d57df90fadep-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.12e0be826d694p-29}, {"fall_delay", 0x1.b24e9da51d828p-29}}),
            model("a109", "d_tff", {{d("d_tt")},{d("d_clk")},{},{},{d("q109")},{d("qn109")}}, {{"clk_delay", 0x1.ae2f15aad6bfap-29}, {"set_delay", 0x1.05d23a948d559p-28}, {"reset_delay", 0x1.37fc864eea430p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.dfa9756627e1fp-29}, {"fall_delay", 0x1.9db0f5c1bbb43p-29}}),
            model("a110", "d_tff", {{d("d_tt")},{d("d_clk")},{},{},{},{d("qn110")}}, {{"clk_delay", 0x1.068226939920bp-29}, {"set_delay", 0x1.7b54ddf16e071p-29}, {"reset_delay", 0x1.f5a6f547a1468p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.e688ad5c9dd16p-29}, {"fall_delay", 0x1.5a589e1f37f03p-29}}),
            model("a111", "d_tff", {{d("d_tt")},{d("d_clk")},{},{},{d("q111")},{}}, {{"clk_delay", 0x1.7cb4b5ef859d5p-29}, {"set_delay", 0x1.2e5d9e5c45270p-30}, {"reset_delay", 0x1.db89ed6be11f1p-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.d1eb05793c031p-29}, {"fall_delay", 0x1.33dcfe54a3802p-29}}),
            model("a112", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{d("q112")},{d("qn112")}}, {{"clk_delay", 0x1.a1d07dbc02771p-30}, {"set_delay", 0x1.6c3696066a91ep-29}, {"reset_delay", 0x1.ab6f65aea7931p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.9f10cdbfd34a8p-29}, {"fall_delay", 0x1.235ede6b8874bp-29}}),
            model("a113", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{},{d("qn113")}}, {{"clk_delay", 0x1.3edbbe4560327p-29}, {"set_delay", 0x1.5bb8761d4f867p-29}, {"reset_delay", 0x1.cb0bcd82c613ap-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.5fd7fe1796495p-29}, {"fall_delay", 0x1.2b9dee6015fa7p-29}}),
            model("a114", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{d("q114")},{}}, {{"clk_delay", 0x1.53796628c200cp-29}, {"set_delay", 0x1.2b9dee6015fa7p-30}, {"reset_delay", 0x1.369cae50d2accp-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.ab6f65aea7931p-29}, {"fall_delay", 0x1.0f71228732719p-28}}),
            model("a115", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q115")},{d("qn115")}}, {{"clk_delay", 0x1.7e148ded9d33ap-29}, {"set_delay", 0x1.2b9dee6015fa7p-29}, {"reset_delay", 0x1.9f10cdbfd34a8p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.58f8c6212059ep-29}, {"fall_delay", 0x1.0f71228732719p-28}}),
            model("a116", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{},{d("qn116")}}, {{"clk_delay", 0x1.c6ec45887f50dp-29}, {"set_delay", 0x1.68170e0c23cf0p-29}, {"reset_delay", 0x1.ec080d54fc2a8p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.d34add7753996p-30}, {"fall_delay", 0x1.5d184e1b671ccp-29}}),
            model("a117", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q117")},{}}, {{"clk_delay", 0x1.0941d68fc84d4p-28}, {"set_delay", 0x1.773555f727443p-29}, {"reset_delay", 0x1.471ace39edb83p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.f1876d4d5a83bp-30}, {"fall_delay", 0x1.6ad6be0852fbap-29}}),
            model("a118", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{d("q118")},{d("qn118")}}, {{"clk_delay", 0x1.09f1c28ed4187p-28}, {"set_delay", 0x1.18601e7acbc27p-30}, {"reset_delay", 0x1.cc6ba580dda9fp-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.db89ed6be11f1p-29}, {"fall_delay", 0x1.f706cd45b8dcdp-29}}),
            model("a119", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{},{d("qn119")}}, {{"clk_delay", 0x1.ba8dad99ab083p-29}, {"set_delay", 0x1.d76a65719a5c4p-29}, {"reset_delay", 0x1.5fd7fe1796495p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.70561e00b154cp-29}, {"fall_delay", 0x1.395c5e4d01d95p-29}}),
            model("a120", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{d("q120")},{}}, {{"clk_delay", 0x1.419b6e418f5f0p-30}, {"set_delay", 0x1.f027954f42ed6p-29}, {"reset_delay", 0x1.7475a5faf817ap-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.b7cdfd9d7bdbap-30}, {"fall_delay", 0x1.58f8c6212059ep-29}}),
            model("a121", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q121")},{d("qn121")}}, {{"clk_delay", 0x1.50b9b62c92d43p-29}, {"set_delay", 0x1.1c7fa67512854p-29}, {"reset_delay", 0x1.18601e7acbc27p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.68170e0c23cf0p-29}, {"fall_delay", 0x1.8a7325dc717c3p-29}}),
            model("a122", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{},{d("qn122")}}, {{"clk_delay", 0x1.86539de22ab95p-29}, {"set_delay", 0x1.45baf63bd621ep-29}, {"reset_delay", 0x1.28de3e63e6cdep-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d08b2d7b246cdp-30}, {"fall_delay", 0x1.a4902db831a3ap-30}}),
            model("a123", "d_tff", {{d("d_tt")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q123")},{}}, {{"clk_delay", 0x1.79f505f35670cp-29}, {"set_delay", 0x1.ec080d54fc2a8p-29}, {"reset_delay", 0x1.d34add7753996p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d1eb05793c031p-29}, {"fall_delay", 0x1.da2a156dc988dp-29}}),
            model("a124", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q124")},{d("qn124")}}, {{"clk_delay", 0x1.e688ad5c9dd16p-30}, {"set_delay", 0x1.e528d55e863b1p-29}, {"reset_delay", 0x1.9f10cdbfd34a8p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.5798ee2308c3ap-30}, {"fall_delay", 0x1.209f2e6f59482p-30}}),
            model("a125", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn125")}}, {{"clk_delay", 0x1.1ddf7e732a1b9p-30}, {"set_delay", 0x1.c16ce59020f7ap-29}, {"reset_delay", 0x1.e1094d643f784p-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.6d966e0482283p-30}, {"fall_delay", 0x1.8a7325dc717c3p-29}}),
            model("a126", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q126")},{}}, {{"clk_delay", 0x1.1700467cb42c2p-29}, {"set_delay", 0x1.4c9a2e324c115p-30}, {"reset_delay", 0x1.96d1bdcb45c4cp-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.6297ae13c575ep-29}, {"fall_delay", 0x1.9c511dc3a41dfp-30}}),
            model("a127", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q127")},{d("qn127")}}, {{"clk_delay", 0x1.f4471d4989b04p-30}, {"set_delay", 0x1.ae2f15aad6bfap-29}, {"reset_delay", 0x1.445b1e3dbe8b9p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.0ec1368826a67p-29}, {"fall_delay", 0x1.4c9a2e324c115p-29}}),
            model("a128", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn128")}}, {{"clk_delay", 0x1.261e8e67b7a15p-30}, {"set_delay", 0x1.28de3e63e6cdep-29}, {"reset_delay", 0x1.369cae50d2accp-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.accf3dacbf296p-30}, {"fall_delay", 0x1.6d966e0482283p-30}}),
            model("a129", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q129")},{}}, {{"clk_delay", 0x1.fc862d3e1735fp-29}, {"set_delay", 0x1.5bb8761d4f867p-29}, {"reset_delay", 0x1.c00d0d9209616p-30}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.8393ede5fb8ccp-29}, {"fall_delay", 0x1.da2a156dc988dp-29}}),
            model("a130", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q130")},{d("qn130")}}, {{"clk_delay", 0x1.235ede6b8874bp-30}, {"set_delay", 0x1.209f2e6f59482p-30}, {"reset_delay", 0x1.8bd2fdda89128p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.b24e9da51d828p-29}, {"fall_delay", 0x1.96d1bdcb45c4cp-30}}),
            model("a131", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{},{d("qn131")}}, {{"clk_delay", 0x1.ab6f65aea7931p-29}, {"set_delay", 0x1.a070a5bdeae0cp-29}, {"reset_delay", 0x1.6976e60a3b655p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.c84c1d8696e71p-30}, {"fall_delay", 0x1.0e114a891adb4p-28}}),
            model("a132", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_set")},{d("d_rst")},{d("q132")},{}}, {{"clk_delay", 0x1.d1eb05793c031p-29}, {"set_delay", 0x1.5e7826197eb30p-29}, {"reset_delay", 0x1.cb0bcd82c613ap-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.9571e5cd2e2e8p-29}, {"fall_delay", 0x1.2b9dee6015fa7p-29}}),
            model("a133", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{},{},{d("q133")},{d("qn133")}}, {{"clk_delay", 0x1.773555f727443p-29}, {"set_delay", 0x1.0d615e8a0f102p-29}, {"reset_delay", 0x1.8d32d5d8a0a8cp-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.445b1e3dbe8b9p-30}, {"fall_delay", 0x1.05224e95818a7p-29}}),
            model("a134", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{},{},{},{d("qn134")}}, {{"clk_delay", 0x1.0c01868bf779dp-28}, {"set_delay", 0x1.f2e7454b7219fp-29}, {"reset_delay", 0x1.07e1fe91b0b70p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.ec080d54fc2a8p-29}, {"fall_delay", 0x1.0941d68fc84d4p-29}}),
            model("a135", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{},{},{d("q135")},{}}, {{"clk_delay", 0x1.068226939920bp-28}, {"set_delay", 0x1.bbed8597c29e8p-29}, {"reset_delay", 0x1.353cd652bb167p-29}, {"ic", 0x1.0000000000000p+0}, {"rise_delay", 0x1.e3c8fd606ea4dp-30}, {"fall_delay", 0x1.1b1fce76faef0p-30}}),
            model("a136", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{d("q136")},{d("qn136")}}, {{"clk_delay", 0x1.f4471d4989b04p-29}, {"set_delay", 0x1.311d4e5874539p-30}, {"reset_delay", 0x1.db89ed6be11f1p-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.0b519a8cebaebp-28}, {"fall_delay", 0x1.7475a5faf817ap-29}}),
            model("a137", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{},{d("qn137")}}, {{"clk_delay", 0x1.9f10cdbfd34a8p-30}, {"set_delay", 0x1.eec7bd512b572p-29}, {"reset_delay", 0x1.0d615e8a0f102p-28}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.ab6f65aea7931p-29}, {"fall_delay", 0x1.5bb8761d4f867p-29}}),
            model("a138", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sset")},{d("d_srst")},{d("q138")},{}}, {{"clk_delay", 0x1.24beb669a00b0p-29}, {"set_delay", 0x1.18601e7acbc27p-29}, {"reset_delay", 0x1.bd4d5d95da34dp-30}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.9f10cdbfd34a8p-29}, {"fall_delay", 0x1.3c1c0e493105ep-29}}),
            model("a139", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q139")},{d("qn139")}}, {{"clk_delay", 0x1.b24e9da51d828p-30}, {"set_delay", 0x1.68170e0c23cf0p-30}, {"reset_delay", 0x1.9c511dc3a41dfp-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.03c2769769f42p-29}, {"fall_delay", 0x1.5798ee2308c3ap-29}}),
            model("a140", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{},{d("qn140")}}, {{"clk_delay", 0x1.10210e863e3cbp-29}, {"set_delay", 0x1.f027954f42ed6p-29}, {"reset_delay", 0x1.fc862d3e1735fp-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.209f2e6f59482p-30}, {"fall_delay", 0x1.b7cdfd9d7bdbap-30}}),
            model("a141", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_sr")},{d("d_sr")},{d("q141")},{}}, {{"clk_delay", 0x1.10210e863e3cbp-29}, {"set_delay", 0x1.10210e863e3cbp-28}, {"reset_delay", 0x1.cc6ba580dda9fp-29}, {"ic", 0x0.0p+0}, {"rise_delay", 0x1.15a06e7e9c95ep-29}, {"fall_delay", 0x1.c2ccbd8e388dfp-30}}),
            model("a142", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{d("q142")},{d("qn142")}}, {{"clk_delay", 0x1.9f10cdbfd34a8p-29}, {"set_delay", 0x1.e2692562570e8p-29}, {"reset_delay", 0x1.05224e95818a7p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.1700467cb42c2p-29}, {"fall_delay", 0x1.f5a6f547a1468p-29}}),
            model("a143", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{},{d("qn143")}}, {{"clk_delay", 0x1.a4902db831a3ap-29}, {"set_delay", 0x1.50b9b62c92d43p-29}, {"reset_delay", 0x1.10210e863e3cbp-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.d34add7753996p-30}, {"fall_delay", 0x1.b50e4da14caf1p-29}}),
            model("a144", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_hi")},{d("d_rb")},{d("q144")},{}}, {{"clk_delay", 0x1.5798ee2308c3ap-30}, {"set_delay", 0x1.9f10cdbfd34a8p-30}, {"reset_delay", 0x1.0052da9c2efc7p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.c2ccbd8e388dfp-30}, {"fall_delay", 0x1.c2ccbd8e388dfp-29}}),
            model("a145", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q145")},{d("qn145")}}, {{"clk_delay", 0x1.80d43de9cc603p-29}, {"set_delay", 0x1.e3c8fd606ea4dp-29}, {"reset_delay", 0x1.209f2e6f59482p-29}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.15a06e7e9c95ep-29}, {"fall_delay", 0x1.0102c69b3ac79p-29}}),
            model("a146", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{},{d("qn146")}}, {{"clk_delay", 0x1.eec7bd512b572p-29}, {"set_delay", 0x1.823415e7e3f68p-29}, {"reset_delay", 0x1.0941d68fc84d4p-28}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.f706cd45b8dcdp-29}, {"fall_delay", 0x1.8393ede5fb8ccp-30}}),
            model("a147", "d_srff", {{d("d_ss")},{d("d_rr")},{d("d_clk")},{d("d_rb")},{d("d_hi")},{d("q147")},{}}, {{"clk_delay", 0x1.6c3696066a91ep-29}, {"set_delay", 0x1.68170e0c23cf0p-30}, {"reset_delay", 0x1.33dcfe54a3802p-30}, {"ic", 0x1.0000000000000p+1}, {"rise_delay", 0x1.4f59de2e7b3dep-30}, {"fall_delay", 0x1.eec7bd512b572p-29}})}});
}
// END tff_srff_directed
