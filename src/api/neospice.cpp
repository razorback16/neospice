#include "api/neospice.hpp"
#include <cstring>
#include "core/fourier.hpp"
#include "event/kernel.hpp"
#include "output/output.hpp"
#include "output/raw_writer.hpp"
#include "parser/netlist_parser.hpp"
#include "parser/passive_compat.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <type_traits>

namespace neospice {

const event::EventResult* operating_point_events(const SimulationResult& result) {
    auto events_of = [](const AnalysisResult& a) -> const event::EventResult* {
        if (auto* dc = std::get_if<DCResult>(&a); dc && dc->events) return &*dc->events;
        return nullptr;
    };
    if (const event::EventResult* e = events_of(result.analysis)) return e;
    for (const AnalysisResult& a : result.earlier_analyses)
        if (const event::EventResult* e = events_of(a)) return e;
    return nullptr;
}

const event::EventResult* transient_events(const SimulationResult& result) {
    auto events_of = [](const AnalysisResult& a) -> const event::EventResult* {
        if (auto* tr = std::get_if<TransientResult>(&a); tr && tr->events) return &*tr->events;
        return nullptr;
    };
    if (const event::EventResult* e = events_of(result.analysis)) return e;
    for (const AnalysisResult& a : result.earlier_analyses)
        if (const event::EventResult* e = events_of(a)) return e;
    return nullptr;
}

std::vector<const event::EventResult*> analysis_events(const SimulationResult& result) {
    std::vector<const event::EventResult*> out;
    auto add = [&](const AnalysisResult& a) {
        std::visit([&](const auto& r) {
            using T = std::decay_t<decltype(r)>;
            if constexpr (std::is_same_v<T, DCResult> || std::is_same_v<T, DCSweepResult> ||
                          std::is_same_v<T, ACResult> || std::is_same_v<T, NoiseResult> ||
                          std::is_same_v<T, TransientResult>) {
                if (r.events) out.push_back(&*r.events);
            }
        }, a);
    };
    for (const AnalysisResult& a : result.earlier_analyses) add(a);
    add(result.analysis);
    return out;
}

const event::EventResult* eprint_events(const SimulationResult& result) {
    if (result.step && !result.step->results.empty())
        return eprint_events(result.step->results.back());
    const auto all = analysis_events(result);
    return all.empty() ? nullptr : all.back();
}

namespace {
std::string lower(const std::string& s) {
    std::string r = s;
    std::transform(r.begin(), r.end(), r.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return r;
}

// One Simulator run is one ngspice 47 CKTdoJob, which sets CKTgmin from the
// task's gmin before its first analysis (cktdojob.c:72).  new_gmin leaves
// CKTgmin = max(gmin, gshunt) for the rest of the job (cktop.c:443), so the
// deck value is put back when the run ends.  CKTdiagGmin is not reset.
struct JobGmin {
    SimOptions& options;
    double task_gmin;
    explicit JobGmin(SimOptions& o) : options(o), task_gmin(o.gmin) {}
    ~JobGmin() { options.gmin = task_gmin; }
};

// The programs and libraries that the circuit's code models started
// (d_process, d_cosim) end with the run, also when it ends with an exception.
struct ExternalCodeRun {
    Circuit& circuit;
    explicit ExternalCodeRun(Circuit& c) : circuit(c) {}
    ~ExternalCodeRun() {
        if (circuit.has_event_instances()) circuit.event_kernel()->release_instances();
    }
};

// The newest result of one analysis type among the analyses a run produced.
template <typename Result>
const Result* newest_result(const SimulationResult& result) {
    if (const auto* r = std::get_if<Result>(&result.analysis)) return r;
    for (auto it = result.earlier_analyses.rbegin(); it != result.earlier_analyses.rend(); ++it)
        if (const auto* r = std::get_if<Result>(&*it)) return r;
    return nullptr;
}

// A code model's cm_cexit (an event::RunTerminated thrown from the model
// call) becomes the API's failed status, RunTerminatedError. Each Simulator
// entry point that runs an analysis converts it in a function-try-block.
[[noreturn]] void throw_run_terminated(const event::RunTerminated& exit) {
    std::vector<RunTerminatedError::Message> messages;
    messages.reserve(exit.messages.size());
    for (const auto& d : exit.messages) messages.push_back({d.to_stderr, d.text});
    throw RunTerminatedError(exit.code, std::move(messages));
}
} // anonymous namespace

RunTerminatedError::RunTerminatedError(int exit_code, std::vector<Message> messages)
    : SimulationError("fatal error in ngspice, exit(" + std::to_string(exit_code) + ")",
                      [&] {
                          SimStatus status;
                          status.converged = false;
                          for (const Message& m : messages) status.warnings.push_back(m.text);
                          return status;
                      }()),
      exit_code_(exit_code),
      messages_(std::move(messages)) {}

// ---------------------------------------------------------------------------
// .save filtering helpers
// ---------------------------------------------------------------------------

// The .save list to apply: none (every vector) when a .save card names all.
static const std::vector<std::string>& saved_signals(const Circuit& ckt) {
    static const std::vector<std::string> none;
    return ckt.save_all ? none : ckt.save_signals;
}

template<typename Result>
static void apply_save_filter(Result& r, const std::vector<std::string>& sigs) {
    if (sigs.empty()) return;
    std::unordered_set<std::string> keep(sigs.begin(), sigs.end());
    auto erase_missing = [&keep](auto& map) {
        for (auto it = map.begin(); it != map.end(); ) {
            if (keep.count(it->first) == 0)
                it = map.erase(it);
            else
                ++it;
        }
    };
    if constexpr (requires { r.node_voltages; }) {
        erase_missing(r.node_voltages);
        erase_missing(r.branch_currents);
    } else {
        erase_missing(r.voltages);
        erase_missing(r.currents);
    }
    // The ngspice 47 vector list: the saved vectors, by raw-file label.
    if constexpr (requires { r.columns; }) {
        std::erase_if(r.columns, [&keep](const auto& c) {
            return keep.count(ngspice_raw_variable(c.name).label) == 0;
        });
    }
    // The operating-point plot of .options keepopinfo keeps the saved
    // vectors as every plot of the analysis does (outitf.c beginPlot pass 1).
    if constexpr (requires { r.keepopinfo_plot; }) {
        if (!sigs.empty() && r.keepopinfo_plot) {
            DCResult plot = *r.keepopinfo_plot;
            apply_save_filter(plot, sigs);
            r.keepopinfo_plot = std::make_shared<const DCResult>(std::move(plot));
        }
    }
}

// Noise and .pz results keep their own vectors (their raw plots refuse a
// .save card); only their operating-point plot takes the .save list.
template<typename Result>
static void apply_keepopinfo_save_filter(Result& r, const std::vector<std::string>& sigs) {
    if (sigs.empty() || !r.keepopinfo_plot) return;
    DCResult plot = *r.keepopinfo_plot;
    apply_save_filter(plot, sigs);
    r.keepopinfo_plot = std::make_shared<const DCResult>(std::move(plot));
}

// ---------------------------------------------------------------------------

void Simulator::configure_parser(NetlistParser& parser) const {
    parser.set_force_pspice_compat(pspice_compat_override_);
    parser.set_force_ps_mode(ps_mode_override_);
    parser.set_force_a_mode(a_mode_override_);
    parser.set_force_lt_mode(lt_mode_override_);
    parser.set_force_hs_mode(hs_mode_override_);
    parser.set_force_xs_mode(xs_mode_override_);
    parser.set_variables(variables_);
    parser.set_allow_external_code(allow_external_code_);
}

void Simulator::set_variable(const std::string& name, const FrontEndVariable& value) {
    variables_[name] = value;
    if (name == "ngbehavior" && value.type == FrontEndVariable::Type::String)
        set_ngbehavior(value.str);
}

void Simulator::set_command(const std::string& assignment) {
    const std::string name = apply_set_assignment(variables_, assignment);
    const auto& v = variables_.at(name);
    if (name == "ngbehavior" && v.type == FrontEndVariable::Type::String) set_ngbehavior(v.str);
}

void Simulator::define_variable(const std::string& assignment) {
    const std::string name = apply_define_option(variables_, assignment);
    const auto& v = variables_.at(name);
    if (name == "ngbehavior" && v.type == FrontEndVariable::Type::String) set_ngbehavior(v.str);
}

namespace {

// translate_inst_name (frontend/subckt.c:1131-1144) applied once per level:
// the instance "x1.xb.q1" (prefix "x1.xb") is "q.x1.q.xb.q1"; an X name
// takes no letter.
std::string listing_instance_name(const std::string& t, std::size_t prefix) {
    const std::string name = t.substr(prefix + 1);
    const char letter = name.empty() ? '\0' : name[0];
    std::string out;
    std::size_t from = 0;
    while (from <= prefix) {
        std::size_t dot = t.find('.', from);
        if (dot == std::string::npos || dot > prefix) dot = prefix;
        if (letter != 'x' && letter != 'X') {
            out += letter;
            out += '.';
        }
        out += t.substr(from, dot - from + 1);
        from = dot + 1;
        if (dot == prefix) break;
    }
    return out + name;
}

// modtranslate (frontend/subckt.c:1741-1790) applied once per level: the
// model "x1.xb.m" (prefix "x1.xb") is "x1:xb:m".
std::string listing_model_name(const std::string& t, std::size_t prefix) {
    std::string out = t.substr(0, prefix);
    std::replace(out.begin(), out.end(), '.', ':');
    return out + ':' + t.substr(prefix + 1);
}

// model_name_match (misc/string.c:1066-1090): the model, or a binned model
// "<name>.<digits>".
bool listing_model_match(const std::string& token, const std::string& model) {
    if (model.compare(0, token.size(), token) != 0) return false;
    if (model.size() == token.size()) return true;
    if (model[token.size()] != '.' || model.size() == token.size() + 1) return false;
    for (std::size_t i = token.size() + 1; i < model.size(); ++i)
        if (!std::isdigit(static_cast<unsigned char>(model[i]))) return false;
    return true;
}

// upper() (inp.c:217-232): the listing prints each card through
// inp_casefix (inpcom.c:3476-3535), truncated to LBSIZE_SP - 1 characters: a
// double quote becomes a blank unless the card keeps its quotes, any other
// character that is neither printable nor white space becomes '_', and
// letters are lowercased.
std::string listing_upper(std::string s) {
    constexpr std::size_t kLbsizeSp = 4096;
    if (s.size() > kLbsizeSp - 1) s.resize(kLbsizeSp - 1);
    inp_casefix(s);
    return s;
}

bool has_dot_if(const std::vector<TokenizedLine>& lines) {
    for (const auto& l : lines)
        if (!l.tokens.empty() && (l.tokens[0] == ".if" || l.tokens[0] == ".IF")) return true;
    return false;
}

// The .model cards that ngspice 47 comments out before expansion, so that
// its listing does not show them: inp_rem_unused_models (inpcom.c:9552-9675)
// keeps a model when some device card names it. A model of a subcircuit that
// is not instantiated was commented out with the subcircuit
// (comment_out_unused_subckt_models, inpcom.c:3261-3375), so the cards that
// count are those of the expanded deck. V, I, B, E, F, G, H, K and T cards
// name no model; an A card names its model last (get_adevice_model_name).
// Nothing is removed when the deck has an .if (inpcom.c:1133-1140).
std::vector<bool> unused_listing_models(const PreparedNetlist& prepared,
                                        const std::vector<TokenizedLine>& lines) {
    std::vector<bool> drop(lines.size(), false);
    bool any_if = has_dot_if(prepared.lines);
    for (const auto& [name, def] : prepared.subcircuit_defs)
        any_if = any_if || has_dot_if(def.body);
    if (any_if) return drop;
    std::unordered_set<std::string> named;
    for (const auto& l : lines) {
        if (l.tokens.empty() || l.tokens[0].empty() || l.tokens[0][0] == '.') continue;
        const std::size_t at = std::min(l.designator_pos, l.tokens[0].size() - 1);
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(l.tokens[0][at])));
        if (std::strchr("*vibefghkt", c) != nullptr) continue;
        const auto add = [&](std::string t) {
            for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            named.insert(std::move(t));
        };
        if (c == 'a') {
            add(l.tokens.back());
            continue;
        }
        for (std::size_t j = 1; j < l.tokens.size(); ++j)
            if (l.tokens[j].find('=') == std::string::npos) add(l.tokens[j]);
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto& l = lines[i];
        if (l.tokens.size() < 2 || (l.tokens[0] != ".model" && l.tokens[0] != ".MODEL")) continue;
        std::string model = l.tokens[1];
        for (char& ch : model) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        bool used = named.count(model) != 0;
        const std::size_t dot = model.rfind('.');
        if (!used && dot != std::string::npos && listing_model_match(model.substr(0, dot), model))
            used = named.count(model.substr(0, dot)) != 0;
        drop[i] = !used;
    }
    return drop;
}

}  // namespace

