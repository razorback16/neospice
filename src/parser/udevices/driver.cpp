// The translation driver: port of ngspice 47 u_instances
// (frontend/inpcompat.c:455-632), plus the outcome and I/O metadata
// bookkeeping of this module.

#include "parser/udevices/udevices.hpp"
#include "parser/udevices/internal.hpp"

#include <cstdlib>
#include <sstream>

namespace neospice::udevices {

using namespace detail;

std::string card_text(const TokenizedLine& line) {
    std::string s;
    for (std::size_t i = 0; i < line.tokens.size(); ++i) {
        if (i) s += ' ';
        s += line.tokens[i];
    }
    return s;
}

std::string stream_text(const std::vector<Message>& messages, Stream stream) {
    std::string s;
    for (const auto& m : messages)
        if (m.stream == stream) s += m.text;
    return s;
}

std::vector<std::string> trans_out_lines(const std::vector<Message>& messages) {
    std::vector<std::string> lines;
    std::istringstream in(stream_text(messages, Stream::Stdout));
    std::string line;
    static constexpr const char kPrefix[] = "TRANS_OUT  ";
    while (std::getline(in, line)) {
        if (line.compare(0, sizeof(kPrefix) - 1, kPrefix) == 0)
            lines.push_back(line.substr(sizeof(kPrefix) - 1));
    }
    return lines;
}

namespace {

// --- I/O metadata (passive record) -----------------------------------------

std::string second_token(const std::string& text) {
    StrTok st(text);
    st.next();
    auto t = st.next();
    return t ? *t : std::string();
}

// The words of `text` from `from` to `to` (npos: end) with white space
// around '=' removed, so "dpwr = $g_dpwr" is one word.
std::vector<std::string> section_words(const std::string& text, std::size_t from,
                                       std::size_t to) {
    std::string seg = text.substr(from, to == std::string::npos ? std::string::npos : to - from);
    std::string joined;
    for (std::size_t i = 0; i < seg.size(); ++i) {
        const char c = seg[i];
        if (isspace_c(c)) {
            std::size_t j = skip_ws(seg, i);
            const bool next_eq = j < seg.size() && seg[j] == '=';
            const bool prev_eq = !joined.empty() && joined.back() == '=';
            if (!next_eq && !prev_eq) joined += ' ';
            i = j - 1;
        } else {
            joined += c;
        }
    }
    std::vector<std::string> words;
    StrTok st(joined);
    while (auto w = st.next()) words.push_back(*w);
    return words;
}

SubcktIoRecord subckt_io_record(const std::string& text, int line_number) {
    SubcktIoRecord r;
    r.name = second_token(text);
    r.line_number = line_number;
    const std::size_t opt = text.find("optional:");
    const std::size_t par = text.find("params:");
    const std::size_t txt = text.find("text:");
    std::size_t port_end = std::string::npos;
    for (std::size_t p : {opt, par, txt})
        if (p != std::string::npos && (port_end == std::string::npos || p < port_end)) port_end = p;
    {
        StrTok st(text.substr(0, port_end));
        st.next();
        st.next();
        while (auto t = st.next()) r.ports.push_back(*t);
    }
    if (opt != std::string::npos) {
        std::size_t end = std::string::npos;
        for (std::size_t p : {par, txt})
            if (p != std::string::npos && p > opt && (end == std::string::npos || p < end)) end = p;
        for (const auto& w : section_words(text, opt + 9, end)) {
            const std::size_t e = w.find('=');
            if (e == std::string::npos)
                r.optional_bindings.emplace_back(w, "");
            else
                r.optional_bindings.emplace_back(w.substr(0, e), w.substr(e + 1));
        }
    }
    if (par != std::string::npos) {
        std::size_t end = (txt != std::string::npos && txt > par) ? txt : std::string::npos;
        r.params = section_words(text, par + 7, end);
    }
    return r;
}

// Number of node tokens after the power and ground nodes that the parser of
// each type reads before the timing model (udevices.c:3491-4232); -1 when
// unknown. `has_tmodel` is false for pullup/pulldn.
int pin_count(const InstanceHdr& h, bool& has_tmodel) {
    const std::string& t = h.instance_type;
    has_tmodel = true;
    if (is_vector_gate(t)) return h.num1 >= 2 ? h.num1 + 1 : -1;
    if (is_vector_tristate(t)) return h.num1 >= 2 ? h.num1 + 2 : -1;
    if (is_buf_gate(t)) return 2;
    if (is_buf_tristate(t)) return 3;
    if (is_xor_gate(t)) return 3;
    if (is_xor_tristate(t)) return 4;
    if (is_tristate_buf_array(t)) return h.num1 >= 1 ? 2 * h.num1 + 1 : -1;
    if (is_buf_gate_array(t)) return h.num1 >= 1 ? 2 * h.num1 : -1;
    if (is_vector_gate_array(t))
        return (h.num1 >= 2 && h.num2 >= 1) ? h.num1 * h.num2 + h.num2 : -1;
    if (is_tristate_vector_array(t))
        return (h.num1 >= 2 && h.num2 >= 1) ? h.num1 * h.num2 + 1 + h.num2 : -1;
    if (is_xor_gate_array(t)) return h.num1 >= 1 ? 3 * h.num1 : -1;
    if (is_tristate_xor_array(t)) return h.num1 >= 1 ? 3 * h.num1 + 1 : -1;
    if (is_compound_gate(t)) return (h.num1 >= 2 && h.num2 >= 1) ? h.num1 * h.num2 + 1 : -1;
    if (eq(t, "dff") || eq(t, "dltch")) return h.num1 >= 1 ? 3 + 3 * h.num1 : -1;
    if (eq(t, "jkff") || eq(t, "srff")) return h.num1 >= 1 ? 3 + 4 * h.num1 : -1;
    if (eq(t, "dlyline")) return 2;
    if (eq(t, "pullup") || eq(t, "pulldn")) {
        has_tmodel = false;
        return h.num1 >= 0 ? h.num1 : -1;
    }
    return -1;
}

UInstanceIoRecord instance_io_record(const TokenizedLine& line, const std::string& text,
                                     const std::string& subckt) {
    UInstanceIoRecord r;
    r.subckt = subckt;
    r.tokens = line.tokens;
    r.line_number = line.line_number;
    auto hdr = create_instance_header(text);
    if (!hdr) return r;
    r.instance = hdr->instance_name;
    r.type = hdr->instance_type;
    r.num1 = hdr->num1;
    r.num2 = hdr->num2;
    std::vector<std::string> words;
    StrTok st(text);
    while (auto w = st.next()) words.push_back(*w);
    if (words.size() > 2) r.power_node = words[2];
    if (words.size() > 3) r.ground_node = words[3];
    bool has_tmodel = true;
    const int pins = pin_count(*hdr, has_tmodel);
    if (pins < 0) return r;
    std::size_t at = 4 + static_cast<std::size_t>(pins);
    if (has_tmodel) {
        if (at < words.size()) r.timing_model = words[at];
        ++at;
    }
    if (at < words.size()) r.io_model = words[at];
    for (std::size_t i = at + 1; i < words.size(); ++i) {
        r.params.push_back(words[i]);
        const std::size_t e = words[i].find('=');
        if (e == std::string::npos) continue;
        const std::string key = words[i].substr(0, e);
        if (key == "mntymxdly") r.mntymxdly = words[i].substr(e + 1);
        if (key == "io_level") r.io_level = words[i].substr(e + 1);
    }
    return r;
}

void record_uio_model(IoMetadata& io, const TokenizedLine& line, const std::string& text,
                      const std::string& subckt) {
    if (!ciprefix(".model", text)) return;
    StrTok st(text);
    st.next(" \t");
    auto name = st.next(" \t");
    auto utype = st.next(" \t(");
    if (!name || !utype || *utype != "uio") return;
    io.uio_models.push_back(UioModelRecord{subckt, *name, line.tokens, line.line_number});
}

struct Replacement {
    std::size_t header = 0;
    std::size_t ends = 0;
    std::size_t outcome = 0;
};

}  // namespace

// inpcompat.c:455-632
DeckTranslation translate_deck(const std::vector<TokenizedLine>& deck,
                               const VariableTable& variables,
                               BehavioralTranslator* behavioral) {
    DeckTranslation result;
    TranslationContext ctx(variables, behavioral);

    std::vector<std::string> text(deck.size());
    for (std::size_t i = 0; i < deck.size(); ++i) text[i] = card_text(deck[i]);

    std::vector<Replacement> replacements;
    int models_ok = 0, models_not_ok = 0;
    int udev_ok = 0, udev_not_ok = 0;
    bool create_called = false, repeat_pass = false;
    bool skip_next = false;
    std::optional<std::size_t> subcktcard;
    int ps_global_tmodels = 0;

    // Outcome bookkeeping (not in ngspice).
    std::optional<std::size_t> outcome;       // index in result.subckts
    bool saw_u_card = false;                  // first pass of `outcome`
    std::size_t second_pass_instance = 0;     // next instance index in pass 2
    std::string io_subckt;                    // enclosing subckt for metadata
    auto finish_untranslated = [&](UntranslatedReason reason) {
        if (!outcome) return;
        SubcktOutcome& o = result.subckts[*outcome];
        o.status = SubcktStatus::Untranslated;
        o.reason = reason;
        for (std::size_t k = 0; k < o.instance_count; ++k)
            result.instances[o.first_instance + k].status = InstanceStatus::Untranslated;
        outcome.reset();
    };

    try {
        /* NOTE: PSpice ref. manual Product Version 16.5 page 105.
           Subcircuits can be nested. That is, an X device can appear between
           .SUBCKT and .ENDS commands. However, subcircuit definitions cannot
           be nested. */
        if (!get_numeric_variable(variables, "ps_global_tmodels", ps_global_tmodels))
            ps_global_tmodels = 0;
        if (ps_global_tmodels) {
            ctx.initialize_udevice(nullptr);
            /* First scan for global timing models */
            bool insub = false;
            for (std::size_t c = 0; c < deck.size(); ++c) {
                const std::string& line = text[c];
                if (ciprefix(".subckt", line)) {
                    ctx.u_subckt_line(line);
                    insub = true;
                } else if (ciprefix(".ends", line)) {
                    insub = false;
                }
                if (!insub && ciprefix(".model", line)) (void)ctx.u_process_model_line(line, true);
            }
        }

        // Metadata: uio models and the subcircuit of each line.
        {
            std::string sub;
            for (std::size_t c = 0; c < deck.size(); ++c) {
                const std::string& line = text[c];
                if (ciprefix(".subckt", line)) {
                    sub = second_token(line);
                } else if (ciprefix(".ends", line)) {
                    sub.clear();
                } else {
                    record_uio_model(result.io, deck[c], line, sub);
                }
            }
        }

        /* Now scan for subckts containing U* instances and local timing models */
        std::size_t card = 0;
        while (card < deck.size()) {
            const std::string& cut_line = text[card];

            skip_next = false;
            if (ciprefix(".subckt", cut_line)) {
                models_ok = models_not_ok = 0;
                udev_ok = udev_not_ok = 0;
                subcktcard = card;
                if (!repeat_pass) {
                    if (create_called) ctx.cleanup_udevice(false);
                    ctx.initialize_udevice(&text[*subcktcard]);
                    create_called = true;

                    SubcktOutcome o;
                    o.name = second_token(cut_line);
                    o.line_number = deck[card].line_number;
                    o.first_instance = result.instances.size();
                    result.subckts.push_back(o);
                    outcome = result.subckts.size() - 1;
                    saw_u_card = false;
                    io_subckt = o.name;
                    result.io.subckts.push_back(subckt_io_record(cut_line, o.line_number));
                } else {
                    second_pass_instance = outcome ? result.subckts[*outcome].first_instance : 0;
                }
            } else if (ciprefix(".ends", cut_line)) {
                if (repeat_pass) {
                    std::optional<std::vector<std::string>> newcard;
                    const bool pending = ctx.behavioral_not_translated();
                    if (!pending) newcard = ctx.replacement_udevice_cards();
                    if (newcard) {
                        /* replace linenum_orig and linesource */
                        Replacement r;
                        r.header = *subcktcard;
                        r.ends = card;
                        if (outcome) {
                            SubcktOutcome& o = result.subckts[*outcome];
                            o.status = SubcktStatus::Translated;
                            o.reason = UntranslatedReason::None;
                            o.header_text = remove_optional_section(text[*subcktcard]);
                            o.body_text = *newcard;
                            r.outcome = *outcome;
                            outcome.reset();
                        }
                        replacements.push_back(r);
                    } else {
                        finish_untranslated(pending ? UntranslatedReason::BehavioralNotTranslated
                                            : ctx.name_collisions() > 0
                                                ? UntranslatedReason::NameCollision
                                                : UntranslatedReason::SecondPassFailed);
                        models_ok = models_not_ok = 0;
                        udev_ok = udev_not_ok = 0;
                    }
                }
                if (models_not_ok > 0 || udev_not_ok > 0) {
                    if (outcome) {
                        if (saw_u_card) {
                            finish_untranslated(models_not_ok > 0
                                                    ? UntranslatedReason::ModelNotAccepted
                                                    : UntranslatedReason::CardNotAccepted);
                        } else {
                            outcome.reset();  // NotCandidate
                        }
                    }
                    repeat_pass = false;
                    ctx.cleanup_udevice(false);
                    create_called = false;
                } else if (udev_ok > 0) {
                    repeat_pass = true;
                    if (!subcktcard) break;  // card = subcktcard = NULL ends the loop
                    card = *subcktcard;
                    skip_next = true;
                } else {
                    outcome.reset();
                    repeat_pass = false;
                    ctx.cleanup_udevice(false);
                    create_called = false;
                }
                subcktcard.reset();
                io_subckt.clear();
            } else if (ciprefix(".model", cut_line)) {
                if (subcktcard && !repeat_pass) {
                    // Add .model local to subckt
                    if (!ctx.u_process_model_line(cut_line, false)) {
                        models_not_ok++;
                    } else {
                        models_ok++;
                    }
                }
            } else if (ciprefix("u", cut_line) || ciprefix("x", cut_line)) {
                /* U* device instance or X* instance of a subckt */
                if (subcktcard) {
                    const bool is_u = ciprefix("u", cut_line);
                    if (repeat_pass) {
                        ctx.clear_instance_missing_timing_model();
                        bool ok;
                        try {
                            ok = ctx.u_process_instance(cut_line);
                        } catch (const UdeviceExit&) {
                            finish_untranslated(UntranslatedReason::Fatal);
                            throw;
                        }
                        if (ok && is_u && outcome) {
                            InstanceOutcome& io = result.instances[second_pass_instance++];
                            io.status = ctx.instance_missing_timing_model()
                                            ? InstanceStatus::TranslatedWithoutTimingModel
                                            : InstanceStatus::Translated;
                        }
                        if (!ok) {
                            finish_untranslated(UntranslatedReason::SecondPassFailed);
                            repeat_pass = false;
                            ctx.cleanup_udevice(false);
                            create_called = false;
                            subcktcard.reset();
                            models_ok = models_not_ok = 0;
                            udev_ok = udev_not_ok = 0;
                            skip_next = false;
                        }
                    } else {
                        if (is_u) {
                            saw_u_card = true;
                            if (outcome) {
                                InstanceOutcome io;
                                io.subckt = result.subckts[*outcome].name;
                                auto hdr = create_instance_header(cut_line);
                                io.instance = hdr ? hdr->instance_name : deck[card].tokens[0];
                                io.type = hdr ? hdr->instance_type : std::string();
                                io.line_number = deck[card].line_number;
                                result.instances.push_back(io);
                                result.subckts[*outcome].instance_count++;
                            }
                            result.io.instances.push_back(
                                instance_io_record(deck[card], cut_line, io_subckt));
                        }
                        if (ctx.u_check_instance(cut_line)) {
                            udev_ok++;
                        } else {
                            udev_not_ok++;
                        }
                    }
                }
            } else {
                if (!ciprefix("*", cut_line)) udev_not_ok++;
            }

            if (!skip_next) card++;
        }
        if (create_called) ctx.cleanup_udevice(false);
        ctx.cleanup_udevice(true);
    } catch (const UdeviceExit&) {
        result.fatal = true;
        result.exit_status = EXIT_FAILURE;
    }

    // Subcircuits whose outcome stayed open (no .ends, or a fatal stop).
    for (auto& o : result.subckts) {
        if (o.status == SubcktStatus::NotCandidate && o.instance_count > 0 &&
            o.reason == UntranslatedReason::None) {
            // A U card was seen but the definition ended without a decision.
            o.status = SubcktStatus::Untranslated;
            o.reason = result.fatal ? UntranslatedReason::Fatal
                                    : UntranslatedReason::CardNotAccepted;
        }
    }

    // Splice the replacements into the deck (inpcompat.c:502-561).
    std::vector<const Replacement*> at_header(deck.size(), nullptr);
    for (const auto& r : replacements) at_header[r.header] = &r;
    result.lines.reserve(deck.size());
    for (std::size_t i = 0; i < deck.size(); ++i) {
        const Replacement* r = at_header[i];
        if (!r) {
            result.lines.push_back(deck[i]);
            continue;
        }
        const TokenizedLine& header = deck[i];
        const SubcktOutcome& o = result.subckts[r->outcome];
        TokenizedLine h;
        h.tokens = split_card_tokens(o.header_text);
        h.line_number = header.line_number;
        h.library_text = header.library_text;
        result.lines.push_back(std::move(h));
        for (const auto& body : o.body_text) {
            TokenizedLine b;
            b.tokens = split_card_tokens(body);
            b.line_number = header.line_number;
            b.library_text = header.library_text;
            result.lines.push_back(std::move(b));
        }
        result.lines.push_back(deck[r->ends]);
        i = r->ends;
    }

    result.messages = ctx.messages();
    return result;
}

}  // namespace neospice::udevices
