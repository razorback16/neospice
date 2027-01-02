#include <nanobind/nanobind.h>
#include <nanobind/ndarray.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/vector.h>
#include <nanobind/stl/map.h>
#include <nanobind/stl/optional.h>
#include <nanobind/stl/complex.h>
#include <nanobind/stl/unique_ptr.h>
#include <nanobind/stl/unordered_map.h>
#include "api/neospice.hpp"
#include "output/raw_writer.hpp"
#include <cstring>

namespace nb = nanobind;
using namespace neospice;

// SimulationResult contains unique_ptr<StepResult> → not copyable.
// StepResult contains vector<SimulationResult> → also not copyable.
// std::is_copy_constructible gives a false positive for StepResult because
// vector's copy ctor is not SFINAE-constrained; override the trait here.
NAMESPACE_BEGIN(NB_NAMESPACE)
NAMESPACE_BEGIN(detail)
template <> struct is_copy_constructible<SimulationResult> : std::false_type {};
template <> struct is_copy_constructible<SweepResult> : std::false_type {};
template <> struct is_copy_constructible<StepResult>       : std::false_type {};
NAMESPACE_END(detail)
NAMESPACE_END(NB_NAMESPACE)

// Helper: copy std::vector<double> into a heap-allocated NumPy array
static nb::ndarray<nb::numpy, double, nb::shape<-1>>
make_owned_double_array(const std::vector<double>& vec) {
    size_t n = vec.size();
    double* data = new double[n];
    std::memcpy(data, vec.data(), n * sizeof(double));
    nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<double*>(p); });
    return nb::ndarray<nb::numpy, double, nb::shape<-1>>(data, {n}, owner);
}

// Helper: copy std::vector<std::complex<double>> into a heap-allocated NumPy array
static nb::ndarray<nb::numpy, std::complex<double>, nb::shape<-1>>
make_owned_complex_array(const std::vector<std::complex<double>>& vec) {
    size_t n = vec.size();
    auto* data = new std::complex<double>[n];
    std::memcpy(data, vec.data(), n * sizeof(std::complex<double>));
    nb::capsule owner(data, [](void* p) noexcept {
        delete[] static_cast<std::complex<double>*>(p);
    });
    return nb::ndarray<nb::numpy, std::complex<double>, nb::shape<-1>>(data, {n}, owner);
}