std::string Simulator::dump_stage(const std::string& filepath, FrontEndStage stage) {
    NetlistParser parser;
    configure_parser(parser);
    if (stage == FrontEndStage::Autobridge)
        return "autobridge stage: not available (auto-bridge generation is not implemented yet)\n";
    PreparedNetlist prepared = parser.prepare_file(filepath);
    if (stage == FrontEndStage::Translate) return format_translate_stage(prepared.udevice_stage);
    // listing expand (inp.c:239-290, com_listing at :86-131): "\t<title>\n\n",
    // each card as "%6d : %s", then "%6d : .end" with the next index.
    std::string out = "\t" + prepared.title + "\n\n";
    const auto lines = parser.expand_prepared(prepared);
    const std::vector<bool> drop = unused_listing_models(prepared, lines);
    char buf[32];
    // The title card is listed like any card: not when it is a comment
    // (inp.c:257-262).
    if (prepared.title.empty() || prepared.title[0] != '*')
        out += "     1 : " + prepared.title + "\n";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto& l = lines[i];
        if (l.tokens.empty() || drop[i]) continue;
        // numparam has consumed the .param cards by listing time; they are
        // comments there, which the listing skips (inp.c:262).
        if (l.tokens[0] == ".param") continue;
        std::snprintf(buf, sizeof(buf), "%6d : ", l.line_number);
        out += buf;
        std::string card;
        for (std::size_t j = 0; j < l.tokens.size(); ++j) {
            if (j) card += ' ';
            if (j == 0 && l.designator_pos > 0 && l.designator_pos < l.tokens[0].size()) {
                // subckt.c translate() names an expanded instance
                // <letter>.<instance>.<name> at every level: x1.xb.q1 is
                // q.x1.q.xb.q1.
                card += listing_instance_name(l.tokens[0], l.designator_pos - 1);
                continue;
            }
            const auto ref = std::find_if(l.listing_refs.begin(), l.listing_refs.end(),
                                          [&](const ListingRef& r) { return r.token == j; });
            if (ref != l.listing_refs.end() && ref->prefix > 0 && ref->prefix < l.tokens[j].size()) {
                card += ref->model ? listing_model_name(l.tokens[j], ref->prefix)
                                  : listing_instance_name(l.tokens[j], ref->prefix);
                continue;
            }
            card += l.tokens[j];
        }
        // The deck has been through inp_remove_excess_ws (inpcom.c:3913-3934)
        // before expansion: no white space around '=' and the like.
        out += listing_upper(inp_remove_ws(card));
        out += '\n';
    }
    std::snprintf(buf, sizeof(buf), "%6d : .end\n", static_cast<int>(lines.size()) + 1);
    out += buf;
    return out;
}

