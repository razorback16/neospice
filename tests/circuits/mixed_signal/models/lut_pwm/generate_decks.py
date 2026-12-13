#!/usr/bin/env python3
"""Writes the lut_pwm fixture decks (task 6.8) next to this script.

The decks are deterministic: the three-level stimuli come from a fixed seed.
Run `python3 generate_decks.py` after editing; the goldens are regenerated
with the command in INDEX.md.
"""
import pathlib
import random

HERE = pathlib.Path(__file__).resolve().parent
ADC = ".model adc1 adc_bridge (in_low=1.5 in_high=3.5)"
DAC = ".model dac1 dac_bridge (out_low=0 out_high=3.3)"


def write(name, text):
    (HERE / (name + ".cir")).write_text(text)


def pwl3(seed, steps, step_ns, edge_ns=2):
    """A PWL source over `steps` steps of `step_ns` ns at 0, 5 or 2.5 V
    (2.5 V sits in the adc unknown band)."""
    rnd = random.Random(seed)
    pts = []
    level = rnd.choice([0, 5, 2.5])
    pts.append("0 %g" % level)
    for k in range(1, steps):
        new = rnd.choice([0, 5, 2.5])
        if new == level:
            continue
        t = k * step_ns
        pts.append("%dn %g" % (t, level))
        pts.append("%dn %g" % (t + edge_ns, new))
        level = new
    pts.append("%dn %g" % (steps * step_ns, level))
    return "pwl(" + " ".join(pts) + ")"


def loads(nets, prefix="r"):
    return "".join("%s%d %s 0 10k\n" % (prefix, i + 1, n) for i, n in enumerate(nets))


