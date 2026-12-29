#include "devices/mosfet_common.hpp"
#include "core/types.hpp"
#include "parser/model_cards.hpp"
#include "parser/tokenizer.hpp"
#include "devices/mos1/mos1_device.hpp"
#include "devices/mos1/mos1_model_card.hpp"
#include "devices/mos2/mos2_device.hpp"
#include "devices/mos2/mos2_model_card.hpp"
#include "devices/mos3/mos3_device.hpp"
#include "devices/mos3/mos3_model_card.hpp"
#include "devices/mos6/mos6_device.hpp"
#include "devices/mos6/mos6_model_card.hpp"
#include "devices/mos9/mos9_device.hpp"
#include "devices/mos9/mos9_model_card.hpp"
#include "devices/bsim3/bsim3_device.hpp"
#include "devices/bsim3/bsim3_model_card.hpp"
#include "devices/bsim1/bsim1_device.hpp"
#include "devices/bsim1/bsim1_model_card.hpp"
#include "devices/bsim2/bsim2_device.hpp"
#include "devices/bsim2/bsim2_model_card.hpp"
#include "devices/bsim3v0/bsim3v0_device.hpp"
#include "devices/bsim3v0/bsim3v0_model_card.hpp"
#include "devices/bsim3v1/bsim3v1_device.hpp"
#include "devices/bsim3v1/bsim3v1_model_card.hpp"
#include "devices/bsim3v32/bsim3v32_device.hpp"
#include "devices/bsim3v32/bsim3v32_model_card.hpp"
#include "devices/bsim4/bsim4_model_card.hpp"
#include "devices/bsim4v5/bsim4v5_device.hpp"
#include "devices/bsim4v5/bsim4v5_model_card.hpp"
#include "devices/bsim4v6/bsim4v6_device.hpp"
#include "devices/bsim4v6/bsim4v6_model_card.hpp"
#include "devices/bsim4v7/bsim4v7_model_card.hpp"
#include "devices/bsimsoi/bsimsoi_device.hpp"
#include "devices/bsimsoi/bsimsoi_model_card.hpp"
#include "devices/soi3/soi3_device.hpp"
#include "devices/soi3/soi3_model_card.hpp"
#include "devices/bsim3soipd/bsim3soipd_device.hpp"
#include "devices/bsim3soipd/bsim3soipd_model_card.hpp"
#include "devices/bsim3soifd/bsim3soifd_device.hpp"
#include "devices/bsim3soifd/bsim3soifd_model_card.hpp"
#include "devices/bsim3soidd/bsim3soidd_device.hpp"
#include "devices/bsim3soidd/bsim3soidd_model_card.hpp"
#include "devices/vdmos/vdmos_device.hpp"
#include "devices/vdmos/vdmos_model_card.hpp"
#include "devices/hisim2/hisim2_device.hpp"
#include "devices/hisim2/hisim2_model_card.hpp"
#include "devices/hisimhv/hisimhv_device.hpp"
#include "devices/hisimhv/hisimhv_model_card.hpp"
#include "devices/hisimhv1/hisimhv1_device.hpp"
#include "devices/hisimhv1/hisimhv1_model_card.hpp"
#include "devices/model_card_utils.hpp"
#include <algorithm>
#include <cstdio>