void Simulator::set_ngbehavior(const std::string& value) {
    const auto has = [&](const char* f) { return value.find(f) != std::string::npos; };
    bool hs = has("hs"), ps = has("ps"), xs = has("xs"), lt = has("lt"),
         ki = has("ki"), a = has("a"), s3 = has("s3"), eg = has("eg"),
         spe = has("spe"), mc = has("mc");
    if (spe) ps = lt = ki = eg = false;
    if (hs && ps) hs = false;  // 47 warns and keeps ps
    if (mc) eg = hs = spe = ps = xs = lt = ki = a = false;
    std::string refused;
    for (auto [flag, name] : {std::pair{hs, "hs"}, {lt, "lt"}, {ki, "ki"},
                              {s3, "s3"}, {eg, "eg"}, {spe, "spe"}})
        if (flag) refused += (refused.empty() ? "" : ", ") + std::string(name);
    if (!refused.empty())
        throw UnsupportedInputError("ngbehavior=" + value + ": compatibility mode " + refused +
                                    " is not implemented");
    pspice_compat_override_ = ps;
    ps_mode_override_ = ps;
    a_mode_override_ = a;
    lt_mode_override_ = false;
    hs_mode_override_ = false;
    xs_mode_override_ = xs;
}

Circuit Simulator::load(const std::string& filepath) {
    NetlistParser parser;
    configure_parser(parser);
    auto ckt = parser.parse_file(filepath);
    ckt.set_source_path(filepath);
    // Read file contents for potential re-parsing (.step param)
    std::ifstream ifs(filepath);
    if (ifs) {
        std::ostringstream ss;
        ss << ifs.rdbuf();
        ckt.set_source_text(ss.str());
    }
    return ckt;
}

