#pragma once
#include "core/types.hpp"
#include "devices/model_card_runtime.hpp"
#include "parser/expression.hpp"
#include "parser/model_cards.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <utility>

namespace neospice {

// The value com_altermod receives from inp_evaluate_temper (inp.c:2392),
// which prints the result with "%g" before the model parameter is set. The
// text is read with ft_numparse (numparse.c), whose rounding differs from
// strtod in the last bit.
inline double temper_altermod_value(double value) {
    char text[64];
    std::snprintf(text, sizeof text, "%g", value);
    if (!std::isfinite(value)) return value;
    const char* p = text;
    const bool negative = *p == '-';
    if (negative) ++p;
    const auto digits = [&p] {
        double number = 0.0;
        for (; *p >= '0' && *p <= '9'; ++p) number = number * 10.0 + (*p - '0');
        return number;
    };
    double mantissa = digits();
    if (*p == '.') {
        const char* fraction = ++p;
        const double numerator = digits();
        mantissa += numerator * std::pow(10.0, static_cast<double>(fraction - p));
    }
    if (negative) mantissa = -mantissa;
    if (*p != 'e') return mantissa;
    const double exponent = std::strtod(p + 1, nullptr);
    return mantissa * (exponent == 0.0 ? 1.0 : std::pow(10.0, exponent));
}

// A .model card of a device that neospice converts by hand (SW, CSW, R, C,
// L), kept with the TEMPER expressions ngspice 47 inp_parse_temper
// (inp.c:2243) takes off the line. The converted model starts from the
// numeric parameters only, as the blanked card does in 47. Before each
// analysis, and at each point of a .dc TEMP sweep, inp_evaluate_temper sets
// every expression's value with com_altermod; here the value is written into
// the card and the card converted again. The list is walked in reverse, as
// 47 prepends each expression to modtlist, so the first assignment in the
// source is applied last.
template <class T>
struct TemperatureModelCard : ModelCardRuntime {
    using Convert = T (*)(const ModelCard&);

    ModelCard card;
    T model;

    TemperatureModelCard(ModelCard source, Convert convert)
        : card(std::move(source)), model(convert(card)) {
        update_model_temperature = [this, convert](double celsius) {
            const std::unordered_map<std::string, double> parameters{{"temper", celsius}};
            for (auto it = card.temperature_expressions.rbegin();
                 it != card.temperature_expressions.rend(); ++it) {
                const double value = eval_temperature_expression(it->second, parameters);
                if (!std::isfinite(value))
                    throw ParseError("Model '" + card.name +
                                     "': non-finite temperature expression for '" +
                                     it->first + "'");
                card.params[it->first] = temper_altermod_value(value);
            }
            model = convert(card);
        };
    }

    // The update captures this object, and devices point at `model`.
    TemperatureModelCard(const TemperatureModelCard&) = delete;
    TemperatureModelCard& operator=(const TemperatureModelCard&) = delete;
};

} // namespace neospice