namespace neospice {

namespace {
// An error raised while converting a model card is reported with the line of
// the instance that uses it. An UnsupportedInputError keeps its type, so a
// model selection that ngspice 47 accepts and neospice does not implement
// stays an explicit rejection.
[[noreturn]] void rethrow_at_line(const ParseError& e, int line) {
    const std::string text = "Line " + std::to_string(line) + ": " + e.what();
    if (dynamic_cast<const UnsupportedInputError*>(&e)) throw UnsupportedInputError(text);
    throw ParseError(text);
}

} // namespace

// ngspice 47 INPdomodel (inpdomod.c:271-289, cases 8 and 49) picks the BSIM3
// implementation by the prefix of the VERSION text. It tests the prefixes in
// turn and the last match wins: 3.0 BSIM3v0, 3.1 BSIM3v1, 3.2 BSIM3v32, then
// "default" anywhere in the text or 3.3 BSIM3 (v3.3). No match is "Device
// type BSIM3 version %s not available in this binary".
Bsim3Kind select_bsim3(const ModelCard& card, int line) {
    const std::string version = ngspice_model_version(card);
    auto has = [&](const char* p) { return version.rfind(p, 0) == 0; };
    bool found = false;
    Bsim3Kind kind = Bsim3Kind::v33;
    if (has("3.0")) { kind = Bsim3Kind::v0;  found = true; }
    if (has("3.1")) { kind = Bsim3Kind::v1;  found = true; }
    if (has("3.2")) { kind = Bsim3Kind::v32; found = true; }
    if (version.find("default") != std::string::npos || has("3.3")) {
        kind = Bsim3Kind::v33;
        found = true;
    }
    if (!found)
        throw ParseError("Line " + std::to_string(line) + ": Device type BSIM3 version " +
                         version + " not available in this binary");
    return kind;
}

// ngspice 47 INPdomodel (inpdomod.c, case 73) tests the prefixes in turn and
// the last match wins: 1.1 or 1.2 select HiSIMHV1, "default" anywhere in the
// text or 2.0, 2.1, 2.2 select HiSIMHV2. Any other text is "Device type
// HiSIMHV version %s not available in this binary".
HisimhvKind select_hisimhv(const ModelCard& card, int line) {
    const std::string version = ngspice_model_version(card);
    auto has = [&](const char* p) { return version.rfind(p, 0) == 0; };
    if (version.find("default") != std::string::npos || has("2.0") || has("2.1") || has("2.2"))
        return HisimhvKind::v2;
    if (has("1.1") || has("1.2")) return HisimhvKind::v1;
    throw ParseError("Line " + std::to_string(line) + ": Device type HiSIMHV version " + version +
                     " not available in this binary");
}

// ngspice 47 INPdomodel (inpdomod.c:297-314, cases 14 and 54): VERSION 4.0 to
// 4.5 select BSIM4v5, 4.6 BSIM4v6, 4.7 BSIM4v7, "default" or 4.8 BSIM4 (4.8.x).
// Any other text is "Device type BSIM4 version %s not available in this
// binary".
Bsim4Kind select_bsim4(const ModelCard& card, int line) {
    const std::string version = ngspice_model_version(card);
    auto has = [&](const char* p) { return version.rfind(p, 0) == 0; };
    // inpdomod.c tests the prefixes in turn and the last match wins, so
    // "default" anywhere in the text selects BSIM4.
    if (version.find("default") != std::string::npos || has("4.8")) return Bsim4Kind::v48;
    if (has("4.7")) return Bsim4Kind::v7;
    if (has("4.0") || has("4.1") || has("4.2") || has("4.3") || has("4.4") || has("4.5"))
        return Bsim4Kind::v5;
    if (has("4.6")) return Bsim4Kind::v6;
    throw ParseError("Line " + std::to_string(line) + ": Device type BSIM4 version " + version +
                     " not available in this binary");
}

namespace {
std::string to_lower(const std::string& s) {
    std::string result = s;
    std::transform(result.begin(), result.end(), result.begin(), ::tolower);
    return result;
}
// Model cards retain their declaration spelling in the cache. Prefer direct
// lookups, then resolve mixed-case references to that same shared card.
auto find_model(const std::unordered_map<std::string, ModelCard>& models,
                const std::string& name) {
    auto found = models.find(name);
    if (found != models.end()) return found;
    const auto lower = to_lower(name);
    found = models.find(lower);
    if (found != models.end()) return found;
    return std::find_if(models.begin(), models.end(), [&](const auto& item) {
        return to_lower(item.first) == lower;
    });
}
} // anonymous namespace

std::unique_ptr<ParsedElement> parse_mosfet_element(
    const std::vector<std::string>& tokens, ParseContext& ctx)
{
    // M name nd ng ns nb [nsub] modelname [W=.. L=.. NF=.. AD=.. AS=.. PD=..
    //                                      PS=.. NRD=.. NRS=.. SA=.. SB=.. SD=..]
    // 5-terminal form (e.g. HiSIM_HV): M1 d g s b sub modelname ...
    if (tokens.size() < 5) {
        ctx.error("M card requires name, drain, gate, source and a model");
        return nullptr;
    }
    // ngspice 47 INP2M starts looking for the model after three terminals.
    // Only VDMOS may omit the fourth terminal (its optional thermal node).
    auto third_model = find_model(ctx.models, tokens[4]);
    const bool three_terminals = third_model != ctx.models.end();
    if (three_terminals) {
        const auto& type = third_model->second.type;
        if (type != "vdmos" && type != "vdmosn" && type != "vdmosp") {
            ctx.error("Three-terminal M card requires a VDMOS model");
            return nullptr;
        }
    } else if (tokens.size() < 6) {
        ctx.error("M card requires a valid model after its terminals");
        return nullptr;
    }
    auto m = std::make_unique<ParsedMosfet>();
    m->name        = tokens[0];
    m->nd          = ctx.node(tokens[1]);
    m->ng          = ctx.node(tokens[2]);
    m->ns          = ctx.node(tokens[3]);
    m->nb          = three_terminals ? GROUND_INTERNAL : ctx.node(tokens[4]);
    m->nb_given    = !three_terminals;
    m->line_number = ctx.line_number;

    // Detect 5- or 6-terminal M-cards by scanning forward from
    // tokens[5].  The rule: any non-model-name, non-key=value token
    // before the first model-name token is an extra terminal node.
    //
    // 4-terminal (standard MOSFET):  M1 d g s b model [params]
    // 5-terminal (HiSIM_HV):         M1 d g s b sub model [params]
    // 6-terminal (BSIMSOI):           M1 d g s e p b model [params]
    size_t param_start = 6;
    if (three_terminals) {
        m->model_name = tokens[4];
        param_start = 5;
    } else {
        bool tok5_is_model = find_model(ctx.models, tokens[5]) != ctx.models.end();
        if (!tok5_is_model && tokens.size() >= 7 &&
            tokens[5].find('=') == std::string::npos &&
            tokens[6].find('=') == std::string::npos) {
            // tokens[5] is an extra terminal.  Check whether tokens[6]
            // is the model name (5-terminal) or yet another node
            // (6-terminal).
            bool tok6_is_model = find_model(ctx.models, tokens[6]) != ctx.models.end();
            if (!tok6_is_model && tokens.size() >= 8 &&
                tokens[6].find('=') == std::string::npos &&
                tokens[7].find('=') == std::string::npos) {
                // 6-terminal form (e.g. BSIMSOI): tokens[5]=p, tokens[6]=b
                m->nsub = ctx.node(tokens[5]);
                m->nsub_given = true;
                m->npnode = ctx.node(tokens[6]);
                m->nbulk_given = true;
                m->model_name = tokens[7];
                param_start = 8;
                // 7-terminal form (BSIMSOI d g s e p b t): INP2M reads up to
                // seven terminals before the model name.
                const bool tok7_is_model =
                    find_model(ctx.models, tokens[7]) != ctx.models.end();
                if (!tok7_is_model && tokens.size() >= 9 &&
                    tokens[8].find('=') == std::string::npos &&
                    find_model(ctx.models, tokens[8]) != ctx.models.end()) {
                    m->ntemp = ctx.node(tokens[7]);
                    m->ntemp_given = true;
                    m->model_name = tokens[8];
                    param_start = 9;
                }
            } else {
                // 5-terminal form: tokens[5] is substrate node
                m->nsub = ctx.node(tokens[5]);
                m->nsub_given = true;
                m->model_name = tokens[6];
                param_start = 7;
            }
        } else {
            m->model_name = tokens[5];
        }
    }

    if (const auto model = find_model(ctx.models, m->model_name); model != ctx.models.end())
        m->model_name = model->first;

    for (size_t i = param_start; i < tokens.size(); ++i) {
        // Reconstruct a "key", "valstr" pair from the token stream, tolerating
        // every whitespace split around '=' that ngspice's character-pointer
        // gettok() would naturally absorb:
        //   "key=value"   (glued)        -> one token
        //   "key="  "value"              -> '=' glued left, value next token
        //   "key"  "=value"              -> '=' glued right, key its own token
        //   "key"  "="  "value"          -> all three separate
        // A bare token with no '=' anywhere is an extra positional/flag token
        // and is skipped (preserves prior behaviour for unknown bare tokens).
        std::string key, valstr;
        auto eq = tokens[i].find('=');
        if (eq != std::string::npos) {
            key = to_lower(tokens[i].substr(0, eq));
            valstr = tokens[i].substr(eq + 1);
            if (valstr.empty() && i + 1 < tokens.size() &&
                tokens[i + 1].find('=') == std::string::npos) {
                // "key=" <value>
                ++i;
                valstr = tokens[i];
            } else if (key.empty()) {
                // Bare "=" token: this is the separator of a "key" "=" "value"
                // triple whose key was the previous bare token; that previous
                // token was already skipped, so skip the value here too.
                if (valstr.empty() && i + 1 < tokens.size())
                    ++i;
                continue;
            }
        } else if (i + 1 < tokens.size() &&
                   (tokens[i + 1] == "=" ||
                    (!tokens[i + 1].empty() && tokens[i + 1][0] == '='))) {
            // "key" "=" "value"  or  "key" "=value"
            key = to_lower(tokens[i]);
            std::string nxt = tokens[i + 1];
            if (nxt == "=") {
                if (i + 2 >= tokens.size()) continue;
                ++i;            // consume '='
                ++i;            // consume value
                valstr = tokens[i];
            } else {
                // "=value" glued onto the separator token
                ++i;
                valstr = nxt.substr(1);
            }
        } else {
            // ngspice 47 reads `thermal` as an instance flag (vdmosdev.c IOP
            // "thermal"); every other bare token stays ignored as before.
            const std::string flag = to_lower(tokens[i]);
            if (flag == "thermal") m->thermal_flag = true;
            else if (flag == "off") m->instance_options.emplace_back("off", 1.0);
            // BSIMSOI IF_FLAG (b4soi.c "tnodeout"); other levels reject it.
            else if (flag == "tnodeout") m->instance_options.emplace_back("tnodeout", 1.0);
            continue;  // bare token, no associated value
        }
        if (key == "tnodeout" || key == "thermal") {
            // IF_FLAG: INPgetValue consumes no value, so INPdevParse reads
            // the value as the next parameter name and rejects it.
            ctx.error("unknown parameter (" + valstr + ")");
            return nullptr;
        }
        if (key == "ic") {
            // ic=VDS,VGS,VBS  or  ic=VDS,VGS  or  ic=VDS
            std::vector<double> icvals;
            size_t start = 0;
            while (start < valstr.size()) {
                size_t comma = valstr.find(',', start);
                if (comma == std::string::npos) comma = valstr.size();
                std::string field = valstr.substr(start, comma - start);
                if (!field.empty())
                    icvals.push_back(parse_spice_number(field));
                start = comma + 1;
            }
            m->ic_values = icvals;
            m->ic_count = static_cast<int>(icvals.size());
            if (icvals.size() >= 1) { m->ic_vds = icvals[0]; m->ic_vds_given = true; }
            if (icvals.size() >= 2) { m->ic_vgs = icvals[1]; m->ic_vgs_given = true; }
            if (icvals.size() >= 3) { m->ic_vbs = icvals[2]; m->ic_vbs_given = true; }
            if (icvals.size() >= 4) { m->ic_ves = icvals[3]; m->ic_ves_given = true; }
            if (icvals.size() >= 5) { m->ic_vps = icvals[4]; m->ic_vps_given = true; }
            continue;
        }
        if (valstr.empty()) continue;
        double val = parse_spice_number(valstr);
        static constexpr std::string_view geometry_keys[] = {
            "w", "l", "nf", "ad", "as", "pd", "ps", "nrd", "nrs", "sa", "sb", "sd", "m"};
        if (std::find(std::begin(geometry_keys), std::end(geometry_keys), key) !=
            std::end(geometry_keys))
            m->geometry_params.emplace_back(key, val);
        if      (key == "w")   { m->geom.W = val; m->wGiven = true; m->geom.wGiven = true; }
        else if (key == "l")   { m->geom.L = val; m->lGiven = true; m->geom.lGiven = true; }
        else if (key == "nf")  m->geom.NF  = val;
        else if (key == "ad")  m->geom.AD  = val;
        else if (key == "as")  m->geom.AS  = val;
        else if (key == "pd")  m->geom.PD  = val;
        else if (key == "ps")  m->geom.PS  = val;
        else if (key == "nrd") m->geom.NRD = val;
        else if (key == "nrs") m->geom.NRS = val;
        else if (key == "sa")  m->geom.SA  = val;
        else if (key == "sb")  m->geom.SB  = val;
        else if (key == "sd")  m->geom.SD  = val;
        else if (key == "m")   m->geom.M   = val;
        else {
            // INPdevParse (inpdpar.c) hands every other key to the device's
            // instance table; a key the table lacks is rejected at resolve.
            m->instance_options.emplace_back(key, val);
        }
    }
    return m;
}

namespace {
// INPdevParse (inpdpar.c): the .model line's instance defaults, then the
// element line's geometry, then TEMP, DTEMP and OFF, all through the
// device's ngspice instance table.
template <typename Dev>
void apply_mos_instance_options(Dev& dev, const ModelCardRuntime& card, const ParsedMosfet& m) {
    for (const auto& [key, value] : card.instance_defaults) {
        if (!dev.set_instance_param(key, value)) {
            throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" + m.name +
                             "': model instance default (" + key + ") was rejected");
        }
    }
    for (const auto& [key, value] : m.geometry_params) {
        if (!dev.set_instance_param(key, value)) {
            throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" + m.name +
                             "': unknown parameter (" + key +
                             ") for this model level; it is not an instance parameter of this model in ngspice 47");
        }
    }
    for (const auto& [key, value] : m.instance_options) {
        if (!dev.set_instance_param(key, value)) {
            throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" + m.name +
                             "': unknown parameter (" + key +
                             ") for this model level; it is not an instance parameter of this model in ngspice 47");
        }
    }
}

