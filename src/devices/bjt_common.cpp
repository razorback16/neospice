#include "devices/bjt_common.hpp"
#include "core/types.hpp"
#include "devices/bjt/bjt_model_card.hpp"
#include "devices/hicum2/hicum2_device.hpp"
#include "devices/hicum2/hicum2_model_card.hpp"
#include "devices/vbic/vbic_device.hpp"
#include "devices/vbic/vbic_model_card.hpp"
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

std::unique_ptr<ParsedElement> parse_bjt_element(
    const std::vector<std::string>& tokens, ParseContext& ctx)
{
    // Q name nc nb ne [ns [nt]] modelname [area=X] [areab=X] [areac=X] [m=X] [ic=VBE,VCE] [off]
    if (tokens.size() < 5) {
        ctx.error("Q card requires at least name, nc, nb, ne, model");
        return nullptr;
    }
    auto q = std::make_unique<ParsedBJT>();
    q->name = tokens[0];
    q->nc = ctx.node(tokens[1]);
    q->nb = ctx.node(tokens[2]);
    q->ne = ctx.node(tokens[3]);
    q->line_number = ctx.line_number;

    // ngspice 47 INP2Q: nodes are read until a token names a model (from the
    // fourth token on), with at most five nodes. Missing substrate and
    // thermal ports are tied to ground; resolve_bjts rejects a fifth node
    // for a model that has only four (model_max_numnodes).
    auto is_model_name = [&](const std::string& tok) {
        const std::string lower = to_lower(tok);
        for (const auto& [mname, _] : ctx.models)
            if (to_lower(mname) == lower) return true;
        return false;
    };
    size_t param_start;
    if (is_model_name(tokens[4])) {
        q->ns = ctx.node("0");  // default substrate = ground
        q->model_name = tokens[4];
        param_start = 5;
    } else if (tokens.size() >= 7 && !is_model_name(tokens[5]) &&
               is_model_name(tokens[6])) {
        q->ns = ctx.node(tokens[4]);
        q->nt = ctx.node(tokens[5]);
        q->nt_given = true;
        q->model_name = tokens[6];
        param_start = 7;
    } else if (tokens.size() >= 6) {
        q->ns = ctx.node(tokens[4]);
        q->model_name = tokens[5];
        param_start = 6;
    } else {
        ctx.error("Q card: cannot determine model name");
        return nullptr;
    }

    // Parse optional parameters: area, areab, areac, m, temp, dtemp, ic, off.
    // ngspice 47 INPdevParse accepts an unlabeled number only directly after
    // the model name (it becomes "area"); any other bare word must be an
    // instance keyword.
    // Join "key = value", "key =value" and "key= value" into "key=value"
    // (INPgetTok treats '=' as a separator).
    std::vector<std::string> ptoks;
    for (size_t i = param_start; i < tokens.size(); ++i) {
        const std::string& t = tokens[i];
        if (t.empty()) continue;
        if (!ptoks.empty() && t.front() == '=' &&
            ptoks.back().find('=') == std::string::npos) {
            ptoks.back() += t;
        } else if (!ptoks.empty() && ptoks.back().back() == '=' &&
                   t.find('=') == std::string::npos) {
            ptoks.back() += t;
        } else {
            ptoks.push_back(t);
        }
    }
    for (size_t i = 0; i < ptoks.size(); ++i) {
        const std::string& tok = ptoks[i];
        auto eq = tok.find('=');
        if (eq == std::string::npos) {
            std::string lower = to_lower(tok);
            if (lower == "off") {
                q->geom.off = true;
                q->instance_options.emplace_back("off", 1.0);
                continue;
            }
            bool is_number = false;
            double num = 0.0;
            try {
                num = parse_spice_number(tok);
                is_number = true;
            } catch (...) {}
            if (is_number && i == 0) {
                q->geom.area = num;
                q->geom.area_given = true;
                q->leading_area = num;
                q->leading_area_given = true;
            } else {
                // Deferred: rejected for a Gummel-Poon BJT in resolve_bjts.
                q->instance_options.emplace_back(lower, 0.0);
            }
            continue;
        }
        std::string key = to_lower(tok.substr(0, eq));
        std::string valstr = tok.substr(eq + 1);
        if (key == "ic") {
            // ic=VBE,VCE (HICUM also takes VCS)
            std::vector<double> icvals;
            size_t start = 0;
            while (start < valstr.size()) {
                size_t comma = valstr.find(',', start);
                if (comma == std::string::npos) comma = valstr.size();
                std::string field = valstr.substr(start, comma - start);
                if (!field.empty()) icvals.push_back(parse_spice_number(field));
                start = comma + 1;
            }
            if (icvals.size() >= 1) { q->ic_vbe = icvals[0]; q->ic_vbe_given = true; }
            if (icvals.size() >= 2) { q->ic_vce = icvals[1]; q->ic_vce_given = true; }
            if (icvals.size() >= 3) { q->ic_vcs = icvals[2]; q->ic_vcs_given = true; }
            q->ic_count = icvals.size();
            continue;
        }
        double val = parse_spice_number(valstr);
        if (key == "area") { q->geom.area = val; q->geom.area_given = true; }
        else if (key == "areab") { q->geom.areab = val; q->geom.areab_given = true; }
        else if (key == "areac") { q->geom.areac = val; q->geom.areac_given = true; }
        else if (key == "m") { q->geom.m = val; q->geom.m_given = true; }
        else if (key == "off") { q->geom.off = val != 0.0; }
        q->instance_options.emplace_back(key, val);
    }
    return q;
}

