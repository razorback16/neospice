#include "devices/hfet_common.hpp"
#include "core/types.hpp"
#include "devices/hfet1/hfet1_device.hpp"
#include "devices/hfet1/hfet1_model_card.hpp"
#include "devices/hfet2/hfet2_device.hpp"
#include "devices/hfet2/hfet2_model_card.hpp"
#include "devices/mes/mes_device.hpp"
#include "devices/mesa/mesa_device.hpp"
#include "devices/mesa/mesa_model_card.hpp"
#include "devices/mes/mes_model_card.hpp"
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

// INPdevParse (inpdpar.c): the .model line's instance defaults, then the
// element line's own parameters, through the device's instance table.
template <typename Dev>
void apply_z_parameters(Dev& dev, const ModelCardRuntime& card, const ParsedHFET& z, bool mes) {
    for (const auto& [key, value] : card.instance_defaults)
        if (!dev.set_instance_param(key, value))
            throw ParseError("Line " + std::to_string(z.line_number) + ": Z card '" + z.name +
                             "': model instance default (" + key + ") was rejected");
    if (z.length_given) (void)dev.set_instance_param("l", z.length);
    if (z.width_given) (void)dev.set_instance_param("w", z.width);
    if (z.m_given) (void)dev.set_instance_param("m", z.m);
    // INP2Z drops an unlabeled leading value for MES (no AREA).
    if (z.area_given && !(mes && z.area_from_leading_value))
        (void)dev.set_instance_param("area", z.area);
    if (z.off) (void)dev.set_instance_param("off", 1.0);
    for (const auto& [key, value] : z.instance_options)
        if (!dev.set_instance_param(key, value))
            throw ParseError("Line " + std::to_string(z.line_number) + ": Z card '" + z.name +
                             "': unknown parameter (" + key + ") for this model level "
                             "(ngspice 47 rejects it)");
}

std::unique_ptr<ParsedElement> parse_hfet_element(
    const std::vector<std::string>& tokens, ParseContext& ctx)
{
    // Z name drain gate source model [L=val] [W=val] [M=val] [off] [ic=VDS,VGS]
    if (tokens.size() < 5) {
        ctx.error("Z card requires at least name, nd, ng, ns, model");
        return nullptr;
    }
    auto z = std::make_unique<ParsedHFET>();
    z->name = tokens[0];
    z->nd = ctx.node(tokens[1]);
    z->ng = ctx.node(tokens[2]);
    z->ns = ctx.node(tokens[3]);
    z->model_name = tokens[4];
    z->line_number = ctx.line_number;
    for (size_t i = 5; i < tokens.size(); ++i) {
        auto eq = tokens[i].find('=');
        if (eq != std::string::npos) {
            std::string key = to_lower(tokens[i].substr(0, eq));
            std::string valstr = tokens[i].substr(eq + 1);
            if (key == "l") {
                z->length = parse_spice_number(valstr); z->length_given = true;
            } else if (key == "w") {
                z->width = parse_spice_number(valstr); z->width_given = true;
            } else if (key == "m") {
                z->m = parse_spice_number(valstr); z->m_given = true;
            } else if (key == "area") {
                z->area = parse_spice_number(valstr); z->area_given = true;
            } else if (key == "ic") {
                z->ic_vector_given = true;
                std::vector<double> icvals;
                size_t start = 0;
                while (start < valstr.size()) {
                    size_t comma = valstr.find(',', start);
                    if (comma == std::string::npos) comma = valstr.size();
                    std::string field = valstr.substr(start, comma - start);
                    if (!field.empty()) icvals.push_back(parse_spice_number(field));
                    start = comma + 1;
                }
                if (icvals.size() >= 1) { z->ic_vds = icvals[0]; z->ic_vds_given = true; }
                if (icvals.size() >= 2) { z->ic_vgs = icvals[1]; z->ic_vgs_given = true; }
            } else if (key == "icvds") {
                z->ic_vds = parse_spice_number(valstr); z->ic_vds_given = true;
            } else if (key == "icvgs") {
                z->ic_vgs = parse_spice_number(valstr); z->ic_vgs_given = true;
            } else if (key == "temp" || key == "dtemp") {
                z->instance_options.emplace_back(key, parse_spice_number(valstr));
            } else if (key == "td" || key == "ts") {
                z->mesa_options.emplace_back(key, parse_spice_number(valstr));
            }
        } else {
            std::string lower = to_lower(tokens[i]);
            if (lower == "off") {
                z->off = true;
                continue;
            }
            if (!z->area_given) {
                try {
                    z->area = parse_spice_number(tokens[i]);
                    z->area_given = true;
                    z->area_from_leading_value = true;
                } catch (...) {}
            }
        }
    }
    return z;
}

