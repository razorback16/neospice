// The uniform RC line (U element, URC model) against the linked ngspice 47.
// URCsetup builds the line from resistors and capacitors or diodes, so every
// vector of both simulators is compared, the nodes of the line included.
#include "framework/live_reference.hpp"

#include "core/circuit.hpp"
#include "devices/urc.hpp"

#include <initializer_list>
#include <string>

using namespace neospice;

namespace {

void expect_all(const std::string& circuit, std::initializer_list<const char*> analyses) {
    for (const char* a : analyses) live::expect_match(circuit, a);
}

template <class Error>
std::string error_of(const std::string& deck) {
    Simulator sim;
    try {
        (void)sim.parse(deck);
    } catch (const Error& e) {
        return e.what();
    }
    return {};
}

} // namespace

// N on the card, N from FMAX, two models, and a behavioral source whose
// current equation follows the nodes of the lines.
TEST(Urc, CapacitorLines) {
    expect_all("urc capacitors\n"
               "v1 in 0 dc 1 ac 1 pulse(0 1 1u 1u 1u 10u 40u)\n"
               "r1 in a 50\n"
               "u1 a b 0 um l=2\n"
               "u2 b c 0 um l=1 n=4\n"
               "u3 b d g u2 l=3\n"
               "rg g 0 10\n"
               "b1 q 0 v=v(c)*2\n"
               "rq q 0 1k\nrl c 0 1k\nrd d 0 1k\n"
               ".model um urc k=2 fmax=1e6 rperl=100 cperl=1n\n"
               ".model u2 urc k=1.3 fmax=3e5 rperl=700 cperl=300p\n",
               {".op", ".dc v1 -1 1 0.5", ".tran 1u 50u", ".tran 1u 50u uic",
                ".ac dec 5 1 1e7", ".noise v(c) v1 dec 5 1 1e7"});
}

// ISPERL: diodes with AREA from the taper, below and above the threshold.
TEST(Urc, DiodeLines) {
    expect_all("urc diodes\n"
               "v1 in 0 dc 0.4 ac 1 sin(0.5 1 50meg)\n"
               "r1 in a 50\n"
               "u1 a b 0 ud l=2 n=5\n"
               "u2 b c 0 ud2 l=5\n"
               "rl c 0 5k\n"
               ".model ud urc k=1.7 rperl=300 cperl=2p isperl=1e-13 rsperl=3\n"
               ".model ud2 urc fmax=1e10 isperl=1e-15\n",
               {".op", ".dc v1 -1 1.2 0.1", ".tran 1n 60n", ".ac dec 5 1 1e9",
                ".noise v(c) v1 dec 2 1 1e9", ".temp 85\n.op", ".temp -30\n.ac dec 5 1k 1e9",
                ".dc temp -20 100 40"});
}

// The nodes and elements of a line in a subcircuit take its hierarchical name.
TEST(Urc, SubcircuitAndSharedCommonNode) {
    expect_all("urc in a subcircuit\n"
               ".param len=20m\n"
               ".subckt utm in out gnd1\n"
               "u1 in out gnd1 urcmod l={len}\n"
               ".model urcmod urc cperl=100p rperl=100k fmax=10g\n"
               ".ends\n"
               "x1 p q 0 utm\n"
               "x2 q r c utm\n"
               "rc c 0 1k\nr3 r 0 100k\n"
               "vs p 0 dc 0 ac 1 pulse(0 5 15.9n 0.2n 0.2n 15.8n 32n)\n",
               {".op", ".tran 0.2n 47n 0 0.1n", ".ac dec 3 1k 1g"});
    Simulator sim;
    const auto ckt = sim.parse("names\n.subckt s a b\nu1 a b 0 um l=1 n=2\n.model um urc\n.ends\n"
                               "x1 1 2 s\nv1 1 0 1\nr1 2 0 1\n.op\n.end\n");
    const auto names = ckt.node_names();
    EXPECT_NE(std::find(names.begin(), names.end(), "u.x1.u1#hi1"), names.end());
    const auto* line = dynamic_cast<const UrcLine*>(ckt.find_device_ptr("x1.u1"));
    ASSERT_NE(line, nullptr);
    EXPECT_EQ(line->lumps(), 2);
    EXPECT_EQ(ckt.device_info("x1.u1").type, "U");
}

// inp2u.c and INPdevParse: a leading bare number is read and ignored, N is
// rounded, the length defaults to 0 and may be negative, N=0 makes no element.
TEST(Urc, CardForms) {
    for (const char* card : {"um 5 l=1", "um l 2 n 2.7", "um", "um l=1 n=0", "um l=-1 n=3"})
        live::expect_match(std::string("urc card ") + card +
                               "\nv1 in 0 1\nr1 in a 50\nu1 a buf 0 " + card +
                               "\nr2 buf 0 1k\nr3 a buf 1meg\n.model um urc k=2 rperl=100 urc\n",
                           ".op");
    // A node named like a PSpice digital primitive.
    live::expect_match("urc on node buf\nv1 in 0 1\nr1 in buf 50\nu1 buf b 0 um l=1\nr2 b 0 1k\n"
                       ".model um urc\n",
                       ".op");
}

// The cards ngspice 47 stops on, with its reasons.
TEST(Urc, RefusedCards) {
    const auto deck = [](const std::string& card) {
        return "urc\nv1 a 0 1\n" + card + "\nr2 b 0 1k\n.model um urc\n.model rm r\n.op\n.end\n";
    };
    const auto message = [&](const std::string& card) { return error_of<ParseError>(deck(card)); };
    EXPECT_NE(message("u1 a b 0 um l=1 m=2").find("unknown parameter (m)"), std::string::npos);
    EXPECT_NE(message("u1 a b 0 um l=1 7").find("unknown parameter (7)"), std::string::npos);
    EXPECT_NE(message("u1 a b 0 none l=1").find("Unable to find definition of model"),
              std::string::npos);
    EXPECT_NE(message("u1 a b 0 rm l=1").find("incorrect model type"), std::string::npos);
    EXPECT_NE(message("u1 a b").find("three nodes"), std::string::npos);
    EXPECT_NE(message("u1 inv a b 0 1 2 io").find("digital primitive"), std::string::npos);
    EXPECT_NE(error_of<UnsupportedInputError>(
                  "urc\nv1 a 0 1\nu1 a b 0 um\nr2 b 0 1k\n.model um urc rperl={temper}\n.op\n.end\n")
                  .find("temperature expressions on URC models"),
              std::string::npos);
}