void resolve_bjts(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx)
{
    // Resolve deferred BJTs (Q-cards dispatch to BJT, VBIC or HICUM by LEVEL)
    // LEVEL=0, 1 (default), or 2         -> BJT (Gummel-Poon)
    // LEVEL=4 or LEVEL=9               -> VBIC
    // LEVEL=8                          -> HICUM level 2
    std::unordered_map<std::string, std::unique_ptr<BJTModelCard>> bjt_cards;
    std::unordered_map<std::string, std::unique_ptr<VBICModelCard>> vbic_cards;
    std::unordered_map<std::string, std::unique_ptr<HICUM2ModelCard>> hicum2_cards;

    for (const auto& elem : elements) {
        const auto& q = static_cast<const ParsedBJT&>(*elem);
        auto it = models.find(q.model_name);
        if (it == models.end()) {
            auto it2 = models.find(to_lower(q.model_name));
            if (it2 == models.end()) {
                throw ParseError("Line " + std::to_string(q.line_number) +
                    ": Unknown model '" + q.model_name + "' for BJT '" + q.name + "'");
            }
            it = it2;
        }
        // Check that the model type is NPN, PNP, or LPNP (lateral PNP, which
        // ngspice treats as PNP polarity with a lateral substrate).
        std::string model_type = to_lower(it->second.type);
        if (model_type != "npn" && model_type != "pnp" && model_type != "lpnp") {
            throw ParseError("Line " + std::to_string(q.line_number) +
                             ": Q card '" + q.name + "' references non-BJT model '" +
                             q.model_name + "'");
        }

        // Determine level: default=1 (BJT), 4 or 9 = VBIC, 8 = HICUM
        auto level_it = it->second.params.find("level");
        int level = (level_it == it->second.params.end()) ? 1
                    : model_level_value(level_it->second);

        if (level != 0 && level != 1 && level != 2 && level != 4 && level != 8 && level != 9) {
            throw ParseError("Line " + std::to_string(q.line_number) +
                             ": unsupported BJT model level " + std::to_string(level) +
                             " for '" + q.model_name + "'");
        }
        if (q.nt_given && level != 4 && level != 8 && level != 9) {
            throw ParseError("Line " + std::to_string(q.line_number) + ": Q card '" +
                             q.name + "': too many nodes for this model type "
                             "(ngspice 47 INP2Q)");
        }
        if (level == 4 || level == 9) {
            // VBIC model
            auto card_it = vbic_cards.find(q.model_name);
            if (card_it == vbic_cards.end()) {
                try {
                    card_it = vbic_cards.emplace(q.model_name,
                                                  to_vbic_card(it->second)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping BJT '%s'\n",
                            q.line_number, e.what(), q.name.c_str());
                    continue;
                }
            }
            auto dev = VBICDevice::make(q.name, q.nc, q.nb, q.ne, q.ns,
                                        q.nt_given ? q.nt : GROUND_INTERNAL,
                                        q.nt_given, *card_it->second);
            // ngspice 47 INPdevParse: .model instance defaults, then the
            // element-line parameters, then INP2Q's leading area.
            auto apply = [&](const std::string& key, double value) {
                if (!dev->set_instance_param(key, value)) {
                    throw ParseError("Line " + std::to_string(q.line_number) + ": VBIC '" +
                                     q.name + "': unknown parameter (" + key +
                                     ") (ngspice 47 rejects it)");
                }
            };
            for (const auto& [key, value] : card_it->second->instance_defaults)
                apply(key, value);
            for (const auto& [key, value] : q.instance_options)
                apply(key, value);
            if (q.leading_area_given) apply("area", q.leading_area);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), q.parse_order);
            if (q.ic_vbe_given || q.ic_vce_given) {
                dev->set_ic(q.ic_vbe, q.ic_vbe_given, q.ic_vce, q.ic_vce_given);
            }
            ckt.add_device(std::move(dev));
        } else if (level == 8) {
            // HICUM level 2
            // A model card that ngspice 47 rejects (hicum2mpar.c E_BADPARM,
            // for example TYPE=) stops the parse, as in 47.
            auto card_it = hicum2_cards.find(q.model_name);
            if (card_it == hicum2_cards.end()) {
                card_it = hicum2_cards.emplace(q.model_name,
                                               to_hicum2_card(it->second)).first;
            }
            auto dev = HICUM2Device::make(q.name, q.nc, q.nb, q.ne, q.ns,
                                          q.nt_given ? q.nt : GROUND_INTERNAL,
                                          q.nt_given, *card_it->second);
            // ngspice 47 INPdevParse: .model instance defaults, then the
            // element-line parameters, then INP2Q's leading area.
            auto apply = [&](const std::string& key, double value) {
                if (!dev->set_instance_param(key, value)) {
                    throw ParseError("Line " + std::to_string(q.line_number) + ": HICUM '" +
                                     q.name + "': unknown parameter (" + key +
                                     ") (ngspice 47 rejects it)");
                }
            };
            for (const auto& [key, value] : card_it->second->instance_defaults)
                apply(key, value);
            for (const auto& [key, value] : q.instance_options)
                apply(key, value);
            if (q.leading_area_given) apply("area", q.leading_area);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), q.parse_order);
            if (q.ic_count > 3) {
                throw ParseError("Line " + std::to_string(q.line_number) + ": HICUM '" +
                                 q.name + "': IC takes at most VBE, VCE and VCS "
                                 "(ngspice 47 rejects it)");
            }
            if (q.ic_count > 0) {
                dev->set_ic(q.ic_vbe, q.ic_vbe_given, q.ic_vce, q.ic_vce_given,
                            q.ic_vcs, q.ic_vcs_given);
            }
            ckt.add_device(std::move(dev));
        } else {
            // Standard BJT (level 1 or unspecified)
            auto card_it = bjt_cards.find(q.model_name);
            if (card_it == bjt_cards.end()) {
                try {
                    card_it = bjt_cards.emplace(q.model_name,
                                                to_bjt_card(it->second)).first;
                } catch (const ParseError& e) {
                    fprintf(stderr, "Warning: Line %d: %s — skipping BJT '%s'\n",
                            q.line_number, e.what(), q.name.c_str());
                    continue;
                }
            }
            auto dev = BJTDevice::make(q.name, q.nc, q.nb, q.ne, q.ns,
                                       BJTDevice::Geom{}, *card_it->second);
            // ngspice 47 INPdevParse: .model instance defaults, then the
            // element-line parameters, then INP2Q's leading area.
            auto apply = [&](const std::string& key, double value) {
                if (!dev->set_instance_param(key, value)) {
                    throw ParseError("Line " + std::to_string(q.line_number) + ": BJT '" +
                                     q.name + "': unknown parameter (" + key +
                                     ") (ngspice 47 rejects it)");
                }
            };
            for (const auto& [key, value] : card_it->second->instance_defaults)
                apply(key, value);
            for (const auto& [key, value] : q.instance_options)
                apply(key, value);
            if (q.leading_area_given) apply("area", q.leading_area);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), q.parse_order);
            if (q.ic_vbe_given || q.ic_vce_given) {
                dev->set_ic(q.ic_vbe, q.ic_vbe_given, q.ic_vce, q.ic_vce_given);
            }
            ckt.add_device(std::move(dev));
        }
    }
    for (auto& [name, card] : bjt_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : vbic_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hicum2_cards) {
        ckt.add_model_card(std::move(card));
    }
}

void register_bjt_parser(DeviceRegistry& reg) {
    DeviceRegistry::ElementParserEntry entry;
    entry.prefix = 'q';
    entry.parse = parse_bjt_element;
    entry.resolve = resolve_bjts;
    reg.add_element_parser(std::move(entry));
}

} // namespace neospice
