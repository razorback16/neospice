#include "api/neospice.hpp"
#include "core/fourier.hpp"
#include "output/output.hpp"
#include "parser/netlist_parser.hpp"
#include "devices/vsource.hpp"
#include "devices/isource.hpp"
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace neospice {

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

// The newest result of one analysis type among the analyses a run produced.
template <typename Result>
const Result* newest_result(const SimulationResult& result) {
    if (const auto* r = std::get_if<Result>(&result.analysis)) return r;
    for (auto it = result.earlier_analyses.rbegin(); it != result.earlier_analyses.rend(); ++it)
        if (const auto* r = std::get_if<Result>(&*it)) return r;
    return nullptr;
}
} // anonymous namespace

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
    char buf[32];
    out += "     1 : " + prepared.title + "\n";  // the title card
    for (const auto& l : lines) {
        if (l.tokens.empty()) continue;
        // numparam has consumed the .param cards by listing time; they are
        // comments there, which the listing skips (inp.c:262).
        if (l.tokens[0] == ".param") continue;
        std::snprintf(buf, sizeof(buf), "%6d : ", l.line_number);
        out += buf;
        for (std::size_t j = 0; j < l.tokens.size(); ++j) {
            if (j) out += ' ';
            if (j == 0 && l.designator_pos > 0 && l.designator_pos < l.tokens[0].size()) {
                // subckt.c translate() names an expanded instance
                // <letter>.<instance>.<name> at every level: x1.xb.q1 is
                // q.x1.q.xb.q1.
                const std::string& t = l.tokens[0];
                const char letter = t[l.designator_pos];
                std::size_t from = 0;
                while (from < l.designator_pos) {
                    const std::size_t dot = t.find('.', from);
                    if (dot == std::string::npos || dot >= l.designator_pos) break;
                    out += letter;
                    out += '.';
                    out += t.substr(from, dot - from + 1);
                    from = dot + 1;
                }
                out += t.substr(from);
                continue;
            }
            out += l.tokens[j];
        }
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

DCResult Simulator::run_dc(Circuit& ckt) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_dc(ckt);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

DCResult Simulator::re_solve(Circuit& ckt) {
    ckt.finalize_if_needed();
    auto result = neospice::re_solve_dc(ckt);
    apply_save_filter(result,saved_signals(ckt));
    return result;
}
ACResult Simulator::re_solve_ac(Circuit& ckt, ACMode mode, int npoints, double fstart, double fstop) {
    ckt.finalize_if_needed();
    auto result = neospice::re_solve_ac(ckt,mode,npoints,fstart,fstop);
    apply_save_filter(result,saved_signals(ckt));
    return result;
}

DCSweepResult Simulator::run_dc_sweep(Circuit& ckt,
                                      const std::vector<DCSweepParam>& params) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_dc_sweep(ckt, params);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

TransientResult Simulator::run_transient(Circuit& ckt, double tstep, double tstop) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_transient(ckt, tstep, tstop);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

ACResult Simulator::run_ac(Circuit& ckt, ACMode mode,
                           int npoints, double fstart, double fstop) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_ac(ckt, mode, npoints, fstart, fstop);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

TransientResult Simulator::run_transient(Circuit& ckt, double tstep, double tstop,
                                         const TransientOptions& opts) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_transient(ckt, tstep, tstop, opts);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

ACResult Simulator::run_ac(Circuit& ckt, ACMode mode,
                           int npoints, double fstart, double fstop,
                           const ACOptions& opts) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    auto result = solve_ac(ckt, mode, npoints, fstart, fstop, opts);
    apply_save_filter(result, saved_signals(ckt));
    return result;
}

NoiseResult Simulator::run_noise(Circuit& ckt, const std::string& output_node,
                                 const std::string& input_src,
                                 ACMode mode,
                                 int npoints, double fstart, double fstop) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    return solve_noise(ckt, output_node, input_src, mode, npoints, fstart, fstop);
}

TFResult Simulator::run_tf(Circuit& ckt, const std::string& output_var,
                           const std::string& input_src) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    return solve_tf(ckt, output_var, input_src);
}

SensResult Simulator::run_sens(Circuit& ckt, const std::string& output_var) {
    ckt.finalize_if_needed();
    JobGmin job_gmin{ckt.options};
    return solve_sens(ckt, output_var);
}

GradientResult Simulator::sensitivity(Circuit& ckt, const std::vector<std::string>& outputs,
                                      const std::vector<std::string>& parameters) {
    ckt.finalize_if_needed();
    return solve_gradient(ckt, outputs, parameters);
}

ACGradientResult Simulator::sensitivity_ac(Circuit& ckt, const std::vector<std::string>& outputs,
    const std::vector<std::string>& parameters, const std::vector<double>& frequencies) {
    ckt.finalize_if_needed();
    return solve_ac_gradient(ckt, outputs, parameters, frequencies);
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

SimulationResult Simulator::run(Circuit& ckt) {
    ckt.finalize_if_needed();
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
}

SimulationResult Simulator::run_step_sweep(Circuit& ckt) {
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
}

void Simulator::register_device(std::string_view prefix, ModelMatcher matcher,
                                DeviceFactory factory) {
    registry_.push_back({std::string(prefix), std::move(matcher), std::move(factory)});
}

} // namespace neospice