Circuit Simulator::parse(const std::string& netlist_text) {
    NetlistParser parser;
    configure_parser(parser);
    auto ckt = parser.parse(netlist_text);
    ckt.set_source_text(netlist_text);
    return ckt;
}

int Simulator::numdgt() const {
    auto it = variables_.find("numdgt");
    if (it == variables_.end()) return -1;
    const FrontEndVariable& v = it->second;
    if (v.type == FrontEndVariable::Type::Real) return static_cast<int>(std::floor(v.real + 0.5));
    if (v.type == FrontEndVariable::Type::Num) return v.num;
    return -1;
}

event::EprintText Simulator::eprint(const SimulationResult& result,
                                    const std::vector<std::string>& nodes) const {
    if (const event::EventResult* events = eprint_events(result))
        return event::format_eprint(*events, nodes, numdgt());
    return event::format_eprint(event::EventResult{}, nodes, numdgt());
}

event::EprintText Simulator::eprint(const Circuit& ckt, const std::vector<std::string>& nodes) const {
    const event::EventKernel* kernel = ckt.event_kernel();
    if (kernel == nullptr || !ckt.has_event_instances())
        return event::format_eprint(event::EventResult{}, nodes, numdgt());
    return event::format_eprint(event::make_event_result(*kernel, ""), nodes, numdgt(),
                                kernel->num_jobs() > 0);
}

