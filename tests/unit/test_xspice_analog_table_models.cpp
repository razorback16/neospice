// The XSPICE analog code models table2d and table3d (ngspice 47
// xspice/icm/table) against the linked ngspice 47: operating point, DC sweeps
// inside and outside the table, AC and transient, the ENO orders, the port
// types, the data file lookup and its format, and the messages of a bad file.
// Where 47 has a defect or undefined behavior that neospice does not copy, the
// test checks the message or compares with an equivalent circuit
// (docs/source-compatibility.md).
#include "framework/live_reference.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace neospice;

namespace {

std::string temp_dir() {
    static const std::string dir = [] {
        const std::string d =
            ::testing::TempDir() + "/neospice_tablemodel_" + std::to_string(::getpid());
        std::filesystem::create_directories(d);
        return d;
    }();
    return dir;
}

void write_file(const std::string& name, const std::string& text) {
    std::ofstream(temp_dir() + "/" + name) << text;
}

std::string g17(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

std::string join(const std::vector<double>& v) {
    std::string s;
    for (double x : v) s += (s.empty() ? "" : " ") + g17(x);
    return s;
}

// A smooth function with a different slope everywhere.
double f2(double x, double y) { return std::sin(x) * y + 0.1 * x * x - 0.3 * y; }

// A polynomial of degree two in every variable: the ENO interpolation of order
// three or more is exact for it, so the derivatives do not depend on the
// stencil.
double f3(double x, double y, double z) {
    return 1 + 0.5 * x + y + z + 0.3 * y * z + 0.2 * (y * y + z * z) + 0.1 * x * (y + z) +
           0.05 * x * x;
}

const std::vector<double> kX2 = {0, 0.5, 1.2, 2, 2.9, 4, 5.5};
const std::vector<double> kY2 = {-1, 0, 0.7, 1.5, 2.2, 3, 4.1, 5};

std::string table2d_text() {
    std::string t = "* 2d test table\n* sizes\n" + std::to_string(kX2.size()) + "\n" +
                    std::to_string(kY2.size()) + "\n* x\n" + join(kX2) + "\n* y\n" + join(kY2) +
                    "\n* data\n";
    for (double y : kY2) {
        std::vector<double> row;
        for (double x : kX2) row.push_back(f2(x, y));
        t += join(row) + "\n";
    }
    return t;
}

// Axes of different sizes; every axis has at least 2*order-2 = 6 values for
// order 4 except x, which needs 4.
const std::vector<double> kX3 = {0, 1, 2.5, 3, 4.2};
const std::vector<double> kY3 = {0, 0.5, 1.5, 2, 3.2, 4};
const std::vector<double> kZ3 = {-1, 0, 1, 2.5, 3, 4.5};

std::string table3d_text(const std::vector<double>& xs, const std::vector<double>& ys,
                         const std::vector<double>& zs) {
    std::string t = "* 3d test table\n" + std::to_string(xs.size()) + "\n" +
                    std::to_string(ys.size()) + "\n" + std::to_string(zs.size()) + "\n" + join(xs) +
                    "\n" + join(ys) + "\n" + join(zs) + "\n";
    for (double z : zs) {
        t += "* z=" + g17(z) + "\n";
        for (double y : ys) {
            std::vector<double> row;
            for (double x : xs) row.push_back(f3(x, y, z));
            t += join(row) + "\n";
        }
    }
    return t;
}

void write_tables() {
    write_file("t2.table", table2d_text());
    write_file("t3.table", table3d_text(kX3, kY3, kZ3));
    const std::vector<double> sym = {0, 0.5, 1.2, 2, 3, 4};
    write_file("t3s.table", table3d_text(sym, sym, sym));
}

// `circuit` with every '@' (a data file name) replaced by the test directory.
std::string with_files(std::string circuit) {
    write_tables();
    for (std::size_t at; (at = circuit.find('@')) != std::string::npos;)
        circuit.replace(at, 1, temp_dir() + "/");
    return circuit;
}

void expect_all_analyses(const std::string& circuit) {
    live::expect_match(circuit, ".op");
    live::expect_match(circuit, ".dc v1 -1 7 0.25");
    live::expect_match(circuit, ".dc v2 -2 6 0.4 v1 0.5 4 1.5");
    live::expect_match(circuit, ".ac dec 5 1 1meg");
    live::expect_match(circuit, ".tran 5u 1m");
    live::expect_match(circuit, ".tran 2u 600u 100u 3u");
}

// The run ends with the messages that hold `text`.
void expect_refused(const std::string& deck, const std::string& text) {
    SCOPED_TRACE(text);
    Simulator sim;
    auto ckt = sim.parse(deck + ".op\n.end\n");
    try {
        (void)sim.run(ckt);
        FAIL() << "expected an error with: " << text;
    } catch (const RunTerminatedError& e) {
        std::string all;
        for (const auto& m : e.messages()) all += m.text;
        EXPECT_NE(all.find(text), std::string::npos) << all;
        EXPECT_EQ(e.exit_code(), 1);
    }
}

// A table2d with the given file text, wired to two voltage sources.
std::string deck2(const std::string& table_name, const std::string& params = "order=2") {
    return "* bad table\nv1 x 0 dc 1.2\nv2 y 0 dc 0.7\na1 x y o t\n.model t table2d(file=\"" +
           temp_dir() + "/" + table_name + "\" " + params + ")\nr1 o 0 1k\n";
}

const std::string kTable2d = R"(* table2d, voltage and current ports, three orders
v1 x 0 dc 1.2 ac 1 sin(1.5 2.5 1k)
v2 y 0 dc 0.7 ac 0.5 pulse(-0.5 4 20u 100u 100u 300u 800u)
r1 x 0 1k
r2 y 0 1k
a1 x y o1 t1
.model t1 table2d(file="@t2.table" order=3 gain=2 offset=0.1)
r3 o1 0 1k
a2 %vd(x 0) %vd(y 0) %vd(o2 0) t2
.model t2 table2d(file="@t2.table" order=2)
r4 o2 0 2k
a3 %vd(x y) %vd(y 0) %id(o3 p) t3
.model t3 table2d(file="@t2.table" order=4 gain=-0.5)
r5 o3 p 100
r6 p 0 1k
i3 0 ci dc 1.2 ac 1 sin(1.2 1 3k)
a4 %i(ci) %vd(y 0) o4 t4
.model t4 table2d(file="@t2.table" order=3 verbose=2)
r7 o4 0 1k
)";

const std::string kTable2dOutside = R"(* table2d, biased outside the table
v1 x 0 dc 6.4 ac 1 sin(5 3 1k)
v2 y 0 dc -1.3 ac 0.5 pulse(-2 6 20u 100u 100u 300u 800u)
a1 x y o1 t1
.model t1 table2d(file="@t2.table" order=3 verbose=1)
r3 o1 0 1k
)";

