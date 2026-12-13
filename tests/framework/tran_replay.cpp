// Kernel replay of the transient event-trace goldens. See tran_replay.hpp.
//
// ngspice 47 citations are relative to third_party/ngspice47-reference/
// source/src; dctran.c is spicelib/analysis/dctran.c.
#include "framework/tran_replay.hpp"

#include "api/neospice.hpp"
#include "core/circuit.hpp"
#include "core/matrix.hpp"
#include "core/timestep.hpp"
#include "core/tran_event_hooks.hpp"
#include "devices/xspice_hybrid/xspice_hybrid.hpp"
#include "event/event_op.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"
#include "event/trace_writer.hpp"
#include "framework/evt_trace.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

namespace neospice::test::tran_replay {

namespace et = neospice::test::evt_trace;
namespace fs = std::filesystem;
using event::EventKernel;
using event::MifConnData;
using event::MifInfo;
using event::MifInstance;
using event::MifPortData;
using event::MifPortType;
namespace ckt_mode = event::ckt_mode;

namespace {

const char* const kCorpusToken = "__KICAD_MODELS_ROOT__";
const char* const kDeckDirToken = "__DECK_DIR__";

std::string read_file(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void replace_all(std::string& s, const std::string& from, const std::string& to) {
    for (std::size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size()))
        s.replace(p, from.size(), to);
}

bool has_tran_card(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        std::size_t i = line.find_first_not_of(" \t");
        if (i == std::string::npos) continue;
        std::string w = line.substr(i, 5);
        for (char& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (w == ".tran" && (line.size() == i + 5 || std::isspace(static_cast<unsigned char>(line[i + 5]))))
            return true;
    }
    return false;
}

// The deck of golden `stem` in `dir` or dir/examples (.cir, .deck).
std::string deck_for(const fs::path& dir, const std::string& stem) {
    for (const fs::path& d : {dir, dir / "examples"}) {
        if (!fs::is_directory(d)) continue;
        std::vector<fs::path> files;
        for (const auto& e : fs::directory_iterator(d))
            if (e.is_regular_file()) files.push_back(e.path());
        std::sort(files.begin(), files.end());
        for (const fs::path& p : files)
            if (p.stem() == stem && (p.extension() == ".cir" || p.extension() == ".deck"))
                return p.string();
    }
    return {};
}

std::string hex(double d) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%a", d);
    return buf;
}

// Records compare field by field in order, except `n` and analog_call's
// `noncon`. Returns "" when equal, else the first differing field.
std::string record_diff(const et::Value& g, const et::Value& o) {
    const bool analog_call = g.has("r") && g["r"].str() == "analog_call";
    auto keep = [&](const std::string& k) { return k != "n" && !(analog_call && k == "noncon"); };
    std::vector<const std::pair<std::string, et::Value>*> a, b;
    for (const auto& m : g.members())
        if (keep(m.first)) a.push_back(&m);
    for (const auto& m : o.members())
        if (keep(m.first)) b.push_back(&m);
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        if (i >= a.size()) return "extra field '" + b[i]->first + "'";
        if (i >= b.size()) return "missing field '" + a[i]->first + "'";
        if (a[i]->first != b[i]->first)
            return "field '" + a[i]->first + "' vs '" + b[i]->first + "'";
        const std::string x = a[i]->second.dump(), y = b[i]->second.dump();
        if (x != y) return "field '" + a[i]->first + "': " + x + " vs " + y;
    }
    return {};
}

std::string strip_n(const et::Value& v) {
    std::string s = "{";
    bool first = true;
    for (const auto& m : v.members()) {
        if (m.first == "n") continue;
        s += (first ? "" : ",") + ("\"" + m.first + "\":") + m.second.dump();
        first = false;
    }
    return s + "}";
}

std::vector<std::string> message_lines(const std::string& text) {
    std::vector<std::string> out;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        if (line.rfind("Instance: ", 0) == 0) out.push_back(line);
    return out;
}

bool ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

