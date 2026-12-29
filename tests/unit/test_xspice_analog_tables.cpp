// The XSPICE analog code models pwl and xfer on A cards against the linked
// ngspice 47.
#include "framework/live_reference.hpp"

#include "parser/netlist_parser.hpp"

#include <string>

using namespace neospice;

namespace {

const std::string kTables = R"(* pwl xfer, A cards
v1 in 0 dc 0.5 ac 1 sin(0.5 2 1k)
v2 p 0 pulse(-1 2 10u 1u 1u 100u 250u)
r1 in 0 1k
a1 in o1 p1
.model p1 pwl(x_array=[-1 0 0.5 1 2] y_array=[-0.5 0 1 1.2 1.3] input_domain=0.1)
a2 %vnam(v1) %i(o2) p2
.model p2 pwl(x_array=[-3m -1m 0 1m] y_array=[-1m 0 0 2m] input_domain=0.1m fraction=false limit=true)
a3 %vd(p in) %vd(o3 o1) p3
.model p3 pwl(x_array=[-1 0 1] y_array=[3 0 2] limit=true input_domain=0.4)
r2 o1 0 1k
r3 o2 0 1k
r4 o3 0 1k
c4 o3 0 10n
a4 %i(q) o4 x1
r5 in q 1k
.model x1 xfer(table=[0 -6 0 100 0 -30 1e4 -20 -90 1e5 -60 -170])
a5 in %id(o5 0) x2
.model x2 xfer(table=[1 9 1m 2m 100 9 2m 0 1e4 9 0 -1m] r_i=true span=4 offset=2)
r6 o4 0 1k
r7 o5 0 1k
e1 t 0 in 0 1.5
r8 t 0 1k
a6 t o6 p1
r9 o6 0 1k
)";

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 1.5 0.05");
    live::expect_match(circuit, ".dc v1 1.5 -1 -0.05");
    live::expect_match(circuit, ".ac dec 5 1 1meg");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 1u 300u uic");
    live::expect_match(circuit, ".options reltol=1e-5 abstol=1e-13 convlimit convstep=0.1 "
                                "convabsstep=0.05\n.tran 2u 300u");
}

// A Touchstone file for the lifetime of the object; the path is absolute.
struct DataFile {
    DataFile(const std::string& name, const std::string& text)
        : path(::testing::TempDir() + "/neospice_" + std::to_string(::getpid()) + "_" + name) {
        std::ofstream(path) << text;
    }
    ~DataFile() { std::remove(path.c_str()); }
    std::string path;
};

// The space at the end of the option line stops 47's reader at the end of the
// string (xfer/cfunc.mod:69-89).
const char kTwoPort[] =
    "! comment\n# Hz S RI R 50 \n! freq s11 s21 s12 s22\n"
    "100 0.1 0.2 0.3 0.4 0.5 0.6 0.7 0.8\n1000 0.2 0.1 0.9 -0.4 0.5 0.6 0.7 0.8\n"
    "10000 0.1 0.3 0.1 -0.8 0.5 0.6 0.7 0.8\n";

const char kThreePort[] =
    "# Hz S DB R 50 \n100 -1 10 -2 20 -3 30\n -4 40 -5 50 -6 60\n -7 70 -8 80 -9 90\n"
    "2000 -2 10 -3 20 -4 30\n -5 40 -6 50 -7 60\n -8 70 -9 80 -1 90\n";

std::string file_circuit(const std::string& two, const std::string& three) {
    return "touchstone\nv1 in 0 dc 0.5 ac 1\nr1 in 0 1k\na1 in o1 m1\na2 in o2 m2\n"
           "a3 in o3 m3\nr2 o1 0 1k\nr3 o2 0 1k\nr4 o3 0 1k\n"
           ".model m1 xfer(file=\"" + two + "\" span=9 offset=3)\n"
           ".model m2 xfer(file=\"" + three + "\" span=19 offset=5)\n"
           ".model m3 xfer(file=\"" + two + "\" span=9 offset=1 rad=true r_i=false)\n";
}

}  // namespace

TEST(XspiceAnalogTables, PwlXferMatchNgspice47) { expect_all_analyses(kTables); }

