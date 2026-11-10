#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

// The owning typed model card keeps updates alive for exactly as long as the
// UCB model they modify. No global registry or dangling model-address cache.
struct ModelCardRuntime {
    std::function<void(double)> update_model_temperature;
    void prepare_model_temperature(double temperature_kelvin) {
        if (update_model_temperature)
            update_model_temperature(temperature_kelvin - 273.15);
    }

    // ngspice 47 create_model (inpgmod.c) keeps a settable instance parameter
    // found on a .model line as a default for every instance of the model.
    // INPdevParse (inpdpar.c) applies the defaults through the instance table
    // before the element line's own parameters. The list is in that
    // application order, which is the reverse of the source order, because
    // create_model prepends each default (wl_cons). Values are already
    // converted for the parameter's type (INPgetValue).
    std::vector<std::pair<std::string, double>> instance_defaults;
};

} // namespace neospice