// The B3SOI devices (LEVEL 55, 56, 57). inp2m.c binds the fifth, sixth and
// seventh terminal by position; the device maps them as b3soi*def.h
// declares the fields.
template <typename Dev, typename Card, typename ToCard>
void add_b3soi_device(const ParsedMosfet& m, const ModelCard& model_card,
                      std::unordered_map<std::string, std::unique_ptr<Card>>& cards,
                      ToCard to_card, Circuit& ckt) {
    auto card_it = cards.find(m.model_name);
    if (card_it == cards.end()) {
        try {
            card_it = cards.emplace(m.model_name, to_card(model_card)).first;
        } catch (const ParseError& e) {
            rethrow_at_line(e, m.line_number);
        }
    }
    // b3soi*par.c IC takes one to five values; another count is E_BADPARM.
    if (m.ic_count > 5) {
        throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" + m.name +
                         "': no such parameter on this device or parameter is missing (ic takes at most "
                         "five values)");
    }
    typename Dev::Geom g;
    g.W = m.geom.W;   g.wGiven = m.wGiven;
    g.L = m.geom.L;   g.lGiven = m.lGiven;
    g.M = m.geom.M;
    g.AD = m.geom.AD; g.AS = m.geom.AS;
    g.PD = m.geom.PD; g.PS = m.geom.PS;
    g.NRD = m.geom.NRD; g.NRS = m.geom.NRS;
    constexpr int32_t absent = Dev::ABSENT_NODE;
    auto dev = Dev::make(m.name, m.nd, m.ng, m.ns, m.nb,
                         m.nsub_given ? m.nsub : absent,
                         m.nbulk_given ? m.npnode : absent,
                         m.ntemp_given ? m.ntemp : absent,
                         g, *card_it->second);
    dev->set_ngspice_setup_order(model_card.effective_setup_order(), m.parse_order);
    if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
        dev->set_ic(m.ic_vds, m.ic_vds_given,
                    m.ic_vgs, m.ic_vgs_given,
                    m.ic_vbs, m.ic_vbs_given);
    }
    if (m.ic_ves_given || m.ic_vps_given)
        dev->set_ic_ves_vps(m.ic_ves, m.ic_ves_given, m.ic_vps, m.ic_vps_given);
    apply_mos_instance_options(*dev, *card_it->second, m);
    ckt.add_device(std::move(dev));
}
} // anonymous namespace