// A pwl next to an E TABLE card, whose device has the same type in the load
// order, and in a circuit with event instances.
TEST(XspiceAnalogTables, PwlNextToTableAndDigitalMatchesNgspice47) {
    const std::string circuit =
        "table and pwl\nv1 in 0 dc 0.5 ac 1 sin(0.5 2 1k)\n"
        "e1 t 0 table {v(in)}=(-1,-1)(0,0)(1,3)\nr1 t 0 1k\n"
        "a1 t o p\n.model p pwl(x_array=[-1 0 1 3] y_array=[2 1 0 0] input_domain=0.1)\n"
        "r2 o 0 1k\nc2 o 0 10n\n";
    const std::string digital =
        "a2 [o] [d] adc\n.model adc adc_bridge(in_low=0.4 in_high=0.8)\n"
        "a3 [d] [q] dac\n.model dac dac_bridge\nr3 q o 10k\n";
    for (const std::string& c : {circuit, circuit + digital}) {
        for (const char* analysis : {".op", ".dc v1 -1 1.5 0.05", ".ac dec 3 1 1meg", ".tran 5u 1m"}) {
            NgspiceRunner ngspice;
            const std::string deck = c + analysis + "\n.end\n";
            const DataFile file("table.cir", deck);
            Simulator sim;
            auto ckt = sim.parse(deck);
            const auto run = sim.run(ckt);
            // The nodes e1_int1 and e1_int2 of 47's translation are not results.
            const auto same = [&](const auto& expected, const auto& actual) {
                for (const char* node : {"in", "t", "o"})
                    EXPECT_EQ(expected.voltage(node), actual.voltage(node)) << analysis << node;
            };
            if (std::string(analysis).rfind(".op", 0) == 0)
                same(ngspice.run_dc(file.path), std::get<DCResult>(run.analysis));
            else if (std::string(analysis).rfind(".dc", 0) == 0)
                same(ngspice.run_dc_sweep(file.path), std::get<DCSweepResult>(run.analysis));
            else if (std::string(analysis).rfind(".ac", 0) == 0)
                same(ngspice.run_ac(file.path), std::get<ACResult>(run.analysis));
            else
                same(ngspice.run_transient(file.path), std::get<TransientResult>(run.analysis));
        }
    }
}

TEST(XspiceAnalogTables, XferTouchstoneFilesMatchNgspice47) {
    const DataFile two("two.s2p", kTwoPort), three("three.s3p", kThreePort);
    const std::string circuit = file_circuit(two.path, three.path);
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".ac dec 5 10 100k");
    live::expect_match(circuit, ".tran 10u 1m");
}

// 47 reads the unit of the option line and does not use it. A file in KHz
// gives what 47 gives for the same data in Hz.
TEST(XspiceAnalogTables, XferTouchstoneUnitScalesTheFrequency) {
    std::string khz = kTwoPort;
    const auto put = [&](const char* from, const char* to) {
        khz.replace(khz.find(from), std::string(from).size(), to);
    };
    put("# Hz S RI", "# KHz RI");
    put("\n100 ", "\n0.1 ");
    put("\n1000 ", "\n1 ");
    put("\n10000 ", "\n10 ");
    const DataFile two("hz.s2p", kTwoPort), scaled("khz.s2p", khz), three("three.s3p", kThreePort);
    live::expect_ac_equivalent(file_circuit(scaled.path, three.path),
                               file_circuit(two.path, three.path), ".ac dec 5 10 100k",
                               {"o1", "o2", "o3"});
}

// The messages of a table or file that cannot be used; the output stays 0.
TEST(XspiceAnalogTables, XferBadTablesGiveZeroAndAMessage) {
    const auto check = [](const std::string& params, const std::string& message) {
        const std::string circuit = "bad\nv1 in 0 1 ac 1\na1 in o m\n.model m xfer(" + params +
                                    ")\nr1 o 0 1k\n";
        // NgspiceRunner takes 47's "Can not open file" for a failed run.
        if (message.rfind("Can not open", 0) != 0) live::expect_match(circuit, ".ac dec 1 1 10");
        Simulator sim;
        auto ckt = sim.parse(circuit + ".op\n.end\n");
        const auto run = sim.run(ckt);
        const auto& op = std::get<DCResult>(run.analysis);
        EXPECT_EQ(op.voltage("o"), 0.0);
        bool found = false;
        for (const std::string& w : op.status.warnings)
            found = found || w.find(message) != std::string::npos;
        EXPECT_TRUE(found) << message;
    };
    check("table=[3 1 0 2 1 0]", "badly formed table");
    check("table=[1 1 0 2 1 0] span=3 offset=2", "impossible span/offset");
    check("file=\"/nonexistent.s2p\"", "Can not open file /nonexistent.s2p");
    check("table=[1 1 0] file=\"/nonexistent.s2p\"", "both file and table");
}

TEST(XspiceAnalogTables, PwlShortYArrayIsRefused) {
    NetlistParser p;
    try {
        p.parse("t\nv1 a 0 1\na1 a b m\n.model m pwl(x_array=[0 1 2] y_array=[0 1])\n"
                "r1 b 0 1k\n.op\n.end\n");
        FAIL() << "expected an error";
    } catch (const UnsupportedInputError& e) {
        EXPECT_NE(std::string(e.what()).find("y_array has fewer values"), std::string::npos)
            << e.what();
    }
}