const std::string kTable3d = R"(* table3d, voltage and current ports
v1 x 0 dc 1.2 ac 1 sin(1.5 2.5 1k)
v2 y 0 dc 0.7 ac 0.5 pulse(-0.5 5 20u 100u 100u 300u 800u)
v3 z 0 dc 1.1 ac 0.25 sin(1.5 2 2.3k)
r1 x 0 1k
a1 x y z o1 t1
.model t1 table3d(file="@t3.table" order=3 gain=2 offset=0.1)
r3 o1 0 1k
a2 %vd(x 0) %vd(y 0) %vd(z 0) %vd(o2 0) t2
.model t2 table3d(file="@t3.table" order=2)
r4 o2 0 2k
a3 %vd(x y) %vd(y 0) %vd(z 0) %id(o3 p) t3
.model t3 table3d(file="@t3.table" order=4 gain=-0.5)
r5 o3 p 100
r6 p 0 1k
i3 0 ci dc 1.2 sin(1.2 1 3k)
a4 %i(ci) %vd(y 0) %vd(z 0) o4 t4
.model t4 table3d(file="@t3.table" order=3 verbose=2)
r7 o4 0 1k
)";

const std::string kTable3dOutside = R"(* table3d, biased outside the table
v1 x 0 dc 5.4 sin(5 3 1k)
v2 y 0 dc -1.3 pulse(-2 6 20u 100u 100u 300u 800u)
v3 z 0 dc 6 sin(5 3 2.3k)
a1 x y z o1 t1
.model t1 table3d(file="@t3.table" order=3 verbose=1)
r3 o1 0 1k
)";