Circuit Simulator::parse_with_input_dir(const std::string& netlist_text,
                                        const std::string& input_dir) {
    NetlistParser parser;
    configure_parser(parser);
    parser.set_input_dir(input_dir);
    auto ckt = parser.parse(netlist_text);
    ckt.set_source_text(netlist_text);
    return ckt;
}

DCResult Simulator::run_dc(Circuit& ckt) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_dc(ckt);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

DCResult Simulator::re_solve(Circuit& ckt) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    auto result = neospice::re_solve_dc(ckt);
    apply_save_filter(result,saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}
ACResult Simulator::re_solve_ac(Circuit& ckt, ACMode mode, int npoints, double fstart, double fstop) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    auto result = neospice::re_solve_ac(ckt,mode,npoints,fstart,fstop);
    apply_save_filter(result,saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

DCSweepResult Simulator::run_dc_sweep(Circuit& ckt,
                                      const std::vector<DCSweepParam>& params) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_dc_sweep(ckt, params);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

TransientResult Simulator::run_transient(Circuit& ckt, double tstep, double tstop) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_transient(ckt, tstep, tstop);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

ACResult Simulator::run_ac(Circuit& ckt, ACMode mode,
                           int npoints, double fstart, double fstop) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_ac(ckt, mode, npoints, fstart, fstop);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

TransientResult Simulator::run_transient(Circuit& ckt, double tstep, double tstop,
                                         const TransientOptions& opts) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_transient(ckt, tstep, tstop, opts);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

ACResult Simulator::run_ac(Circuit& ckt, ACMode mode,
                           int npoints, double fstart, double fstop,
                           const ACOptions& opts) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    auto result = solve_ac(ckt, mode, npoints, fstart, fstop, opts);
    apply_save_filter(result, saved_signals(ckt));
    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

NoiseResult Simulator::run_noise(Circuit& ckt, const std::string& output_node,
                                 const std::string& input_src,
                                 ACMode mode,
                                 int npoints, double fstart, double fstop) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    return solve_noise(ckt, output_node, input_src, mode, npoints, fstart, fstop);
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

TFResult Simulator::run_tf(Circuit& ckt, const std::string& output_var,
                           const std::string& input_src) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    return solve_tf(ckt, output_var, input_src);
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

SensResult Simulator::run_sens(Circuit& ckt, const std::string& output_var) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    return solve_sens(ckt, output_var);
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

GradientResult Simulator::sensitivity(Circuit& ckt, const std::vector<std::string>& outputs,
                                      const std::vector<std::string>& parameters) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    return solve_gradient(ckt, outputs, parameters);
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

ACGradientResult Simulator::sensitivity_ac(Circuit& ckt, const std::vector<std::string>& outputs,
    const std::vector<std::string>& parameters, const std::vector<double>& frequencies) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    return solve_ac_gradient(ckt, outputs, parameters, frequencies);
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

// ngspice 47 CKTdoJob (cktdojob.c:177-205) runs the jobs of the task by
// analysis type, in analInfo[] order (analysis.c:36): AC, DC transfer, OP,
// TRAN, PZ, TF, DISTO, NOISE, SENS.  CKTnewAnal puts each new job at the head
// of the task's list (cktnewan.c:33-35), so the jobs of one type run from the
// last card of the deck to the first.
static int ngspice47_analysis_rank(const AnalysisCommand& cmd) {
    return std::visit(overloaded{
        [](const ACCmd&) { return 1; },
        [](const DCSweepCmd&) { return 2; },
        [](const OpCmd&) { return 3; },
        [](const TranCmd&) { return 4; },
        [](const PZCmd&) { return 5; },
        [](const TFCmd&) { return 6; },
        [](const NoiseCmd&) { return 8; },
        [](const SensCmd&) { return 9; },
    }, static_cast<const AnalysisCmdVariant&>(cmd));
}

static std::vector<std::size_t> ngspice47_job_order(const std::vector<AnalysisCommand>& analyses) {
    std::vector<std::size_t> order(analyses.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const int ra = ngspice47_analysis_rank(analyses[a]);
        const int rb = ngspice47_analysis_rank(analyses[b]);
        return ra != rb ? ra < rb : a > b;
    });
    return order;
}