void resolve_mosfets(
    std::vector<std::unique_ptr<ParsedElement>>& elements,
    const std::unordered_map<std::string, ModelCard>& models,
    Circuit& ckt, ParseContext& ctx)
{
    // Resolve deferred MOSFETs.  Level dispatch:
    //   LEVEL=1           -> MOS1 (Shichman-Hodges)
    //   LEVEL=4           -> BSIM1
    //   LEVEL=5           -> BSIM2
    //   LEVEL=6           -> MOS6 (Sakurai-Newton n-th power law)
    //   LEVEL=9           -> MOS9 (Modified Level 3)
    //   LEVEL=8 or 49     -> BSIM3v3 (VERSION 3.0 BSIM3v0, 3.1 BSIM3v1, 3.2 BSIM3v32)
    //   LEVEL=14 or 54    -> BSIM4 (VERSION default or 4.8),
    //                        BSIM4v7 (4.7), BSIM4v6 (4.6) or BSIM4v5 (4.0 to 4.5)
    //   LEVEL=61 or 68    -> HiSIM2
    //   LEVEL=73           -> HiSIM_HV 2.x (VERSION default, 2.0 to 2.2) or
    //                        HiSIM_HV 1.x (1.1, 1.2): 5-terminal high-voltage MOSFET
    //   LEVEL=10 or 58     -> BSIMSOI  (6-terminal SOI MOSFET)
    //   LEVEL=57           -> B3SOIPD (BSIMPD 2.2.3 partially depleted SOI)
    //   LEVEL=55           -> B3SOIFD (BSIMFD 2.1 fully depleted SOI)
    //   LEVEL=56           -> B3SOIDD (BSIMDD 2.1 dynamically depleted SOI)
    std::unordered_map<std::string, std::unique_ptr<BSIM4ModelCard>> bsim4_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM4v5ModelCard>> bsim4v5_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM4v6ModelCard>> bsim4v6_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM4v7ModelCard>> bsim4v7_cards;
    std::unordered_map<std::string, std::unique_ptr<MOS1ModelCard>> mos1_cards;
    std::unordered_map<std::string, std::unique_ptr<MOS2ModelCard>> mos2_cards;
    std::unordered_map<std::string, std::unique_ptr<MOS3ModelCard>> mos3_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM1ModelCard>> bsim1_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM2ModelCard>> bsim2_cards;
    std::unordered_map<std::string, std::unique_ptr<MOS6ModelCard>> mos6_cards;
    std::unordered_map<std::string, std::unique_ptr<MOS9ModelCard>> mos9_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM3ModelCard>> bsim3_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM3v0ModelCard>> bsim3v0_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM3v1ModelCard>> bsim3v1_cards;
    std::unordered_map<std::string, std::unique_ptr<BSIM3v32ModelCard>> bsim3v32_cards;
    std::unordered_map<std::string, std::unique_ptr<HSM2ModelCard>> hisim2_cards;
    std::unordered_map<std::string, std::unique_ptr<HSMHVModelCard>> hisimhv_cards;
    std::unordered_map<std::string, std::unique_ptr<HSMHV1ModelCard>> hisimhv1_cards;
    std::unordered_map<std::string, std::unique_ptr<B4SOIModelCard>> bsimsoi_cards;
    std::unordered_map<std::string, std::unique_ptr<SOI3ModelCard>> soi3_cards;
    std::unordered_map<std::string, std::unique_ptr<B3SOIPDModelCard>> b3soipd_cards;
    std::unordered_map<std::string, std::unique_ptr<B3SOIFDModelCard>> b3soifd_cards;
    std::unordered_map<std::string, std::unique_ptr<B3SOIDDModelCard>> b3soidd_cards;
    std::unordered_map<std::string, std::unique_ptr<VDMOSModelCard>> vdmos_cards;
    std::unordered_map<std::string, int> mosfet_levels;

    for (const auto& elem : elements) {
        const auto& m = static_cast<const ParsedMosfet&>(*elem);
        auto it = models.find(m.model_name);
        if (it == models.end()) {
            // Model names are case-insensitive; fall back to a lowercase lookup
            // (handles a lowercase .model definition referenced in upper case,
            // matching the BJT/JFET resolvers).
            it = models.find(to_lower(m.model_name));
        }
        if (it == models.end()) {
            throw ParseError("Line " + std::to_string(m.line_number) +
                ": Unknown model '" + m.model_name + "' for MOSFET '" + m.name + "'");
        }

        try {

        // VDMOS is dispatched by model *type* string, not by LEVEL.  A
        // ".MODEL name VDMOS(...)" card carries type "vdmos"/"vdmosn"/"vdmosp".
        const std::string& mtype = it->second.type;
        if (mtype == "vdmos" || mtype == "vdmosn" || mtype == "vdmosp") {
            if (m.nbulk_given) {
                throw ParseError("Line " + std::to_string(m.line_number) +
                                 ": VDMOS accepts at most five terminals");
            }
            auto card_it = vdmos_cards.find(m.model_name);
            if (card_it == vdmos_cards.end()) {
                try {
                    card_it = vdmos_cards.emplace(m.model_name,
                                                   to_vdmos_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            VDMOSDevice::Geom vdmos_geom;
            vdmos_geom.M = m.geom.M;
            // ngspice VDMOS M-card node order: drain, gate, source, [Tj], [Tcase].
            // Optional thermal terminals occupy nb/nsub in ParsedMosfet. The
            // setup makes a node for a terminal the card omits when the
            // instance has the `thermal` flag and the model gives Rthjc; without
            // self-heating it grounds both.
            std::optional<int32_t> n_tj, n_tc;
            if (m.nb_given) n_tj = m.nb;
            if (m.nsub_given) n_tc = m.nsub;
            auto dev = VDMOSDevice::make(m.name, m.nd, m.ng, m.ns, n_tj, n_tc,
                                         vdmos_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            apply_mos_instance_options(*dev, *card_it->second, m);
            if (m.thermal_flag) (void)dev->set_instance_param("thermal", 1.0);
            // VDMOS IC is the vector (VDS, VGS) (vdmospar.c); a third entry is
            // rejected there.
            if (m.ic_vbs_given)
                throw ParseError("Line " + std::to_string(m.line_number) + ": VDMOS '" +
                                 m.name + "': IC takes at most VDS,VGS");
            if (m.ic_vds_given) (void)dev->set_instance_param("icvds", m.ic_vds);
            if (m.ic_vgs_given) (void)dev->set_instance_param("icvgs", m.ic_vgs);
            ckt.add_device(std::move(dev));
            continue;
        }

        // Detect MOSFET level (cached per model name)
        int level;
        auto lev_it = mosfet_levels.find(m.model_name);
        if (lev_it != mosfet_levels.end()) {
            level = lev_it->second;
        } else {
            level = detect_mosfet_level(it->second);
            mosfet_levels[m.model_name] = level;
        }

        // inp2m.c model_numnodes: only the SOI models take seven terminals.
        if (m.ntemp_given && level != 10 && level != 58 && level != 57 && level != 55 &&
            level != 56) {
            throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" +
                             m.name + "': too many nodes connected to instance");
        }

        if (level == 1) {
            // MOS1 Level 1 Shichman-Hodges
            auto card_it = mos1_cards.find(m.model_name);
            if (card_it == mos1_cards.end()) {
                try {
                    card_it = mos1_cards.emplace(m.model_name,
                                                  to_mos1_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            MOS1Device::Geom mos1_geom;
            mos1_geom.W   = m.geom.W;
            mos1_geom.L   = m.geom.L;
            mos1_geom.wGiven = m.wGiven;
            mos1_geom.lGiven = m.lGiven;
            mos1_geom.AD  = m.geom.AD;
            mos1_geom.AS  = m.geom.AS;
            mos1_geom.PD  = m.geom.PD;
            mos1_geom.PS  = m.geom.PS;
            mos1_geom.NRD = m.geom.NRD;
            mos1_geom.NRS = m.geom.NRS;
            mos1_geom.M   = m.geom.M;
            auto dev = MOS1Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        mos1_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 2) {
            // MOS2 Level 2 MOSFET (Grove-Frohman analytic model)
            auto card_it = mos2_cards.find(m.model_name);
            if (card_it == mos2_cards.end()) {
                try {
                    card_it = mos2_cards.emplace(m.model_name,
                                                  to_mos2_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            MOS2Device::Geom mos2_geom;
            mos2_geom.W   = m.geom.W;
            mos2_geom.L   = m.geom.L;
            mos2_geom.AD  = m.geom.AD;
            mos2_geom.AS  = m.geom.AS;
            mos2_geom.PD  = m.geom.PD;
            mos2_geom.PS  = m.geom.PS;
            mos2_geom.NRD = m.geom.NRD;
            mos2_geom.NRS = m.geom.NRS;
            mos2_geom.M   = m.geom.M;
            mos2_geom.wGiven = m.wGiven;
            mos2_geom.lGiven = m.lGiven;
            auto dev = MOS2Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        mos2_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 3) {
            // MOS3 Level 3 MOSFET
            auto card_it = mos3_cards.find(m.model_name);
            if (card_it == mos3_cards.end()) {
                try {
                    card_it = mos3_cards.emplace(m.model_name,
                                                  to_mos3_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            MOS3Device::Geom mos3_geom;
            mos3_geom.W   = m.geom.W;
            mos3_geom.L   = m.geom.L;
            mos3_geom.AD  = m.geom.AD;
            mos3_geom.AS  = m.geom.AS;
            mos3_geom.PD  = m.geom.PD;
            mos3_geom.PS  = m.geom.PS;
            mos3_geom.NRD = m.geom.NRD;
            mos3_geom.NRS = m.geom.NRS;
            mos3_geom.M   = m.geom.M;
            mos3_geom.wGiven = m.wGiven;
            mos3_geom.lGiven = m.lGiven;
            auto dev = MOS3Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        mos3_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 8 || level == 49) {
            // BSIM3 — dispatch to v3.0, v3.1, v3.2x or v3.3 by the VERSION
            // prefix, as inpdomod.c does. (In PSpice mode a LEVEL=6 or 7 card
            // is rewritten to LEVEL=8 VERSION=3.2.4 when the card is read.)
            auto add = [&]<typename Dev>(std::type_identity<Dev>, auto& cards, auto to_card) {
                auto card_it = cards.find(m.model_name);
                if (card_it == cards.end()) {
                    try {
                        card_it = cards.emplace(m.model_name, to_card(it->second)).first;
                    } catch (const ParseError& e) {
                        rethrow_at_line(e, m.line_number);
                    }
                }
                typename Dev::Geom g;
                g.W   = m.geom.W;
                g.L   = m.geom.L;
                g.AD  = m.geom.AD;
                g.AS  = m.geom.AS;
                g.PD  = m.geom.PD;
                g.PS  = m.geom.PS;
                g.NRD = m.geom.NRD;
                g.NRS = m.geom.NRS;
                g.M   = m.geom.M;
                g.wGiven = m.wGiven;
                g.lGiven = m.lGiven;
                auto dev = Dev::make(m.name, m.nd, m.ng, m.ns, m.nb, g, *card_it->second);
                dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
                if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                    dev->set_ic(m.ic_vds, m.ic_vds_given,
                                m.ic_vgs, m.ic_vgs_given,
                                m.ic_vbs, m.ic_vbs_given);
                }
                apply_mos_instance_options(*dev, *card_it->second, m);
                ckt.add_device(std::move(dev));
            };
            switch (select_bsim3(it->second, m.line_number)) {
            case Bsim3Kind::v0:
                add(std::type_identity<BSIM3v0Device>{}, bsim3v0_cards, to_bsim3v0_card);
                break;
            case Bsim3Kind::v1:
                add(std::type_identity<BSIM3v1Device>{}, bsim3v1_cards, to_bsim3v1_card);
                break;
            case Bsim3Kind::v32:
                add(std::type_identity<BSIM3v32Device>{}, bsim3v32_cards, to_bsim3v32_card);
                break;
            case Bsim3Kind::v33:
                add(std::type_identity<BSIM3Device>{}, bsim3_cards, to_bsim3_card);
                break;
            }
        } else if (level == 4) {
            // BSIM1 (Berkeley Short-Channel IGFET Model)
            auto card_it = bsim1_cards.find(m.model_name);
            if (card_it == bsim1_cards.end()) {
                try {
                    card_it = bsim1_cards.emplace(m.model_name,
                                                  to_bsim1_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            // b1.c lists `ic` as IF_VECTOR, a type INPgetValue does not read, so
            // 47 stops an element line with IC= ("parameter value out of range
            // or the wrong type"). VDS=, VGS= and VBS= are separate parameters.
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given)
                throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" +
                                 m.name + "': ic: parameter value out of range or the wrong type");
            BSIM1Device::Geom g;
            g.W   = m.geom.W;
            g.L   = m.geom.L;
            g.AD  = m.geom.AD;
            g.AS  = m.geom.AS;
            g.PD  = m.geom.PD;
            g.PS  = m.geom.PS;
            g.NRD = m.geom.NRD;
            g.NRS = m.geom.NRS;
            g.M   = m.geom.M;
            g.wGiven = m.wGiven;
            g.lGiven = m.lGiven;
            auto dev = BSIM1Device::make(m.name, m.nd, m.ng, m.ns, m.nb, g, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 5) {
            // BSIM2 (Berkeley Short-Channel IGFET Model 2)
            auto card_it = bsim2_cards.find(m.model_name);
            if (card_it == bsim2_cards.end()) {
                try {
                    card_it = bsim2_cards.emplace(m.model_name,
                                                  to_bsim2_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            // b2.c lists `ic` as IF_VECTOR, a type INPgetValue does not read, so
            // 47 stops an element line with IC= ("parameter value out of range
            // or the wrong type"). VDS=, VGS= and VBS= are separate parameters.
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given)
                throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" +
                                 m.name + "': ic: parameter value out of range or the wrong type");
            BSIM2Device::Geom g;
            g.W   = m.geom.W;
            g.L   = m.geom.L;
            g.AD  = m.geom.AD;
            g.AS  = m.geom.AS;
            g.PD  = m.geom.PD;
            g.PS  = m.geom.PS;
            g.NRD = m.geom.NRD;
            g.NRS = m.geom.NRS;
            g.M   = m.geom.M;
            g.wGiven = m.wGiven;
            g.lGiven = m.lGiven;
            auto dev = BSIM2Device::make(m.name, m.nd, m.ng, m.ns, m.nb, g, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 6) {
            // MOS6 Sakurai-Newton n-th power law
            auto card_it = mos6_cards.find(m.model_name);
            if (card_it == mos6_cards.end()) {
                try {
                    card_it = mos6_cards.emplace(m.model_name,
                                                  to_mos6_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            MOS6Device::Geom mos6_geom;
            mos6_geom.W   = m.geom.W;
            mos6_geom.L   = m.geom.L;
            mos6_geom.AD  = m.geom.AD;
            mos6_geom.AS  = m.geom.AS;
            mos6_geom.PD  = m.geom.PD;
            mos6_geom.PS  = m.geom.PS;
            mos6_geom.NRD = m.geom.NRD;
            mos6_geom.NRS = m.geom.NRS;
            mos6_geom.M   = m.geom.M;
            mos6_geom.wGiven = m.wGiven;
            mos6_geom.lGiven = m.lGiven;
            auto dev = MOS6Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        mos6_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 9) {
            // MOS9 Modified Level 3
            auto card_it = mos9_cards.find(m.model_name);
            if (card_it == mos9_cards.end()) {
                try {
                    card_it = mos9_cards.emplace(m.model_name,
                                                  to_mos9_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            MOS9Device::Geom mos9_geom;
            mos9_geom.W   = m.geom.W;
            mos9_geom.L   = m.geom.L;
            mos9_geom.AD  = m.geom.AD;
            mos9_geom.AS  = m.geom.AS;
            mos9_geom.PD  = m.geom.PD;
            mos9_geom.PS  = m.geom.PS;
            mos9_geom.NRD = m.geom.NRD;
            mos9_geom.NRS = m.geom.NRS;
            mos9_geom.M   = m.geom.M;
            mos9_geom.wGiven = m.wGiven;
            mos9_geom.lGiven = m.lGiven;
            auto dev = MOS9Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        mos9_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 14 || level == 54) {
            // BSIM4 (LEVEL=14 or 54). inpdomod.c selects the implementation by
            // the VERSION prefix.
            auto add = [&]<typename Dev>(std::type_identity<Dev>, auto& cards, auto to_card) {
                auto card_it = cards.find(m.model_name);
                if (card_it == cards.end()) {
                    try {
                        card_it = cards.emplace(m.model_name, to_card(it->second)).first;
                    } catch (const ParseError& e) {
                        rethrow_at_line(e, m.line_number);
                    }
                }
                typename Dev::Geom g;
                g.W = m.geom.W;   g.wGiven = m.geom.wGiven;
                g.L = m.geom.L;   g.lGiven = m.geom.lGiven;
                g.NF = m.geom.NF;
                g.AD = m.geom.AD; g.AS = m.geom.AS;
                g.PD = m.geom.PD; g.PS = m.geom.PS;
                g.NRD = m.geom.NRD; g.NRS = m.geom.NRS;
                g.SA = m.geom.SA; g.SB = m.geom.SB; g.SD = m.geom.SD;
                g.M = m.geom.M;
                auto dev = Dev::make(m.name, m.nd, m.ng, m.ns, m.nb, g, *card_it->second);
                dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
                if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                    dev->set_ic(m.ic_vds, m.ic_vds_given,
                                m.ic_vgs, m.ic_vgs_given,
                                m.ic_vbs, m.ic_vbs_given);
                }
                apply_mos_instance_options(*dev, *card_it->second, m);
                ckt.add_device(std::move(dev));
            };
            switch (select_bsim4(it->second, m.line_number)) {
            case Bsim4Kind::v5:
                add(std::type_identity<BSIM4v5Device>{}, bsim4v5_cards, to_bsim4v5_card);
                break;
            case Bsim4Kind::v6:
                add(std::type_identity<BSIM4v6Device>{}, bsim4v6_cards, to_bsim4v6_card);
                break;
            case Bsim4Kind::v7:
                add(std::type_identity<BSIM4v7Device>{}, bsim4v7_cards, to_bsim4v7_card);
                break;
            case Bsim4Kind::v48:
                add(std::type_identity<BSIM4Device>{}, bsim4_cards, to_bsim4_card);
                break;
            }
        } else if (level == 61 || level == 68) {
            // HiSIM2
            auto card_it = hisim2_cards.find(m.model_name);
            if (card_it == hisim2_cards.end()) {
                try {
                    card_it = hisim2_cards.emplace(m.model_name,
                                                    to_hisim2_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            HSM2Device::Geom hsm2_geom;
            hsm2_geom.W   = m.geom.W;
            hsm2_geom.L   = m.geom.L;
            hsm2_geom.M   = m.geom.M;
            hsm2_geom.wGiven = m.wGiven;
            hsm2_geom.lGiven = m.lGiven;
            hsm2_geom.NF  = m.geom.NF;
            hsm2_geom.AD  = m.geom.AD;
            hsm2_geom.AS  = m.geom.AS;
            hsm2_geom.PD  = m.geom.PD;
            hsm2_geom.PS  = m.geom.PS;
            hsm2_geom.NRD = m.geom.NRD;
            hsm2_geom.NRS = m.geom.NRS;
            auto dev = HSM2Device::make(m.name, m.nd, m.ng, m.ns, m.nb,
                                        hsm2_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 73) {
            // HiSIM_HV (5-terminal high-voltage MOSFET); inpdomod.c selects
            // HiSIM_HV 1.x or 2.x by the VERSION prefix.
            auto add = [&]<typename Dev>(std::type_identity<Dev>, auto& cards, auto to_card) {
                auto card_it = cards.find(m.model_name);
                if (card_it == cards.end()) {
                    try {
                        card_it = cards.emplace(m.model_name, to_card(it->second)).first;
                    } catch (const ParseError& e) {
                        rethrow_at_line(e, m.line_number);
                    }
                }
                typename Dev::Geom hv_geom;
                hv_geom.W   = m.geom.W;
                hv_geom.L   = m.geom.L;
                hv_geom.M   = m.geom.M;
                hv_geom.wGiven = m.wGiven;
                hv_geom.lGiven = m.lGiven;
                hv_geom.NF  = m.geom.NF;
                hv_geom.AD  = m.geom.AD;
                hv_geom.AS  = m.geom.AS;
                hv_geom.PD  = m.geom.PD;
                hv_geom.PS  = m.geom.PS;
                hv_geom.NRD = m.geom.NRD;
                hv_geom.NRS = m.geom.NRS;
                // Use 5th terminal (substrate) if given; pass GROUND_INTERNAL-1
                // as sentinel for "no substrate node" (make() maps it to UCB -1).
                int32_t n_sub = m.nsub_given ? m.nsub : (GROUND_INTERNAL - 1);
                // The 6th terminal is the temperature node (INP2M allows six
                // nodes for the HiSIMHV models).
                int32_t n_temp = m.nbulk_given ? m.npnode : (GROUND_INTERNAL - 1);
                auto dev = Dev::make(m.name, m.nd, m.ng, m.ns, m.nb, n_sub, n_temp,
                                     hv_geom, *card_it->second);
                dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
                if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                    dev->set_ic(m.ic_vds, m.ic_vds_given,
                                m.ic_vgs, m.ic_vgs_given,
                                m.ic_vbs, m.ic_vbs_given);
                }
                apply_mos_instance_options(*dev, *card_it->second, m);
                ckt.add_device(std::move(dev));
            };
            if (select_hisimhv(it->second, m.line_number) == HisimhvKind::v1)
                add(std::type_identity<HSMHV1Device>{}, hisimhv1_cards, to_hisimhv1_card);
            else
                add(std::type_identity<HSMHVDevice>{}, hisimhv_cards, to_hisimhv_card);
        } else if (level == 10 || level == 58) {
            // BSIMSOI (6-terminal SOI MOSFET)
            auto card_it = bsimsoi_cards.find(m.model_name);
            if (card_it == bsimsoi_cards.end()) {
                try {
                    card_it = bsimsoi_cards.emplace(m.model_name,
                                                     to_bsimsoi_card(it->second)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            B4SOIDevice::Geom soi_geom;
            soi_geom.W   = m.geom.W;
            soi_geom.L   = m.geom.L;
            soi_geom.M   = m.geom.M;
            soi_geom.wGiven = m.wGiven;
            soi_geom.lGiven = m.lGiven;
            soi_geom.NF  = m.geom.NF;
            soi_geom.AD  = m.geom.AD;
            soi_geom.AS  = m.geom.AS;
            soi_geom.PD  = m.geom.PD;
            soi_geom.PS  = m.geom.PS;
            soi_geom.NRD = m.geom.NRD;
            soi_geom.NRS = m.geom.NRS;
            soi_geom.SA  = m.geom.SA;
            soi_geom.SB  = m.geom.SB;
            soi_geom.SD  = m.geom.SD;
            // BSIMSOI terminal mapping from ParsedMosfet (B4SOInames order
            // d g s e p b t): nb=e, nsub=5th, npnode=6th, ntemp=7th. A
            // terminal the line does not give stays absent (inp2m.c -1).
            constexpr int32_t absent = B4SOIDevice::ABSENT_NODE;
            int32_t n_e = m.nb;
            int32_t n_p = m.nsub_given ? m.nsub : absent;
            int32_t n_b = m.nbulk_given ? m.npnode : absent;
            int32_t n_t = m.ntemp_given ? m.ntemp : absent;
            auto dev = B4SOIDevice::make(m.name, m.nd, m.ng, m.ns,
                                          n_e, n_p, n_b, n_t,
                                          soi_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            if (m.ic_vds_given || m.ic_vgs_given || m.ic_vbs_given) {
                dev->set_ic(m.ic_vds, m.ic_vds_given,
                            m.ic_vgs, m.ic_vgs_given,
                            m.ic_vbs, m.ic_vbs_given);
            }
            apply_mos_instance_options(*dev, *card_it->second, m);
            ckt.add_device(std::move(dev));
        } else if (level == 60) {
            // SOI3 (STAG), six terminals: drain, front gate, source, back
            // gate, body and thermal node (SOI3names). The parser puts the
            // back gate in nb, the body in nsub and the thermal node in npnode.
            // inp2m.c leaves the terminals a line does not give at -1, and 47
            // then aborts in the sparse matrix (spGetElement), so the card
            // needs all six.
            if (!m.nsub_given || !m.nbulk_given) {
                throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" +
                                 m.name + "': an SOI3 (LEVEL=60) instance needs six terminals "
                                 "(drain, front gate, source, back gate, body, thermal); "
                                 "ngspice 47 aborts when one is missing");
            }
            if (m.ic_values.size() > 4) {
                throw ParseError("Line " + std::to_string(m.line_number) + ": MOSFET '" +
                                 m.name + "': IC takes at most four values (VDS, VGFS, VGBS, VBS)");
            }
            // The type flag of the card is NSOI or PSOI; any other type name
            // is an unrecognized parameter and leaves the N type.
            ModelCard card = it->second;
            const std::string soi_type = to_lower(card.type);
            if (soi_type != "nsoi" && soi_type != "psoi") {
                fprintf(stderr, "Warning: Line %d: model '%s': unrecognized parameter (%s) - "
                        "ignored for LEVEL=60; using N polarity\n", m.line_number,
                        m.model_name.c_str(), soi_type.c_str());
                card.type = "nsoi";
            } else {
                card.type = soi_type;
            }
            auto card_it = soi3_cards.find(m.model_name);
            if (card_it == soi3_cards.end()) {
                try {
                    card_it = soi3_cards.emplace(m.model_name, to_soi3_card(card)).first;
                } catch (const ParseError& e) {
                    rethrow_at_line(e, m.line_number);
                }
            }
            SOI3Device::Geom soi3_geom;
            soi3_geom.L = m.geom.L;
            soi3_geom.lGiven = m.lGiven;
            soi3_geom.W = m.geom.W;
            soi3_geom.wGiven = m.wGiven;
            soi3_geom.M = m.geom.M;
            soi3_geom.mGiven = false;
            auto dev = SOI3Device::make(m.name, m.nd, m.ng, m.ns, m.nb, m.nsub, m.npnode,
                                        soi3_geom, *card_it->second);
            dev->set_ngspice_setup_order(it->second.effective_setup_order(), m.parse_order);
            // INPdevParse: the model's instance defaults, then the line's
            // parameters (M, L, W, AS, ... through the instance table), then IC.
            apply_mos_instance_options(*dev, *card_it->second, m);
            if (!m.ic_values.empty()) dev->set_ic(m.ic_values);
            ckt.add_device(std::move(dev));
        } else if (level == 57) {
            add_b3soi_device<B3SOIPDDevice>(m, it->second, b3soipd_cards, to_bsim3soipd_card, ckt);
        } else if (level == 55) {
            add_b3soi_device<B3SOIFDDevice>(m, it->second, b3soifd_cards, to_bsim3soifd_card, ckt);
        } else if (level == 56) {
            add_b3soi_device<B3SOIDDDevice>(m, it->second, b3soidd_cards, to_bsim3soidd_card, ckt);
        } else {
            const std::string text = "Line " + std::to_string(m.line_number) +
                                     ": Unsupported MOSFET LEVEL=" + std::to_string(level) +
                                     " for model '" + m.model_name + "'";
            if (level == 7)  // inpdomod.c: no MOS7 device in the binary
                throw ParseError("Line " + std::to_string(m.line_number) +
                                 ": Device type MOS7 not available in this binary");
            throw ParseError(text);
        }

        } catch (const ParseError&) {
            throw;
        }
    }
    // Transfer card ownership to the Circuit (cards must outlive the devices).
    for (auto& [name, card] : soi3_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim4_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim4v5_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim4v6_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim4v7_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mos1_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mos2_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mos3_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim1_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim2_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mos6_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : mos9_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim3_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim3v0_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim3v1_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsim3v32_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hisim2_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hisimhv_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : hisimhv1_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : bsimsoi_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : b3soipd_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : b3soifd_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : b3soidd_cards) {
        ckt.add_model_card(std::move(card));
    }
    for (auto& [name, card] : vdmos_cards) {
        ckt.add_model_card(std::move(card));
    }
}

void register_mosfet_parser(DeviceRegistry& reg) {
    DeviceRegistry::ElementParserEntry entry;
    entry.prefix = 'm';
    entry.parse = parse_mosfet_element;
    entry.resolve = resolve_mosfets;
    reg.add_element_parser(std::move(entry));
}

} // namespace neospice
