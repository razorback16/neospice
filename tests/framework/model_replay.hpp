// Model-level replay of ngspice 47 event-trace goldens: the real event kernel
// runs the real translated code models on the instance and node structure
// recorded in a trace golden. Instances that are not translated digital
// models (the auto-inserted adc/dac/bidi bridges, which are hybrid or analog
// side) run a scripted model that repeats what the golden records them
// doing, as tests/unit/test_event_replay.cpp does.
//
// Every record the kernel emits (iter_begin, iter_pass, node_eval, inst_call
// with its call data, dc_output, post_output, post_inst, dequeue, deq_output,
// deq_inst, backup, accept, hybrids, op_alter, iter_end) must equal the
// golden's, in order, and the final node histories must equal the golden's
// history record. Failures are reported through gtest.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace neospice::test::model_replay {

struct PortSpec {
    std::string node;
    bool digital = true;
    bool invert = false;
};

struct ConnSpec {
    std::string name;
    bool in = false;
    bool out = false;
    std::vector<PortSpec> ports;  // empty: a null connection
};

struct InstSpec {
    std::string name;
    // Empty: a scripted instance with the connections in `conns`. Otherwise
    // the SPICE model name of a translated digital model; `ports` then holds
    // the ports of each connection in the model's ifspec order and `params`
    // the parameters given on the model card (every other parameter keeps its
    // ifspec default and is null, as MIF leaves it).
    std::string model;
    std::vector<ConnSpec> conns;
    std::vector<std::vector<PortSpec>> ports;
    std::vector<std::pair<std::string, double>> params;
};

struct Fixture {
    std::string golden;  // relative to TEST_CIRCUITS_DIR
    std::vector<InstSpec> insts;
    int max_op_alternations = -1;  // .options maxopalter
    // `.options digital_delay_type` (0..3), absent when not set.
    std::optional<int> digital_delay_type;
};

PortSpec d(std::string node, bool invert = false);
PortSpec a(std::string node);
std::vector<PortSpec> digital(const std::vector<std::string>& nodes);
std::vector<PortSpec> analog(int count);
ConnSpec conn(std::string name, bool in, bool out, std::vector<PortSpec> ports);

// Scripted bridges.
InstSpec adc(std::string name, std::string ain, std::string dout);
InstSpec dac(std::string name, std::string din, std::string aout);
// An instance of a translated model.
InstSpec model(std::string name, std::string model_name,
               std::vector<std::vector<PortSpec>> ports,
               std::vector<std::pair<std::string, double>> params = {});

// Replays the golden; compares everything; reports failures via gtest.
void replay(const Fixture& fixture);

}  // namespace neospice::test::model_replay
