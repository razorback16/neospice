#include "devices/jfet_common.hpp"
#include "core/types.hpp"
#include "devices/jfet/jfet_model_card.hpp"
#include "devices/jfet2/jfet2_device.hpp"
#include "devices/jfet2/jfet2_model_card.hpp"
#include "parser/model_cards.hpp"
#include "parser/tokenizer.hpp"
#include <algorithm>
#include <cstdio>

namespace neospice {

namespace {
std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}
} // anonymous namespace

std::unique_ptr<ParsedElement> parse_jfet_element(
    const std::vector<std::string>& tokens, ParseContext& ctx)
{
    // J name drain gate source model [area] [off] [ic=VDS,VGS]
    if (tokens.size() < 5) {
        ctx.error("J card requires at least name, nd, ng, ns, model");
        return nullptr;
    }
    auto j = std::make_unique<ParsedJFET>();
    j->name = tokens[0];
    j->nd = ctx.node(tokens[1]);
    j->ng = ctx.node(tokens[2]);
    j->ns = ctx.node(tokens[3]);
    j->model_name = tokens[4];
    j->line_number = ctx.line_number;
    // Parse remaining: area=, m=, ic=, off, or bare area number
    for (size_t i = 5; i < tokens.size(); ++i) {
        auto eq = tokens[i].find('=');
        if (eq != std::string::npos) {
            std::string key = to_lower(tokens[i].substr(0, eq));
            std::string valstr = tokens[i].substr(eq + 1);
            // Handle "key= <value>" where whitespace split put value in next token
            if (valstr.empty() && i + 1 < tokens.size() &&
                tokens[i + 1].find('=') == std::string::npos) {
                ++i;
                valstr = tokens[i];
            }
            if (key == "area") {
                j->geom.area = parse_spice_number(valstr);
                j->geom.area_given = true;
            } else if (key == "m") {
                j->geom.m = parse_spice_number(valstr);
                j->geom.m_given = true;
            } else if (key == "ic") {
                // ic=VDS,VGS
                std::vector<double> icvals;
                size_t start = 0;
                while (start < valstr.size()) {
                    size_t comma = valstr.find(',', start);
                    if (comma == std::string::npos) comma = valstr.size();
                    std::string field = valstr.substr(start, comma - start);
                    if (!field.empty()) icvals.push_back(parse_spice_number(field));
                    start = comma + 1;
                }
                if (icvals.size() >= 1) { j->ic_vds = icvals[0]; j->ic_vds_given = true; }
                if (icvals.size() >= 2) { j->ic_vgs = icvals[1]; j->ic_vgs_given = true; }
            } else if (key == "temp" || key == "dtemp" || key == "ic-vds" || key == "ic-vgs") {
                j->instance_options.emplace_back(key, parse_spice_number(valstr));
            } else {
                // ngspice 47 INPdevParse (inpdpar.c): a keyword missing from
                // JFETpTable (jfet.c, jfet2.c) fails the card.
                ctx.error("JFET '" + j->name + "': unknown parameter (" + key + ")");
            }
        } else {
            std::string lower = to_lower(tokens[i]);
            if (lower == "off") {
                j->instance_options.emplace_back("off", 1.0);
                continue;
            }
            // Bare number = area factor (legacy SPICE2 syntax). INPdevParse
            // reads one leading number; any other bare word is an unknown
            // parameter.
            bool leading_area = false;
            if (!j->geom.area_given && i == 5) {
                try {
                    j->geom.area = parse_spice_number(tokens[i]);
                    j->geom.area_given = true;
                    leading_area = true;
                } catch (const ParseError&) {}
            }
            if (!leading_area)
                ctx.error("JFET '" + j->name + "': unknown parameter (" + tokens[i] + ")");
        }
    }
    return j;
}