NB_MODULE(_core, m) {
    m.doc() = "neospice: fast SPICE circuit simulator";

    // --- Enums ---
    nb::enum_<ACMode>(m, "ACMode")
        .value("DEC", ACMode::DEC)
        .value("OCT", ACMode::OCT)
        .value("LIN", ACMode::LIN);

    nb::enum_<IntegrationMethod>(m, "IntegrationMethod")
        .value("TRAPEZOIDAL", IntegrationMethod::TRAPEZOIDAL)
        .value("GEAR2", IntegrationMethod::GEAR2);

    nb::enum_<ConvergenceMethod>(m, "ConvergenceMethod")
        .value("DIRECT", ConvergenceMethod::DIRECT)
        .value("GMIN_STEPPING", ConvergenceMethod::GMIN_STEPPING)
        .value("SOURCE_STEPPING", ConvergenceMethod::SOURCE_STEPPING)
        .value("PSEUDO_TRANSIENT", ConvergenceMethod::PSEUDO_TRANSIENT)
        .value("OP_TRANSIENT", ConvergenceMethod::OP_TRANSIENT)
        .value("GAIN_HOMOTOPY", ConvergenceMethod::GAIN_HOMOTOPY);

    nb::enum_<PZType>(m, "PZType")
        .value("POLES", PZType::POLES)
        .value("ZEROS", PZType::ZEROS)
        .value("BOTH", PZType::BOTH);

    nb::enum_<PZTransferType>(m, "PZTransferType")
        .value("VOLTAGE", PZTransferType::VOLTAGE)
        .value("CURRENT", PZTransferType::CURRENT);

    // --- SimStatus ---
    nb::class_<SimStatus>(m, "SimStatus")
        .def_ro("converged", &SimStatus::converged)
        .def_ro("iterations", &SimStatus::iterations)
        .def_ro("convergence_method", &SimStatus::convergence_method)
        .def_ro("residual", &SimStatus::residual)
        .def_ro("worst_node_idx", &SimStatus::worst_node_idx)
        .def_ro("gmin_steps", &SimStatus::gmin_steps)
        .def_ro("source_steps", &SimStatus::source_steps)
        .def_ro("warnings", &SimStatus::warnings)
        .def_ro("elapsed_seconds", &SimStatus::elapsed_seconds);

    // --- Options structs ---
    nb::class_<SimOptions>(m, "SimulatorOptions")
        .def(nb::init<>())
        .def_rw("abstol", &SimOptions::abstol)
        .def_rw("reltol", &SimOptions::reltol)
        .def_rw("vntol", &SimOptions::vntol)
        .def_rw("trtol", &SimOptions::trtol)
        .def_rw("chgtol", &SimOptions::chgtol)
        .def_rw("gmin", &SimOptions::gmin)
        .def_rw("temp", &SimOptions::temp)
        .def_rw("tnom", &SimOptions::tnom)
        .def_rw("threads", &SimOptions::threads)
        .def_rw("max_iter", &SimOptions::max_iter)
        .def_rw("itl1", &SimOptions::itl1)
        .def_rw("itl4", &SimOptions::itl4)
        .def_rw("method", &SimOptions::method)
        .def_rw("no_throw", &SimOptions::no_throw)
        .def_rw("verbose", &SimOptions::verbose);

    nb::class_<SourceSpec>(m, "SourceSpec")
        .def(nb::init<>())
        .def_rw("dc", &SourceSpec::dc)
        .def_rw("ac_mag", &SourceSpec::ac_mag)
        .def_rw("ac_phase", &SourceSpec::ac_phase);

    nb::class_<PulseSpec>(m, "PulseSpec")
        .def(nb::init<>())
        .def_rw("v1", &PulseSpec::v1)
        .def_rw("v2", &PulseSpec::v2)
        .def_rw("td", &PulseSpec::td)
        .def_rw("tr", &PulseSpec::tr)
        .def_rw("tf", &PulseSpec::tf)
        .def_rw("pw", &PulseSpec::pw)
        .def_rw("per", &PulseSpec::per);

    nb::class_<SinSpec>(m, "SinSpec")
        .def(nb::init<>())
        .def_rw("vo", &SinSpec::vo)
        .def_rw("va", &SinSpec::va)
        .def_rw("freq", &SinSpec::freq)
        .def_rw("td", &SinSpec::td)
        .def_rw("theta", &SinSpec::theta)
        .def_rw("phase", &SinSpec::phase);

    nb::class_<TransientOptions>(m, "TransientOptions")
        .def(nb::init<>())
        .def_rw("uic", &TransientOptions::uic)
        .def_rw("tstart", &TransientOptions::tstart)
        .def_rw("tmax", &TransientOptions::tmax);

    nb::class_<ACOptions>(m, "ACOptions")
        .def(nb::init<>());

    nb::class_<DCSweepParam>(m, "DCSweepParam")
        .def(nb::init<>())
        .def_rw("source_name", &DCSweepParam::source_name)
        .def_rw("start", &DCSweepParam::start)
        .def_rw("stop", &DCSweepParam::stop)
        .def_rw("step", &DCSweepParam::step);

    // --- Circuit (move-only) ---
    nb::class_<Circuit>(m, "Circuit")
        .def(nb::init<>())
        .def_ro("title", &Circuit::title)
        .def_rw("options", &Circuit::options)
        .def("node_names", &Circuit::node_names)
        .def("device_names", &Circuit::device_names)
        .def("device_info", [](Circuit& c, const std::string& name) {
            return c.device_info(name);
        })
        .def("set_param", &Circuit::set_param)
        .def("update_param", &Circuit::update_param)
        .def("clear_reuse_cache", &Circuit::clear_reuse_cache)
        .def("reuse_statistics", &Circuit::reuse_statistics)
        .def("R", [](Circuit& c, const std::string& name,
                     const std::string& n1, const std::string& n2, double val) -> int {
            return static_cast<int32_t>(c.R(name, c.node(n1), c.node(n2), val));
        })
        .def("C", [](Circuit& c, const std::string& name,
                     const std::string& n1, const std::string& n2, double val,
                     std::optional<double> ic) -> int {
            return static_cast<int32_t>(c.C(name, c.node(n1), c.node(n2), val, ic));
        }, nb::arg("name"), nb::arg("n1"), nb::arg("n2"), nb::arg("val"),
           nb::arg("ic") = nb::none())
        .def("L", [](Circuit& c, const std::string& name,
                     const std::string& n1, const std::string& n2, double val) -> int {
            return static_cast<int32_t>(c.L(name, c.node(n1), c.node(n2), val));
        })
        .def("V", [](Circuit& c, const std::string& name,
                     const std::string& np, const std::string& nn,
                     double dc, double ac, double phase) -> int {
            return static_cast<int32_t>(c.V(name, c.node(np), c.node(nn), dc, ac, phase));
        }, nb::arg("name"), nb::arg("np"), nb::arg("nn"),
           nb::arg("dc") = 0.0, nb::arg("ac") = 0.0, nb::arg("phase") = 0.0)
        .def("I", [](Circuit& c, const std::string& name,
                     const std::string& np, const std::string& nn,
                     double dc, double ac, double phase) -> int {
            return static_cast<int32_t>(c.I(name, c.node(np), c.node(nn), dc, ac, phase));
        }, nb::arg("name"), nb::arg("np"), nb::arg("nn"),
           nb::arg("dc") = 0.0, nb::arg("ac") = 0.0, nb::arg("phase") = 0.0)
        .def("E", [](Circuit& c, const std::string& name,
                     const std::string& op, const std::string& on,
                     const std::string& cp, const std::string& cn, double gain) -> int {
            return static_cast<int32_t>(c.E(name, c.node(op), c.node(on), c.node(cp), c.node(cn), gain));
        })
        .def("G", [](Circuit& c, const std::string& name,
                     const std::string& op, const std::string& on,
                     const std::string& cp, const std::string& cn, double gm) -> int {
            return static_cast<int32_t>(c.G(name, c.node(op), c.node(on), c.node(cp), c.node(cn), gm));
        })
        .def("model", [](Circuit& c, const std::string& model_text) -> int {
            return static_cast<int32_t>(c.model(model_text));
        })
        .def("D", [](Circuit& c, const std::string& name,
                     const std::string& anode, const std::string& cathode,
                     const std::string& model) -> int {
            return static_cast<int32_t>(c.D(name, c.node(anode), c.node(cathode), model));
        })
        .def("Q", [](Circuit& c, const std::string& name,
                     const std::string& nc, const std::string& nb,
                     const std::string& ne, const std::string& model) -> int {
            return static_cast<int32_t>(
                c.Q(name, c.node(nc), c.node(nb), c.node(ne), model));
        })
        .def("Q", [](Circuit& c, const std::string& name,
                     const std::string& nc, const std::string& nb,
                     const std::string& ne, const std::string& ns,
                     const std::string& model) -> int {
            return static_cast<int32_t>(
                c.Q(name, c.node(nc), c.node(nb), c.node(ne), c.node(ns), model));
        })
        .def("J", [](Circuit& c, const std::string& name,
                     const std::string& nd, const std::string& ng,
                     const std::string& ns, const std::string& model) -> int {
            return static_cast<int32_t>(
                c.J(name, c.node(nd), c.node(ng), c.node(ns), model));
        })
        .def("M", [](Circuit& c, const std::string& name,
                     const std::string& nd, const std::string& ng,
                     const std::string& ns, const std::string& nb,
                     const std::string& model, double w, double l) -> int {
            return static_cast<int32_t>(
                c.M(name, c.node(nd), c.node(ng), c.node(ns), c.node(nb), model, w, l));
        }, nb::arg("name"), nb::arg("nd"), nb::arg("ng"), nb::arg("ns"),
           nb::arg("nb"), nb::arg("model"), nb::arg("w") = 1e-6,
           nb::arg("l") = 1e-7)
        .def("B", [](Circuit& c, const std::string& name,
                     const std::string& np, const std::string& nn,
                     const std::string& expr_spec,
                     double tc1, double tc2, double temp, double dtemp) -> int {
            return static_cast<int32_t>(c.B(name, c.node(np), c.node(nn),
                                            expr_spec, tc1, tc2, temp, dtemp));
        }, nb::arg("name"), nb::arg("np"), nb::arg("nn"),
           nb::arg("expr"),
           nb::arg("tc1") = 0.0, nb::arg("tc2") = 0.0,
           nb::arg("temp") = -1.0, nb::arg("dtemp") = 0.0)
        .def("is_finalized", &Circuit::is_finalized)
        .def("finalize", &Circuit::finalize_if_needed)
        .def("include", &Circuit::include)
        .def("X", [](Circuit& c, const std::string& name,
                     const std::string& subckt,
                     const std::vector<std::string>& nodes) {
            c.X(name, subckt, nodes);
        }, nb::arg("name"), nb::arg("subckt"), nb::arg("nodes"));

    nb::class_<DeviceInfo>(m, "DeviceInfo")
        .def_ro("name", &DeviceInfo::name)
        .def_ro("type", &DeviceInfo::type)
        .def_ro("nodes", &DeviceInfo::nodes)
        .def_ro("value", &DeviceInfo::value);

    nb::class_<SweepPoint>(m, "SweepPoint")
        .def(nb::init<>())
        .def_rw("parameters", &SweepPoint::parameters)
        .def_rw("device_values", &SweepPoint::device_values)
        .def_rw("temperature_celsius", &SweepPoint::temperature_celsius);
    nb::class_<SweepOptions>(m, "SweepOptions")
        .def(nb::init<>())
        .def_rw("workers", &SweepOptions::workers)
        .def_rw("seed", &SweepOptions::seed);
    nb::class_<SweepSample>(m, "SweepSample")
        .def_ro("point", &SweepSample::point)
        .def_ro("error", &SweepSample::error)
        .def_prop_ro("result", [](SweepSample& sample) -> SimulationResult* {
            return sample.result ? &*sample.result : nullptr;
        }, nb::rv_policy::reference_internal);
    nb::class_<SweepResult>(m, "SweepResult")
        .def_prop_ro("samples", [](nb::object owner) {
            auto& batch = nb::cast<SweepResult&>(owner);
            nb::list samples;
            for (auto& sample : batch.samples)
                samples.append(nb::cast(&sample, nb::rv_policy::reference_internal, owner));
            return samples;
        })
        .def_ro("workers_used", &SweepResult::workers_used);
    nb::enum_<VariationDistribution>(m, "VariationDistribution")
        .value("Gaussian", VariationDistribution::Gaussian)
        .value("Uniform", VariationDistribution::Uniform);
    nb::class_<ParameterVariation>(m, "ParameterVariation")
        .def(nb::init<>())
        .def_rw("parameter", &ParameterVariation::parameter)
        .def_rw("nominal", &ParameterVariation::nominal)
        .def_rw("spread", &ParameterVariation::spread)
        .def_rw("distribution", &ParameterVariation::distribution);
    nb::class_<MonteCarloOptions>(m, "MonteCarloOptions")
        .def(nb::init<>())
        .def_rw("samples", &MonteCarloOptions::samples)
        .def_rw("execution", &MonteCarloOptions::execution)
        .def_rw("correlation", &MonteCarloOptions::correlation);
    nb::class_<SampleStatistics>(m, "SampleStatistics")
        .def_ro("count", &SampleStatistics::count)
        .def_ro("mean", &SampleStatistics::mean)
        .def_ro("standard_deviation", &SampleStatistics::standard_deviation)
        .def_ro("minimum", &SampleStatistics::minimum)
        .def_ro("maximum", &SampleStatistics::maximum)
        .def_ro("yield_fraction", &SampleStatistics::yield)
        .def_ro("histogram", &SampleStatistics::histogram)
        .def_ro("bin_edges", &SampleStatistics::bin_edges);
    m.def("summarize_samples", &summarize_samples,
          nb::arg("values"), nb::arg("lower"), nb::arg("upper"), nb::arg("bins") = 10);

    nb::class_<GradientResult>(m, "GradientResult")
        .def_ro("outputs", &GradientResult::outputs)
        .def_ro("parameters", &GradientResult::parameters)
        .def_ro("values", &GradientResult::values)
        .def_ro("jacobian", &GradientResult::jacobian)
        .def_ro("adjoint_solves", &GradientResult::adjoint_solves)
        .def_ro("status", &GradientResult::status);
    nb::class_<ACGradientResult>(m, "ACGradientResult")
        .def_ro("outputs", &ACGradientResult::outputs)
        .def_ro("parameters", &ACGradientResult::parameters)
        .def_ro("frequency", &ACGradientResult::frequency)
        .def_ro("values", &ACGradientResult::values)
        .def_ro("jacobian", &ACGradientResult::jacobian)
        .def_ro("adjoint_solves", &ACGradientResult::adjoint_solves)
        .def_ro("status", &ACGradientResult::status);

    nb::class_<ReuseStatistics>(m, "ReuseStatistics")
        .def_ro("dc_symbolic_analyses", &ReuseStatistics::dc_symbolic_analyses)
        .def_ro("ac_symbolic_analyses", &ReuseStatistics::ac_symbolic_analyses)
        .def_ro("dc_runs", &ReuseStatistics::dc_runs)
        .def_ro("ac_runs", &ReuseStatistics::ac_runs);

    // --- Simulator ---
    nb::class_<Simulator>(m, "Simulator")
        .def(nb::init<>())
        .def("load", &Simulator::load)
        // Text input; `input_dir` is the deck directory for the relative
        // data files of file-backed code models (plan U4,
        // Simulator::parse_with_input_dir). None: no deck directory, as in
        // ngspice 47's API text path.
        .def("parse", [](Simulator& self, const std::string& text,
                         std::optional<std::string> input_dir) {
            return input_dir ? self.parse_with_input_dir(text, *input_dir) : self.parse(text);
        }, nb::arg("text"), nb::arg("input_dir") = nb::none())
        // ngspice 47's -D name=value and `set name=value` (the reference set
        // runs its decks with -D ngbehavior=psa).
        .def("set_ngbehavior", &Simulator::set_ngbehavior)
        .def("define_variable", &Simulator::define_variable)
        .def("set_command", &Simulator::set_command)
        .def("set_allow_external_code", &Simulator::set_allow_external_code, nb::arg("allow"),
             "Allow the code models d_process (starts a program that the netlist names) and "
             "d_cosim (loads a shared library that it names). Off by default; turn it on only "
             "for netlists you trust.")
        .def("run_dc", &Simulator::run_dc)
        .def("re_solve", &Simulator::re_solve)
        .def("re_solve_ac", &Simulator::re_solve_ac)
        .def("run_transient",
             nb::overload_cast<Circuit&, double, double>(&Simulator::run_transient))
        .def("run_transient_with_opts",
             nb::overload_cast<Circuit&, double, double, const TransientOptions&>(
                 &Simulator::run_transient))
        .def("run_ac",
             nb::overload_cast<Circuit&, ACMode, int, double, double>(
                 &Simulator::run_ac))
        .def("run_ac_with_opts",
             nb::overload_cast<Circuit&, ACMode, int, double, double, const ACOptions&>(
                 &Simulator::run_ac))
        .def("run_noise", &Simulator::run_noise)
        .def("run_dc_sweep", &Simulator::run_dc_sweep)
        .def("run_tf", &Simulator::run_tf)
        .def("run_sens", &Simulator::run_sens)
        .def("sensitivity", &Simulator::sensitivity, nb::arg("circuit"), nb::arg("outputs"),
             nb::arg("parameters") = std::vector<std::string>{})
        .def("sensitivity_ac", &Simulator::sensitivity_ac, nb::arg("circuit"), nb::arg("outputs"),
             nb::arg("parameters"), nb::arg("frequencies"))
        .def("run", &Simulator::run)
        // ngspice 47's `eprint <nodes>` (plan D10, U1) on the run's last
        // analysis with event results; returns EprintText (out, err, rc).
        .def("eprint", [](const Simulator& self, const SimulationResult& result,
                          const std::vector<std::string>& nodes) {
            return self.eprint(result, nodes);
        }, nb::arg("result"), nb::arg("nodes"))
        .def("run_step_sweep", &Simulator::run_step_sweep)
        .def("run_sweep", &Simulator::run_sweep, nb::arg("netlist"), nb::arg("points"),
             nb::arg("options") = SweepOptions{}, nb::arg("from_file") = false,
             nb::call_guard<nb::gil_scoped_release>())
        .def("monte_carlo", &Simulator::monte_carlo, nb::arg("netlist"), nb::arg("variations"),
             nb::arg("options") = MonteCarloOptions{}, nb::arg("from_file") = false,
             nb::call_guard<nb::gil_scoped_release>());

    // --- Event results (design section 4.8) ---
    nb::class_<event::EventPoint>(m, "EventPoint")
        .def_ro("time", &event::EventPoint::time)
        .def_ro("op", &event::EventPoint::op)
        .def_ro("value", &event::EventPoint::text, "printed value, \"0s\" .. \"Uu\" for digital")
        .def_ro("state", &event::EventPoint::state, "\"0\", \"1\" or \"U\" for digital")
        .def_ro("strength", &event::EventPoint::strength, "\"s\", \"r\", \"z\" or \"u\" for digital")
        .def_ro("drivers", &event::EventPoint::drivers)
        .def_prop_ro("state_name", [](const event::EventPoint& p) {
            return std::string(event::digital_state_name(p.value.digital.state));
        })
        .def_prop_ro("strength_name", [](const event::EventPoint& p) {
            return std::string(event::digital_strength_name(p.value.digital.strength));
        })
        .def("__repr__", [](const event::EventPoint& p) {
            return "EventPoint(" + p.text + (p.op ? ", op" : "") + ")";
        });
    nb::class_<event::EventNodeResult>(m, "EventNode")
        .def_ro("name", &event::EventNodeResult::name)
        .def_ro("type", &event::EventNodeResult::type)
        .def_ro("index", &event::EventNodeResult::index)
        .def_ro("points", &event::EventNodeResult::points)
        .def_prop_ro("value", [](const event::EventNodeResult& n) -> nb::object {
            const event::EventPoint* p = n.final_point();
            return p ? nb::cast(p->text) : nb::none();
        }, "the last retained value, printed");
    nb::class_<event::EventStatistics>(m, "EventStatistics")
        .def_ro("op_alternations", &event::EventStatistics::op_alternations)
        .def_ro("op_load_calls", &event::EventStatistics::op_load_calls)
        .def_ro("op_event_passes", &event::EventStatistics::op_event_passes)
        .def_ro("tran_load_calls", &event::EventStatistics::tran_load_calls)
        .def_ro("tran_time_backups", &event::EventStatistics::tran_time_backups);
    nb::class_<event::EventMessage>(m, "EventMessage")
        .def_ro("port_index", &event::EventMessage::port_index)
        .def_ro("node", &event::EventMessage::node)
        .def_ro("instance", &event::EventMessage::instance)
        .def_ro("connection", &event::EventMessage::connection)
        .def_ro("port", &event::EventMessage::port)
        .def_ro("step", &event::EventMessage::step)
        .def_ro("op", &event::EventMessage::op)
        .def_ro("text", &event::EventMessage::text);
    nb::class_<event::EprintText>(m, "EprintText")
        .def_ro("out", &event::EprintText::out, "the stdout text of eprint")
        .def_ro("err", &event::EprintText::err, "the stderr text of eprint")
        .def_ro("rc", &event::EprintText::rc, "0 when the results were printed")
        .def("__str__", [](const event::EprintText& t) { return t.out; });
    nb::class_<event::EventResult>(m, "EventResult")
        .def_ro("analysis", &event::EventResult::analysis)
        .def_ro("rc", &event::EventResult::rc)
        .def_ro("nodes", &event::EventResult::nodes)
        .def_ro("statistics", &event::EventResult::statistics)
        .def_ro("messages", &event::EventResult::messages)
        .def("eprint", [](const event::EventResult& r, const std::vector<std::string>& nodes,
                          int numdgt) { return event::format_eprint(r, nodes, numdgt); },
             nb::arg("nodes"), nb::arg("numdgt") = -1,
             "the text of ngspice's eprint for these results")
        .def("node", [](const event::EventResult& r, const std::string& name) {
            const event::EventNodeResult* n = r.find(name);
            if (!n) throw nb::key_error(name.c_str());
            return *n;
        })
        .def("values", [](const event::EventResult& r) {
            std::map<std::string, std::string> out;
            for (const auto& n : r.nodes)
                if (const event::EventPoint* p = n.final_point()) out[n.name] = p->text;
            return out;
        }, "node name to last retained value, printed")
        .def("to_json", &event::event_result_json);
    nb::class_<DCResult::Column>(m, "DCColumn")
        .def_ro("name", &DCResult::Column::name, "ngspice vector name, e.g. auto_dac3#branch_1_0")
        .def_ro("current", &DCResult::Column::current)
        .def_ro("value", &DCResult::Column::value)
        .def_prop_ro("label", [](const DCResult::Column& c) {
            return ngspice_raw_variable(c.name).label;
        }, "the raw-file label, e.g. i(auto_dac3)");
    m.def("raw_label", [](const std::string& name) { return ngspice_raw_variable(name).label; },
          "ngspice 47 raw-file label of a vector name");

    // --- DCResult ---
    nb::class_<DCResult>(m, "DCResult")
        .def("voltage", [](DCResult& self, const std::string& node) -> double {
            try { return self.voltage(node); }
            catch (const std::out_of_range&) {
                throw nb::key_error(node.c_str());
            }
        })
        .def("current", [](DCResult& self, const std::string& dev) -> double {
            try { return self.current(dev); }
            catch (const std::out_of_range&) {
                throw nb::key_error(dev.c_str());
            }
        })
        .def("diff", [](DCResult& self, const std::string& np, const std::string& nn) {
            try { return self.diff(np, nn); }
            catch (const std::out_of_range& e) {
                throw nb::key_error(e.what());
            }
        })
        .def("signal_names", &DCResult::signal_names)
        .def_ro("status", &DCResult::status)
        .def_prop_ro("columns", [](const DCResult& self) -> nb::object {
            if (!self.ngspice_columns) return nb::none();
            return nb::cast(self.columns);
        }, "ngspice-ordered vectors (circuits with event instances), else None")
        .def_prop_ro("events", [](const DCResult& self) -> nb::object {
            return self.events ? nb::cast(*self.events) : nb::none();
        });

    // --- TransientResult ---
    nb::class_<TransientResult::Column>(m, "TransientColumn")
        .def_ro("name", &TransientResult::Column::name, "ngspice vector name, e.g. auto_dac3#branch_1_0")
        .def_ro("current", &TransientResult::Column::current)
        .def_prop_ro("values", [](const TransientResult::Column& c) {
            return make_owned_double_array(c.values);
        }, nb::rv_policy::move)
        .def_prop_ro("label", [](const TransientResult::Column& c) {
            return ngspice_raw_variable(c.name).label;
        }, "the raw-file label, e.g. i(auto_dac3)");
    nb::class_<TransientResult>(m, "TransientResult")
        .def_prop_ro("time", [](TransientResult& self) {
            return make_owned_double_array(self.time);
        }, nb::rv_policy::move)
        .def("voltage", [](TransientResult& self, const std::string& node) {
            try { return make_owned_double_array(self.voltage(node)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(node.c_str());
            }
        })
        .def("current", [](TransientResult& self, const std::string& dev) {
            try { return make_owned_double_array(self.current(dev)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(dev.c_str());
            }
        })
        .def("diff", [](TransientResult& self, const std::string& np, const std::string& nn) {
            try { return make_owned_double_array(self.diff(np, nn)); }
            catch (const std::out_of_range& e) {
                throw nb::key_error(e.what());
            }
        })
        .def("signal_names", &TransientResult::signal_names)
        .def_ro("rejected_steps", &TransientResult::rejected_steps)
        .def_ro("status", &TransientResult::status)
        .def_prop_ro("columns", [](const TransientResult& self) -> nb::object {
            if (!self.ngspice_columns) return nb::none();
            return nb::cast(self.columns);
        }, "ngspice-ordered vectors (circuits with event instances), else None")
        .def_prop_ro("events", [](const TransientResult& self) -> nb::object {
            return self.events ? nb::cast(*self.events) : nb::none();
        });

    // --- ACResult ---
    nb::class_<ACResult>(m, "ACResult")
        .def_prop_ro("frequency", [](ACResult& self) {
            return make_owned_double_array(self.frequency);
        }, nb::rv_policy::move)
        .def("voltage", [](ACResult& self, const std::string& node) {
            try { return make_owned_complex_array(self.voltage(node)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(node.c_str());
            }
        })
        .def("current", [](ACResult& self, const std::string& dev) {
            try { return make_owned_complex_array(self.current(dev)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(dev.c_str());
            }
        })
        .def("magnitude_db", [](ACResult& self, const std::string& node) {
            try { return make_owned_double_array(self.magnitude_db(node)); }
            catch (const std::out_of_range&) { throw nb::key_error(node.c_str()); }
        })
        .def("phase_deg", [](ACResult& self, const std::string& node) {
            try { return make_owned_double_array(self.phase_deg(node)); }
            catch (const std::out_of_range&) { throw nb::key_error(node.c_str()); }
        })
        .def("magnitude", [](ACResult& self, const std::string& node) {
            try { return make_owned_double_array(self.magnitude(node)); }
            catch (const std::out_of_range&) { throw nb::key_error(node.c_str()); }
        })
        .def("diff", [](ACResult& self, const std::string& np, const std::string& nn) {
            try { return make_owned_complex_array(self.diff(np, nn)); }
            catch (const std::out_of_range& e) {
                throw nb::key_error(e.what());
            }
        })
        .def("diff_magnitude_db", [](ACResult& self,
                const std::string& np, const std::string& nn) {
            try { return make_owned_double_array(self.diff_magnitude_db(np, nn)); }
            catch (const std::out_of_range& e) { throw nb::key_error(e.what()); }
        })
        .def("current_magnitude_db", [](ACResult& self, const std::string& dev) {
            try { return make_owned_double_array(self.current_magnitude_db(dev)); }
            catch (const std::out_of_range&) { throw nb::key_error(dev.c_str()); }
        })
        .def("current_phase_deg", [](ACResult& self, const std::string& dev) {
            try { return make_owned_double_array(self.current_phase_deg(dev)); }
            catch (const std::out_of_range&) { throw nb::key_error(dev.c_str()); }
        })
        .def("current_magnitude", [](ACResult& self, const std::string& dev) {
            try { return make_owned_double_array(self.current_magnitude(dev)); }
            catch (const std::out_of_range&) { throw nb::key_error(dev.c_str()); }
        })
        .def("signal_names", &ACResult::signal_names)
        .def_ro("status", &ACResult::status)
        .def_prop_ro("events", [](const ACResult& self) -> nb::object {
            return self.events ? nb::cast(*self.events) : nb::none();
        }, "the AC operating point's event-node results, or None")
        .def_prop_ro("keepopinfo_plot", [](const ACResult& self) -> nb::object {
            return self.keepopinfo_plot ? nb::cast(*self.keepopinfo_plot) : nb::none();
        }, "under .options keepopinfo, the \"AC Operating Point\" plot as a DCResult, else None");

    // --- DCSweepResult ---
    nb::class_<DCSweepResult>(m, "DCSweepResult")
        .def_prop_ro("sweep_values", [](DCSweepResult& self) {
            return make_owned_double_array(self.sweep_values);
        }, nb::rv_policy::move)
        .def_ro("sweep_var", &DCSweepResult::sweep_var)
        .def("voltage", [](DCSweepResult& self, const std::string& node) {
            try { return make_owned_double_array(self.voltage(node)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(node.c_str());
            }
        })
        .def("current", [](DCSweepResult& self, const std::string& dev) {
            try { return make_owned_double_array(self.current(dev)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(dev.c_str());
            }
        })
        .def("diff", [](DCSweepResult& self,
                const std::string& np, const std::string& nn) {
            try { return make_owned_double_array(self.diff(np, nn)); }
            catch (const std::out_of_range& e) { throw nb::key_error(e.what()); }
        })
        .def("signal_names", &DCSweepResult::signal_names)
        .def_ro("status", &DCSweepResult::status)
        .def_prop_ro("events", [](const DCSweepResult& self) -> nb::object {
            return self.events ? nb::cast(*self.events) : nb::none();
        }, "the sweep's event-node results, or None");

    // --- NoiseResult ---
    nb::class_<NoiseResult>(m, "NoiseResult")
        .def_prop_ro("frequency", [](NoiseResult& self) {
            return make_owned_double_array(self.frequency);
        }, nb::rv_policy::move)
        .def_prop_ro("output_noise_density", [](NoiseResult& self) {
            return make_owned_double_array(self.output_noise_density);
        }, nb::rv_policy::move)
        .def_prop_ro("input_noise_density", [](NoiseResult& self) {
            return make_owned_double_array(self.input_noise_density);
        }, nb::rv_policy::move)
        .def("output_noise_sqrt", [](NoiseResult& self) {
            return make_owned_double_array(self.output_noise_sqrt());
        })
        .def("input_noise_sqrt", [](NoiseResult& self) {
            return make_owned_double_array(self.input_noise_sqrt());
        })
        .def("integrated_output_noise", &NoiseResult::integrated_output_noise)
        .def("integrated_input_noise", &NoiseResult::integrated_input_noise)
        .def("device_names", &NoiseResult::device_names)
        .def("device_noise_density", [](NoiseResult& self, const std::string& name) {
            try { return make_owned_double_array(self.device_noise_density(name)); }
            catch (const std::out_of_range&) {
                throw nb::key_error(name.c_str());
            }
        })
        .def("signal_names", &NoiseResult::signal_names)
        .def_ro("status", &NoiseResult::status)
        .def_prop_ro("events", [](const NoiseResult& self) -> nb::object {
            return self.events ? nb::cast(*self.events) : nb::none();
        }, "the noise operating point's event-node results, or None")
        .def_prop_ro("keepopinfo_plot", [](const NoiseResult& self) -> nb::object {
            return self.keepopinfo_plot ? nb::cast(*self.keepopinfo_plot) : nb::none();
        }, "under .options keepopinfo, the \"NOISE Operating Point\" plot as a DCResult, else None");

    // --- TFResult ---
    nb::class_<TFResult>(m, "TFResult")
        .def_ro("output_var", &TFResult::output_var)
        .def_ro("input_src", &TFResult::input_src)
        .def_ro("transfer_function", &TFResult::transfer_function)
        .def_ro("input_impedance", &TFResult::input_impedance)
        .def_ro("output_impedance", &TFResult::output_impedance)
        .def_ro("status", &TFResult::status);

    // --- SensResult ---
    nb::class_<SensResult::Entry>(m, "SensEntry")
        .def_ro("element", &SensResult::Entry::element)
        .def_ro("parameter", &SensResult::Entry::parameter)
        .def_ro("sensitivity", &SensResult::Entry::sensitivity)
        .def_ro("normalized", &SensResult::Entry::normalized);

    nb::class_<SensResult>(m, "SensResult")
        .def_ro("output_var", &SensResult::output_var)
        .def_ro("output_value", &SensResult::output_value)
        .def_ro("entries", &SensResult::entries)
        .def("find", [](SensResult& self, const std::string& element) {
            try { return self.find(element); }
            catch (const std::out_of_range&) {
                throw nb::key_error(element.c_str());
            }
        })
        .def("sensitivity", [](SensResult& self, const std::string& element) {
            try { return self.sensitivity(element); }
            catch (const std::out_of_range&) {
                throw nb::key_error(element.c_str());
            }
        })
        .def("normalized_sensitivity", [](SensResult& self, const std::string& element) {
            try { return self.normalized_sensitivity(element); }
            catch (const std::out_of_range&) {
                throw nb::key_error(element.c_str());
            }
        })
        .def("signal_names", &SensResult::signal_names)
        .def_ro("status", &SensResult::status);

    // --- PZResult ---
    nb::class_<PZResult>(m, "PZResult")
        .def_prop_ro("poles", [](PZResult& self) {
            return make_owned_complex_array(self.poles);
        }, nb::rv_policy::move)
        .def_prop_ro("zeros", [](PZResult& self) {
            return make_owned_complex_array(self.zeros);
        }, nb::rv_policy::move)
        .def_ro("type", &PZResult::type)
        .def_ro("transfer_type", &PZResult::transfer_type)
        .def_ro("input_pos", &PZResult::input_pos)
        .def_ro("input_neg", &PZResult::input_neg)
        .def_ro("output_pos", &PZResult::output_pos)
        .def_ro("output_neg", &PZResult::output_neg)
        .def_ro("status", &PZResult::status)
        .def_prop_ro("keepopinfo_plot", [](const PZResult& self) -> nb::object {
            return self.keepopinfo_plot ? nb::cast(*self.keepopinfo_plot) : nb::none();
        }, "under .options keepopinfo, the \"Distortion Operating Point\" plot as a DCResult, else None");

    // --- MeasureResult ---
    nb::class_<MeasureResult>(m, "MeasureResult")
        .def_ro("values", &MeasureResult::values);

    // --- StepResult ---
    nb::class_<StepResult>(m, "StepResult")
        .def_prop_ro("step_values", [](StepResult& self) {
            size_t n = self.step_values.size();
            double* data = new double[n];
            std::memcpy(data, self.step_values.data(), n * sizeof(double));
            nb::capsule owner(data, [](void* p) noexcept { delete[] static_cast<double*>(p); });
            return nb::ndarray<nb::numpy, double, nb::shape<-1>>(data, {n}, owner);
        })
        .def_ro("step_variable", &StepResult::step_variable)
        .def_ro("results", &StepResult::results);

    // --- SimulationResult ---
    nb::class_<SimulationResult>(m, "SimulationResult")
        .def_prop_ro("analysis_type", [](const SimulationResult& self) -> nb::object {
            return std::visit([](auto&& arg) -> nb::object {
                using T = std::decay_t<decltype(arg)>;
                if constexpr (std::is_same_v<T, std::monostate>) return nb::none();
                else if constexpr (std::is_same_v<T, DCResult>) return nb::str("dc");
                else if constexpr (std::is_same_v<T, TransientResult>) return nb::str("transient");
                else if constexpr (std::is_same_v<T, ACResult>) return nb::str("ac");
                else if constexpr (std::is_same_v<T, DCSweepResult>) return nb::str("dc_sweep");
                else if constexpr (std::is_same_v<T, NoiseResult>) return nb::str("noise");
                else if constexpr (std::is_same_v<T, TFResult>) return nb::str("tf");
                else if constexpr (std::is_same_v<T, SensResult>) return nb::str("sens");
                else if constexpr (std::is_same_v<T, PZResult>) return nb::str("pz");
                else return nb::none();
            }, self.analysis);
        })
        .def_prop_ro("dc", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<DCResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("transient", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<TransientResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("ac", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<ACResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("dc_sweep", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<DCSweepResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("noise", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<NoiseResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("tf", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<TFResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("sens", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<SensResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("pz", [](const SimulationResult& self) -> nb::object {
            auto* p = std::get_if<PZResult>(&self.analysis);
            return p ? nb::cast(*p, nb::rv_policy::copy) : nb::none();
        })
        .def_prop_ro("measures", [](const SimulationResult& self) -> nb::object {
            return self.measures ? nb::cast(*self.measures) : nb::none();
        })
        .def_prop_ro("step", [](const SimulationResult& self) -> nb::object {
            return self.step ? nb::cast(*self.step) : nb::none();
        })
        .def_ro("print_output", &SimulationResult::print_output)
        .def_prop_ro("events", [](const SimulationResult& self) -> nb::object {
            const event::EventResult* e = operating_point_events(self);
            return e ? nb::cast(*e) : nb::none();
        }, "the operating point's event-node results, or None")
        .def_prop_ro("transient_events", [](const SimulationResult& self) -> nb::object {
            const event::EventResult* e = transient_events(self);
            return e ? nb::cast(*e) : nb::none();
        }, "the transient's event-node results, or None")
        .def_prop_ro("analysis_events", [](const SimulationResult& self) {
            std::vector<event::EventResult> out;
            for (const event::EventResult* e : analysis_events(self)) out.push_back(*e);
            return out;
        }, "every analysis' event-node results in run order");
}
