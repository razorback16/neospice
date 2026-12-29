// The XSPICE switch models aswitch and pswitch on A cards against the linked
// ngspice 47. Their AC branches in 47 have the wrong sign (see the head of the
// model files), so the AC results are compared with 47's for B sources of the
// same resistance law.
#include "framework/live_reference.hpp"

#include <string>

using namespace neospice;

namespace {

const std::string kSwitches = R"(* switches, A cards
v1 in 0 dc 0.5 ac 1 sin(0.5 2 1k)
v2 p 0 dc 1 pulse(-1 2 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in %gd(p o1) s1
.model s1 aswitch(cntl_off=0.2 cntl_on=0.8 r_off=1e6 r_on=10 log=true)
a2 %vd(in p) %gd(p o2) s2
.model s2 aswitch(cntl_off=0 cntl_on=1 r_off=10k r_on=10 log=false limit=true)
a3 %vnam(vs) %gd(p o3) s3
.model s3 aswitch(cntl_off=0 cntl_on=-1m r_off=1e5 r_on=100 limit=true)
r2 o1 0 1k
r3 o2 0 1k
r4 o3 0 1k
vs in ss 0
rss ss 0 1k
c4 o3 0 10n
a4 %gd(in 0) %gd(p o4) s4
.model s4 pswitch(cntl_off=0.2 cntl_on=0.8 r_off=1e6 r_on=10)
a5 %gd(in p) %gd(p o5) s5
.model s5 pswitch(cntl_off=1 cntl_on=0 r_off=1e4 r_on=10 log=false r_cntl_in=5k)
a6 %g(in) %gd(p o6) s6
.model s6 pswitch(cntl_off=0.8 cntl_on=0.2 r_off=1e5 r_on=10 r_cntl_in=100k)
r5 o4 0 1k
r6 o5 0 1k
r7 o6 0 1k
c7 o6 0 10n
)";

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 1.5 0.05");
    live::expect_match(circuit, ".dc v1 1.5 -1 -0.05");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 1u 300u uic");
    live::expect_match(circuit, ".options reltol=1e-5 abstol=1e-13 convlimit convstep=0.1 "
                                "convabsstep=0.05\n.tran 2u 300u");
}

const std::string kSubcircuit = R"(* most models in a subcircuit with bridges
v1 in 0 dc 0.5 ac 1 sin(0.5 2 1k)
v2 ck 0 pulse(0 1 10u 1u 1u 100u 250u)
.subckt b1 a c out params: lim=2
vu u 0 {lim}
vl l 0 {-lim}
a1 a u l x1 m1
.model m1 climit(gain=1.5 limit_range=0.1)
a2 [%v x1 %vd a c] x2 m2
.model m2 mult(out_gain=0.5)
a3 x2 x3 m3
.model m3 hyst(in_low=-0.1 in_high=0.3 hyst=0.1)
a4 x3 x4 m4
.model m4 slew(rise_slope=5e4 fall_slope=5e4)
a5 %vd(x1 x4) %id(out 0) m5
.model m5 pwl(x_array=[-2 0 2] y_array=[-1m 0 2m])
a6 a %gd(u out) m6
.model m6 aswitch(cntl_off=0 cntl_on={lim/2} r_off=1e5 r_on=100 limit=true)
a7 %gd(c 0) %gd(out l) m7
.model m7 pswitch(r_off=1e5 r_on=1k)
a8 [out] [dg] adc
.model adc adc_bridge(in_low=0.4 in_high=0.8)
a9 [dg] [y] dac
.model dac dac_bridge(t_rise=1u t_fall=1u)
rz y out 5k
ro out 0 1k
co out 0 10n
.ends
x1 in ck o1 b1
)";

const std::string kSources =
    "switches in ac\nv1 c 0 dc 0.5 ac 1\nv2 p 0 dc 2 ac 0.3 40\nr1 p a 1k\nr2 a 0 5k\n"
    "rc c d 10k\n";

}  // namespace

TEST(XspiceAnalogSwitches, AswitchPswitchMatchNgspice47) { expect_all_analyses(kSwitches); }