SimulationResult Simulator::run(Circuit& ckt) try {
    ckt.finalize_if_needed();
    ExternalCodeRun external_code{ckt};
    JobGmin job_gmin{ckt.options};
    if (!ckt.step_commands.empty()) {
        return run_step_sweep(ckt);
    }
    // One run is one CKTdoJob: each analysis starts from the CKTrhsOld the
    // one before it left, and every analysis that needs an operating point
    // computes its own (acan.c:134 calls CKTop even after an .op).
    struct JobScope {
        Circuit& c;
        explicit JobScope(Circuit& circuit) : c(circuit) { c.begin_job(); }
        ~JobScope() { c.end_job(); }
    } job_scope{ckt};
    ckt.restart_random_sources();
    SimulationResult result;
    for (const std::size_t index : ngspice47_job_order(ckt.analyses)) {
        const auto& cmd = ckt.analyses[index];
        ckt.clear_operating_point();
        if (!std::holds_alternative<std::monostate>(result.analysis))
            result.earlier_analyses.push_back(std::move(result.analysis));
        std::visit(overloaded{
            [&](const OpCmd&) {
                auto dc = solve_dc(ckt);
                apply_save_filter(dc, saved_signals(ckt));
                result.analysis = std::move(dc);
            },
            [&](const TranCmd& c) {
                TransientOptions topts;
                topts.uic = c.uic;
                topts.tstart = c.tstart;
                topts.tmax = c.tmax;
                auto tran = solve_transient(ckt, c.tstep, c.tstop, topts);
                apply_save_filter(tran, saved_signals(ckt));
                result.analysis = std::move(tran);
            },
            [&](const ACCmd& c) {
                auto ac = solve_ac(ckt, c.mode, c.npoints, c.fstart, c.fstop);
                apply_save_filter(ac, saved_signals(ckt));
                result.analysis = std::move(ac);
            },
            [&](const DCSweepCmd& c) {
                auto sw = solve_dc_sweep(ckt, c.params);
                apply_save_filter(sw, saved_signals(ckt));
                result.analysis = std::move(sw);
            },
            [&](const NoiseCmd& c) {
                auto nr = solve_noise(ckt, c.output, c.input_src,
                                      c.mode, c.npoints, c.fstart, c.fstop,
                                      c.pts_per_summary, c.output_ref);
                nr.save_given = !saved_signals(ckt).empty();
                apply_keepopinfo_save_filter(nr, saved_signals(ckt));
                result.analysis = std::move(nr);
            },
            [&](const TFCmd& c) {
                auto tf = solve_tf(ckt, c.output, c.input_src);
                tf.save_given = !saved_signals(ckt).empty();
                result.analysis = std::move(tf);
            },
            [&](const SensCmd& c) {
                result.analysis = solve_sens(ckt, c.output);
            },
            [&](const PZCmd& c) {
                auto pz = solve_pz(ckt, c.in_pos, c.in_neg,
                                   c.out_pos, c.out_neg,
                                   c.transfer, c.type);
                pz.save_given = !saved_signals(ckt).empty();
                apply_keepopinfo_save_filter(pz, saved_signals(ckt));
                result.analysis = std::move(pz);
            }
        }, cmd);
    }

    // Execute .meas commands after all analyses complete, on the analysis
    // that ran last (ci_last_an, outitf.c:215, runcoms.c:380).
    if (!ckt.measures.empty()) {
        const auto* tran_ptr = std::get_if<TransientResult>(&result.analysis);
        const auto* ac_ptr = std::get_if<ACResult>(&result.analysis);
        const auto* dc_sweep_ptr = std::get_if<DCSweepResult>(&result.analysis);
        result.measures = execute_measures(ckt.measures, tran_ptr, ac_ptr, dc_sweep_ptr);
    }

    // Execute .print / .plot commands on the newest plot of each type, as
    // ft_cktcoms selects it (dotcards.c setcplot).
    if (!ckt.prints.empty()) {
        const auto* tran_ptr = newest_result<TransientResult>(result);
        const auto* ac_ptr = newest_result<ACResult>(result);
        const auto* dc_sweep_ptr = newest_result<DCSweepResult>(result);
        const auto* noise_ptr = newest_result<NoiseResult>(result);
        const auto* dc_op_ptr = newest_result<DCResult>(result);
        for (const auto& pcmd : ckt.prints) {
            std::string formatted;
            if (pcmd.is_plot) {
                formatted = format_plot(pcmd, tran_ptr, ac_ptr, dc_sweep_ptr, noise_ptr, dc_op_ptr);
            } else {
                formatted = format_print(pcmd, tran_ptr, ac_ptr, dc_sweep_ptr, noise_ptr, dc_op_ptr);
            }
            result.print_output.push_back(std::move(formatted));
        }
    }

    // Execute .four / .fourier commands after transient completes
    if (const auto* tran_ptr = newest_result<TransientResult>(result);
        !ckt.fourier_commands.empty() && tran_ptr) {
        for (const auto& fcmd : ckt.fourier_commands) {
            auto four_results = compute_fourier(fcmd.fundamental_freq,
                                                fcmd.signals,
                                                *tran_ptr);
            std::string formatted = format_fourier(four_results);
            result.print_output.push_back(std::move(formatted));
        }
    }

    return result;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

SimulationResult Simulator::run_step_sweep(Circuit& ckt) try {
    SimulationResult outer;
    const auto& sc = ckt.step_commands[0];

    StepResult step_result;
    step_result.step_variable = sc.name.empty() ? "temp" : sc.name;

    double val = sc.start;
    int direction = (sc.step > 0) ? 1 : -1;
    while (direction > 0 ? val <= sc.stop + std::abs(sc.step) * 0.001
                         : val >= sc.stop - std::abs(sc.step) * 0.001) {
        step_result.step_values.push_back(val);

        switch (sc.kind) {
        case StepCommand::SOURCE: {
            std::string target = lower(sc.name);
            for (auto& dev : ckt.devices()) {
                if (lower(dev->name()) == target) {
                    if (auto* vs = dynamic_cast<VSource*>(dev.get()))
                        vs->set_dc_value(val);
                    else if (auto* is = dynamic_cast<ISource*>(dev.get()))
                        is->set_dc_value(val);
                }
            }
            break;
        }
        case StepCommand::TEMP:
            ckt.options.temp = val + 273.15;
            break;
        case StepCommand::PARAM: {
            std::string source = ckt.source_text();
            if (source.empty() && !ckt.source_path().empty()) {
                std::ifstream f(ckt.source_path());
                if (f) {
                    std::ostringstream ss;
                    ss << f.rdbuf();
                    source = ss.str();
                }
            }
            if (!source.empty()) {
                // Replace or append .param override.
                // We search for existing .param <name> lines and replace
                // them. If none found, inject after the title line.
                std::string val_str = std::to_string(val);
                std::string name_lower = lower(sc.name);
                std::string modified;
                bool replaced = false;
                std::istringstream iss(source);
                std::string line;
                while (std::getline(iss, line)) {
                    // Check if this line is a .param defining our variable
                    std::string line_lower = lower(line);
                    // Match lines like ".param RVAL=..." or ".param RVAL =..."
                    auto pos = line_lower.find(".param");
                    if (pos != std::string::npos) {
                        // Find the param name after .param
                        auto npos = pos + 6;
                        while (npos < line_lower.size() && std::isspace(static_cast<unsigned char>(line_lower[npos])))
                            ++npos;
                        auto nstart = npos;
                        while (npos < line_lower.size() &&
                               (std::isalnum(static_cast<unsigned char>(line_lower[npos])) || line_lower[npos] == '_'))
                            ++npos;
                        std::string pname = line_lower.substr(nstart, npos - nstart);
                        if (pname == name_lower) {
                            modified += ".param " + sc.name + "=" + val_str + "\n";
                            replaced = true;
                            continue;
                        }
                    }
                    modified += line + "\n";
                }
                if (!replaced) {
                    // Inject after title line
                    auto nl = modified.find('\n');
                    std::string override_line = ".param " + sc.name + "=" + val_str + "\n";
                    if (nl != std::string::npos) {
                        modified.insert(nl + 1, override_line);
                    } else {
                        modified += "\n" + override_line;
                    }
                }
                Circuit new_ckt = parse(modified);
                // The re-parsed text keeps the deck's file context.
                if (ckt.event_kernel() && new_ckt.event_kernel())
                    new_ckt.event_kernel()->set_files(ckt.event_kernel()->files());
                new_ckt.step_commands.clear();
                auto inner = run(new_ckt);
                step_result.results.push_back(std::move(inner));
            }
            val += sc.step;
            continue;  // skip the shared run(ckt) below
        }
        }

        ckt.reset_state();

        auto saved_steps = std::move(ckt.step_commands);
        ckt.step_commands.clear();
        auto result = run(ckt);
        ckt.step_commands = std::move(saved_steps);

        step_result.results.push_back(std::move(result));
        val += sc.step;
    }

    outer.step = std::make_unique<StepResult>(std::move(step_result));
    return outer;
} catch (const event::RunTerminated& exit) {
    throw_run_terminated(exit);
}

void Simulator::register_device(std::string_view prefix, ModelMatcher matcher,
                                DeviceFactory factory) {
    registry_.push_back({std::string(prefix), std::move(matcher), std::move(factory)});
}

} // namespace neospice