void resolve_hfets(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx)
{
    // Resolve deferred Z elements (MES, HFET1, HFET2) by model LEVEL.
    std::unordered_map<std::string, std::unique_ptr<MESModelCard>> mes_cards;
    std::unordered_map<std::string, std::unique_ptr<MESAModelCard>> mesa_cards;
    std::unordered_map<std::string, std::unique_ptr<HFETAModelCard>> hfet1_cards;
    std::unordered_map<std::string, std::unique_ptr<HFET2ModelCard>> hfet2_cards;

    for (const auto& elem : elements) {
        const auto& z = static_cast<const ParsedHFET&>(*elem);
        auto it = models.find(z.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(z.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(z.line_number) +
                    ": Unknown model '" + z.model_name + "' for HFET/MES '" + z.name + "'");
            }
            it = it2;
        }
        std::string model_type = to_lower(it->second.type);
        if (model_type != "nhfet" && model_type != "phfet" &&
            model_type != "nmf" && model_type != "pmf") {
            throw ParseError("Line " + std::to_string(z.line_number) +
                ": Z card references unknown model type '" + it->second.type + "'");
        }
        // ngspice 47 inpdomod.c selects the device by LEVEL alone for any
        // NMF, PMF, NHFET or PHFET card (INPfindLev: default 1, rounded,
        // out-of-range values become 1): 0-1 MES, 2-4 MESA, 5 HFET1, 6 HFET2.
        int level = 1;
        auto lvl_it = it->second.params.find("level");
        if (lvl_it != it->second.params.end()) {
            const double rounded = lvl_it->second + 0.5;
            level = (rounded > -2147483648.0 && rounded < 2147483648.0)
                ? static_cast<int>(rounded) : 1;
            if (level < 0 || level > 99) level = 1;
        }
        if (level > 6) {
            throw ParseError("Line " + std::to_string(z.line_number) +
                ": Z card '" + z.name + "': model '" + z.model_name + "' has LEVEL=" +
                std::to_string(level) + "; ngspice 47 supports only mesfet levels "
                "1-4 and hfet levels 5-6");
        }
        const bool mes = level <= 1;
        if (level >= 2 && level <= 4) {
            // MESA (levels 2-4): its instance table has L, W, M, ICVDS, ICVGS,
            // TD, TS, DTEMP and OFF. INP2Z hands an unlabeled leading value to
            // AREA and the element line's IC= and TEMP= to the table, which
            // lacks all three, so ngspice 47 rejects the card.
            auto refuse = [&](const char* what) {
                throw ParseError("Line " + std::to_string(z.line_number) + ": Z card '" +
                    z.name + "': " + what + " (ngspice 47 rejects it for a MESA model "
                    "of LEVEL=" + std::to_string(level) + ")");
            };
            if (z.area_given) refuse("no such parameter on this device (area)");
            if (z.ic_vector_given) refuse("unknown parameter (ic)");
            // MESA supports the N type only; setup reports any other type and
            // sets NMF (mesasetup.c). An NHFET or PHFET card type is passed as
            // an unrecognized parameter and leaves the type unset.
            ModelCard card = it->second;
            if (model_type != "nmf" && model_type != "pmf") {
                fprintf(stderr, "Warning: Line %d: model '%s': unrecognized parameter (%s) - "
                        "ignored for LEVEL=%d\n", z.line_number,
                        z.model_name.c_str(), model_type.c_str(), level);
                card.type = "pmf";
            } else {
                card.type = model_type;
            }
            auto card_it = mesa_cards.find(z.model_name);
            if (card_it == mesa_cards.end()) {
                try {
                    card_it = mesa_cards.emplace(z.model_name, to_mesa_card(card)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping MESA '%s'\n",
                            z.line_number, e.what(), z.name.c_str());
                    continue;
                }
            }
            MESADevice::Geom geom;
            geom.length = z.length; geom.width = z.width; geom.m = z.m;
            geom.length_given = z.length_given;
            geom.width_given = z.width_given;
            geom.m_given = z.m_given;
            auto dev = MESADevice::make(z.name, z.nd, z.ng, z.ns, geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), z.parse_order);
            if (z.ic_vds_given || z.ic_vgs_given) {
                dev->set_ic(z.ic_vds, z.ic_vds_given, z.ic_vgs, z.ic_vgs_given);
            }
            apply_z_parameters(*dev, *card_it->second, z, false);
            for (const auto& [key, value] : z.mesa_options)
                if (!dev->set_instance_param(key, value))
                    throw ParseError("Line " + std::to_string(z.line_number) + ": Z card '" +
                                     z.name + "': unknown parameter (" + key + ")");
            ckt.add_device(std::move(dev));
            continue;
        }
        // create_model passes the type name to the selected device as a flag
        // parameter. MES knows only nmf/pmf and HFET1/2 only nhfet/phfet; any
        // other name is "unrecognized parameter - ignored", which leaves the
        // default N polarity (messetup.c, hfetsetup.c, hfet2 model default).
        ModelCard card = it->second;
        const bool type_known = mes ? (model_type == "nmf" || model_type == "pmf")
                                    : (model_type == "nhfet" || model_type == "phfet");
        if (!type_known) {
            fprintf(stderr, "Warning: Line %d: model '%s': unrecognized parameter (%s) - "
                    "ignored for LEVEL=%d; using N polarity\n", z.line_number,
                    z.model_name.c_str(), model_type.c_str(), level);
            card.type = mes ? "nmf" : "nhfet";
        } else {
            card.type = model_type;
        }
        int32_t nd = z.nd;
        int32_t ng = z.ng;
        int32_t ns = z.ns;

        if (mes) {
            auto card_it = mes_cards.find(z.model_name);
            if (card_it == mes_cards.end()) {
                try {
                    card_it = mes_cards.emplace(z.model_name,
                                                to_mes_card(card)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping HFET '%s'\n",
                            z.line_number, e.what(), z.name.c_str());
                    continue;
                }
            }
            MESDevice::Geom geom;
            // ngspice 47: area scales each instance; M counts parallel copies.
            // INP2Z drops an unlabeled leading value for MES (no AREA).
            if (!z.area_from_leading_value) geom.area = z.area;
            geom.m = z.m;
            auto dev = MESDevice::make(z.name, nd, ng, ns,
                                       geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), z.parse_order);
            if (z.ic_vds_given || z.ic_vgs_given) {
                dev->set_ic(z.ic_vds, z.ic_vds_given, z.ic_vgs, z.ic_vgs_given);
            }
            apply_z_parameters(*dev, *card_it->second, z, true);
            ckt.add_device(std::move(dev));
        } else if (level == 6) {
            auto card_it = hfet2_cards.find(z.model_name);
            if (card_it == hfet2_cards.end()) {
                try {
                    card_it = hfet2_cards.emplace(z.model_name,
                                                  to_hfet2_card(card)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping HFET '%s'\n",
                            z.line_number, e.what(), z.name.c_str());
                    continue;
                }
            }
            HFET2Device::Geom geom;
            geom.L = z.length; geom.W = z.width; geom.M = z.m;
            auto dev = HFET2Device::make(z.name, nd, ng, ns,
                                         geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), z.parse_order);
            if (z.ic_vds_given || z.ic_vgs_given) {
                dev->set_ic(z.ic_vds, z.ic_vds_given, z.ic_vgs, z.ic_vgs_given);
            }
            apply_z_parameters(*dev, *card_it->second, z, false);
            ckt.add_device(std::move(dev));
        } else {
            // LEVEL=5 -> HFET1
            auto card_it = hfet1_cards.find(z.model_name);
            if (card_it == hfet1_cards.end()) {
                try {
                    card_it = hfet1_cards.emplace(z.model_name,
                                                  to_hfet1_card(card)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping HFET '%s'\n",
                            z.line_number, e.what(), z.name.c_str());
                    continue;
                }
            }
            HFETADevice::Geom geom;
            geom.length = z.length; geom.width = z.width; geom.m = z.m;
            geom.length_given = z.length_given;
            geom.width_given = z.width_given;
            geom.m_given = z.m_given;
            auto dev = HFETADevice::make(z.name, nd, ng, ns,
                                         geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), z.parse_order);
            if (z.ic_vds_given || z.ic_vgs_given) {
                dev->set_ic(z.ic_vds, z.ic_vds_given, z.ic_vgs, z.ic_vgs_given);
            }
            apply_z_parameters(*dev, *card_it->second, z, false);
            ckt.add_device(std::move(dev));
        }
    }
    for (auto& [name, card] : mes_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mesa_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hfet1_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hfet2_cards) {
        ckt.add_model_card(std::move(card));
    }
}

void register_hfet_parser(DeviceRegistry& reg) {
    DeviceRegistry::ElementParserEntry entry;
    entry.prefix = 'z';
    entry.parse = parse_hfet_element;
    entry.resolve = resolve_hfets;
    reg.add_element_parser(std::move(entry));
}

} // namespace neospice