// A copy of a deck without the syntax the replay works around (see
// load_circuit): every .control ... .endc block removed, and in every
// PWL( ... ) the parentheses around point pairs removed (PWL( (0 0) (1 1) )
// becomes PWL( 0 0 1 1 ), continuation lines kept). `notes` gets one line per
// kind of change.
std::string normalize_deck(const std::string& text, std::vector<std::string>& notes) {
    std::string out;
    std::istringstream in(text);
    std::string line;
    bool in_control = false, stripped = false;
    while (std::getline(in, line)) {
        std::string w;
        const std::size_t b = line.find_first_not_of(" \t");
        if (b != std::string::npos) w = line.substr(b, 8);
        for (char& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (!in_control && w.rfind(".control", 0) == 0) {
            in_control = stripped = true;
            continue;
        }
        if (in_control) {
            if (w.rfind(".endc", 0) == 0) in_control = false;
            continue;
        }
        out += line + "\n";
    }
    if (stripped) notes.push_back("removed .control block");
    bool flattened = false;
    for (std::size_t p = 0; p + 3 < out.size(); ++p) {
        if (std::tolower(static_cast<unsigned char>(out[p])) != 'p' ||
            std::tolower(static_cast<unsigned char>(out[p + 1])) != 'w' ||
            std::tolower(static_cast<unsigned char>(out[p + 2])) != 'l')
            continue;
        if (p > 0 && ident_char(out[p - 1])) continue;
        std::size_t q = p + 3;
        while (q < out.size() && (out[q] == ' ' || out[q] == '\t')) ++q;
        if (q >= out.size() || out[q] != '(') continue;
        int depth = 0;
        for (std::size_t k = q; k < out.size(); ++k) {
            if (out[k] == '(') {
                if (++depth >= 2) {
                    out[k] = ' ';
                    flattened = true;
                }
            } else if (out[k] == ')') {
                if (depth-- >= 2) {
                    out[k] = ' ';
                } else {
                    break;
                }
            }
        }
    }
    if (flattened) notes.push_back("PWL point pairs without parentheses");
    return out;
}

// The replay stopped at a difference; Result holds it.
struct Diverged {};

class Replay {
public:
    Replay(const Case& c, const Options& opts, Result& res) : c_(c), opts_(opts), res_(res) {}

    ~Replay() {
        if (kernel_) {
            kernel_->set_trace_sink(nullptr);
            kernel_->set_analog_services(nullptr);
        }
        hooks_.reset();
        writer_.reset();  // fclose of the memory stream
        std::free(mem_buf_);
        if (!tmp_deck_.empty()) {
            std::error_code ec;
            fs::remove(tmp_deck_, ec);
        }
    }

    void run();

private:
    const Case& c_;
    const Options& opts_;
    Result& res_;

    std::vector<et::Record> golden_;
    std::string tmp_deck_;
    Circuit ckt_;
    EventKernel* kernel_ = nullptr;

    // The produced trace: EventTraceWriter into a memory stream, parsed back
    // after every flush and compared with the golden at the same position.
    char* mem_buf_ = nullptr;
    std::size_t mem_size_ = 0;
    std::FILE* mem_ = nullptr;
    std::unique_ptr<event::EventTraceWriter> writer_;
    std::size_t parsed_ = 0;
    std::size_t produced_ = 0;
    std::vector<et::Value> produced_history_;

    // Transient job.
    std::unique_ptr<BreakpointTable> breaks_;
    std::unique_ptr<TranEventHooks> hooks_;
    TranCmd tran_;
    double max_step_ = 0.0;   // CKTmaxStep (traninit.c:23-33)
    double delmin_ = 0.0;     // CKTdelmin (traninit.c:35)
    double min_break_ = 0.0;  // CKTminBreak (dctran.c:160-164)
    int max_order_ = 2;       // CKTmaxOrder
    // DCtran's CKTcircuit fields and locals.
    double time_ = 0.0;            // CKTtime
    double delta_ = 0.0;           // CKTdelta
    double save_delta_ = 0.0;      // CKTsaveDelta
    double delta_old_[7] = {};     // CKTdeltaOld
    int order_ = 1;                // CKTorder
    long mode_ = 0;                // CKTmode
    int brk_ = 0;                  // CKTbreak
    bool firsttime_ = true;

    // Hybrids.
    // An analog input's equations: the value is x[pos] - x[neg] (-1 is
    // ground).
    struct InputEqs {
        int32_t pos = -1;
        int32_t neg = -1;
    };
    struct Hybrid {
        XspiceHybridDevice* device = nullptr;
        std::vector<InputEqs> eqs;  // input equations, conn/port order
    };
    // Hybrids with event ports by instance index (EVTtermInsert); analog-only
    // instances by name, since MIFinit_inst gives each of them index 0
    // (mif_inp2.c:686) and the golden's analog_call records carry that index.
    std::map<int, Hybrid> event_hybrids_;
    std::map<std::string, Hybrid> analog_hybrids_;
    std::unique_ptr<NumericMatrix> mat_;
    std::vector<double> rhs_;
    std::vector<double> voltages_;

    // -------------------------------------------------------- comparison
    [[noreturn]] void diverge(const std::string& what) {
        res_.exact = false;
        if (res_.first_diff.empty()) {
            const std::size_t p = std::min(produced_, golden_.size());
            res_.first_diff_n = p < golden_.size() ? golden_[p].seq() : -1;
            std::string ctx;
            for (std::size_t i = (p >= 3 ? p - 3 : 0); i < p; ++i)
                ctx += "\n    before: " + strip_n(golden_[i].v);
            res_.first_diff = what + ctx;
        }
        throw Diverged{};
    }

    // Writes out what the writer holds and compares every new record.
    void sync() {
        writer_->flush();
        std::fflush(mem_);
        while (parsed_ < mem_size_) {
            const char* begin = mem_buf_ + parsed_;
            const void* nl = std::memchr(begin, '\n', mem_size_ - parsed_);
            if (!nl) break;
            const std::size_t len = static_cast<std::size_t>(static_cast<const char*>(nl) - begin);
            et::Value v = et::Value::parse(std::string_view(begin, len));
            parsed_ += len + 1;
            if (produced_ >= golden_.size())
                diverge("record after the golden's end: " + strip_n(v));
            const et::Value& g = golden_[produced_].v;
            std::string d = record_diff(g, v);
            if (!d.empty() && !opts_.save_from_golden && g["r"].str() == "node" &&
                d.rfind("field 'save'", 0) == 0)
                d.clear();
            // With save = true the history differs by design (D5).
            const bool both_history = g["r"].str() == "history" && v["r"].str() == "history";
            if (!d.empty() && !(both_history && !opts_.save_from_golden)) {
                diverge("golden n=" + std::to_string(golden_[produced_].seq()) + " " + d +
                        "\n    golden: " + strip_n(g) + "\n    ours:   " + strip_n(v));
            }
            const std::string& t = g["r"].str();
            if (t == "tran_plan") ++res_.time_points;
            if (t == "tran_step") ++res_.attempts;
            if (t == "history") produced_history_.push_back(std::move(v));
            ++produced_;
            res_.records_compared = static_cast<long>(produced_);
        }
    }

    // The golden record at the produced position (after sync), or null at
    // the end.
    const et::Record* next() {
        sync();
        return produced_ < golden_.size() ? &golden_[produced_] : nullptr;
    }

    // ------------------------------------------------------------- setup
    void load_circuit() {
        std::string deck_path = c_.deck;
        std::string text = read_file(deck_path);
        if (text.find(kCorpusToken) != std::string::npos ||
            text.find(kDeckDirToken) != std::string::npos) {
            const std::string corpus = models_dir();
            if (text.find(kCorpusToken) != std::string::npos && corpus.empty()) {
                res_.skipped = true;
                res_.skip_reason = "KiCad-Spice-Library Models directory not found";
                return;
            }
            replace_all(text, kCorpusToken, corpus);
            replace_all(text, kDeckDirToken, fs::absolute(fs::path(c_.deck)).parent_path().string());
            tmp_deck_ = (fs::temp_directory_path() /
                         ("neospice_tran_replay_" + std::to_string(::getpid()) + "_" + c_.stem + ".cir"))
                            .string();
            std::ofstream(tmp_deck_, std::ios::binary) << text;
            deck_path = tmp_deck_;
        }
        // The golden's -D options (invocation.json).
        const et::Value inv =
            et::Value::parse(read_file(c_.golden_dir + "/" + c_.stem + ".invocation.json"));
        std::vector<std::string> defines;
        const auto& args = inv["args"].array();
        for (std::size_t i = 0; i + 1 < args.size(); ++i)
            if (args[i].str() == "-D") defines.push_back(args[i + 1].str());
        auto load = [&](const std::string& path) {
            Simulator sim;
            for (const std::string& d : defines) sim.define_variable(d);
            ckt_ = sim.load(path);
            ckt_.finalize_if_needed();
        };
        try {
            load(deck_path);
        } catch (const std::exception& e) {
            const std::string what = e.what();
            if (what.find("does not implement the code model") != std::string::npos) {
                res_.skipped = true;
                res_.skip_reason = "front end: " + what;
                return;
            }
            // Deck syntax the neospice front end does not read yet and that
            // the replay does not need (the analog sources' values and
            // breakpoints come from the golden): .control blocks and PWL
            // points in parentheses. Normalize and load again.
            std::string norm = normalize_deck(text, res_.deck_notes);
            if (norm == text) throw;
            res_.deck_notes.insert(res_.deck_notes.begin(), "front end: " + what);
            if (tmp_deck_.empty())
                tmp_deck_ = (fs::temp_directory_path() /
                             ("neospice_tran_replay_" + std::to_string(::getpid()) + "_" + c_.stem +
                              ".cir"))
                                .string();
            std::ofstream(tmp_deck_, std::ios::binary) << norm;
            load(tmp_deck_);
        }
        kernel_ = ckt_.event_kernel();
        if (!kernel_) throw std::runtime_error("deck has no event kernel");
        event::apply_event_options(*kernel_, ckt_.options);
    }

    void setup_hybrids() {
        for (Device* dev : ckt_.device_load_order()) {
            auto* h = dynamic_cast<XspiceHybridDevice*>(dev);
            if (!h) continue;
            const MifInstance& inst = h->adapter().instance();
            Hybrid hy;
            hy.device = h;
            // The equations each analog input reads (MIFload, mifload.c:265-
            // 288): the node voltages of a voltage port, the ibranch of a
            // current port in MIFsetup branch order, the branch of the source
            // a %vnam port names (CKTfndBranch, mifsetup.c:368-377).
            std::size_t branch = 0;
            const auto& branches = h->adapter().branches();
            for (const MifConnData& conn : inst.conn) {
                if (conn.is_null) continue;
                for (const MifPortData& p : conn.port) {
                    if (p.is_null || event::is_event_port_type(p.type)) continue;
                    if (conn.is_output &&
                        (p.type == MifPortType::Voltage || p.type == MifPortType::DiffVoltage))
                        ++branch;
                    if (!conn.is_input) continue;
                    InputEqs e;
                    switch (p.type) {
                    case MifPortType::Voltage:
                    case MifPortType::DiffVoltage:
                    case MifPortType::Conductance:
                        e.pos = ckt_.node_index(p.pos_node_str);
                        if (!p.neg_node_str.empty()) e.neg = ckt_.node_index(p.neg_node_str);
                        break;
                    case MifPortType::Current:
                    case MifPortType::DiffCurrent:
                        if (branch >= branches.size())
                            throw std::runtime_error(inst.name + ": current input branch");
                        e.pos = branches[branch++];
                        break;
                    case MifPortType::VsourceCurrent: {
                        const Device* src = ckt_.find_device_ptr(p.vsource_str);
                        if (!src || src->branch_index() < 0)
                            throw std::runtime_error(inst.name + ": %vnam source " + p.vsource_str);
                        e.pos = src->branch_index();
                        break;
                    }
                    default:
                        throw std::runtime_error(inst.name + ": analog input port type");
                    }
                    hy.eqs.push_back(e);
                }
            }
            if (inst.event_driven)
                event_hybrids_[inst.inst_index] = std::move(hy);
            else
                analog_hybrids_[inst.name] = std::move(hy);
        }
        mat_ = std::make_unique<NumericMatrix>(ckt_.pattern());
        rhs_.assign(static_cast<std::size_t>(ckt_.num_vars()), 0.0);
        voltages_.assign(static_cast<std::size_t>(ckt_.num_vars()), 0.0);

        // The golden's first load calls the hybrids in the circuit's load
        // order (DEVices slots).
        std::vector<std::string> golden, ours;
        for (const et::Record& r : golden_) {
            if (r.type() != "analog_call") continue;
            const std::string name = r["name"].str();
            if (std::find(golden.begin(), golden.end(), name) != golden.end()) break;
            golden.push_back(name);
        }
        for (const Device* dev : ckt_.device_load_order())
            if (const auto* h = dynamic_cast<const XspiceHybridDevice*>(dev))
                ours.push_back(h->adapter().instance().name);
        if (!golden.empty() && ours != golden) {
            std::string g, o;
            for (const auto& s : golden) g += " " + s;
            for (const auto& s : ours) o += " " + s;
            diverge("hybrid load order: golden" + g + ", ours" + o);
        }
    }

    // One MIFload of hybrid `inst` with the golden's analog inputs `rec`
    // ("in", in conn/port order), in CKTmode `mode` at CKTtime `time` with
    // CKTdeltaOld `delta_old`.
    void analog_call(const et::Record& rec, long mode, double time, const double* delta_old) {
        Hybrid* hy = nullptr;
        auto an = analog_hybrids_.find(rec["name"].str());
        if (an != analog_hybrids_.end()) {
            hy = &an->second;
        } else {
            auto ev = event_hybrids_.find(static_cast<int>(rec["inst"].integer()));
            if (ev != event_hybrids_.end()) hy = &ev->second;
        }
        if (!hy) diverge("analog_call of a non-hybrid: " + strip_n(rec.v));
        IntegratorCtx ctx;
        ctx.mode = static_cast<int>(mode);
        ctx.current_time = time;
        for (int i = 0; i < 7; ++i) ctx.delta_old[i] = delta_old[i];
        ctx.options = &ckt_.options;
        const auto& ins = rec["in"].array();
        const auto& eqs = hy->eqs;
        if (ins.size() != eqs.size()) diverge("analog_call input count: " + strip_n(rec.v));
        // Solution values that give each input exactly: x[pos] - x[neg] ==
        // in, a ground equation reading 0.
        std::vector<int32_t> set;
        auto is_set = [&](int32_t eq) { return std::find(set.begin(), set.end(), eq) != set.end(); };
        auto value = [&](int32_t eq) { return eq < 0 ? 0.0 : voltages_[static_cast<std::size_t>(eq)]; };
        auto assign = [&](int32_t eq, double v) {
            if (eq < 0 || is_set(eq)) {
                if (value(eq) != v) diverge("analog inputs disagree on an equation: " + strip_n(rec.v));
                return;
            }
            voltages_[static_cast<std::size_t>(eq)] = v;
            set.push_back(eq);
        };
        for (std::size_t k = 0; k < eqs.size(); ++k) {
            const double in = ins[k].real();
            const InputEqs& e = eqs[k];
            if (e.neg < 0) {
                assign(e.pos, in);
            } else if (e.pos < 0) {
                assign(e.neg, -in);
            } else if (is_set(e.pos) && !is_set(e.neg)) {
                assign(e.neg, value(e.pos) - in);
            } else {
                if (!is_set(e.neg)) assign(e.neg, 0.0);
                assign(e.pos, in + value(e.neg));
            }
            if (value(e.pos) - value(e.neg) != in)
                diverge("analog input not representable: " + strip_n(rec.v));
        }
        const IntegratorCtx* saved = tls_integrator_ctx;
        tls_integrator_ctx = &ctx;
        hy->device->evaluate(voltages_, *mat_, rhs_);
        tls_integrator_ctx = saved;
    }

    // ------------------------------------------------------------- jobs
    void job(const std::string& name);
    void operating_point(const std::string& name);
    void transient();
    bool attempts();
    int niiter();
    double trunc();
    void outcome(const char* what, double att_time, double att_delta, long att_mode, int conv);
};

void Replay::run() {
    golden_ = et::read_trace(c_.golden_dir + "/" + c_.stem + ".trace.jsonl.gz");
    res_.golden_records = static_cast<long>(golden_.size());
    load_circuit();
    if (res_.skipped) return;
    mem_ = open_memstream(&mem_buf_, &mem_size_);
    if (!mem_) throw std::runtime_error("open_memstream failed");
    writer_ = std::make_unique<event::EventTraceWriter>(mem_);
    try {
        setup_hybrids();
        kernel_->set_trace_sink(writer_.get());
        for (const et::Record* r = next(); r; r = next()) {
            if (r->type() != "analysis")
                diverge("expected an analysis record, golden n=" + std::to_string(r->seq()) +
                        ": " + strip_n(r->v));
            job((*r)["name"].str());
        }
        // The history golden: the history records of the trace.
        if (opts_.save_from_golden) {
            std::vector<et::Record> hist =
                et::read_trace(c_.golden_dir + "/" + c_.stem + ".history.jsonl.gz");
            std::vector<const et::Value*> g;
            for (const et::Record& r : hist)
                if (r.type() == "history") g.push_back(&r.v);
            if (g.size() != produced_history_.size())
                diverge("history golden has " + std::to_string(g.size()) + " records, replay " +
                        std::to_string(produced_history_.size()));
            for (std::size_t i = 0; i < g.size(); ++i) {
                const std::string d = record_diff(*g[i], produced_history_[i]);
                if (!d.empty()) diverge("history golden record " + std::to_string(i) + ": " + d);
            }
        }
        // Code-model messages (cm_message_send, cm.c:665-677) against the
        // golden stdout.
        std::string text;
        for (const auto& d : kernel_->diagnostics())
            if (!d.to_stderr) text += d.text;
        const auto ours = message_lines(text);
        const auto theirs = message_lines(read_file(c_.golden_dir + "/" + c_.stem + ".stdout"));
        if (ours != theirs)
            diverge("code-model messages differ: golden " + std::to_string(theirs.size()) +
                    " lines, replay " + std::to_string(ours.size()));
        res_.exact = true;
    } catch (const Diverged&) {
        res_.exact = false;
    }
    for (int i = 0; kernel_->num_jobs() > 0 && i < kernel_->counts().num_nodes; ++i) {
        std::vector<std::string> lines;
        for (const EventKernel::HistoryEntry& e : kernel_->node_history(i)) {
            std::string s = hex(e.step) + (e.op ? " op " : " - ") +
                            event::EventTraceWriter::format_value(kernel_->node_type(i), e.value);
            for (const event::EventValue& d : e.drivers)
                s += " " + event::EventTraceWriter::format_value(kernel_->node_type(i), d);
            lines.push_back(s);
        }
        res_.history.emplace_back(kernel_->node_info(i).name, std::move(lines));
    }
}

// One analysis job: EVTsetup (cktdojob.c:188-205), the trace header, the
// operating point and, for "tran", the transient.
void Replay::job(const std::string& name) {
    if (kernel_->setup(name) != 0) diverge("EVTsetup failed");
    // D5: save from the golden's node records.
    if (opts_.save_from_golden)
        for (std::size_t i = produced_ + 1;
             i < golden_.size() && (golden_[i].type() == "node" || golden_[i].type() == "inst" ||
                                    golden_[i].type() == "output");
             ++i)
            if (golden_[i].type() == "node")
                kernel_->node_info(static_cast<int>(golden_[i]["node"].integer())).save =
                    golden_[i]["save"].boolean();
    writer_->write_header(*kernel_, name);
    sync();
    if (name == "tran") {
        // dctran.c:116-164 and traninit.c:21-35.
        const TranCmd* cmd = nullptr;
        for (const AnalysisCommand& a : ckt_.analyses)
            if (const auto* t = std::get_if<TranCmd>(&a)) cmd = t;
        if (!cmd) diverge("the deck has no .tran for the golden's tran analysis");
        tran_ = *cmd;
        max_step_ = tran_.tmax;
        if (max_step_ == 0) {
            if (tran_.tstep < (tran_.tstop - tran_.tstart) / 50.0 && !ckt_.options.nostepsizelimit)
                max_step_ = tran_.tstep;
            else
                max_step_ = (tran_.tstop - tran_.tstart) / 50.0;
        }
        delmin_ = 1e-11 * max_step_;
        max_order_ = ckt_.options.maxord;
        min_break_ = ckt_.options.minbreak;
        if (min_break_ == 0) min_break_ = 10.0 * delmin_;  // dctran.c:160-164
        breaks_ = std::make_unique<BreakpointTable>();
        breaks_->init(tran_.tstop, min_break_);  // dctran.c:146-154
        TranHostConfig cfg;
        cfg.min_break = min_break_;
        cfg.init_time = tran_.tstart;
        cfg.step = tran_.tstep;
        cfg.final_time = tran_.tstop;
        cfg.temp = ckt_.options.temp;
        cfg.ramptime = ckt_.options.ramptime;
        hooks_ = std::make_unique<TranEventHooks>(*kernel_, *breaks_, cfg);
        hooks_->begin_op();  // dctran.c:171-176, 193-194, 217-221
    }
    operating_point(name);
    if (name != "tran") return;
    const et::Record* r = next();
    if (r && r->type() == "history") {
        // dctran.c:283-286: the operating point failed.
        writer_->write_history(*kernel_, "tran", static_cast<int>((*r)["rc"].integer()));
        sync();
        return;
    }
    transient();
}

// The operating point, record by record (EVTop, evtop.c:71-197, and OPtran
// inside CKTop): the golden's iter_begin, dequeue, hybrids and analog_call
// records drive the kernel and the hybrids at their sites; the analog
// driver's records are copied. Returns after EVTop's exit (tran) or after
// the job's history record (dcop).
void Replay::operating_point(const std::string& name) {
    MifInfo& mif = kernel_->mif();
    event::HostState& host = kernel_->host();
    const double zero_delta_old[7] = {0, 0, 0, 0, 0, 0, 0};
    const et::Record* last_call = nullptr;
    bool history_done = false;
    sync();
    for (std::size_t i = produced_; i < golden_.size(); ++i) {
        const et::Record& r = golden_[i];
        const std::string& t = r.type();
        if (t == "analysis") {
            // dcop.c:107-124: the job ends with the MODEINITSMSIG load after
            // its history record.
            if (history_done) return;
            diverge("job " + name + " ends without its history record");
        } else if (t == "op_begin") {
            mif.circuit.anal_type = event::Analysis::Dc;
            mif.circuit.evt_step = 0.0;
            writer_->put_op_begin(r["firstmode"].integer(), r["continuemode"].integer(),
                                  r["first_call"].boolean(), r["alternations"].integer(),
                                  r["num_to_call"].integer());
            if (r["first_call"].boolean()) kernel_->op_mark_first_call();
        } else if (t == "iter_begin") {
            const std::string& a = r["anal"].str();
            mif.circuit.anal_type = a == "TRAN" ? event::Analysis::Tran : event::Analysis::Dc;
            mif.circuit.evt_step = r["evt_step"].real();
            host.mode = r["mode"].integer();
            kernel_->iterate();
        } else if (t == "inst_call") {
            last_call = &r;
        } else if (t == "hybrids") {
            if (last_call) {
                host.mode = (*last_call)["mode"].integer();
                const std::string& a = (*last_call)["anal"].str();
                mif.circuit.anal_type = a == "TRAN" ? event::Analysis::Tran : event::Analysis::Dc;
            }
            host.time = r["time"].real();
            mif.circuit.evt_step = r["evt_step"].real();
            kernel_->call_hybrids();
        } else if (t == "post_inst" && r["call"].str() == "ANALOG") {
            // Posted by a hybrid in the analog call that follows, at the
            // evt_step of the operating point.
            mif.circuit.evt_step = r["posted"].real();
        } else if (t == "analog_call") {
            if (r["pert"].integer() != -1) continue;  // made by the same MIFload
            host.mode = r["mode"].integer();
            const std::string& a = r["anal"].str();
            mif.circuit.anal_type = a == "TRAN" ? event::Analysis::Tran : event::Analysis::Dc;
            analog_call(r, r["mode"].integer(), r["time"].real(), zero_delta_old);
        } else if (t == "op_solve") {
            writer_->put_op_solve(r["kind"].str().c_str(), r["rc"].integer(), r["mode"].integer());
        } else if (t == "op_alter") {
            writer_->put_op_alter(r["alternations"].integer(), r["num_changed"].integer(),
                                  r["exit"].str().c_str(), r["rc"].integer());
            if (r["exit"].str() != "continue") {
                // EVTop_save after EVTop: dcop.c:69, dctran.c:233.
                kernel_->op_save(name == "dcop", 0.0);
                if (name == "tran") {
                    sync();
                    return;
                }
            }
        } else if (t == "dequeue") {
            mif.circuit.evt_step = r["time"].real();
            mif.breakpoint.current = 1e30;
            kernel_->dequeue(r["time"].real());
        } else if (t == "marker") {
            writer_->put_marker(r["what"].str().c_str(), r["rc"].integer());
        } else if (t == "optran_plan") {
            writer_->put_step_plan("optran", r["time"].real(), r["delta"].real(), r["order"].integer(),
                                   r["brk0"].real(), r["brk1"].real(), r["bp_current"].real(),
                                   r["bp_last"].real(), r["save_delta"].real(), r["break"].integer());
        } else if (t == "optran_event") {
            writer_->put_step_event("optran", r["time"].real(), r["evt_step"].real(),
                                    r["delta"].real(), r["bp_current"].real(), r["bp_last"].real());
        } else if (t == "optran_step") {
            writer_->put_step_outcome("optran", r["time"].real(), r["delta"].real(),
                                      r["mode"].integer(), r["conv"].integer(),
                                      r["outcome"].str().c_str(), r["new_time"].real(),
                                      r["new_delta"].real(), r["order"].integer(),
                                      r["bp_current"].real(), r["bp_last"].real());
        } else if (t == "set_break") {
            // CKTsetBreak of the analog devices in OPtran's CKTaccept
            // (optran.c), on CKTbreaks, the transient's table. A model's
            // request (after its perm_bkpt record, cm.c:477-480) is made by
            // the model call itself.
            const bool from_model = i > 0 && golden_[i - 1].type() == "perm_bkpt" &&
                                    golden_[i - 1]["path"].str() == "set";
            if (!from_model) {
                if (!hooks_) diverge("set_break outside a transient job: " + strip_n(r.v));
                host.time = r["ckt_time"].real();
                hooks_->set_break(r["time"].real());
            }
        } else if (t == "clr_break") {
            if (!hooks_) diverge("clr_break outside a transient job: " + strip_n(r.v));
            host.time = r["ckt_time"].real();
            hooks_->clr_break();
        } else if (t == "accept") {
            // OPtran's EVTaccept (optran.c).
            host.time = r["time"].real();
            kernel_->accept(r["time"].real());
        } else if (t == "backup") {
            host.time = r["ckt_time"].real();
            host.delta = r["delta"].real();
            kernel_->backup(r["time"].real());
        } else if (t == "history") {
            writer_->write_history(*kernel_, name, static_cast<int>(r["rc"].integer()));
            sync();
            if (name == "tran") return;
            history_done = true;
            continue;
        }
        sync();
    }
    if (history_done) return;
    diverge("golden ends inside the operating point of " + name);
}

// One DCtran step outcome record (evt_trace_step_outcome) with the attempt's
// time, delta and mode (evt_trace_step_attempt, dctran.c:704-706).
void Replay::outcome(const char* what, double att_time, double att_delta, long att_mode, int conv) {
    writer_->step_outcome(*kernel_, "tran", att_time, att_delta, att_mode, conv, what, time_, delta_,
                          order_);
}

// GoldenAnalog, NIiter (dctran.c:709): the hybrids' MIFload calls of the
// attempt with the golden's analog inputs and modes, in the golden's order;
// returns NIiter's result, the conv of the attempt's tran_step record.
int Replay::niiter() {
    sync();
    std::size_t i = produced_;
    std::vector<std::size_t> calls;
    for (; i < golden_.size(); ++i) {
        const std::string& t = golden_[i].type();
        if (t == "tran_step" || t == "trunc") break;
        if (t == "analog_call" && golden_[i]["pert"].integer() == -1) calls.push_back(i);
    }
    std::size_t s = i;
    while (s < golden_.size() && golden_[s].type() != "tran_step") ++s;
    if (s == golden_.size()) diverge("golden has no outcome for the attempt at " + hex(time_));
    event::HostState& host = kernel_->host();
    for (std::size_t k : calls) {
        const et::Record& r = golden_[k];
        host.mode = r["mode"].integer();
        analog_call(r, r["mode"].integer(), time_, delta_old_);
    }
    return static_cast<int>(golden_[s]["conv"].integer());
}

// GoldenAnalog, CKTtrunc (dctran.c:796, 825): the golden's result, written
// as the trunc record with this replay's order and delta.
double Replay::trunc() {
    const et::Record* r = next();
    if (!r || r->type() != "trunc")
        diverge("expected a trunc record at golden n=" +
                std::to_string(r ? r->seq() : -1L) + (r ? ": " + strip_n(r->v) : std::string()));
    const double newdelta = (*r)["newdelta"].real();
    writer_->trunc(order_, delta_, newdelta);
    return newdelta;
}

// The transient of DCtran after the operating point (dctran.c:270-935, the
// executable's branches), with the XSPICE blocks through TranEventHooks.
void Replay::transient() {
    event::HostState& host = kernel_->host();
    hooks_->end_op();  // dctran.c:270-281
    // dctran.c:282-292, 130
    order_ = 1;
    for (double& d : delta_old_) d = max_step_;
    delta_ = std::min(tran_.tstop / 100, tran_.tstep) / 10;
    save_delta_ = tran_.tstop / 50;
    // dctran.c:315-321
    mode_ = (tran_.uic ? ckt_mode::kUic : 0) | ckt_mode::kTran | ckt_mode::kInitTran;
    const std::size_t nstates = static_cast<std::size_t>(ckt_.num_states()) * sizeof(double);
    if (nstates) std::memcpy(ckt_.state1(), ckt_.state0(), nstates);
    time_ = 0.0;
    brk_ = 1;  // dctran.c:194
    firsttime_ = true;
    for (;;) {
        // nextTime (dctran.c:349-475). CKTaccept: the analog devices'
        // breakpoints (GoldenAnalog: the golden's set_break records).
        host.time = time_;
        for (const et::Record* r = next(); r && r->type() == "set_break"; r = next())
            hooks_->set_break((*r)["time"].real());
        // dctran.c:370-372
        if (time_ > (*breaks_)[0]) hooks_->clr_break();
        brk_ = 0;  // dctran.c:392
        hooks_->accept(time_, mode_);  // dctran.c:420-425
        if (almost_equal_ulps(time_, tran_.tstop, 100)) {  // dctran.c:435-475
            writer_->write_history(*kernel_, "tran", event::kOk);
            sync();
            return;
        }
        // resume (dctran.c:476-665)
        delta_ = std::min(delta_, max_step_);
        order_ = hooks_->order_after_temp_break(time_, order_);  // 483-485
        const BreakpointTable& b = *breaks_;
        if (almost_equal_ulps(time_, b[0], 100) || b[0] - time_ <= delmin_) {  // 488-525
            order_ = 1;
            delta_ = std::min(delta_, .1 * std::min(save_delta_, b[1] - b[0]));
            if (firsttime_) {
                if (mode_ & ckt_mode::kUic) hooks_->set_break(tran_.tstep);
                delta_ /= 10;
            }
        }
        hooks_->force_temp_break(time_, delta_, save_delta_);  // 551-561
        // 567-579
        while ((b[0] <= time_ + min_break_ || almost_equal_ulps(b[0], time_, 100)) &&
               b[0] < tran_.tstop)
            hooks_->clr_break();
        if (time_ + delta_ > b[0]) {  // 581-585
            brk_ = 1;
            save_delta_ = delta_;
            delta_ = b[0] - time_;
        } else if (!almost_equal_ulps(time_ + delta_, tran_.tstop, 100) &&
                   time_ + 1.9 * delta_ > b[0]) {  // 588-596
            save_delta_ = delta_;
            delta_ = (b[0] - time_) / 2.0;
        }
        writer_->step_plan(*kernel_, "tran", time_, delta_, order_, b[0], b[1], save_delta_, brk_);
        hooks_->event_phase(time_, delta_, save_delta_, mode_);  // 607-645
        for (int i = 5; i >= 0; i--) delta_old_[i + 1] = delta_old_[i];  // 656-659
        delta_old_[0] = delta_;
        ckt_.rotate_state();  // 661-665
        if (!attempts()) return;
    }
}

// The attempts of one time point (dctran.c:668-935). Returns true at
// "goto nextTime", false when the run ends (Timestep too small).
bool Replay::attempts() {
    const std::size_t nstates = static_cast<std::size_t>(ckt_.num_states()) * sizeof(double);
    for (;;) {
        const double olddelta = delta_;  // 677
        time_ += delta_;
        delta_old_[0] = delta_;
        hooks_->begin_attempt(time_, delta_, delta_old_, mode_);  // 691-706
        const double att_time = time_, att_delta = delta_;
        const long att_mode = mode_;
        const int conv = niiter();  // 709
        mode_ = (mode_ & ckt_mode::kUic) | ckt_mode::kTran | ckt_mode::kInitPred;  // 712
        if (firsttime_ && nstates) {  // 713-718
            std::memcpy(ckt_.state2(), ckt_.state1(), nstates);
            std::memcpy(ckt_.state3(), ckt_.state1(), nstates);
        }
        bool next_time = false;
        if (conv != 0) {  // 725-741
            time_ = time_ - delta_;
            delta_ = delta_ / 8;
            if (firsttime_)
                mode_ = (mode_ & ckt_mode::kUic) | ckt_mode::kTran | ckt_mode::kInitTran;
            order_ = 1;
            outcome("nonconv", att_time, att_delta, att_mode, conv);
        } else if (hooks_->past_breakpoint(time_)) {  // 745-762
            hooks_->retreat_to_breakpoint(time_, delta_, save_delta_, order_, firsttime_, mode_);
            outcome("past_breakpoint", att_time, att_delta, att_mode, conv);
        } else {
            if (firsttime_) {  // 769-790
                firsttime_ = false;
                outcome("first", att_time, att_delta, att_mode, conv);
                return true;
            }
            double newdelta = trunc();  // 792-800
            if (newdelta > .9 * delta_) {
                // 812-819
                if (hooks_->call_hybrids(time_, delta_, delta_old_, mode_)) {
                    hooks_->retreat_to_breakpoint(time_, delta_, save_delta_, order_, firsttime_,
                                                  mode_);
                    outcome("past_breakpoint", att_time, att_delta, att_mode, conv);
                } else {
                    if ((order_ == 1) && (max_order_ > 1)) {  // 821-833
                        newdelta = delta_;
                        order_ = 2;
                        newdelta = trunc();
                        if (newdelta <= 1.05 * delta_) order_ = 1;
                    }
                    delta_ = newdelta;  // 835
                    outcome("accept", att_time, att_delta, att_mode, conv);
                    next_time = true;
                }
            } else {  // 879-896
                time_ = time_ - delta_;
                delta_ = newdelta;
                outcome("trunc_reject", att_time, att_delta, att_mode, conv);
            }
        }
        if (next_time) return true;
        if (delta_ <= delmin_) {  // 900-916
            if (olddelta > delmin_) {
                delta_ = delmin_;
                outcome("delmin", att_time, att_delta, att_mode, conv);
            } else {
                outcome("too_small", att_time, att_delta, att_mode, conv);
                writer_->write_history(*kernel_, "tran", event::kErrTimestep);
                sync();
                return false;
            }
        }
        hooks_->backup(time_, delta_, mode_);  // 918-935, the executable's 933
    }
}

}  // namespace

