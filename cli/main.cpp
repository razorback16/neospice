#include "api/neospice.hpp"
#include "event/event_result.hpp"
#include "event/trace_writer.hpp"
#include "output/raw_writer.hpp"
#include <charconv>
#include <iostream>
#include <string>
#include <filesystem>
#include <chrono>
#include <fstream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: neospice <netlist.cir> [-o output.raw] [--split] "
                     "[-D name[=value]] [--set name[=value]] "
                     "[--dump-stage translate|expand|autobridge] [--events events.json] [--event-trace trace.jsonl] "
                     "[--eprint node[,node...]] [--allow-external-code] [--threads count]\n";
        return 1;
    }

    std::string input_path = argv[1];
    std::string output_path;
    // --events: the event-node values of each analysis (EventResult) as one
    // JSON line, in the layout of the ngspice 47 event-trace history record.
    // One line per analysis that has event results (.op, .dc, .ac, .noise,
    // transient), in run order; written only for a circuit with event
    // instances.
    std::string events_path;
    // --eprint NODE[,NODE...]: after the run, the text of ngspice 47's
    // `eprint NODE ...` (plan D10, U1) for the last analysis with event
    // results: stdout text to stdout, error text to stderr. After a failed
    // analysis, the partial history of that analysis (ngspice prints the
    // circuit's current job data). The exit status is the run's.
    std::optional<std::vector<std::string>> eprint_nodes;
    // --event-trace: the run's event trace (the ngspice 47 event-trace
    // format, event/trace_writer.hpp) as JSONL. Event circuits only.
    std::string event_trace_path;
    // --allow-external-code: d_process may start its program and d_cosim load
    // its shared library (Simulator::set_allow_external_code).
    bool allow_external_code = false;
    bool split = false;
    // Front-end variables in command-line order: -D name=value is ngspice's
    // command-line definition (a string), --set name=value a `set` line of
    // spinit or .spiceinit (typed: number, real or string).
    std::vector<std::pair<bool, std::string>> variables;  // (is_set, assignment)
    std::optional<neospice::Simulator::FrontEndStage> dump_stage;
    // The variables neospice reads: ngbehavior and the U-device translator's
    // ps_* options (udevices.c:242-260, cp_getvar). ngspice 47 accepts any
    // name; another name would be silently ignored here, so it is refused.
    static const std::set<std::string> kVariables = {
        "ngbehavior",        "ps_global_tmodels",      "ps_global_hash_table",
        "ps_ports_and_pins", "ps_udevice_msgs",        "ps_udevice_exit",
        "ps_scan_gates_optimize", "ps_tpz_delays",     "ps_with_inverters",
        "ps_with_tri_inverters",  "ps_use_mntymx",
        // The event code's variables (event/elaborate.hpp): auto-bridging
        // (evtcheck_nodes.c), the gate delay type (dlmain.c), xtrtol
        // (cktdojob.c) and noisyxspice (evtload.c).
        "auto_bridge", "no_auto_bridge_family", "digital_delay_type", "xtrtol",
        "noisyxspice",
        // Whether NF divides W when a binned MOS model is chosen (inpgmod.c).
        "wnflag",
        // Silences TRNOISE sources (1-f-code.c); the process id from which
        // ngspice 47 would fill its pool of normal variates (wallace.c).
        "notrnoise", "rndprocess",
        // cp_numdgt, the precision of --eprint (evtprint.c:379-383).
        "numdgt"};
    // auto_bridge_<...> (evtcheck_nodes.c:448-678) and family vcc names.
    const auto known_variable = [&](const std::string& name) {
        return kVariables.count(name) != 0 || name.rfind("auto_bridge_", 0) == 0;
    };

    int threads = 1;
    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-o" && i + 1 < argc) {
            output_path = argv[++i];
        } else if (arg == "--events" && i + 1 < argc) {
            events_path = argv[++i];
        } else if (arg == "--eprint" && i + 1 < argc) {
            // Node names separated by commas; an empty list is eprint
            // without arguments (its usage line).
            std::vector<std::string> nodes;
            std::istringstream list(argv[++i]);
            for (std::string name; std::getline(list, name, ',');)
                if (!name.empty()) nodes.push_back(name);
            eprint_nodes = std::move(nodes);
        } else if (arg == "--event-trace" && i + 1 < argc) {
            event_trace_path = argv[++i];
        } else if (arg == "--allow-external-code") {
            allow_external_code = true;
        } else if (arg == "--threads" && i + 1 < argc) {
            const std::string count = argv[++i];
            const auto [end, error] =
                std::from_chars(count.data(), count.data() + count.size(), threads);
            if (error != std::errc{} || end != count.data() + count.size() || threads < 1) {
                std::cerr << "Error: --threads " << count << " (expected a number of at least 1)\n";
                return 1;
            }
        } else if (arg == "--split") {
            split = true;
        } else if ((arg == "-D" || arg == "--set") && i + 1 < argc) {
            std::string kv = argv[++i];
            const std::string name = kv.substr(0, kv.find('='));
            if (!known_variable(name)) {
                std::cerr << "Error: " << arg << " " << name
                          << " is not supported (only ngbehavior, the ps_* U-device "
                             "options and the XSPICE event variables)\n";
                return 1;
            }
            variables.emplace_back(arg == "--set", kv);
        } else if (arg == "--dump-stage" && i + 1 < argc) {
            const std::string stage = argv[++i];
            using S = neospice::Simulator::FrontEndStage;
            if (stage == "translate") dump_stage = S::Translate;
            else if (stage == "expand") dump_stage = S::Expand;
            else if (stage == "autobridge") dump_stage = S::Autobridge;
            else {
                std::cerr << "Error: --dump-stage " << stage
                          << " (expected translate, expand or autobridge)\n";
                return 1;
            }
        } else {
            std::cerr << "Error: unknown argument '" << arg << "'\n";
            return 1;
        }
    }

    if (output_path.empty()) {
        auto p = std::filesystem::path(input_path);
        output_path = p.replace_extension(".raw").string();
    }

    // A circuit with XSPICE event instances (its run warnings are printed).
    bool event_circuit = false;
    // The --eprint text of a run whose analysis failed, printed after the
    // error.
    std::optional<neospice::event::EprintText> failed_eprint;
    const auto print_eprint = [](const neospice::event::EprintText& text) {
        std::cout << text.out << std::flush;
        std::cerr << text.err << std::flush;
    };
    // Declared before the circuit: the circuit's kernel holds a pointer to
    // the writer and is destroyed first.
    std::unique_ptr<neospice::event::EventTraceWriter> trace_writer;
    try {
        using Clock = std::chrono::high_resolution_clock;
        neospice::Simulator sim;
        sim.set_allow_external_code(allow_external_code);
        for (const auto& [is_set, kv] : variables) {
            if (is_set) sim.set_command(kv);
            else sim.define_variable(kv);
        }
        if (dump_stage && *dump_stage == neospice::Simulator::FrontEndStage::Autobridge) {
            // The generated bridge deck as ngspice 47 prints it with
            // auto_bridge >= 2 (evtcheck_nodes.c:796-801): the parser
            // prints it while loading; a later load error is not part of
            // the stage.
            bool shown = false;
            for (const auto& [is_set, kv] : variables)
                if (kv.substr(0, kv.find('=')) == "auto_bridge") shown = true;
            if (!shown) sim.set_command("auto_bridge=2");
            try {
                (void)sim.load(input_path);
            } catch (const neospice::ControlledExitError& e) {
                return e.status();
            } catch (const std::exception& e) {
                std::cerr << "Error: " << e.what() << "\n";
                return 1;
            }
            return 0;
        }
        if (dump_stage) {
            std::cout << sim.dump_stage(input_path, *dump_stage);
            return 0;
        }
        auto t_parse = Clock::now();
        auto ckt = sim.load(input_path);
        ckt.options.threads = threads;
        event_circuit = ckt.has_event_instances();
        if (!event_trace_path.empty()) {
            if (!event_circuit || ckt.event_kernel() == nullptr) {
                std::cerr << "Error: --event-trace needs a circuit with XSPICE event "
                             "instances; this circuit is analog only\n";
                return 1;
            }
            trace_writer = std::make_unique<neospice::event::EventTraceWriter>(event_trace_path);
            if (!trace_writer->ok()) {
                std::cerr << "Error: cannot write the event trace '" << event_trace_path << "'\n";
                return 1;
            }
            ckt.event_kernel()->set_trace_sink(trace_writer.get());
        }
        auto t_loaded = Clock::now();
        neospice::SimulationResult result;
        try {
            result = sim.run(ckt);
        } catch (const neospice::RunTerminatedError&) {
            throw;  // controlled_exit: ngspice ends the process, no eprint
        } catch (const neospice::SimulationError&) {
            // eprint after a failed analysis reads the circuit's current
            // event job, as ngspice's does (evtprint.c:160-178).
            if (eprint_nodes) failed_eprint = sim.eprint(ckt, *eprint_nodes);
            throw;
        }
        auto t_sim = Clock::now();
        // What the models with external code reported, for example a library
        // that d_cosim could not load: ngspice 47 goes on after it.
        if (allow_external_code && event_circuit)
            for (const auto& d : ckt.event_kernel()->diagnostics())
                (d.to_stderr ? std::cerr : std::cout) << d.text << std::flush;

        if (std::holds_alternative<std::monostate>(result.analysis) && !result.step) {
            std::cerr << "No analysis commands found in netlist\n";
            return 1;
        }

        for (const auto& po : result.print_output) {
            std::cout << po;
        }
        // Print output from .step sub-results
        if (result.step) {
            for (size_t i = 0; i < result.step->results.size(); ++i) {
                for (const auto& po : result.step->results[i].print_output) {
                    std::cout << po;
                }
            }
        }

        if (split) {
            std::visit(neospice::overloaded{
                [](std::monostate) {},
                [&](const neospice::DCResult& dc) {
                    neospice::write_raw(output_path, dc, ckt.title);
                    std::cout << "DC results written to " << output_path << "\n";
                },
                [&](const neospice::ACResult& ac) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".ac.raw").string();
                    neospice::write_raw(path, ac, ckt.title);
                    std::cout << "AC results written to " << path << "\n";
                },
                [&](const neospice::TransientResult& tran) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".tran.raw").string();
                    neospice::write_raw(path, tran, ckt.title);
                    std::cout << "Transient results written to " << path << "\n";
                },
                [&](const neospice::DCSweepResult& sw) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".dcsweep.raw").string();
                    neospice::write_raw(path, sw, ckt.title);
                    std::cout << "DC sweep results written to " << path << "\n";
                },
                [&](const neospice::NoiseResult& noise) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".noise.raw").string();
                    neospice::write_raw(path, noise, ckt.title);
                    std::cout << "Noise results written to " << path << "\n";
                },
                [&](const neospice::TFResult& tf) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".tf.raw").string();
                    neospice::write_raw(path, tf, ckt.title);
                    std::cout << "Transfer function results written to " << path << "\n";
                },
                [&](const neospice::PZResult& pz) {
                    auto path = std::filesystem::path(output_path)
                        .replace_extension(".pz.raw").string();
                    neospice::write_raw(path, pz, ckt.title);
                    std::cout << "Pole-zero results written to " << path << "\n";
                },
                [&](const neospice::SensResult& sens) {
                    neospice::write_raw(output_path, sens, ckt.title);
                }
            }, result.analysis);
        } else {
            neospice::write_raw(output_path, result, ckt.title);
            std::cout << "Results written to " << output_path << "\n";
        }

        if (eprint_nodes) print_eprint(sim.eprint(result, *eprint_nodes));

        if (!events_path.empty()) {
            const auto all_events = neospice::analysis_events(result);
            if (!all_events.empty()) {
                std::ofstream out(events_path, std::ios::binary);
                for (const neospice::event::EventResult* events : all_events)
                    out << neospice::event::event_result_json(*events);
            }
        }
        if (trace_writer && !trace_writer->close()) {
            std::cerr << "Error: writing the event trace '" << event_trace_path << "' failed\n";
            return 1;
        }

        auto t_write = Clock::now();
        auto parse_us = std::chrono::duration<double, std::micro>(t_loaded - t_parse).count();
        auto sim_us = std::chrono::duration<double, std::micro>(t_sim - t_loaded).count();
        auto write_us = std::chrono::duration<double, std::micro>(t_write - t_sim).count();
        auto total_us = std::chrono::duration<double, std::micro>(t_write - t_parse).count();
        std::cerr << "[neospice] parse=" << parse_us/1000.0 << " ms, sim="
                  << sim_us/1000.0 << " ms, write=" << write_us/1000.0
                  << " ms, total=" << total_us/1000.0 << " ms\n";
    } catch (const neospice::ControlledExitError& e) {
        // The front end printed ngspice's controlled_exit message already.
        return e.status();
    } catch (const neospice::ParseError& e) {
        std::cerr << "Parse error: " << e.what() << "\n";
        return 1;
    } catch (const neospice::RunTerminatedError& e) {
        // A code model called cm_cexit(code) (cmutil.c:528-531): the
        // messages the run printed, each on the stream ngspice prints it to,
        // then controlled_exit's line for a nonzero code and the exit status
        // (frontend/error.c:28-44).
        for (const auto& m : e.messages()) {
            std::ostream& os = m.to_stderr ? std::cerr : std::cout;
            os << m.text;
            if (m.text.empty() || m.text.back() != '\n') os << '\n';
            os.flush();
        }
        if (e.exit_code() != 0)
            std::cerr << "\nERROR: fatal error in ngspice, exit(" << e.exit_code() << ")\n";
        return e.exit_code();
    } catch (const neospice::SimulationError& e) {
        const auto& status = e.status();
        // The warnings an event run gathered, as ngspice prints them before
        // it stops ("Warning: Too many analog/event-driven solution
        // alternations", evtop.c). Analog runs keep their output.
        if (event_circuit)
            for (const std::string& w : status.warnings) std::cerr << w << "\n";
        std::cerr << "Simulation error: " << e.what() << "\n";
        std::cerr << "  converged: " << (status.converged ? "true" : "false") << "\n";
        std::cerr << "  iterations: " << status.iterations << "\n";
        std::cerr << "  residual: " << status.residual << "\n";
        std::cerr << "  worst_node_idx: " << status.worst_node_idx << "\n";
        std::cerr << "  method: "
                  << neospice::convergence_method_name(status.convergence_method) << "\n";
        if (failed_eprint) print_eprint(*failed_eprint);
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }

    return 0;
}