// The noise analysis of `circuit` (a deck without its analysis card) against
// ngspice 47.
void expect_noise(const std::string& circuit, const std::string& card) {
    SCOPED_TRACE(circuit.substr(0, circuit.find('\n')));
    static int serial = 0;
    const std::string path = ::testing::TempDir() + "/neospice_noise_" + std::to_string(::getpid()) +
                             "_" + std::to_string(serial++) + ".cir";
    std::ofstream(path) << circuit << card << "\n.end\n";
    NgspiceRunner ngspice;
    const auto expected = ngspice.run_noise(path);
    Simulator sim;
    auto ckt = sim.load(path);
    const auto run = sim.run(ckt);
    std::remove(path.c_str());
    ASSERT_TRUE(std::holds_alternative<NoiseResult>(run.analysis));
    const auto cmp = compare_noise(expected, std::get<NoiseResult>(run.analysis), {1e-13, 1e-30});
    EXPECT_FALSE(cmp.signals.empty());
    EXPECT_TRUE(cmp.passed) << cmp.worst_signal << ": " << cmp.worst_error;
}

}  // namespace

TEST(XspiceTable, Table2dMatchesNgspice47) { expect_all_analyses(with_files(kTable2d)); }

TEST(XspiceTable, Table2dOutsideTheTable) {
    const std::string deck = with_files(kTable2dOutside);
    live::expect_match(deck, ".op");
    live::expect_match(deck, ".dc v1 -3 9 0.5");
    live::expect_match(deck, ".ac dec 3 1 1meg");
    live::expect_match(deck, ".tran 5u 1m");
}

TEST(XspiceTable, Table3dMatchesNgspice47) {
    const std::string deck = with_files(kTable3d);
    live::expect_match(deck, ".op");
    live::expect_match(deck, ".dc v1 -1 7 0.25");
    live::expect_match(deck, ".dc v2 -2 6 0.4 v1 0.5 4 1.5");
    live::expect_match(deck, ".tran 5u 1m");
    live::expect_match(deck, ".tran 2u 600u 100u 3u");
}

TEST(XspiceTable, Table3dOutsideTheTable) {
    const std::string deck = with_files(kTable3dOutside);
    live::expect_match(deck, ".op");
    live::expect_match(deck, ".dc v1 -3 9 0.5");
    live::expect_match(deck, ".tran 5u 1m");
}

// 47 stores the AC gain of the z input in the place of the y input and leaves
// the z input without one. neospice stores both. The table is symmetric in y
// and z, so that the gain of one input in 47 is the gain of the other in the
// deck with the two inputs exchanged.
TEST(XspiceTable, Table3dAcGainsOfAllInputs) {
    write_tables();
    const std::string head = "* table3d ac\nv1 x 0 dc 1.2";
    const std::string tail = "\nr1 o 0 1k\n";
    const std::string model = ".model t table3d(file=\"" + temp_dir() + "/t3s.table\" order=3)\n";
    const auto deck = [&](const std::string& ax, const std::string& ay, const std::string& az,
                          const char* a1) {
        return head + ax + "\nv2 y 0 dc 0.7" + ay + "\nv3 z 0 dc 1.3" + az + "\n" + a1 + "\n" +
               model + tail;
    };
    // x: the same in both.
    live::expect_match(deck(" ac 1", "", "", "a1 x y z o t"), ".ac dec 3 10 1meg");
    // z: neospice's gain of the z input is 47's gain of the input called iny
    // in the deck whose ac source sits on y.
    live::expect_ac_equivalent(deck("", "", " ac 1", "a1 x y z o t"),
                               deck("", " ac 1", "", "a1 x y z o t"), ".ac dec 3 10 1meg", {"o"});
    // y: the gain of the y input is that of the z input of the deck with y
    // and z exchanged, which 47 stores in the place of its y input, the node
    // that the exchanged deck wires to z.
    live::expect_ac_equivalent(deck("", " ac 1", "", "a1 x y z o t"),
                               deck("", "", " ac 1", "a1 x z y o t"), ".ac dec 3 10 1meg", {"o"});
}

