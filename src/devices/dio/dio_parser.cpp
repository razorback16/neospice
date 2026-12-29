#include "devices/dio/dio_parser.hpp"
#include "devices/dio/dio_model_card.hpp"
#include "core/types.hpp"
#include "parser/model_cards.hpp"
#include "parser/tokenizer.hpp"
#include <algorithm>
#include <cstdio>
#include <unordered_set>

namespace neospice {

namespace {
std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}

// INPlookMod: whether a .model card defines `token`.
bool names_model(const ParseContext& ctx, const std::string& token) {
    return ctx.models.count(token) != 0 || ctx.models.count(to_lower(token)) != 0;
}
} // anonymous namespace

std::unique_ptr<ParsedElement> parse_diode_element(
    const std::vector<std::string>& tokens, ParseContext& ctx)
{
    // D name anode cathode [tj] modelname [area=.. pj=.. m=.. ic=.. temp=.. dtemp=..]
    if (tokens.size() < 4) {
        ctx.error("Diode requires name, anode, cathode, modelname");
        return nullptr;
    }
    auto dd = std::make_unique<ParsedDiode>();
    dd->name = tokens[0];
    dd->anode = ctx.node(tokens[1]);
    dd->cathode = ctx.node(tokens[2]);
    // INP2D: the model is the first name after the two nodes that a .model
    // card defines, and one more node, tj, can stand before it.
    std::size_t model_at = 3;
    if (tokens.size() > 4 && !names_model(ctx, tokens[3]) && names_model(ctx, tokens[4])) {
        dd->tj = ctx.node(tokens[3]);
        model_at = 4;
    }
    dd->model_name = tokens[model_at];
    dd->line_number = ctx.line_number;
    // get_number_terminals (inpcom.c): in PSpice mode a D card without the
    // word `thermal` has two nodes, and the next word is the model name.
    if (dd->tj && ctx.ps_mode)
        dd->model_name_found = std::any_of(tokens.begin(), tokens.end(), [](const std::string& t) {
            return to_lower(t) == "thermal";
        });
    // Instance parameters follow ngspice 47's DIOpTable (dio.c). Every value
    // goes through the SPICE number parser so scale suffixes are honored, and
    // each parameter records that it was given: ngspice 47 diosetup.c lets an
    // explicit AREA=1 or PJ=0 override the model's AREA/PJ.
    for (size_t i = model_at + 1; i < tokens.size(); ++i) {
        auto eq = tokens[i].find('=');
        if (eq == std::string::npos) {
            const std::string flag = to_lower(tokens[i]);
            if (flag == "off") {
                dd->geom.off = true;
            } else if (flag == "thermal") {
                dd->geom.thermal = true;
            } else if (i > model_at + 1) {
                // INPdevParse (inpdpar.c) reads an unlabeled number only
                // directly after the model name.
                ctx.error("Diode '" + dd->name + "': unknown parameter (" + tokens[i] + ")");
            } else {
                // Unlabeled number after the model name: area factor
                // (inp2d.c "waslead").
                try {
                    dd->geom.area = parse_spice_number(tokens[i]);
                    dd->geom.area_given = true;
                } catch (const ParseError&) {
                    ctx.error("Diode '" + dd->name + "': unexpected token '" +
                              tokens[i] + "'");
                }
            }
            continue;
        }
        const std::string key = to_lower(tokens[i].substr(0, eq));
        const std::string text = tokens[i].substr(eq + 1);
        const double v = parse_spice_number(text);
        if (key == "area")      { dd->geom.area = v; dd->geom.area_given = true; }
        else if (key == "lm")   { dd->geom.lm = v; dd->geom.lm_given = true; }
        else if (key == "lp")   { dd->geom.lp = v; dd->geom.lp_given = true; }
        else if (key == "wm")   { dd->geom.wm = v; dd->geom.wm_given = true; }
        else if (key == "wp")   { dd->geom.wp = v; dd->geom.wp_given = true; }
        else if (key == "pj" || key == "perim") { dd->geom.pj = v; dd->geom.pj_given = true; }
        else if (key == "w")    { dd->geom.w = v; dd->geom.w_given = true; }
        else if (key == "l")    { dd->geom.l = v; dd->geom.l_given = true; }
        else if (key == "m")    { dd->geom.m = v; dd->geom.m_given = true; }
        else if (key == "temp") dd->geom.temp = v;
        else if (key == "dtemp") dd->geom.dtemp = v;
        else if (key == "ic")   { dd->ic_vd = v; dd->ic_vd_given = true; }
        else if (key == "off")  dd->geom.off = (v != 0.0);
        else if (key == "thermal")
            // THERMAL is a flag (IF_FLAG): INPgetValue reads no value for it,
            // so the value is an unknown keyword.
            ctx.error("Diode '" + dd->name + "': thermal: unknown parameter (" + text + ")");
        else
            // ngspice 47 INPdevParse (inpdpar.c): a keyword missing from
            // DIOpTable (dio.c) fails the card.
            ctx.error("Diode '" + dd->name + "': unknown parameter (" + key + ")");
    }
    return dd;
}

