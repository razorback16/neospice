// The PSpice U-device translation stage of prepare() (see udevice_stage.hpp).

#include "parser/udevice_stage.hpp"

#include "core/types.hpp"
#include "parser/udevices/logicexp.hpp"
#include "parser/udevices_dhi_correction.hpp"

#include <cctype>
#include <cstdio>
#include <memory>
#include <string>

namespace neospice {

namespace {

bool ciprefix(const char* prefix, const std::string& s) {
    std::size_t i = 0;
    for (; *prefix; ++prefix, ++i) {
        if (i >= s.size()) return false;
        if (std::tolower(static_cast<unsigned char>(*prefix)) !=
            std::tolower(static_cast<unsigned char>(s[i])))
            return false;
    }
    return true;
}

// Marker card for a .subckt of an already processed file (see process_file).
bool is_blocker(const TokenizedLine& l) {
    return l.tokens.size() == 1 && l.tokens[0] == ".param\x01neospice-ps-pass";
}

// Rebuild the cards of `deck` with the translated subcircuits of `result`
// spliced in, as u_instances does (inpcompat.c:502-561): the .subckt line
// without its optional: section, the replacement cards, the original .ends.
// The k-th SubcktOutcome belongs to the k-th .subckt card (u_instances opens
// one per .subckt card it meets outside the repeat pass), and a replacement
// ends at the first .ends after its .subckt.
//
// New cards take the line number, library flag and source file of the
// .subckt line (inpcompat.c:506-509). A replacement card whose text is the
// text of a card of the original definition (an X card the translator
// passes through) is that card, tokens and line number included, so a card
// the translator did not change is neither re-tokenized nor reported at
// another line. Each translated subcircuit is also
// recorded, uncorrected, and then corrected for plain-gate $d_hi inputs.
std::vector<TokenizedLine> splice(const std::vector<TokenizedLine>& deck,
                                  const udevices::DeckTranslation& result, int source_file,
                                  UdeviceStageRecord& record) {
    std::vector<std::size_t> headers;
    for (std::size_t i = 0; i < deck.size(); ++i)
        if (ciprefix(".subckt", udevices::card_text(deck[i]))) headers.push_back(i);

    std::vector<TokenizedLine> out;
    out.reserve(deck.size());
    std::size_t next = 0;  // next deck card to copy
    for (std::size_t k = 0; k < result.subckts.size() && k < headers.size(); ++k) {
        const udevices::SubcktOutcome& o = result.subckts[k];
        if (o.status != udevices::SubcktStatus::Translated) continue;
        const std::size_t h = headers[k];
        std::size_t e = h + 1;
        while (e < deck.size() && !ciprefix(".ends", udevices::card_text(deck[e]))) ++e;
        if (e >= deck.size() || h < next) continue;  // not reachable for a translated outcome
        for (; next < h; ++next) out.push_back(deck[next]);

        const TokenizedLine& header = deck[h];
        auto fresh = [&](const std::string& text) {
            TokenizedLine l;
            l.line_number = header.line_number;
            l.library_text = header.library_text;
            l.source_file = header.source_file;
            l.tokens = split_card_tokens(text);
            return l;
        };
        TokenizedLine new_header = fresh(o.header_text);
        if (o.header_text == udevices::card_text(header)) new_header.tokens = header.tokens;

        std::vector<TokenizedLine> body;
        std::size_t reuse_from = h + 1;
        for (const auto& text : o.body_text) {
            TokenizedLine b = fresh(text);
            for (std::size_t j = reuse_from; j < e; ++j) {
                if (udevices::card_text(deck[j]) == text) {
                    b = deck[j];
                    reuse_from = j + 1;
                    break;
                }
            }
            body.push_back(std::move(b));
        }

        TranslatedSubckt rec;
        rec.name = o.name;
        rec.source_file = source_file;
        rec.lines.push_back(new_header);
        rec.lines.insert(rec.lines.end(), body.begin(), body.end());
        rec.lines.push_back(deck[e]);
        record.translated.push_back(std::move(rec));

        // The plain-gate $d_hi correction, applied to what goes on.
        std::vector<udevices::InstanceOutcome> instances(
            result.instances.begin() + static_cast<std::ptrdiff_t>(o.first_instance),
            result.instances.begin() + static_cast<std::ptrdiff_t>(o.first_instance + o.instance_count));
        auto corrections = correct_plain_gate_dhi(o.name, body, instances, header);
        record.dhi_corrections.insert(record.dhi_corrections.end(), corrections.begin(),
                                      corrections.end());

        out.push_back(std::move(new_header));
        for (auto& b : body) out.push_back(std::move(b));
        out.push_back(deck[e]);
        next = e + 1;
    }
    for (; next < deck.size(); ++next) out.push_back(deck[next]);
    return out;
}

void print_messages(const std::vector<udevices::Message>& messages) {
    for (const auto& m : messages) {
        std::FILE* f = m.stream == udevices::Stream::Stdout ? stdout : stderr;
        std::fputs(m.text.c_str(), f);
    }
    std::fflush(stdout);
}

// One call of u_instances over deck[begin, end), replaced in place.
// `processed` marks the source files whose cards an earlier per-file call
// already went through: ngspice inserts `.param temp` and `.param vt` after
// each of their .subckt lines (inpcompat.c:725-751), and such a card in a
// definition stops its translation (inpcompat.c:614-617). A blocker card
// stands in for them during the call.
void process_range(std::vector<TokenizedLine>& lines, std::size_t begin, std::size_t end,
                   int source_file, const std::vector<bool>* processed,
                   const UdeviceStageOptions& opts, UdeviceStageRecord& record) {
    std::vector<TokenizedLine> deck;
    deck.reserve(end - begin + 16);
    for (std::size_t i = begin; i < end; ++i) {
        deck.push_back(lines[i]);
        if (processed && lines[i].source_file >= 0 &&
            static_cast<std::size_t>(lines[i].source_file) < processed->size() &&
            (*processed)[static_cast<std::size_t>(lines[i].source_file)] &&
            ciprefix(".subckt", udevices::card_text(lines[i]))) {
            TokenizedLine blocker = lines[i];
            blocker.tokens = {".param\x01neospice-ps-pass"};
            deck.push_back(std::move(blocker));
        }
    }

    static const udevices::VariableTable kNoVariables;
    const udevices::DeckTranslation result =
        udevices::translate_deck(deck, opts.variables ? *opts.variables : kNoVariables,
                                 opts.behavioral);

    UdeviceSection section;
    section.source_file = source_file;
    section.subckts = result.subckts;
    section.instances = result.instances;
    section.io = result.io;
    record.sections.push_back(std::move(section));
    record.messages.insert(record.messages.end(), result.messages.begin(), result.messages.end());
    if (opts.print_messages) print_messages(result.messages);

    if (result.fatal) {
        record.fatal = true;
        record.exit_status = result.exit_status;
        // controlled_exit (frontend/error.c:39-41).
        const std::string text = "\nERROR: fatal error in ngspice, exit(" +
                                 std::to_string(result.exit_status) + ")\n";
        if (opts.print_messages) {
            std::fputs(text.c_str(), stderr);
            std::fflush(stderr);
        }
        throw ControlledExitError(
            "U-device syntax error with ps_udevice_exit set: fatal error in ngspice, exit(" +
                std::to_string(result.exit_status) + ")",
            result.exit_status);
    }

    std::vector<TokenizedLine> spliced = splice(deck, result, source_file, record);
    std::vector<TokenizedLine> kept;
    kept.reserve(spliced.size());
    for (auto& l : spliced)
        if (!is_blocker(l)) kept.push_back(std::move(l));
    lines.erase(lines.begin() + static_cast<std::ptrdiff_t>(begin),
                lines.begin() + static_cast<std::ptrdiff_t>(end));
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(begin),
                 std::make_move_iterator(kept.begin()), std::make_move_iterator(kept.end()));
}

UdeviceStageRecord run_stage(std::vector<TokenizedLine>& lines,
                             const std::vector<SourceFile>& source_files,
                             const UdeviceStageOptions& opts, UdeviceStageRecord& record);

}  // namespace