TEST(XspiceTable, DataFileFormat) {
    // Comments, tabs, commas and parentheses as separators, engineering
    // suffixes, a value that is not a number (read as 0), and rows without a
    // newline at the end.
    write_file("fmt.table",
               "* comment\n4\n* another\n3\n0, 1m 2k\t3meg\n0 (1) 2\n* data\n1 2 3 4\n"
               "1.5e0 2 3 4x\n\t0.1 abc 2 3");
    write_file("crlf.table",
               "4\r\n3\r\n0 1 2 3\r\n0 1 2\r\n0 1 2 3\r\n1 2 3 4\r\n2 3 4 5\r\n");
    write_file("blank.table", "\n4\n3\n\n\n0 1 2 3\n0 1 2\n\n0 1 2 3\n1 2 3 4\n\n\n2 3 4 5\n\n");
    // Fewer rows than the table has leave the rest at zero.
    write_file("fewrows.table", "4\n3\n0 1 2 3\n0 1 2\n0 1 2 3\n1 2 3 4\n");
    // A comment as the last line: 47 reports too little data and goes on without a table.
    write_file("trail.table", "4\n3\n0 1 2 3\n0 1 2\n0 1 2 3\n1 2 3 4\n2 3 4 5\n* end\n");
    for (const char* name : {"fmt.table", "crlf.table", "blank.table", "fewrows.table"}) {
        const std::string deck = deck2(name);
        live::expect_match(deck, ".op");
        live::expect_match(deck, ".dc v1 -1 4 0.5");
    }
    live::expect_match(deck2("trail.table"), ".op");
    live::expect_match(deck2("trail.table"), ".dc v1 -1 4 0.5");
}

TEST(XspiceTable, FileLookup) {
    write_tables();
    // The deck of live::expect_match is written to the temporary directory.
    const std::string base = ::testing::TempDir() + "/";
    std::filesystem::copy_file(temp_dir() + "/t2.table", base + "lookup_t2.table",
                               std::filesystem::copy_options::overwrite_existing);
    const auto deck = [](const std::string& file) {
        return "* lookup\nv1 x 0 dc 1.2\nv2 y 0 dc 0.7\na1 x y o t\n.model t table2d(file=\"" +
               file + "\" order=3)\nr1 o 0 1k\n";
    };
    // In the directory of the deck.
    live::expect_match(deck("lookup_t2.table"), ".op");
    std::filesystem::remove(base + "lookup_t2.table");
    // Otherwise in NGSPICE_INPUT_DIR.
    std::filesystem::create_directories(temp_dir() + "/inputdir");
    std::filesystem::copy_file(temp_dir() + "/t2.table", temp_dir() + "/inputdir/only.table",
                               std::filesystem::copy_options::overwrite_existing);
    expect_refused(deck("only.table"), "cannot open file only.table");
    ::setenv("NGSPICE_INPUT_DIR", (temp_dir() + "/inputdir").c_str(), 1);
    live::expect_match(deck("only.table"), ".op");
    ::unsetenv("NGSPICE_INPUT_DIR");
}