// Subcircuit parameters, a feedback through the switches and a digital path.
TEST(XspiceAnalogSwitches, SubcircuitWithDigitalMatchesNgspice47) {
    live::expect_match(kSubcircuit, ".op");
    live::expect_match(kSubcircuit, ".dc v1 -1 1.5 0.05");
    live::expect_match(kSubcircuit, ".tran 5u 1m");
    live::expect_match(kSubcircuit, ".options noopalter\n.tran 1u 300u uic");
    live::expect_match(kSubcircuit, ".options autopartial\n.tran 5u 300u");
}

TEST(XspiceAnalogSwitches, AswitchAcIsTheLinearization) {
    const std::string card = "a1 c %gd(a 0) s\n.model s aswitch(cntl_off=0 cntl_on=1 r_off=1e5 r_on=10 ";
    live::expect_ac_equivalent(kSources + card + "log=true)\n",
                               kSources + "b1 a 0 i=v(a)/(10*exp(ln(1e4)*(1-v(c))))\n",
                               ".ac dec 2 1 1k", {"a"});
    live::expect_ac_equivalent(kSources + card + "log=false)\n",
                               kSources + "b1 a 0 i=v(a)/(v(c)*(10-1e5)+1e5)\n",
                               ".ac dec 2 1 1k", {"a"});
    // Clamped at r_off.
    std::string low = kSources;
    low.replace(low.find("dc 0.5"), 6, "dc -.2");
    live::expect_ac_equivalent(low + card + "limit=true)\n", low + "rs a 0 1e5\n",
                               ".ac dec 2 1 1k", {"a"});
}

TEST(XspiceAnalogSwitches, PswitchAcIsTheLinearization) {
    const auto card = [](const std::string& params) {
        return kSources + "a1 %gd(d 0) %gd(a 0) s\n.model s pswitch(r_off=1e5 r_on=10 r_cntl_in=30k " +
               params + ")\n";
    };
    const std::string control = kSources + "rs d 0 30k\n";
    // v(d) is 0.375 at the operating point.
    live::expect_ac_equivalent(
        card("cntl_off=0.2 cntl_on=0.7"),
        control + "b1 a 0 i=v(a)/exp(ln(1000)+1.5*ln(1e-4)*((v(d)-0.2)/0.5-0.5)"
                  "-2*ln(1e-4)*((v(d)-0.2)/0.5-0.5)*((v(d)-0.2)/0.5-0.5)*((v(d)-0.2)/0.5-0.5))\n",
        ".ac dec 2 1 1k", {"a", "d"});
    live::expect_ac_equivalent(
        card("cntl_off=0.7 cntl_on=0.2"),
        control + "b1 a 0 i=v(a)/exp(ln(1000)-1.5*ln(1e-4)*((v(d)-0.2)/0.5-0.5)"
                  "+2*ln(1e-4)*((v(d)-0.2)/0.5-0.5)*((v(d)-0.2)/0.5-0.5)*((v(d)-0.2)/0.5-0.5))\n",
        ".ac dec 2 1 1k", {"a", "d"});
    live::expect_ac_equivalent(card("cntl_off=0.2 cntl_on=0.7 log=false"),
                               control + "b1 a 0 i=v(a)/(1e5+(v(d)-0.2)*(10-1e5)/0.5)\n",
                               ".ac dec 2 1 1k", {"a", "d"});
    // Fully on: a resistor.
    live::expect_ac_equivalent(card("cntl_off=0.1 cntl_on=0.2"), control + "ro a 0 10\n",
                               ".ac dec 2 1 1k", {"a", "d"});
}

// Equal thresholds: aswitch prints its message and is open, pswitch widens
// them by 1 mV.
TEST(XspiceAnalogSwitches, EqualThresholdsMatchNgspice47) {
    live::expect_match(kSources + "a1 c %gd(a 0) s\n.model s aswitch(cntl_off=0.5 cntl_on=0.5)\n",
                       ".op");
    live::expect_match(
        kSources + "a1 %gd(c 0) %gd(a 0) s\n.model s pswitch(cntl_off=0.5 cntl_on=0.5 r_on=0)\n",
        ".dc v1 0.498 0.502 0.0005");
}