void resolve_diodes(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx)
{
    std::unordered_map<std::string, std::unique_ptr<DIOModelCard>> dio_cards;
    // inp_rem_unused_models (inpcom.c) drops a model that no card names where
    // get_number_terminals expects the name; INP2D then finds no model.
    std::unordered_set<std::string> found_models;
    for (const auto& elem : elements) {
        const auto& dd = static_cast<const ParsedDiode&>(*elem);
        if (dd.model_name_found) found_models.insert(dd.model_name);
    }
    for (const auto& elem : elements) {
        const auto& dd = static_cast<const ParsedDiode&>(*elem);
        if (!found_models.count(dd.model_name))
            throw ParseError("Line " + std::to_string(dd.line_number) + ": diode '" + dd.name +
                "': could not find a valid modelname (in PSpice mode a third node needs the "
                "flag thermal)");
        auto it = models.find(dd.model_name);
        if (it == models.end()) {
            throw ParseError("Line " + std::to_string(dd.line_number) +
                ": Unknown model '" + dd.model_name + "' for diode '" + dd.name + "'");
        }
        // INPgetMod (inpgmod.c) matches the model's device type against the
        // element's: only a Diode model ("d", inpdomod.c) serves a D card.
        // CIDER numd, nbjt and numos and every other type the pinned 47 build
        // cannot instantiate have no device type there, so the card fails
        // with "incorrect model type" or "could not find a valid modelname".
        if (to_lower(it->second.type) != "d") {
            throw ParseError("Line " + std::to_string(dd.line_number) + ": diode '" + dd.name +
                "': incorrect model type: model '" + dd.model_name + "' is of type '" +
                it->second.type + "', not D");
        }
        auto card_it = dio_cards.find(dd.model_name);
        if (card_it == dio_cards.end()) {
            card_it = dio_cards.emplace(dd.model_name,
                                        to_dio_card(it->second)).first;
        }
        // INPdevParse (inpdpar.c): the .model line's instance defaults first,
        // then the element line's own parameters.
        DIODevice::Geom geom;
        double ic_vd = 0.0;
        bool ic_vd_given = false;
        for (const auto& [key, value] : card_it->second->instance_defaults) {
            if (key == "off") geom.off = true;
            else if (key == "temp") geom.temp = value;
            else if (key == "dtemp") geom.dtemp = value;
            else if (key == "ic") { ic_vd = value; ic_vd_given = true; }
            else if (key == "area") { geom.area = value; geom.area_given = true; }
            else if (key == "pj" || key == "perim") { geom.pj = value; geom.pj_given = true; }
            else if (key == "w") { geom.w = value; geom.w_given = true; }
            else if (key == "l") { geom.l = value; geom.l_given = true; }
            else if (key == "lm") { geom.lm = value; geom.lm_given = true; }
            else if (key == "lp") { geom.lp = value; geom.lp_given = true; }
            else if (key == "wm") { geom.wm = value; geom.wm_given = true; }
            else if (key == "wp") { geom.wp = value; geom.wp_given = true; }
            else if (key == "thermal") geom.thermal = true;
            // sens_area requests sensitivity analysis only.
        }
        const auto& line = dd.geom;
        if (line.area_given) { geom.area = line.area; geom.area_given = true; }
        if (line.pj_given) { geom.pj = line.pj; geom.pj_given = true; }
        if (line.w_given) { geom.w = line.w; geom.w_given = true; }
        if (line.l_given) { geom.l = line.l; geom.l_given = true; }
        if (line.m_given) { geom.m = line.m; geom.m_given = true; }
        if (line.lm_given) { geom.lm = line.lm; geom.lm_given = true; }
        if (line.lp_given) { geom.lp = line.lp; geom.lp_given = true; }
        if (line.wm_given) { geom.wm = line.wm; geom.wm_given = true; }
        if (line.wp_given) { geom.wp = line.wp; geom.wp_given = true; }
        if (line.off) geom.off = true;
        if (line.thermal) geom.thermal = true;
        if (line.temp) geom.temp = line.temp;
        if (line.dtemp) geom.dtemp = line.dtemp;
        if (dd.ic_vd_given) { ic_vd = dd.ic_vd; ic_vd_given = true; }
        auto dev = DIODevice::make(dd.name, dd.anode, dd.cathode, geom, *card_it->second, dd.tj);
        dev->set_ngspice_setup_order(it->second.effective_setup_order(), dd.parse_order);
        if (ic_vd_given) {
            dev->set_ic(ic_vd, ic_vd_given);
        }
        ckt.add_device(std::move(dev));
    }
    for (auto& [name, card] : dio_cards) {
        ckt.add_model_card(std::move(card));
    }
}

void register_dio_parser(DeviceRegistry& reg) {
    DeviceRegistry::ElementParserEntry entry;
    entry.prefix = 'd';
    entry.parse = parse_diode_element;
    entry.resolve = resolve_diodes;
    reg.add_element_parser(std::move(entry));
}

} // namespace neospice