TEST(XspiceTable, BadFilesEndTheRun) {
    const auto table = [](const std::string& name, const std::string& text) {
        write_file(name, text);
        return name;
    };
    const std::string body = "0 1 2 3\n1 2 3 4\n2 3 4 5\n";
    expect_refused(deck2(table("x_many.table", "4\n3\n0 1 2 3 4\n0 1 2\n" + body)),
                   "Too many numbers in x row.");
    expect_refused(deck2(table("x_few.table", "4\n3\n0 1 2\n0 1 2\n" + body)),
                   "Not enough numbers in x row.");
    expect_refused(deck2(table("y_many.table", "4\n3\n0 1 2 3\n0 1 2 3\n" + body)),
                   "Too many numbers in y row.");
    expect_refused(deck2(table("y_few.table", "4\n3\n0 1 2 3\n0 1\n" + body)),
                   "Not enough numbers in y row.");
    expect_refused(deck2(table("row_long.table", "4\n3\n0 1 2 3\n0 1 2\n0 1 2 3 4\n1 2 3 4\n")),
                   "Too many numbers in y row no. 1.");
    expect_refused(deck2(table("row_short.table", "4\n3\n0 1 2 3\n0 1 2\n0 1 2 3\n1 2 3\n")),
                   "Not enough numbers in y row no. 2.");
    expect_refused(deck2("missing.table"), "cannot open file " + temp_dir() + "/missing.table");
    // 47 stops with a segmentation fault in the next four.
    expect_refused(deck2(table("rows_many.table", "4\n3\n0 1 2 3\n0 1 2\n" + body + "3 4 5 6\n")),
                   "rows_many.table.");
    expect_refused(deck2(table("small_y.table", "4\n1\n0 1 2 3\n0\n0 1 2 3\n")),
                   "eno2 initialization failure.");
    expect_refused(deck2(table("order3.table", "4\n3\n0 1 2 3\n0 1 2\n" + body), "order=3"),
                   "ng=4 is too big");
    expect_refused(deck2(table("small_x.table", "2\n4\n0 1\n0 1 2 3\n0 1\n1 2\n2 3\n3 4\n"),
                         "order=3"),
                   "eno2 initialization failure.");
    // 47 computes with arrays that have no values; neospice ends the run.
    expect_refused(deck2(table("header.table", "4\n3\n0 1 2 3\n")), "Not enough data in file");
    expect_refused(deck2(table("empty.table", "")), "eno2 initialization failure.");
    // The order is raised to 2.
    write_file("ord1.table", "4\n3\n0 1 2 3\n0 1 2\n" + body);
    live::expect_match(deck2("ord1.table", "order=1"), ".op");

    const std::string t3 = "* bad table\nv1 x 0 dc 1.2\nv2 y 0 dc 0.7\nv3 z 0 dc 1.1\na1 x y z o "
                           "t\nr1 o 0 1k\n.model t table3d(file=\"" +
                           temp_dir() + "/";
    const auto deck3 = [&](const std::string& name, const std::string& params = "order=2") {
        return t3 + name + "\" " + params + ")\n";
    };
    const std::string head = "3\n2\n3\n0 1 2\n0 1\n0 1 2\n";
    expect_refused(deck3(table("z_missing.table", head + "0 1 2\n1 2 3\n")),
                   "Not enough data in file");
    expect_refused(deck3(table("z_many.table", "3\n2\n3\n0 1 2 3\n0 1\n0 1 2\n")),
                   "Too many numbers in x row.");
    expect_refused(deck3(table("z_row.table", head + "0 1 2\n1 2\n0 1 2\n1 2 3\n0 1 2\n1 2 3\n")),
                   "Not enough numbers in y row no. 1 of table 0.");
    expect_refused(deck3(table("z_long.table", head + "0 1 2 3\n")),
                   "Too many numbers in y row no. 0 of table 0.");
    expect_refused(deck3("missing3.table"), "cannot open file " + temp_dir() + "/missing3.table");
    expect_refused(deck3(table("order3d.table", head + "0 1 2\n1 2 3\n0 1 2\n1 2 3\n0 1 2\n1 2 3\n"),
                         "order=3"),
                   "ng=4 is too big");
    expect_refused(deck3(table("empty3.table", "")), "eno3 initialization failure.");
}

TEST(XspiceTable, UicNoiseAndTransferFunction) {
    const std::string deck2d = with_files(kTable2d);
    live::expect_match(deck2d, ".tran 5u 1m uic");
    expect_noise(deck2d, ".noise v(o1) v1 dec 3 10 1meg");
    const std::string deck3d = with_files(kTable3d);
    live::expect_match(deck3d, ".tran 5u 1m uic");
    expect_noise(deck3d, ".noise v(o1) v1 dec 3 10 1meg");
}