std::string models_dir() {
    if (const char* e = std::getenv("NEOSPICE_KICAD_MODELS_DIR"); e && *e && fs::is_directory(e))
        return e;
#ifdef NEOSPICE_KICAD_MODELS_DIR
    if (fs::is_directory(NEOSPICE_KICAD_MODELS_DIR)) return NEOSPICE_KICAD_MODELS_DIR;
#endif
#ifdef NEOSPICE_SOURCE_DIR
    const std::string src = NEOSPICE_SOURCE_DIR;
    const std::size_t p = src.find("/.claude/worktrees/");
    if (p != std::string::npos) {
        const std::string main_copy = src.substr(0, p) + "/third_party/KiCad-Spice-Library/Models";
        if (fs::is_directory(main_copy)) return main_copy;
    }
#endif
    return {};
}

// The ids of every `excluded.ndjson` (one JSON object per line) in `dirs`:
// decks kept with their goldens that no set runs
// (tools/compare_transient_reference.py, excluded_entries).
static std::set<std::string> excluded_ids(const std::vector<fs::path>& dirs) {
    std::set<std::string> out;
    for (const fs::path& d : dirs) {
        const fs::path p = d / "excluded.ndjson";
        if (!fs::is_regular_file(p)) continue;
        std::istringstream lines(read_file(p.string()));
        for (std::string line; std::getline(lines, line);)
            if (line.find_first_not_of(" \t\r") != std::string::npos)
                out.insert(et::Value::parse(line)["id"].str());
    }
    return out;
}