void resolve_jfets(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx)
{
    // Resolve deferred JFETs (J-cards dispatch to JFET or JFET2 based on LEVEL)
    // LEVEL=1 (default, or unspecified) -> JFET (Shichman-Hodges)
    // LEVEL=2                           -> JFET2 (Parker-Skellern)
    std::unordered_map<std::string, std::unique_ptr<JFETModelCard>> jfet_cards;
    std::unordered_map<std::string, std::unique_ptr<JFET2ModelCard>> jfet2_cards;

    for (const auto& elem : elements) {
        const auto& j = static_cast<const ParsedJFET&>(*elem);
        auto it = models.find(j.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(j.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(j.line_number) +
                    ": Unknown model '" + j.model_name + "' for JFET '" + j.name + "'");
            }
            it = it2;
        }
        // Check that the model type is NJF or PJF
        std::string model_type = to_lower(it->second.type);
        if (model_type != "njf" && model_type != "pjf") {
            // INPgetMod (inpgmod.c) finds no JFET-typed model of that name and
            // the card fails ("incorrect model type"); 47 stops the run.
            throw ParseError("Line " + std::to_string(j.line_number) + ": JFET '" + j.name +
                "': incorrect model type: model '" + j.model_name + "' is of type '" +
                it->second.type + "', not NJF or PJF");
        }

        // Determine level: default=1 (JFET), 2 = JFET2 (Parker-Skellern)
        auto level_it = it->second.params.find("level");
        int level = (level_it == it->second.params.end()) ? 1
                    : model_level_value(level_it->second);

        if (level == 2) {
            // JFET2 (Parker-Skellern) model
            auto card_it = jfet2_cards.find(j.model_name);
            if (card_it == jfet2_cards.end()) {
                try {
                    card_it = jfet2_cards.emplace(j.model_name,
                                                   to_jfet2_card(it->second)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping JFET '%s'\n",
                            j.line_number, e.what(), j.name.c_str());
                    continue;
                }
            }
            int32_t nd = j.nd;
            int32_t ng = j.ng;
            int32_t ns = j.ns;
            JFET2Device::Geom g2;
            g2.area = j.geom.area;
            g2.area_given = j.geom.area_given;
            g2.m = j.geom.m;
            g2.m_given = j.geom.m_given;
            auto dev = JFET2Device::make(j.name, nd, ng, ns,
                                          g2, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), j.parse_order);
            if (j.ic_vds_given || j.ic_vgs_given) {
                dev->set_ic(j.ic_vds, j.ic_vds_given, j.ic_vgs, j.ic_vgs_given);
            }
            // ngspice 47 INPdevParse applies the .model line's instance
            // defaults, then the element line's AREA, M, TEMP, DTEMP and OFF
            // through JFET2pTable.
            for (const auto& [key, value] : card_it->second->instance_defaults)
                if (!dev->set_instance_param(key, value))
                    throw ParseError("Line " + std::to_string(j.line_number) + ": JFET '" +
                                     j.name + "': model instance default (" + key + ") was rejected");
            if (j.geom.area_given) (void)dev->set_instance_param("area", j.geom.area);
            if (j.geom.m_given) (void)dev->set_instance_param("m", j.geom.m);
            for (const auto& [key, value] : j.instance_options) {
                if (!dev->set_instance_param(key, value)) {
                    throw ParseError("Line " + std::to_string(j.line_number) + ": JFET '" +
                                     j.name + "': unknown parameter (" + key + ")");
                }
            }
            ckt.add_device(std::move(dev));
        } else {
            // Standard JFET (level 1 or unspecified)
            auto card_it = jfet_cards.find(j.model_name);
            if (card_it == jfet_cards.end()) {
                try {
                    card_it = jfet_cards.emplace(j.model_name,
                                                  to_jfet_card(it->second)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping JFET '%s'\n",
                            j.line_number, e.what(), j.name.c_str());
                    continue;
                }
            }
            int32_t nd = j.nd;
            int32_t ng = j.ng;
            int32_t ns = j.ns;
            auto dev = JFETDevice::make(j.name, nd, ng, ns,
                                         j.geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), j.parse_order);
            if (j.ic_vds_given || j.ic_vgs_given) {
                dev->set_ic(j.ic_vds, j.ic_vds_given, j.ic_vgs, j.ic_vgs_given);
            }
            // ngspice 47 INPdevParse applies the .model line's instance
            // defaults, then the element line's AREA, M, TEMP, DTEMP and OFF
            // through JFETpTable.
            for (const auto& [key, value] : card_it->second->instance_defaults)
                if (!dev->set_instance_param(key, value))
                    throw ParseError("Line " + std::to_string(j.line_number) + ": JFET '" +
                                     j.name + "': model instance default (" + key + ") was rejected");
            if (j.geom.area_given) (void)dev->set_instance_param("area", j.geom.area);
            if (j.geom.m_given) (void)dev->set_instance_param("m", j.geom.m);
            for (const auto& [key, value] : j.instance_options) {
                if (!dev->set_instance_param(key, value)) {
                    throw ParseError("Line " + std::to_string(j.line_number) + ": JFET '" +
                                     j.name + "': unknown parameter (" + key + ")");
                }
            }
            ckt.add_device(std::move(dev));
        }
    }
    for (auto& [name, card] : jfet_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : jfet2_cards) {
        ckt.add_model_card(std::move(card));
    }
}

void register_jfet_parser(DeviceRegistry& reg) {
    DeviceRegistry::ElementParserEntry entry;
    entry.prefix = 'j';
    entry.parse = parse_jfet_element;
    entry.resolve = resolve_jfets;
    reg.add_element_parser(std::move(entry));
}

} // namespace neospice
