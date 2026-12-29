// Translated from ngspice 47 src/xspice/mif/mifnoise.c (MIFnoise) and
// cm_noise_add_source of src/xspice/cm/cm.c.
// Public Domain - 20 Mar 2026 Seth Hillbrand.
//
// MIFnoise finds the noise sources of an instance in two ways. A model with
// the parameters noise_voltage or noise_current gets a white and a flicker
// source at its first output or input port. A model with the parameter
// noise_programmatic is called with Analysis::Noise and registers its sources
// itself. The driver (core/noise.cpp) does the part of N_CALC that is common
// to all devices: the transfer to the output, the sum and the integration.
#include "event/mif_analog_load.hpp"

#include <cmath>
#include <optional>
#include <string>

namespace neospice::event {

// cm_noise_add_source (cm.c:944-1010)
int CallContext::noise_add_source(const char* name, int conn, int port, MifNoiseSource type) {
    if (!noise_ || !name) return -1;
    const int idx = noise_->next_index++;
    if (!noise_->registering) return idx;

    // An invalid source keeps its index and makes no noise.
    if (conn < 0 || conn >= inst_.num_conn() || inst_.conn[static_cast<std::size_t>(conn)].is_null ||
        port < 0 || port >= inst_.conn[static_cast<std::size_t>(conn)].size) {
        kernel_.add_diagnostic(true, "cm_noise_add_source: invalid conn " + std::to_string(conn) +
                                         " port " + std::to_string(port) + " for '" + name + "'\n");
        conn = -1;
    }
    noise_->sources.push_back({std::string("_") + name, conn, port, type});
    return idx;
}

std::vector<MifAnalogLoad::NoiseGenerator> MifAnalogLoad::noise(const NoiseParams& params,
                                                                double freq, double temp) const {
    std::vector<NoiseGenerator> generators;
    if (!inst_.analog) return generators;

    // resolve_noise_nodes (mifnoise.c:141-190); nothing for a voltage source
    // at a port without a branch equation.
    const auto resolve = [&](int conn, int port,
                             MifNoiseSource type) -> std::optional<NoiseGenerator> {
        const auto c = static_cast<std::size_t>(conn);
        const auto p = static_cast<std::size_t>(port);
        const PortSmp& s = smp_[c][p];
        switch (type) {
        case MifNoiseSource::Current: return NoiseGenerator{s.pos_node, s.neg_node, 0.0};
        case MifNoiseSource::CurrentPos: return NoiseGenerator{s.pos_node, -1, 0.0};
        case MifNoiseSource::CurrentNeg: return NoiseGenerator{s.neg_node, -1, 0.0};
        case MifNoiseSource::Voltage: break;
        }
        switch (inst_.conn[c].port[p].type) {
        case MifPortType::Voltage:
        case MifPortType::DiffVoltage:
        case MifPortType::Resistance:
        case MifPortType::DiffResistance: return NoiseGenerator{s.branch, -1, 0.0};
        case MifPortType::Current:
        case MifPortType::DiffCurrent:
        case MifPortType::VsourceCurrent: return NoiseGenerator{s.ibranch, -1, 0.0};
        default: return std::nullopt;
        }
    };

    // eval_declarative_group (mifnoise.c:357-440) at the first port of the
    // first connection that is an output (noise_voltage) or an input
    // (noise_current).
    const auto declarative = [&](int param, bool output, MifNoiseSource type) {
        if (param < 0 || inst_.param[static_cast<std::size_t>(param)].is_null) return;
        for (int i = 0; i < inst_.num_conn(); i++) {
            const MifConnData& conn = inst_.conn[static_cast<std::size_t>(i)];
            if (conn.is_null || !(output ? conn.is_output : conn.is_input)) continue;
            for (int j = 0; j < conn.size; j++) {
                const MifPortData& port = conn.port[static_cast<std::size_t>(j)];
                if (port.is_null) continue;
                // is_voltage_noise_port (mifnoise.c:193-206)
                if (type == MifNoiseSource::Voltage && port.type != MifPortType::Voltage &&
                    port.type != MifPortType::DiffVoltage && port.type != MifPortType::Resistance &&
                    port.type != MifPortType::DiffResistance)
                    return;
                const std::optional<NoiseGenerator> at = resolve(i, j, type);
                if (!at) return;
                const auto value = [&](int p, double missing) {
                    return p >= 0 ? inst_.param[static_cast<std::size_t>(p)].element[0].rvalue
                                  : missing;
                };
                const double sv = value(param, 0.0);
                const double fc = value(params.corner, 0.0);
                const double n = value(params.exponent, 1.0);
                NoiseGenerator white = *at;
                NoiseGenerator flicker = *at;
                white.density = sv * sv;
                flicker.density = (fc > 0 && freq > 0) ? sv * sv * std::pow(fc / freq, n) : 0.0;
                generators.push_back(white);
                generators.push_back(flicker);
                return;
            }
        }
    };
    declarative(params.voltage, true, MifNoiseSource::Voltage);
    declarative(params.current, false, MifNoiseSource::Current);

    // The programmatic sources (mifnoise.c:505-523, 540-610, 660-690).
    if (params.programmatic < 0) return generators;
    const MifParamData& on = inst_.param[static_cast<std::size_t>(params.programmatic)];
    if (!on.is_null && !on.element[0].bvalue) return generators;

    // setup_noise_cm_context (mifnoise.c:443-474)
    MifInfo& mif = kernel_.mif();
    mif.instance = &inst_;
    mif.errmsg = "";
    mif.circuit.call_type = CallType::Analog;
    mif.circuit.init = false;
    mif.circuit.anal_init = false;
    mif.circuit.anal_type = Analysis::Noise;
    MifCircuitData circuit;
    circuit.anal_type = Analysis::Noise;
    circuit.frequency = 2.0 * M_PI * freq;  // CKTomega
    circuit.temperature = temp - 273.15;

    MifNoiseData data;
    data.registering = true;
    {
        CallContext ctx(kernel_, inst_, circuit, &data);
        inst_.model->call(ctx);
    }
    data.registering = false;
    data.next_index = 0;
    data.freq = freq;
    data.density.assign(data.sources.size(), 0.0);
    {
        CallContext ctx(kernel_, inst_, circuit, &data);
        inst_.model->call(ctx);
    }
    mif.circuit.anal_type = Analysis::Ac;  // restore_after_cm_func

    for (std::size_t i = 0; i < data.sources.size(); i++) {
        const MifNoiseData::Source& src = data.sources[i];
        NoiseGenerator g;
        if (src.conn >= 0)
            if (const auto at = resolve(src.conn, src.port, src.type)) g = *at;
        g.density = data.density[i];
        generators.push_back(g);
    }
    return generators;
}

}  // namespace neospice::event