std::vector<Case> discover(const std::string& circuits_dir) {
    std::vector<Case> cases;
    const fs::path ms = fs::path(circuits_dir) / "mixed_signal";
    // tran_reference: index.json order.
    {
        const fs::path dir = ms / "tran_reference";
        const et::Value index = et::Value::parse(read_file((dir / "index.json").string()));
        for (const et::Value& e : index.array()) {
            Case c;
            c.set = "tran_reference";
            c.stem = e["id"].str();
            c.deck = (dir / "decks" / (c.stem + ".cir")).string();
            c.golden_dir = (dir / "goldens").string();
            c.needs_corpus = true;
            cases.push_back(c);
        }
    }
    for (const char* set : {"trace_smoke", "models", "tran"}) {
        const fs::path dir = ms / set;
        for (const fs::path& gdir : {dir / "goldens", dir / "examples" / "goldens"}) {
            if (!fs::is_directory(gdir)) continue;
            std::vector<std::string> stems;
            for (const auto& e : fs::directory_iterator(gdir)) {
                const std::string f = e.path().filename().string();
                const std::string suffix = ".trace.jsonl.gz";
                if (f.size() > suffix.size() && f.compare(f.size() - suffix.size(), suffix.size(), suffix) == 0)
                    stems.push_back(f.substr(0, f.size() - suffix.size()));
            }
            std::sort(stems.begin(), stems.end());
            for (const std::string& stem : stems) {
                const std::string deck = deck_for(dir, stem);
                if (deck.empty()) continue;
                if (excluded_ids({fs::path(deck).parent_path(), dir}).count(stem)) continue;
                if (std::string(set) != "tran" && !has_tran_card(read_file(deck))) continue;
                Case c;
                c.set = set;
                c.stem = stem;
                c.deck = deck;
                c.golden_dir = gdir.string();
                cases.push_back(c);
            }
        }
    }
    return cases;
}

Result replay(const Case& c, const Options& opts) {
    Result res;
    Replay r(c, opts, res);
    r.run();
    return res;
}

}  // namespace neospice::test::tran_replay