# ---------------------------------------------------------------- d_fdiv
def fdiv():
    # (model name, parameters)
    ops = [
        ("fd1", "div_factor=1"),
        ("fd1i1", "div_factor=1 i_count=1"),
        ("fd4i0", "div_factor=4 high_cycles=2"),
        ("fd4i1", "div_factor=4 high_cycles=2 i_count=1"),
        ("fd4i2", "div_factor=4 high_cycles=2 i_count=2"),
        ("fd4i3", "div_factor=4 high_cycles=2 i_count=3"),
        ("fd4i7", "div_factor=4 high_cycles=2 i_count=7"),
        ("fd2h5i1", "div_factor=2 high_cycles=5 i_count=1"),
    ]
    t = ("d_fdiv operating point: initial count at each end\n"
         "* Tests: d_fdiv .op (cfunc.mod:186-201): div_factor 1, i_count 0 (output not set), i_count\n"
         "* equal to div_factor and far above it (zero equivalent), i_count inside and past\n"
         "* high_cycles, high_cycles larger than div_factor.\n"
         "* ngspice 47 source: xspice/icm/digital/d_fdiv/cfunc.mod.\n"
         ".op\n"
         "v0 z 0 dc 0\n"
         "a0 [z] [dz] adc1\n")
    outs = []
    for i, (m, _) in enumerate(ops):
        t += "a%d dz q%d %s\n" % (i + 1, i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, p in ops:
        t += ".model %s d_fdiv (%s)\n" % (m, p)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += ADC + "\n" + DAC + "\n.end\n"
    write("d_fdiv_op", t)

    # transient: a clean clock and a slow-edge clock through the unknown band
    cfg = [
        ("fd1", "div_factor=1 rise_delay=2n fall_delay=3n", "ck"),
        ("fd2", "div_factor=2 high_cycles=1", "ck"),
        ("fd3", "div_factor=3 high_cycles=2 rise_delay=5n fall_delay=1n", "ck"),
        ("fd4", "div_factor=4 high_cycles=2", "ck"),
        ("fd4i3", "div_factor=4 high_cycles=2 i_count=3", "ck"),
        ("fd4i0", "div_factor=4 high_cycles=3 i_count=0", "ck"),
        ("fd3h3", "div_factor=3 high_cycles=3", "ck"),
        ("fd5i4", "div_factor=5 high_cycles=1 i_count=4", "ck"),
        ("fd3slow", "div_factor=3 high_cycles=1", "sck"),
        ("fd2u", "div_factor=2 high_cycles=1 i_count=1", "uck"),
    ]
    t = ("d_fdiv transient: division factors, i_count at each end, unknown input\n"
         "* Tests: d_fdiv edge counting (cfunc.mod:203-243): div_factor 1 to 5, high_cycles below, at\n"
         "* and above div_factor, i_count 0 and div_factor-1, rise and fall delays, a clock that\n"
         "* crosses the adc unknown band slowly (an edge into ONE from UNKNOWN counts) and a\n"
         "* three-level clock.\n"
         "* ngspice 47 source: xspice/icm/digital/d_fdiv/cfunc.mod.\n"
         "vck ck_a 0 pulse(0 5 20n 1n 1n 20n 50n)\n"
         "vsck sck_a 0 pulse(0 5 20n 30n 30n 30n 150n)\n"
         "vuck uck_a 0 " + pwl3(11, 24, 40) + "\n"
         "a0 [ck_a sck_a uck_a] [ck sck uck] adc1\n")
    outs = []
    for i, (m, _, c) in enumerate(cfg):
        t += "a%d %s q%d %s\n" % (i + 1, c, i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, p, _ in cfg:
        t += ".model %s d_fdiv (%s)\n" % (m, p)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += ADC + "\n" + DAC + "\n.tran 1n 1u\n.end\n"
    write("d_fdiv_tran", t)


# ---------------------------------------------------------------- d_lut
def lut_models(rnd_seed, sizes):
    """(model name, n inputs, table string, parameters)"""
    rnd = random.Random(rnd_seed)
    out = []
    for n in sizes:
        full = "".join(rnd.choice("01") for _ in range(1 << n))
        out.append(("lut%d" % n, n, full, ""))
    return out


def lut():
    rnd8 = random.Random(8)
    full8 = "".join(rnd8.choice("01") for _ in range(256))
    ops = [
        ("lut1", 1, "10", "", [0]),            # inverter, input 0
        ("lut1s", 1, "1", "", [1]),            # short table, input 1 -> UNKNOWN entry
        ("lut2x", 2, "0110", "", [1, 0]),      # xor
        ("lut2u", 2, "0110", "", [1, 2]),      # unknown input
        ("lut2l", 2, "01101111", "", [0, 1]),  # long: extra values ignored
        ("lut2q", 2, "0x1?", "", [1, 1]),      # non 0/1 entries are UNKNOWN
        ("lut3s", 3, "01101", "", [1, 1, 1]),  # short table, entry past it
        ("lut3", 3, "01101001", "", [0, 1, 1]),
        ("lut8", 8, full8, "", [1, 0, 1, 1, 0, 0, 1, 0]),
    ]
    t = ("d_lut operating point: table sizes, short and long strings, unknown inputs\n"
         "* Tests: d_lut .op (cfunc.mod:148-232): 1, 2, 3 and 8 inputs, a table shorter and longer\n"
         "* than 2^inputs, entries other than 0 and 1, an input in the adc unknown band.\n"
         "* ngspice 47 source: xspice/icm/digital/d_lut/cfunc.mod.\n"
         ".op\n"
         "v0 l0 0 dc 0\n"
         "v1 l1 0 dc 5\n"
         "v2 lu 0 dc 2.5\n"
         "a0 [l0 l1 lu] [d0 d1 du] adc1\n")
    outs = []
    name = {0: "d0", 1: "d1", 2: "du"}
    for i, (m, n, tab, _, ins) in enumerate(ops):
        t += "a%d [%s] q%d %s\n" % (i + 1, " ".join(name[v] for v in ins), i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, n, tab, p, _ in ops:
        t += '.model %s d_lut (table_values "%s")\n' % (m, tab)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += ADC + "\n" + DAC + "\n.end\n"
    write("d_lut_op", t)

    # transient
    ninp = 8
    t = ("d_lut transient: table sizes, unknown inputs, delays\n"
         "* Tests: d_lut transient (cfunc.mod:233-262): 1 to 4 input tables and an 8 input table\n"
         "* under three-level random stimulus (0, 5 and 2.5 V, the last in the adc unknown band),\n"
         "* distinct rise and fall delays, a short table (unknown entries reached), a long table,\n"
         "* the output going to and from UNKNOWN (rise or fall delay chosen by the old output).\n"
         "* ngspice 47 source: xspice/icm/digital/d_lut/cfunc.mod.\n")
    for k in range(ninp):
        t += "vs%d s%d 0 %s\n" % (k, k, pwl3(100 + k, 40, 25))
    t += "a0 [%s] [%s] adc1\n" % (" ".join("s%d" % k for k in range(ninp)),
                                    " ".join("i%d" % k for k in range(ninp)))
    insts = [
        ("lutA", [0]), ("lutB", [0, 1]), ("lutC", [1, 2, 3]), ("lutD", [4, 5, 6, 7]),
        ("lutE", [0, 1, 2, 3, 4, 5, 6, 7]), ("lutF", [2, 3, 4]), ("lutG", [5, 6]),
        ("lutH", [7, 0, 3]),
    ]
    tabs = {
        "lutA": ("10", "rise_delay=3n fall_delay=1n"),
        "lutB": ("0110", "rise_delay=1n fall_delay=4n"),
        "lutC": ("01101001", "rise_delay=2n fall_delay=2n"),
        "lutD": ("0110100110010110", "rise_delay=5n fall_delay=3n"),
        "lutE": (full8, "rise_delay=2n fall_delay=6n"),
        "lutF": ("0111", "rise_delay=1n fall_delay=1n"),          # short, 3 inputs
        "lutG": ("011011111", "rise_delay=4n fall_delay=2n"),     # long, 2 inputs
        "lutH": ("1x0?01z1", "rise_delay=1n fall_delay=2n"),      # non 0/1 entries
    }
    outs = []
    for i, (m, ins) in enumerate(insts):
        t += "a%d [%s] q%d %s\n" % (i + 1, " ".join("i%d" % v for v in ins), i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, ins in insts:
        tab, p = tabs[m]
        t += '.model %s d_lut (%s table_values "%s")\n' % (m, p, tab)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += ADC + "\n" + DAC + "\n.tran 1n 1u\n.end\n"
    write("d_lut_tran", t)


# ---------------------------------------------------------------- d_genlut
def genlut():
    # name, n in, n out, model parameters, inputs (op)
    t = ("d_genlut operating point: outputs, strengths and tables at the edges\n"
         "* Tests: d_genlut .op (cfunc.mod:182-287): 1 input x 1 output, 2 x 2 and 3 x 3 tables,\n"
         "* 'z' (high impedance) and other entries (undetermined), a table shorter and longer than\n"
         "* outputs x 2^inputs, an input in the adc unknown band.\n"
         "* ngspice 47 source: xspice/icm/digital/d_genlut/cfunc.mod.\n"
         ".op\n"
         "v0 l0 0 dc 0\n"
         "v1 l1 0 dc 5\n"
         "v2 lu 0 dc 2.5\n"
         "a0 [l0 l1 lu] [d0 d1 du] adc1\n")
    insts = [
        # inst, in nets, out nets, model, table
        ("a1", "[d1]", "[g1]", "gl11", "10"),
        ("a2", "[d1 d0]", "[g2a g2b]", "gl22", "01101001"),
        ("a3", "[d0 d1 d1]", "[g3a g3b g3c]", "gl33", "0110100110010110z1zz0101"),
        ("a4", "[d1 du]", "[g4a g4b]", "gl22u", "0110z001"),
        ("a5", "[d1 d1]", "[g5a g5b]", "gl22s", "0101"),       # short: 2nd output undetermined
        ("a6", "[d0 d1]", "[g6a g6b]", "gl22l", "0110010110101010"),  # long: tail ignored
        ("a7", "[d0 d0]", "[g7a g7b]", "gl22z", "z1zz0000"),
    ]
    for inst, ins, outs, m, tab in insts:
        t += "%s %s %s %s\n" % (inst, ins, outs, m)
    seen = set()
    for inst, ins, outs, m, tab in insts:
        if m in seen:
            continue
        seen.add(m)
        t += '.model %s d_genlut (table_values "%s")\n' % (m, tab)
    allouts = ["g1", "g2a", "g2b", "g3a", "g3b", "g3c", "g4a", "g4b", "g5a", "g5b",
               "g6a", "g6b", "g7a", "g7b"]
    t += "a20 [%s] [%s] dac1\n" % (" ".join(allouts), " ".join("a" + o for o in allouts))
    t += loads(["a" + o for o in allouts])
    t += ADC + "\n" + DAC + "\n.end\n"
    # the models above share a model name across tables; give each its own
    t = t.replace("gl22 d_genlut (table_values \"01101001\")", "gl22 d_genlut (table_values \"01101001\")")
    write("d_genlut_op", t)

    ninp = 6
    t = ("d_genlut transient: per-output delays, input delays, strength changes\n"
         "* Tests: d_genlut transient (cfunc.mod:279-399): rise_delay, fall_delay, input_delay and\n"
         "* input_load vectors shorter than, equal to and longer than the port counts and absent\n"
         "* (default 1e-9 delays), outputs that change state, only strength ('z' entries) or\n"
         "* neither, unknown inputs.\n"
         "* ngspice 47 source: xspice/icm/digital/d_genlut/cfunc.mod.\n")
    for k in range(ninp):
        t += "vs%d s%d 0 %s\n" % (k, k, pwl3(200 + k, 40, 25))
    t += "a0 [%s] [%s] adc1\n" % (" ".join("s%d" % k for k in range(ninp)),
                                    " ".join("i%d" % k for k in range(ninp)))
    rnd = random.Random(5)

    def tab(n_in, n_out, zs=True):
        return "".join(rnd.choice("0011z" if zs else "01") for _ in range(n_out << n_in))

    insts = [
        ("a1", "[i0]", "[o1]", "gA", tab(1, 1),
         "rise_delay=[2n] fall_delay=[3n]"),
        ("a2", "[i0 i1]", "[o2a o2b]", "gB", tab(2, 2),
         "rise_delay=[1n 2n] fall_delay=[3n 1n] input_delay=[1n 4n] input_load=[1p 2p]"),
        ("a3", "[i1 i2 i3]", "[o3a o3b]", "gC", tab(3, 2),
         "rise_delay=[2n] fall_delay=[1n] input_delay=[3n] input_load=[3p]"),
        ("a4", "[i2 i3]", "[o4a o4b o4c]", "gD", tab(2, 3, False), ""),
        ("a5", "[i3 i4 i5]", "[o5a o5b]", "gE", tab(3, 2),
         "rise_delay=[1n 2n 3n 4n] fall_delay=[4n 3n 2n 1n] input_delay=[1n 2n 3n 4n]"),
        ("a6", "[i4 i5]", "[o6a o6b]", "gF", "z1" + tab(2, 2)[2:], "input_delay=[0 5n] rise_delay=[1n 1n]"),
        ("a7", "[i0 i5]", "[o7a o7b]", "gG", tab(2, 2), "rise_delay=[1n] fall_delay=[1n]"),
    ]
    for inst, ins, outs, m, tb, p in insts:
        t += "%s %s %s %s\n" % (inst, ins, outs, m)
    for inst, ins, outs, m, tb, p in insts:
        t += '.model %s d_genlut (%s table_values "%s")\n' % (m, p, tb)
    allouts = ["o1", "o2a", "o2b", "o3a", "o3b", "o4a", "o4b", "o4c", "o5a", "o5b",
               "o6a", "o6b", "o7a", "o7b"]
    t += "a20 [%s] [%s] dac1\n" % (" ".join(allouts), " ".join("a" + o for o in allouts))
    t += loads(["a" + o for o in allouts])
    t += ADC + "\n" + DAC + "\n.tran 1n 1u\n.end\n"
    write("d_genlut_tran", t)


# ---------------------------------------------------------------- d_pwm
def pwm():
    ops = [
        ("pdef", "", 0.5),
        ("pp0", "init_phase=0", 0.5),
        ("pm90", "init_phase=-90", 0.5),
        ("pm180", "init_phase=-180", 0.5),
        ("pp90", "init_phase=90", 0.5),
        ("pp359", "init_phase=359", 0.5),
        ("ptab", "cntl_array=[0 1 2] dc_array=[0.2 0.5 0.8] init_phase=-45", 1.5),
        ("pclamp", "cntl_array=[0 1] dc_array=[0.3 0.9] init_phase=270", 5),
    ]
    t = ("d_pwm operating point: initial phase and duty cycle\n"
         "* Tests: d_pwm .op (cfunc.mod:136-161, 167-235): the time-0 analog call sets the initial\n"
         "* state from init_phase (negative, 0, 90, 359) and the clamped duty cycle; the time-0\n"
         "* event call drives the output only near a transition.\n"
         "* ngspice 47 source: xspice/icm/digital/d_pwm/cfunc.mod.\n"
         ".op\n")
    outs = []
    for i, (m, p, v) in enumerate(ops):
        t += "vc%d c%d 0 dc %g\nrc%d c%d 0 1k\n" % (i + 1, i + 1, v, i + 1, i + 1)
        t += "a%d c%d q%d %s\n" % (i + 1, i + 1, i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, p, v in ops:
        t += ".model %s d_pwm (%s)\n" % (m, p)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += DAC + "\n.end\n"
    write("d_pwm_op", t)

    ops = [
        ("pdef", "frequency=2meg", "ramp"),
        ("pm90", "frequency=2meg init_phase=-90", "ramp"),
        ("pm180", "frequency=2meg init_phase=-180", "ramp"),
        ("ptab", "frequency=1meg cntl_array=[0 1 2] dc_array=[0.2 0.5 0.8] init_phase=-45", "ramp"),
        ("pstep", "frequency=1meg cntl_array=[0 1] dc_array=[0.1 0.9]", "step"),
        ("pfast", "frequency=5meg cntl_array=[0 1] dc_array=[0.05 0.95] init_phase=90", "step"),
        ("pconst", "frequency=2meg init_phase=-90", "const"),
    ]
    t = ("d_pwm transient: ramped control input, negative init_phase\n"
         "* Tests: d_pwm transient (cfunc.mod:163-235): a control ramp across and beyond the table\n"
         "* (slope continuation, duty clamped to 0.01..0.99), control steps that make the next\n"
         "* transition due earlier (missed transitions, temporary breakpoints), init_phase -90 and\n"
         "* -180 (previous transition shifted by one period), a constant control.\n"
         "* ngspice 47 source: xspice/icm/digital/d_pwm/cfunc.mod.\n"
         "vramp ramp 0 pwl(0 -0.5 5u 2.5)\n"
         "vstep step 0 pwl(0 0 1.3u 0 1.35u 1 2.7u 1 2.72u 0 3.9u 0 3.91u 1)\n"
         "vconst const 0 dc 0.5\n"
         "rramp ramp 0 1k\nrstep step 0 1k\nrconst const 0 1k\n")
    outs = []
    for i, (m, p, c) in enumerate(ops):
        t += "a%d %s q%d %s\n" % (i + 1, c, i + 1, m)
        outs.append("q%d" % (i + 1))
    for m, p, c in ops:
        t += ".model %s d_pwm (%s)\n" % (m, p)
    t += "a20 [%s] [%s] dac1\n" % (" ".join(outs), " ".join("a" + o for o in outs))
    t += loads(["a" + o for o in outs])
    t += DAC + "\n.tran 10n 6u\n.end\n"
    write("d_pwm_tran", t)

    t = ("d_pwm INIT messages\n"
         "* Tests: d_pwm INIT (cfunc.mod:86-129): a non-increasing cntl_array and a size mismatch\n"
         "* (\"Badly-formed control table\", the instance never drives its output) and duty\n"
         "* cycles 0 and 1 (replaced by 0.01 and 0.99 with a message).\n"
         "* ngspice 47 source: xspice/icm/digital/d_pwm/cfunc.mod.\n"
         "vc c 0 dc 0.5\nrc c 0 1k\n"
         "a1 c q1 pbad1\na2 c q2 pbad2\na3 c q3 pdc\n"
         ".model pbad1 d_pwm (cntl_array=[1 0] dc_array=[0.2 0.8])\n"
         ".model pbad2 d_pwm (cntl_array=[0 1 2] dc_array=[0.2 0.8])\n"
         ".model pdc d_pwm (cntl_array=[0 1] dc_array=[0 1] frequency=2meg)\n"
         "a20 [q1 q2 q3] [aq1 aq2 aq3] dac1\n"
         + loads(["aq1", "aq2", "aq3"]) + DAC + "\n.tran 10n 3u\n.end\n")
    write("d_pwm_bad_table", t)

    t = ("d_pwm in AC analysis\n"
         "* Tests: d_pwm with an event output in .ac (design D5: the model has no AC_GAIN entry, so\n"
         "* the analog input contributes nothing). Goldens only: neospice runs event AC after\n"
         "* phase 6 wave 4, and the comparison is made at the phase gate.\n"
         "* ngspice 47 source: xspice/icm/digital/d_pwm/cfunc.mod.\n"
         "vc c 0 dc 0.5 ac 1\nrc c 0 1k\n"
         "a1 c q1 pac\n"
         ".model pac d_pwm (frequency=1meg init_phase=-90)\n"
         "a20 [q1] [aq1] dac1\n"
         "rl aq1 0 10k\ncl aq1 0 1n\n"
         + DAC + "\n.ac dec 5 1k 10meg\n.end\n")
    write("d_pwm_ac", t)


def pwm_order():
    # Card order is the reverse of slot order, so the golden's analog_call
    # order shows where d_pwm (DEVices slot 98) sits between the bridges
    # (77, 78, 79) and d_osc (94).
    t = ("d_pwm load order among the hybrid models\n"
         "* Tests: the DEVices load slot of d_pwm (neospice slot 98, digital.cm modpath.lst line 22):\n"
         "* the cards are in the reverse of slot order (d_pwm, d_osc, bidi_bridge, dac_bridge,\n"
         "* adc_bridge); the golden's analog_call order within an iteration is adc_bridge, dac_bridge,\n"
         "* bidi_bridge, d_osc, d_pwm, each type's instances in reverse card order.\n"
         "* ngspice 47 source: xspice/icm/digital/modpath.lst.\n"
         "vc c 0 dc 0.5\nrc c 0 1k\n"
         "vb b_in 0 pulse(0 5 100n 1n 1n 300n 700n)\n"
         "a1 c p1 ppw\na2 c p2 ppw\n"
         "a3 c o1 posc\na4 c o2 posc\n"
         "vdir dir 0 pulse(0 3.3 500n 1n 1n 500n 1u)\nrbus c bus 1k\nrbl bus 0 100k\n"
         "a8 [dir] [ddir] adc1\n"
         "a5 [bus] [dbus] [ddir] bidi_bridge1\n"
         "a6 [p1 p2 o1 o2 q1 dbus] [ap1 ap2 ao1 ao2 aq1 adb] dac1\n"
         "a7 [b_in] [q1] adc1\n"
         ".model ppw d_pwm (frequency=2meg init_phase=-90)\n"
         ".model posc d_osc (init_phase=-90)\n"
         ".model bidi_bridge1 bidi_bridge (out_low=0 out_high=3.3 in_low=1.5 in_high=3.5)\n"
         + ADC + "\n" + DAC + "\n"
         + loads(["ap1", "ap2", "ao1", "ao2", "aq1", "adb"]) +
         ".tran 10n 2u\n.end\n")
    write("d_pwm_order", t)


if __name__ == "__main__":
    pwm_order()
    fdiv()
    lut()
    genlut()
    pwm()