UdeviceStageRecord run_udevice_stage(std::vector<TokenizedLine>& lines,
                                     const std::vector<SourceFile>& source_files,
                                     const UdeviceStageOptions& opts) {
    UdeviceStageRecord record;
    if (!opts.ps) return record;
    record.ran = true;

    // One LOGICEXP/PINDLY translator for the whole run: its generated-name
    // counters are process-wide in ngspice 47, so every per-file call of the
    // ps mode shares them (udevices.hpp, translate_deck).
    std::unique_ptr<udevices::LogicexpTranslator> owned;
    UdeviceStageOptions o = opts;
    if (!o.behavioral) {
        owned = std::make_unique<udevices::LogicexpTranslator>();
        o.behavioral = owned.get();
    }
    return run_stage(lines, source_files, o, record);
}

namespace {

UdeviceStageRecord run_stage(std::vector<TokenizedLine>& lines,
                             const std::vector<SourceFile>& source_files,
                             const UdeviceStageOptions& opts, UdeviceStageRecord& record) {
    if (opts.a) {
        // pspice_compat_a: the whole deck once (inpcom.c:1105-1106).
        record.whole_deck = true;
        process_range(lines, 0, lines.size(), -1, nullptr, opts, record);
        return record;
    }

    // ps: each included file after the files it includes (inp_read reads a
    // nested file, and runs pspice_compat on it, before it returns the
    // including file's cards, which hold the nested ones; inpcom.c:1599-1650).
    const std::size_t n = source_files.size();
    if (n <= 1) return record;
    std::vector<std::vector<int>> children(n);
    for (std::size_t k = 1; k < n; ++k) {
        const int p = source_files[k].parent;
        if (p >= 0 && static_cast<std::size_t>(p) < n) children[static_cast<std::size_t>(p)].push_back(static_cast<int>(k));
    }
    std::vector<int> order;  // post-order over the inclusions
    {
        std::vector<std::pair<int, std::size_t>> stack{{0, 0}};
        while (!stack.empty()) {
            auto& [file, child] = stack.back();
            if (child < children[static_cast<std::size_t>(file)].size()) {
                const int c = children[static_cast<std::size_t>(file)][child++];
                stack.push_back({c, 0});
            } else {
                if (file != 0) order.push_back(file);
                stack.pop_back();
            }
        }
    }
    // in_subtree[k][f]: file f is k or included (directly or not) by k.
    auto in_subtree = [&](int k, int f) {
        while (f > 0) {
            if (f == k) return true;
            f = source_files[static_cast<std::size_t>(f)].parent;
        }
        return f == k;
    };
    std::vector<bool> processed(n, false);
    for (int k : order) {
        std::size_t begin = 0;
        while (begin < lines.size() && !in_subtree(k, lines[begin].source_file)) ++begin;
        if (begin < lines.size()) {
            std::size_t end = begin;
            while (end < lines.size() && in_subtree(k, lines[end].source_file)) ++end;
            process_range(lines, begin, end, k, &processed, opts, record);
        }
        processed[static_cast<std::size_t>(k)] = true;
    }
    return record;
}

}  // namespace

std::string format_translate_stage(const UdeviceStageRecord& record) {
    std::string out;
    for (const auto& t : record.translated) {
        for (std::size_t i = 0; i < t.lines.size(); ++i) {
            out += "TRANS_OUT  ";
            if (i + 1 == t.lines.size()) {
                out += ".ends " + t.name;  // udevices.c:887-903
            } else {
                const auto& tokens = t.lines[i].tokens;
                for (std::size_t j = 0; j < tokens.size(); ++j) {
                    if (j) out += ' ';
                    out += tokens[j];
                }
            }
            out += '\n';
        }
    }
    return out;
}

}  // namespace neospice
