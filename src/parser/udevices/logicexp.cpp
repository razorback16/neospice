// LOGICEXP and PINDLY translation: a port of ngspice 47 frontend/logicexp.c.
// See logicexp.hpp for the overview.

#include "parser/udevices/logicexp.hpp"

#include "parser/udevices/internal.hpp"

#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace neospice::udevices {

namespace {

using detail::eq;
using detail::tprintf;

// --- C locale character classes (<ctype.h> as ngspice calls it) ------------
// lexer_getchar reads a plain (signed) char, so bytes from 0x80 up arrive as
// negative values; in the C locale and in UTF-8 locales none of them is a
// space, a digit or a letter.
bool c_isspace(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}
bool c_isdigit(int c) { return c >= '0' && c <= '9'; }
bool c_isalnum(int c) { return c_isdigit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// --- Symbol table (logicexp.c:31-117) --------------------------------------
// logicexp.c:32-39
constexpr int SYM_INPUT = 1;
constexpr int SYM_OUTPUT = 2;
constexpr int SYM_TMODEL = 4;
constexpr int SYM_KEY_WORD = 8;

// struct sym_entry (logicexp.c:41-48). The binary tree ordered by strcmp is a
// std::map ordered by byte comparison; only membership and the attribute are
// ever read.
struct SymEntry {
    int attribute = 0;
    int ref_count = 0;  // for inverters
};
using SymTab = std::map<std::string, SymEntry>;

// --- Lexical scanner (logicexp.c:119-412) ----------------------------------
// logicexp.c:120-123
constexpr int LEX_ID = 256;
constexpr int LEX_OTHER = 257;

// struct lexer (logicexp.c:125-134). lexer_buf holds the C string the
// scanner leaves in it: "" after punctuation, an operator or the end.
struct Lexer {
    std::string line;  // lexer_line
    int pos = 0;       // lexer_pos
    int last_pos = 0;  // lexer_last_pos
    int back = 0;      // lexer_back
    std::string buf;   // lexer_buf
    SymTab sym_tab;    // lexer_sym_tab
};

// new_lexer (logicexp.c:138-150). The line is a C string: it ends at its
// first NUL.
std::unique_ptr<Lexer> new_lexer(const std::string& line) {
    auto lx = std::make_unique<Lexer>();
    lx->line = line.c_str();
    lx->pos = lx->last_pos = lx->back = 0;
    lx->buf.clear();
    return lx;
}

// lexer_set_start (logicexp.c:171-183)
int lexer_set_start(const char* s, Lexer* lx) {
    if (!lx) return -1;
    const std::size_t pos = lx->line.find(s);
    if (pos == std::string::npos) return -1;
    lx->pos = static_cast<int>(pos);
    lx->last_pos = lx->pos;
    lx->back = lx->pos;
    return lx->pos;
}

// lexer_getchar (logicexp.c:190-198)
int lexer_getchar(Lexer& lx) {
    int item = 0;
    item = static_cast<signed char>(lx.line.c_str()[lx.pos]);
    lx.back = lx.pos;
    if (item != 0) lx.pos++;
    return item;
}

// lexer_putback (logicexp.c:200-204)
void lexer_putback(Lexer& lx) {
    if (lx.back >= 0) lx.pos = lx.back;
}

// lex_punct (logicexp.c:206-221)
int lex_punct(int c) {
    switch (c) {
    case ',':
    case '{':
    case '}':
    case '(':
    case ')':
    case ':':
    case '.':
        return c;
    default:
        break;
    }
    return 0;
}

// lex_oper (logicexp.c:223-236)
int lex_oper(int c) {
    switch (c) {
    case '~':
    case '&':
    case '^':
    case '|':
    case '=':
        return c;
    default:
        break;
    }
    return 0;
}

// lex_gate_name (logicexp.c:238-272): returns an XSPICE gate model name.
const char* lex_gate_name(int c, bool is_not) {
    switch (c) {
    case '~':
        return is_not ? "d__inverter__1" : "d__buffer__1";
    case '&':
        return is_not ? "d__nand__1" : "d__and__1";
    case '^':
        return is_not ? "d__xnor__1" : "d__xor__1";
    case '|':
        return is_not ? "d__nor__1" : "d__or__1";
    default:
        return "UNKNOWN";
    }
}

// tmodel_gate_name (logicexp.c:274-310): the XSPICE model name for a
// LOGICEXP without a PINDLY but with a UGATE timing model (not d0_gate).
const char* tmodel_gate_name(int c, bool is_not) {
    switch (c) {
    case '&':
        return is_not ? "dxspice_dly_nand" : "dxspice_dly_and";
    case '|':
        return is_not ? "dxspice_dly_nor" : "dxspice_dly_or";
    case '^':
        return is_not ? "dxspice_dly_xnor" : "dxspice_dly_xor";
    case '~':
        return is_not ? "dxspice_dly_inverter" : "dxspice_dly_buffer";
    default:
        return nullptr;
    }
}

// lex_gate_op (logicexp.c:312-323)
int lex_gate_op(int c) {
    switch (c) {
    case '&':
    case '^':
    case '|':
        return c;
    default:
        break;
    }
    return 0;
}

// lex_ident (logicexp.c:325-332). Pspice and MicroCap are vague about what
// defines an identifier. '$' is not an identifier character, so a node such
// as $d_hi scans as LEX_OTHER "$" followed by the identifier d_hi.
int lex_ident(int c) {
    if (c_isalnum(c) || c == '_' || c == '/' || c == '-' || c == '+')
        return c;
    else
        return 0;
}

// lexer_back_one (logicexp.c:334-337)
void lexer_back_one(Lexer& lx) { lx.pos = lx.last_pos; }

// lexer_scan (logicexp.c:339-394)
int lexer_scan(Lexer& lx) {
    int c;
    lx.last_pos = lx.pos;
    while (true) {
        lx.buf.clear();
        c = lexer_getchar(lx);
        if (c == '\0') {
            return 0;
        } else if (c_isspace(c)) {
            continue;
        } else if (lex_punct(c)) {
            return c;
        } else if (lex_oper(c)) {
            return c;
        } else if (lex_ident(c)) {
            std::size_t i = 0;
            bool need_gt1 = false;
            if (c == '+') {  // an identifier does not begin with '+'
                lx.buf.assign(1, static_cast<char>(c));
                return LEX_OTHER;
            } else if (c == '_' || c == '/' || c == '-') {
                // these need to be followed by at least one more ident
                need_gt1 = true;
            }
            while (lex_ident(c)) {
                lx.buf.push_back(static_cast<char>(c));
                i++;
                c = lexer_getchar(lx);
            }
            if (i == 1 && need_gt1) {
                // The character after it has been consumed and is not put
                // back (logicexp.c:375-378).
                return LEX_OTHER;
            }
            if (c != '\0') lexer_putback(lx);
            return LEX_ID;
        } else {
            lx.buf.assign(1, static_cast<char>(c));
            return LEX_OTHER;
        }
    }
}

// lex_all_digits (logicexp.c:401-411)
bool lex_all_digits(const std::string& str) {
    if (str.empty()) return false;
    for (char ch : str)
        if (!c_isdigit(static_cast<signed char>(ch))) return false;
    return true;
}

// --- Infix to postfix (logicexp.c:471-990) ---------------------------------
// logicexp.c:472-476
constexpr int STACK_SIZE = 100;
constexpr int PUSH_ERROR = 1;
constexpr int POP_ERROR = 2;
constexpr const char* TMP_PREFIX = "tmp__";
constexpr std::size_t TMP_LEN = 5;

bool has_tmp_prefix(const std::string& s) { return s.compare(0, TMP_LEN, TMP_PREFIX) == 0; }

// struct Stack (logicexp.c:478-481)
struct Stack {
    int top = -1;
    std::string array[STACK_SIZE];
};

// struct gate_data (logicexp.c:483-493). The gates form one list in creation
// order: nxt/prev are the neighbours in `gates`. `ins` is the NAME_ENTRY list
// of inputs; its last element is last_input.
struct Gate {
    int type = 0;
    bool finished = false;
    bool is_not = false;
    bool is_possible = false;
    std::string outp;
    std::vector<std::string> ins;
};

// new_gate (logicexp.c:498-534)
Gate new_gate(int c, const std::string& out, const std::string* i1, const std::string* i2) {
    Gate gd;
    gd.type = c;
    gd.finished = gd.is_possible = false;
    gd.is_not = (c == '~');
    gd.outp = out;
    if (i1) {  // Only have second input if there is a first
        gd.ins.push_back(*i1);
        if (i2) {
            gd.ins.push_back(*i2);  // inverters have only one input
            if (has_tmp_prefix(*i1) && !has_tmp_prefix(*i2)) gd.is_possible = true;
        }
    }
    return gd;
}

// tilde_tail (logicexp.c:550-559)
std::string tilde_tail(const std::string& s) {
    if (s.compare(0, 6, "tilde_") == 0) return "~" + s.substr(6);
    return s;
}

// get_precedence (logicexp.c:707-720)
int get_precedence(const std::string& s) {
    switch (s.c_str()[0]) {
    case '~':
        return 4;
    case '&':
        return 3;
    case '^':
        return 2;
    case '|':
        return 1;
    default:
        return 0;
    }
}

// makestr (logicexp.c:743-748)
std::string makestr(int c) { return std::string(1, static_cast<char>(c)); }

// --- PINDLY table (logicexp.c:1376-1523) -----------------------------------
// struct pindly_line (logicexp.c:1376-1383); a NULL string is nullopt.
struct PLine {
    std::optional<std::string> in_name;
    std::optional<std::string> out_name;
    std::optional<std::string> ena_name;
    std::optional<std::string> delays;
};

// struct pindly_table (logicexp.c:1385-1390): an ordered list.
struct PinTable {
    std::vector<PLine> lines;
    int num_entries = 0;
};

// num_pindly_entries (logicexp.c:1401-1407)
int num_pindly_entries(const PinTable* pint) { return pint ? pint->num_entries : 0; }

// add_new_pindly_line (logicexp.c:1417-1430): the index of the new line.
std::size_t add_new_pindly_line(PinTable& pint) {
    pint.lines.emplace_back();
    pint.num_entries++;
    return pint.lines.size() - 1;
}

// nth_pindly_entry (logicexp.c:1482-1497)
std::optional<std::size_t> nth_pindly_entry(const PinTable& pint, int n) {
    /* Entries are from 0 to num_entries - 1 */
    if (n < 0) return std::nullopt;
    if (n > pint.num_entries - 1) return std::nullopt;
    return static_cast<std::size_t>(n);
}

// find_pindly_out_name (logicexp.c:1499-1510)
std::optional<std::size_t> find_pindly_out_name(const PinTable* pint, const std::string& name) {
    if (!pint) return std::nullopt;
    for (std::size_t i = 0; i < pint->lines.size(); ++i)
        if (pint->lines[i].out_name && *pint->lines[i].out_name == name) return i;
    return std::nullopt;
}

// get_one_estimate (logicexp.c:1620-1629)
std::optional<std::string> get_one_estimate(const std::string& s) {
    if (!s.empty() && s[0] != '-') return s;
    return std::nullopt;
}

// "%s" of a string that may be NULL, as glibc prints it.
std::string c_str_or_null(const std::optional<std::string>& s) { return s ? *s : "(null)"; }

}  // namespace

// ---------------------------------------------------------------------------
// The statics and globals of logicexp.c.
// ---------------------------------------------------------------------------

struct LogicexpTranslator::State {
    // The context of the f_logicexp / f_pindly call in progress.
    TranslationContext* ctx = nullptr;

    // logicexp.c:136
    std::unique_ptr<Lexer> parse_lexer;
    // first_gate / last_gate (logicexp.c:495-496)
    std::vector<Gate> gates;
    // evaluate_postfix: static int count = 1 (logicexp.c:894), never reset.
    int postfix_count = 1;
    // logicexp.c:997-999
    int lookahead = 0;
    int number_of_instances = 0;
    bool use_tmodel_delays = false;
    // get_inst_name: static int number = 0 (logicexp.c:1010), never reset.
    int inst_number = 0;
    // logicexp.c:1229
    Lexer* current_lexer = nullptr;
    // logicexp.c:1512
    std::unique_ptr<PinTable> pindly_tab;
    // logicexp.c:1945 (NULL when pindly_instance_set is false)
    std::string pindly_instance_name;
    bool pindly_instance_set = false;

    void out(const std::string& s) { ctx->out(s); }
    void err(const std::string& s) { ctx->err(s); }

    // Symbol table with output.
    SymEntry* member_sym_tab(const std::string& name, SymTab& t);
    void insert_sym_tab(const std::string& name, SymTab& t, int attr);
    SymEntry* add_sym_tab_entry(const std::string& name, int attr, SymTab& stab);

    void lex_init(const std::string& line);
    int lex_set_start(const char* s);
    int lex_scan();

    Gate& insert_gate(Gate gp);
    void move_inputs(std::size_t curr, std::size_t prev);
    void scan_gates(const std::string& lhs, int optimize);
    void gen_scanned_gates();
    void delete_gates();
    int push(Stack& stack, const std::string& item);
    std::string pop(Stack& stack, int& status);
    int infix_to_postfix(const std::string& infix, std::string& postfix);
    int evaluate_postfix(const std::string& postfix);

    void cleanup_parser();
    std::string get_inst_name();
    void gen_models();
    void aerror(const char* s);
    bool amatch(int t);
    bool bstmt_postfix(int optimize);
    std::string get_logicexp_tmodel_delays(const std::string& out_name, int gate_op, bool isnot);
    bool bparse(const std::string& line, bool new_lexer, int optimize);
    bool expect_token(int tok, int expected_tok, const char* expected_str, bool msg, int loc);
    bool f_logicexp(const std::string& line, int optimize);

    void init_pindly_tab();
    void cleanup_pindly_tab();
    void gen_pindly_buffers();
    std::optional<std::string> get_typ_estimate(const std::string& min, const std::string& typ,
                                                const std::string& max);
    std::optional<std::string> get_delay_estimate(const std::string& min, const std::string& typ,
                                                  const std::string& max);
    std::optional<std::string> mntymx_estimate(const std::string& delay_str);
    bool extract_delay(Lexer& lx, int val, std::vector<std::optional<std::size_t>>& pline_arr,
                       int idx, bool tri);
    bool new_gen_output_models(Lexer& lx);
    void set_pindly_instance_name(const std::string* name);
    const std::string* get_pindly_instance_name() const {
        return pindly_instance_set ? &pindly_instance_name : nullptr;
    }
    bool f_pindly(const std::string& line);
};

// --- Symbol table ----------------------------------------------------------

// member_sym_tab (logicexp.c:81-95)
SymEntry* LogicexpTranslator::State::member_sym_tab(const std::string& name, SymTab& t) {
    auto it = t.find(name);
    return it == t.end() ? nullptr : &it->second;
}

// new_sym_entry, insert_sym_tab (logicexp.c:50-79)
void LogicexpTranslator::State::insert_sym_tab(const std::string& name, SymTab& t, int attr) {
    auto [it, inserted] = t.emplace(name, SymEntry{attr, 0});
    (void)it;
    if (!inserted) out(tprintf("NOTE insert_sym_tab %s already there\n", name.c_str()));
}

// add_sym_tab_entry (logicexp.c:97-106)
SymEntry* LogicexpTranslator::State::add_sym_tab_entry(const std::string& name, int attr,
                                                       SymTab& stab) {
    SymEntry* entry = member_sym_tab(name, stab);
    if (!entry) {
        insert_sym_tab(name, stab, attr);
        entry = member_sym_tab(name, stab);
    }
    return entry;
}

// --- Lexer on parse_lexer --------------------------------------------------

// lex_init (logicexp.c:165-169)
void LogicexpTranslator::State::lex_init(const std::string& line) { parse_lexer = new_lexer(line); }

// lex_set_start (logicexp.c:185-188)
int LogicexpTranslator::State::lex_set_start(const char* s) {
    return lexer_set_start(s, parse_lexer.get());
}

// lex_scan (logicexp.c:396-399)
int LogicexpTranslator::State::lex_scan() { return lexer_scan(*parse_lexer); }

// --- Gates -----------------------------------------------------------------

// insert_gate (logicexp.c:536-548)
Gate& LogicexpTranslator::State::insert_gate(Gate gp) {
    gates.push_back(std::move(gp));
    return gates.back();
}

// move_inputs (logicexp.c:561-570): curr's first input (prev's output) is
// replaced by all of prev's inputs; prev is finished.
void LogicexpTranslator::State::move_inputs(std::size_t curr, std::size_t prev) {
    Gate& c = gates[curr];
    Gate& p = gates[prev];
    if (p.finished) return;
    std::vector<std::string> ins = p.ins;
    ins.insert(ins.end(), c.ins.begin() + 1, c.ins.end());
    c.ins = std::move(ins);
    p.ins.clear();
    p.finished = true;
}

// scan_gates (logicexp.c:572-650)
void LogicexpTranslator::State::scan_gates(const std::string& lhs, int optimize) {
    if (optimize < 1) {
        // An empty expression ({}) leaves no gate; ngspice 47 then reads
        // through a NULL last_gate and crashes (logicexp.c:578-583).
        if (gates.empty()) return;
        Gate& current = gates.back();
        if (!lhs.empty()) current.outp = lhs;
        return;
    }

    std::optional<std::size_t> last_curr;
    for (std::size_t ci = 0; ci < gates.size(); ++ci) {
        Gate& current = gates[ci];
        const bool is_gate = (current.type == '&' || current.type == '^' || current.type == '|');
        Gate* previous = ci > 0 ? &gates[ci - 1] : nullptr;
        if (is_gate && current.is_possible) {
            if (previous && previous->type == current.type &&
                previous->is_not == current.is_not) {
                if (current.ins.front() == previous->outp) move_inputs(ci, ci - 1);
            }
        } else if (current.type == '~') {
            if (previous &&
                (previous->type == '&' || previous->type == '|' || previous->type == '^')) {
                if (has_tmp_prefix(current.ins.front()) && has_tmp_prefix(previous->outp)) {
                    if (current.ins.front() == previous->outp) {
                        previous->outp = current.outp;
                        previous->is_not = true;
                        current.finished = true;
                    }
                }
            }
        } else if (is_gate) {
            if (!current.finished && has_tmp_prefix(current.ins.front())) {
                for (std::size_t pi = ci; pi-- > 0;) {
                    Gate& prev = gates[pi];
                    if (prev.type == current.type && prev.is_not == current.is_not &&
                        !prev.finished && has_tmp_prefix(prev.outp) &&
                        current.ins.front() == prev.outp) {
                        move_inputs(ci, pi);
                        break;
                    }
                }
            }
        }
        last_curr = ci;
    }
    if (!lhs.empty() && last_curr) {
        std::size_t pi = *last_curr + 1;
        while (pi > 0 && gates[pi - 1].finished) --pi;
        if (pi > 0) gates[pi - 1].outp = lhs;
    }
}

// gen_scanned_gates (logicexp.c:652-685)
void LogicexpTranslator::State::gen_scanned_gates() {
    for (const Gate& gp : gates) {
        if (gp.finished) continue;
        std::string instance = get_inst_name() + " ";
        const std::string mname = get_logicexp_tmodel_delays(gp.outp, gp.type, gp.is_not);
        if (gp.type == '&' || gp.type == '^' || gp.type == '|') {
            instance += "[";
            for (const auto& nm : gp.ins) instance += " " + tilde_tail(nm);
            instance += " ] " + gp.outp + " " + mname;
        } else if (gp.type == '~') {
            instance += tilde_tail(gp.ins.front()) + " " + gp.outp + " " + mname;
        }
        ctx->u_add_instance(instance);
    }
}

// delete_gates (logicexp.c:687-705)
void LogicexpTranslator::State::delete_gates() { gates.clear(); }

// push (logicexp.c:722-730)
int LogicexpTranslator::State::push(Stack& stack, const std::string& item) {
    if (stack.top == STACK_SIZE - 1) {
        err("ERROR Postfix stack Overflow\n");
        return PUSH_ERROR;
    }
    stack.array[++stack.top] = item;
    return 0;
}

// pop (logicexp.c:732-741)
std::string LogicexpTranslator::State::pop(Stack& stack, int& status) {
    if (stack.top == -1) {
        err("ERROR Postfix stack Underflow\n");
        status = POP_ERROR;
        return "";
    }
    status = 0;
    return stack.array[stack.top--];
}

// infix_to_postfix (logicexp.c:750-890)
int LogicexpTranslator::State::infix_to_postfix(const std::string& infix, std::string& postfix) {
    auto stack = std::make_unique<Stack>();
    int ltok, last_tok = -1;
    int status = 0;
    int lparen_count = 0, rparen_count = 0;

    auto lxp = new_lexer(infix);
    Lexer& lx = *lxp;
    postfix.clear();
    while ((ltok = lexer_scan(lx)) != 0) {  // start while ltok loop
        if (last_tok == -1) {                // check starting token
            if (!(ltok == LEX_ID || ltok == '~' || ltok == '(')) {
                err("ERROR (1) invalid starting token\n");
                status = 1;
                goto err_return;
            }
        } else {
            if (last_tok == LEX_ID) {  // check follower of an ID
                if (!(lex_gate_op(ltok) || ltok == ')')) {
                    err("ERROR (2) incorrect token after ID\n");
                    status = 1;
                    goto err_return;
                }
            } else if (lex_gate_op(last_tok)) {  // check follower of a gate op
                if (!(ltok == LEX_ID || ltok == '~' || ltok == '(')) {
                    err("ERROR (3) incorrect token after gate op\n");
                    status = 1;
                    goto err_return;
                }
            } else if (last_tok == '~') {  // check follower of ~
                if (!(ltok == LEX_ID || ltok == '(')) {
                    err("ERROR (4) incorrect token after '~'\n");
                    status = 1;
                    goto err_return;
                }
            } else if (last_tok == '(') {  // check follower of lparen
                if (!(ltok == LEX_ID || ltok == '~' || ltok == '(')) {
                    err("ERROR (5) incorrect token after lparen\n");
                    status = 1;
                    goto err_return;
                }
            } else if (last_tok == ')') {  // check follower of rparen
                if (!(ltok == ')' || lex_gate_op(ltok))) {
                    err("ERROR (6) incorrect token after rparen\n");
                    status = 1;
                    goto err_return;
                }
            }
        }

        last_tok = ltok;
        if (ltok == LEX_ID) {
            postfix += " " + lx.buf;
            if (has_tmp_prefix(lx.buf))
                out(tprintf("WARNING potential name collision %s in logicexp\n", lx.buf.c_str()));
        } else if (ltok == '(') {
            lparen_count++;
            status = push(*stack, makestr(ltok));
            if (status) goto err_return;
        } else if (ltok == ')') {
            rparen_count++;
            if (rparen_count > lparen_count) {
                err("ERROR (9a) mismatched rparen\n");
                status = 1;
                goto err_return;
            }
            while (stack->top != -1 && !eq(stack->array[stack->top], "(")) {
                postfix += " " + pop(*stack, status);
                if (status) goto err_return;
            }
            pop(*stack, status);
            if (status) goto err_return;
        } else if (lex_gate_op(ltok) || ltok == '~') {
            const std::string tokstr = makestr(ltok);
            if (ltok == '~') {  // change ~ id --> tilde_id and continue
                int next_tok;
                next_tok = lexer_scan(lx);
                if (next_tok == LEX_ID) {
                    postfix += " tilde_" + lx.buf;
                    last_tok = next_tok;
                    continue;  // while ltok loop
                } else {
                    lexer_back_one(lx);
                }
            }
            while (stack->top != -1 && !eq(stack->array[stack->top], "(") &&
                   get_precedence(stack->array[stack->top]) >= get_precedence(tokstr)) {
                postfix += " " + pop(*stack, status);
                if (status) goto err_return;
            }
            status = push(*stack, tokstr);
            if (status) goto err_return;
        } else {
            err(tprintf("ERROR (7) unexpected infix token %d '%s'\n", ltok, lx.buf.c_str()));
            status = 1;
            goto err_return;
        }
    }  // end while ltok loop
    if (lex_gate_op(last_tok) || last_tok == '~') {
        err("ERROR (8) incomplete infix expression\n");
        status = 1;
        goto err_return;
    }
    if (lparen_count != rparen_count) {
        err("ERROR (9) mismatched parentheses\n");
        status = 1;
        goto err_return;
    }
    while (stack->top != -1) {
        postfix += " " + pop(*stack, status);
        if (status) goto err_return;
    }
err_return:
    if (status) err(tprintf("ERROR invalid infix expression: %s\n", infix.c_str()));
    return status;
}

// evaluate_postfix (logicexp.c:892-988). PFX_USE_INVERTERS is not defined in
// ngspice 47, so skip is 1.
int LogicexpTranslator::State::evaluate_postfix(const std::string& postfix) {
    auto stack = std::make_unique<Stack>();
    std::string operand1, operand2;
    std::string tmp;
    int ltok, prevtok = 0;
    int status = 0;
    const int skip = 1;

    auto lxp = new_lexer(postfix);
    Lexer& lx = *lxp;

    while ((ltok = lexer_scan(lx)) != 0) {  // while ltok loop
        if (ltok == LEX_ID) {
            status = push(*stack, lx.buf);
            if (status) goto err_return;
        } else if (ltok == '~') {
            operand1 = pop(*stack, status);
            if (status) goto err_return;
            tmp = tprintf("%s%d", TMP_PREFIX, postfix_count);
            postfix_count++;
            insert_gate(new_gate('~', tmp, &operand1, nullptr));
            status = push(*stack, tmp);
            if (status) goto err_return;
        } else {
            operand2 = pop(*stack, status);
            if (status) goto err_return;
            operand1 = pop(*stack, status);
            if (status) goto err_return;
            if (lex_gate_op(ltok)) {
                tmp = tprintf("%s%d", TMP_PREFIX, postfix_count);
                postfix_count++;
                insert_gate(new_gate(ltok, tmp, &operand1, &operand2));
                status = push(*stack, tmp);
                if (status) goto err_return;
            }
        }
        prevtok = ltok;
    }  // end while ltok loop
    if (prevtok == LEX_ID) {
        tmp = tprintf("%s%d", TMP_PREFIX, postfix_count);
        postfix_count++;
        const std::string n1 = tilde_tail(pop(*stack, status));
        if (status) goto err_return;
        if (!skip && n1[0] == '~') {
            const std::string in = n1.substr(1);
            Gate gp = new_gate('~', tmp, &in, nullptr);
            gp.is_not = true;
            insert_gate(std::move(gp));
        } else {
            Gate gp = new_gate('~', tmp, &n1, nullptr);
            gp.is_not = false;
            insert_gate(std::move(gp));
        }
    }
err_return:
    if (status) err(tprintf("ERROR invalid postfix expression: %s\n", postfix.c_str()));
    return status;
}

// --- LOGICEXP parser (logicexp.c:992-1213) ---------------------------------

// cleanup_parser (logicexp.c:1001-1005)
void LogicexpTranslator::State::cleanup_parser() { parse_lexer.reset(); }

// get_inst_name (logicexp.c:1007-1015)
std::string LogicexpTranslator::State::get_inst_name() {
    inst_number++;
    std::string name = tprintf("a_%d", inst_number);
    number_of_instances++;
    return name;
}

// gen_models (logicexp.c:1017-1067)
void LogicexpTranslator::State::gen_models() {
    ctx->u_add_instance(
        ".model d_inv_zero_delay d_inverter(inertial_delay=true rise_delay=1.0e-12 "
        "fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__inverter__1 d_inverter(inertial_delay=true rise_delay=1.0e-12 "
        "fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__buffer__1 d_buffer(inertial_delay=true rise_delay=1.0e-12 "
        "fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__nand__1 d_nand(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__and__1 d_and(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__xnor__1 d_xnor(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__xor__1 d_xor(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__nor__1 d_nor(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
    ctx->u_add_instance(
        ".model d__or__1 d_or(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
}

// aerror (logicexp.c:1069-1075)
void LogicexpTranslator::State::aerror(const char* s) {
    Lexer* lx = parse_lexer.get();
    out(tprintf("%s [%s]\n", s, lx->line.c_str() + lx->pos));
    cleanup_parser();
}

// amatch (logicexp.c:1077-1088)
bool LogicexpTranslator::State::amatch(int t) {
    if (lookahead == t) {
        lookahead = lex_scan();
    } else {
        out(tprintf("expect = %d lookahead = %d lexer_buf \"%s\"\n", t, lookahead,
                    parse_lexer->buf.c_str()));
        aerror("amatch: syntax error");
        return false;
    }
    return true;
}

// bstmt_postfix (logicexp.c:1090-1156). A stmt is: output_name_id = '{' expr '}'
bool LogicexpTranslator::State::bstmt_postfix(int optimize) {
    std::string lhs, postfix, infix;
    bool retval = true;
    std::size_t right_bracket;
    std::string rest;

    if (lookahead == LEX_ID) {
        lhs = parse_lexer->buf;
        if (has_tmp_prefix(lhs))
            out(tprintf("WARNING potential name collision %s in logicexp\n", lhs.c_str()));
        lookahead = lex_scan();
    } else {
        aerror("bstmt_postfix: syntax error");
        retval = false;
        goto bail_out;
    }
    if (!amatch('=')) {
        retval = false;
        goto bail_out;
    }
    if (lookahead != '{') {
        out("ERROR in bstmt_postfix '{' was expected\n");
        aerror("bstmt_postfix: syntax error");
        retval = false;
        goto bail_out;
    }

    rest = parse_lexer->line.substr(static_cast<std::size_t>(parse_lexer->pos));
    right_bracket = rest.find('}');
    if (right_bracket == std::string::npos) {
        out("ERROR in bstmt_postfix '}' was not found\n");
        aerror("bstmt_postfix: syntax error");
        retval = false;
        goto bail_out;
    }
    infix = rest.substr(0, right_bracket);
    if (infix_to_postfix(infix, postfix)) {
        retval = false;
        goto bail_out;
    }
    if (evaluate_postfix(postfix)) {
        retval = false;
        goto bail_out;
    }
    scan_gates(lhs, optimize);
    gen_scanned_gates();
    lookahead = lex_scan();
    while (lookahead != '}') {
        // ngspice 47 has no end test here. The '}' found above is always
        // reached: the scanner can only step over a '}' that follows a lone
        // '_', '/' or '-' (logicexp.c:375-378), and infix_to_postfix has
        // already rejected such an expression. The test only keeps the loop
        // finite.
        if (lookahead == 0) break;
        lookahead = lex_scan();
    }
    lookahead = lex_scan();

bail_out:
    delete_gates();
    return retval;
}

// get_logicexp_tmodel_delays (logicexp.c:1158-1183)
std::string LogicexpTranslator::State::get_logicexp_tmodel_delays(const std::string& out_name,
                                                                  int gate_op, bool isnot) {
    std::string mname;
    if (use_tmodel_delays) {
        /* This is the case when logicexp has a UGATE
           timing model (not d0_gate) and no pindly.
        */
        const char* nm1 = nullptr;
        const SymEntry* entry = member_sym_tab(out_name, parse_lexer->sym_tab);
        if (entry && (entry->attribute & SYM_OUTPUT)) {
            nm1 = tmodel_gate_name(gate_op, isnot);
            if (nm1) mname += nm1;
        }
        if (!nm1) {
            nm1 = lex_gate_name(gate_op, isnot);
            mname += nm1;
        }
    } else {
        mname += lex_gate_name(gate_op, isnot);
    }
    return mname;
}

// bparse (logicexp.c:1185-1212)
bool LogicexpTranslator::State::bparse(const std::string& line, bool new_lexer_flag, int optimize) {
    bool ret_val = true;

    if (new_lexer_flag) lex_init(line);
    if (!parse_lexer) return false;
    lookahead = lex_set_start("logic:");
    lookahead = lex_scan();  // "logic"
    lookahead = lex_scan();  // ':'
    lookahead = lex_scan();
    while (lookahead != '\0') {
        if (!bstmt_postfix(optimize)) {
            cleanup_parser();
            ret_val = false;
            break;
        }
    }

    if (ret_val) gen_models();
    cleanup_parser();
    return ret_val;
}

// --- f_logicexp (logicexp.c:1215-1365) -------------------------------------

// expect_token (logicexp.c:1231-1260)
bool LogicexpTranslator::State::expect_token(int tok, int expected_tok, const char* expected_str,
                                             bool msg, int loc) {
    if (tok != expected_tok) {
        if (msg) {
            err(tprintf("ERROR expect_token failed tok %d expected_tok %d loc %d\n", tok,
                        expected_tok, loc));
        }
        return false;
    }
    if (tok == LEX_ID) {
        if (expected_str) {
            Lexer* lx = current_lexer;
            if (eq(lx->buf, expected_str)) {
                return true;
            } else {
                if (msg) {
                    err(tprintf("ERROR expect_token failed lexer_buf %s expected_str %s loc %d\n",
                                lx->buf.c_str(), expected_str, loc));
                }
                return false;
            }
        } else {  // Any LEX_ID string matches
            return true;
        }
    }
    return true;
}

// f_logicexp (logicexp.c:1262-1365). If optimize > 0 then perform
// optimizations in scan_gates.
bool LogicexpTranslator::State::f_logicexp(const std::string& line, int optimize) {
    int t, num_ins = 0, num_outs = 0, i;
    bool ret_val = true;
    std::string uname;

    lex_init(line);
    current_lexer = parse_lexer.get();
    (void)add_sym_tab_entry("logic", SYM_KEY_WORD, parse_lexer->sym_tab);
    t = lex_scan();  // U*
    if (!expect_token(t, LEX_ID, nullptr, true, 1)) goto error_return;
    uname = parse_lexer->buf;
    /* logicexp ( int , int ) */
    t = lex_scan();
    if (!expect_token(t, LEX_ID, "logicexp", true, 2)) goto error_return;
    t = lex_scan();
    if (!expect_token(t, '(', nullptr, true, 3)) goto error_return;
    t = lex_scan();
    if (!expect_token(t, LEX_ID, nullptr, true, 4)) goto error_return;
    if (lex_all_digits(parse_lexer->buf)) {
        num_ins = static_cast<int>(std::strtol(parse_lexer->buf.c_str(), nullptr, 10));
    } else {
        err("ERROR logicexp input count is not an integer\n");
        goto error_return;
    }
    t = lex_scan();
    if (!expect_token(t, ',', nullptr, true, 5)) goto error_return;
    t = lex_scan();
    if (!expect_token(t, LEX_ID, nullptr, true, 6)) goto error_return;
    if (lex_all_digits(parse_lexer->buf)) {
        num_outs = static_cast<int>(std::strtol(parse_lexer->buf.c_str(), nullptr, 10));
    } else {
        err("ERROR logicexp output count is not an integer\n");
        goto error_return;
    }
    t = lex_scan();
    if (!expect_token(t, ')', nullptr, true, 7)) goto error_return;
    t = lex_scan();  // pwr
    if (!expect_token(t, LEX_ID, nullptr, true, 8)) goto error_return;
    t = lex_scan();  // gnd
    if (!expect_token(t, LEX_ID, nullptr, true, 9)) goto error_return;
    /* num_ins input ids. An input such as $d_hi scans as LEX_OTHER "$" and
       fails here (loc 10). */
    for (i = 0; i < num_ins; i++) {
        t = lex_scan();
        if (!expect_token(t, LEX_ID, nullptr, true, 10)) goto error_return;
        (void)add_sym_tab_entry(parse_lexer->buf, SYM_INPUT, parse_lexer->sym_tab);
        ctx->u_remember_pin(parse_lexer->buf, 1);
    }
    /* num_outs output ids */
    for (i = 0; i < num_outs; i++) {
        t = lex_scan();
        if (!expect_token(t, LEX_ID, nullptr, true, 11)) goto error_return;
        (void)add_sym_tab_entry(parse_lexer->buf, SYM_OUTPUT, parse_lexer->sym_tab);
        ctx->u_remember_pin(parse_lexer->buf, 2);
    }
    /* timing model */
    t = lex_scan();
    if (!expect_token(t, LEX_ID, nullptr, true, 12)) goto error_return;
    if (!eq(parse_lexer->buf, "d0_gate")) {
        const std::string tm = parse_lexer->buf;
        ctx->u_add_logicexp_model(tm, "d_and", "dxspice_dly_and");
        ctx->u_add_logicexp_model(tm, "d_nand", "dxspice_dly_nand");
        ctx->u_add_logicexp_model(tm, "d_or", "dxspice_dly_or");
        ctx->u_add_logicexp_model(tm, "d_nor", "dxspice_dly_nor");
        ctx->u_add_logicexp_model(tm, "d_xor", "dxspice_dly_xor");
        ctx->u_add_logicexp_model(tm, "d_xnor", "dxspice_dly_xnor");
        ctx->u_add_logicexp_model(tm, "d_buffer", "dxspice_dly_buffer");
        ctx->u_add_logicexp_model(tm, "d_inverter", "dxspice_dly_inverter");
        use_tmodel_delays = true;
    } else {
        use_tmodel_delays = false;
    }
    (void)add_sym_tab_entry(parse_lexer->buf, SYM_TMODEL, parse_lexer->sym_tab);
    ret_val = bparse(line, false, optimize);

    current_lexer = nullptr;
    if (!ret_val) {
        err("ERROR parsing logicexp\n");
        err(tprintf("ERROR in instance %s\n", uname.c_str()));
        cleanup_parser();
    }
    return ret_val;

error_return:
    parse_lexer.reset();
    current_lexer = nullptr;
    return false;
}

// --- f_pindly (logicexp.c:1367-2078) ---------------------------------------

// init_pindly_tab (logicexp.c:1514-1517)
void LogicexpTranslator::State::init_pindly_tab() { pindly_tab = std::make_unique<PinTable>(); }

// cleanup_pindly_tab (logicexp.c:1519-1523)
void LogicexpTranslator::State::cleanup_pindly_tab() { pindly_tab.reset(); }

// gen_pindly_buffers (logicexp.c:1525-1555)
void LogicexpTranslator::State::gen_pindly_buffers() {
    for (const PLine& pline : pindly_tab->lines) {
        const std::string iname = get_inst_name();
        const bool tri = pline.ena_name && !pline.ena_name->empty();
        if (tri) {
            ctx->u_add_instance(tprintf("%s %s %s %s d_tristate_buf_%s", iname.c_str(),
                                        c_str_or_null(pline.in_name).c_str(),
                                        pline.ena_name->c_str(),
                                        c_str_or_null(pline.out_name).c_str(), iname.c_str()));
        } else {
            ctx->u_add_instance(tprintf("%s %s %s d_pindly_buf_%s", iname.c_str(),
                                        c_str_or_null(pline.in_name).c_str(),
                                        c_str_or_null(pline.out_name).c_str(), iname.c_str()));
        }
        // A line that no DELAY reached keeps delays == NULL, which glibc
        // prints as "(null)".
        if (tri) {
            ctx->u_add_instance(tprintf(".model d_tristate_buf_%s d_tristate%s", iname.c_str(),
                                        c_str_or_null(pline.delays).c_str()));
        } else {
            ctx->u_add_instance(tprintf(".model d_pindly_buf_%s d_buffer%s", iname.c_str(),
                                        c_str_or_null(pline.delays).c_str()));
        }
    }
}

// get_typ_estimate (logicexp.c:1557-1618)
std::optional<std::string> LogicexpTranslator::State::get_typ_estimate(const std::string& min,
                                                                      const std::string& typ,
                                                                      const std::string& max) {
    const std::string* tmpmax = nullptr;
    const std::string* tmpmin = nullptr;
    float valmin, valmax, average;

    if (!typ.empty() && typ[0] != '-') return typ;
    if (!max.empty() && max[0] != '-') tmpmax = &max;
    if (!min.empty() && min[0] != '-') tmpmin = &min;
    if (tmpmin && tmpmax) {
        if (!tmpmin->empty() && !tmpmax->empty()) {
            std::string pds;
            char* endmin = nullptr;
            char* endmax = nullptr;
            valmin = std::strtof(tmpmin->c_str(), &endmin);
            valmax = std::strtof(tmpmax->c_str(), &endmax);
            const std::string unitsmin = endmin;
            const std::string unitsmax = endmax;
            if (unitsmin != unitsmax) {
                out(tprintf("WARNING typ_estimate units do not match min %s max %s",
                            tmpmin->c_str(), tmpmax->c_str()));
                if (unitsmin[0] == unitsmax[0]) {
                    average = (valmin + valmax) / static_cast<float>(2.0);
                    pds = tprintf("%.2f%cs", static_cast<double>(average), unitsmin[0]);
                } else if (unitsmin[0] == 'p' && unitsmax[0] == 'n') {
                    valmax = static_cast<float>(1000.0) * valmax;
                    average = (valmin + valmax) / static_cast<float>(2.0);
                    pds = tprintf("%.2fps", static_cast<double>(average));
                } else if (unitsmin[0] == 'n' && unitsmax[0] == 'p') {
                    pds = tprintf("%.2fns", static_cast<double>(valmin));
                } else {
                    pds = tprintf("%.2f%s", static_cast<double>(valmin), unitsmin.c_str());
                }
                const std::string* instance = get_pindly_instance_name();
                out(tprintf(" using delay %s", pds.c_str()));
                if (instance) {
                    out(tprintf(" pindly %s\n", instance->c_str()));
                } else {
                    out("\n");
                }
            } else {
                average = (valmin + valmax) / static_cast<float>(2.0);
                pds = tprintf("%.2f%s", static_cast<double>(average), unitsmax.c_str());
            }
            return pds;
        }
    } else if (tmpmax && !tmpmax->empty()) {
        return *tmpmax;
    } else if (tmpmin && !tmpmin->empty()) {
        return *tmpmin;
    } else {
        return std::nullopt;
    }
    return std::nullopt;
}

// get_delay_estimate (logicexp.c:1631-1649)
std::optional<std::string> LogicexpTranslator::State::get_delay_estimate(const std::string& min,
                                                                        const std::string& typ,
                                                                        const std::string& max) {
    const UdevicesInfo info = ctx->u_get_udevices_info();
    const int delay_type = info.mntymx;
    if (delay_type == 1) {  // min
        if (auto one = get_one_estimate(min)) return one;
    } else if (delay_type == 2) {  // max
        if (auto one = get_one_estimate(max)) return one;
    }
    // typ
    return get_typ_estimate(min, typ, max);
}

// mntymx_estimate (logicexp.c:1651-1690). Input string (t1,t2,t3).
std::optional<std::string> LogicexpTranslator::State::mntymx_estimate(
    const std::string& delay_str) {
    int which = 0;
    std::string dmin, dtyp, dmax;
    // delay_str always ends with ')', so it is never empty here.
    const std::size_t slen = std::strlen(delay_str.c_str()) - 1;
    for (std::size_t i = 1; i < slen; i++) {
        if (delay_str[i] == ',') {
            which++;
            continue;
        }
        switch (which) {
        case 0:
            dmin += delay_str[i];
            break;
        case 1:
            dtyp += delay_str[i];
            break;
        case 2:
            dmax += delay_str[i];
            break;
        default:
            break;
        }
    }
    return get_delay_estimate(dmin, dtyp, dmax);
}

// extract_delay (logicexp.c:1692-1808)
bool LogicexpTranslator::State::extract_delay(Lexer& lx, int val,
                                              std::vector<std::optional<std::size_t>>& pline_arr,
                                              int idx, bool tri) {
    /* NOTE: The delays are specified in a DELAY(t1,t2,t3) function.
       Beware if the format of t1, t2, t3 changes!
       Expect t1, t2, t3:
          -1 or x.y[time_unit] or w[time_unit]
       where the time_unit is ns, ps, etc. and the same for t1, t2, t3;
       x.y represents a decimal number; w is an integer.
       Either numbers can have more that one digit.
    */
    bool in_delay = false, ret_val = true;
    bool shorter = false, update_val = false;
    const UdevicesInfo info = ctx->u_get_udevices_info();
    float del_max_val = 0.0, del_val = 0.0, del_min_val = FLT_MAX;
    shorter = info.shorter_delays;
    std::string dly, ddel_str, tmp_ds;

    if (val != '=') return false;
    val = lexer_scan(lx);
    if (val != '{') return false;
    val = lexer_scan(lx);
    while (val != '}') {
        if (val == 0) {
            // ngspice 47 loops here for ever when the card ends before '}'
            // (the scanner keeps returning 0). The port stops and fails.
            ret_val = false;
            break;
        }
        if (val == LEX_ID) {
            if (eq(lx.buf, "delay")) {
                in_delay = true;
                dly.clear();
            } else {
                if (in_delay) dly += lx.buf;
            }
        } else {
            if (in_delay) {
                std::string delay_string;
                // "%c" of LEX_OTHER (257) writes the byte 0x01.
                dly += static_cast<char>(static_cast<unsigned char>(val));
                if (val == ')') {
                    in_delay = false;
                    const std::optional<std::string> tmps = mntymx_estimate(dly);
                    if (!tmps) {
                        ret_val = false;
                        break;
                    }
                    char* units = nullptr;
                    del_val = std::strtof(tmps->c_str(), &units);
                    update_val = false;
                    if (shorter) {
                        if (del_val < del_min_val) update_val = true;
                    } else if (del_val > del_max_val) {
                        update_val = true;
                    }
                    if (update_val) {
                        ddel_str = *tmps;
                        if (shorter) {
                            del_min_val = del_val;
                        } else {
                            del_max_val = del_val;
                        }
                        if (!ddel_str.empty()) {
                            if (tri) {
                                delay_string = tprintf("(inertial_delay=true delay=%s)",
                                                       ddel_str.c_str());
                            } else {
                                delay_string =
                                    tprintf("(inertial_delay=true rise_delay=%s fall_delay=%s)",
                                            ddel_str.c_str(), ddel_str.c_str());
                            }
                        } else {
                            out("WARNING pindly DELAY not found\n");
                            if (tri) {
                                delay_string = "(inertial_delay=true delay=10ns)";
                            } else {
                                delay_string =
                                    "(inertial_delay=true rise_delay=10ns fall_delay=10ns)";
                            }
                        }
                        for (int i = 0; i < idx; i++)
                            pindly_tab->lines[*pline_arr[static_cast<std::size_t>(i)]].delays =
                                delay_string;
                    }
                }
            }  // end if in_delay
        }
        val = lexer_scan(lx);
    }  // end while != '}'
    return ret_val;
}

// new_gen_output_models (logicexp.c:1810-1943)
bool LogicexpTranslator::State::new_gen_output_models(Lexer& lx) {
    int val, arrlen = 0, idx = 0;
    bool in_pindly = false, in_tristate = false;
    std::string enable_name, last_enable;
    // pline_arr holds arrlen entries in ngspice; a section that names more
    // outputs than that writes past its end. Here it grows instead.
    std::vector<std::optional<std::size_t>> pline_arr;
    auto set_entry = [&](std::optional<std::size_t> p) {
        if (static_cast<std::size_t>(idx) >= pline_arr.size())
            pline_arr.resize(static_cast<std::size_t>(idx) + 1);
        pline_arr[static_cast<std::size_t>(idx++)] = p;
    };

    arrlen = num_pindly_entries(pindly_tab.get());
    if (arrlen <= 0) return false;
    pline_arr.resize(static_cast<std::size_t>(arrlen));
    last_enable.clear();
    val = lexer_scan(lx);
    while (val != 0) {  // Outer while loop
        if (val == LEX_ID) {
            if (eq(lx.buf, "pindly")) {
                in_pindly = true;
                in_tristate = false;
                val = lexer_scan(lx);
                if (val != ':') return false;
            } else if (eq(lx.buf, "tristate")) {
                in_pindly = false;
                in_tristate = true;
                val = lexer_scan(lx);
                if (val != ':') return false;
            } else if (eq(lx.buf, "setup_hold") || eq(lx.buf, "width") || eq(lx.buf, "freq") ||
                       eq(lx.buf, "boolean") || eq(lx.buf, "general")) {
                in_pindly = false;
                in_tristate = false;
            }
        }
        if (in_pindly && val == LEX_ID) {  // start in_pindly and LEX_ID
            while (val == LEX_ID) {
                const auto pline = find_pindly_out_name(pindly_tab.get(), lx.buf);
                if (pline) {
                    set_entry(pline);
                } else {
                    return false;
                }
                val = lexer_scan(lx);
                if (val == ',') val = lexer_scan(lx);
            }
            if (!extract_delay(lx, val, pline_arr, idx, false)) return false;
            for (auto& p : pline_arr) p.reset();
            idx = 0;  // end in_pindly and LEX_ID
        } else if (in_tristate && val == LEX_ID) {
            // start in_tristate and LEX_ID
            if (eq(lx.buf, "enable")) {
                val = lexer_scan(lx);
                if (val == LEX_ID && (eq(lx.buf, "hi") || eq(lx.buf, "lo"))) {
                    bool invert = false;
                    if (eq(lx.buf, "lo")) invert = true;
                    val = lexer_scan(lx);
                    if (val != '=') {
                        // if there is no '=' it must be an enable id
                        if (val != LEX_ID) return false;
                    } else {  // enable id follows '='
                        val = lexer_scan(lx);
                        if (val != LEX_ID) return false;
                    }
                    enable_name.clear();
                    if (invert) enable_name += '~';
                    enable_name += lx.buf;
                } else {
                    return false;
                }
                last_enable = enable_name;
                val = lexer_scan(lx);
                if (val != LEX_ID) return false;
            } else if (!last_enable.empty()) {
                enable_name = last_enable;
            } else {
                return false;
            }
            while (val == LEX_ID) {
                const auto pline = find_pindly_out_name(pindly_tab.get(), lx.buf);
                if (pline) {
                    set_entry(pline);
                    pindly_tab->lines[*pline].ena_name = enable_name;
                    ctx->u_remember_pin(lx.buf, 3);
                } else {
                    return false;
                }
                val = lexer_scan(lx);
                if (val == ',') val = lexer_scan(lx);
            }
            if (!extract_delay(lx, val, pline_arr, idx, true)) return false;
            for (auto& p : pline_arr) p.reset();
            idx = 0;  // end of in_tristate and LEX_ID
        }
        val = lexer_scan(lx);
    }  // end of outer while loop
    return true;
}

// set_pindly_instance_name (logicexp.c:1945-1956)
void LogicexpTranslator::State::set_pindly_instance_name(const std::string* name) {
    pindly_instance_set = name != nullptr;
    pindly_instance_name = name ? *name : std::string();
}

// f_pindly (logicexp.c:1963-2078)
bool LogicexpTranslator::State::f_pindly(const std::string& line) {
    int t, num_ios = 0, num_ena = 0, num_refs = 0, i;
    std::optional<std::size_t> pline;
    std::unique_ptr<Lexer> lxp;

    init_pindly_tab();

    lxp = new_lexer(line);
    Lexer& lxr = *lxp;
    current_lexer = &lxr;
    t = lexer_scan(lxr);  // U*
    if (!expect_token(t, LEX_ID, nullptr, true, 50)) goto error_return;
    set_pindly_instance_name(&lxr.buf);

    /* pindly ( int , int, int ) */
    t = lexer_scan(lxr);
    if (!expect_token(t, LEX_ID, "pindly", true, 51)) goto error_return;

    t = lexer_scan(lxr);
    if (!expect_token(t, '(', nullptr, true, 52)) goto error_return;

    t = lexer_scan(lxr);
    if (!expect_token(t, LEX_ID, nullptr, true, 53)) goto error_return;
    if (lex_all_digits(lxr.buf)) {
        num_ios = static_cast<int>(std::strtol(lxr.buf.c_str(), nullptr, 10));
    } else {
        err("ERROR pindly io count is not an integer\n");
        goto error_return;
    }

    t = lexer_scan(lxr);
    if (!expect_token(t, ',', nullptr, true, 54)) goto error_return;

    t = lexer_scan(lxr);
    if (!expect_token(t, LEX_ID, nullptr, true, 55)) goto error_return;
    if (lex_all_digits(lxr.buf)) {
        num_ena = static_cast<int>(std::strtol(lxr.buf.c_str(), nullptr, 10));
    } else {
        err("ERROR pindly enable count is not an integer\n");
        goto error_return;
    }

    t = lexer_scan(lxr);
    if (!expect_token(t, ',', nullptr, true, 56)) goto error_return;

    t = lexer_scan(lxr);
    if (!expect_token(t, LEX_ID, nullptr, true, 57)) goto error_return;
    if (lex_all_digits(lxr.buf)) {
        num_refs = static_cast<int>(std::strtol(lxr.buf.c_str(), nullptr, 10));
    } else {
        err("ERROR pindly refs count is not an integer\n");
        goto error_return;
    }

    t = lexer_scan(lxr);
    if (!expect_token(t, ')', nullptr, true, 58)) goto error_return;

    t = lexer_scan(lxr);  // pwr
    if (!expect_token(t, LEX_ID, nullptr, true, 59)) goto error_return;
    t = lexer_scan(lxr);  // gnd
    if (!expect_token(t, LEX_ID, nullptr, true, 60)) goto error_return;

    /* num_ios input ids */
    for (i = 0; i < num_ios; i++) {
        t = lexer_scan(lxr);
        if (!expect_token(t, LEX_ID, nullptr, true, 61)) goto error_return;
        pline = add_new_pindly_line(*pindly_tab);
        pindly_tab->lines[*pline].in_name = lxr.buf;
        ctx->u_remember_pin(lxr.buf, 1);
    }

    /* num_ena enable nodes which are ignored */
    /* num_refs reference nodes which are ignored */
    for (i = 0; i < num_ena + num_refs; i++) {
        t = lexer_scan(lxr);
        if (!expect_token(t, LEX_ID, nullptr, true, 62)) goto error_return;
        if (i < num_ena) ctx->u_remember_pin(lxr.buf, 1);
    }
    /* num_ios output ids */
    pline.reset();
    for (i = 0; i < num_ios; i++) {
        t = lexer_scan(lxr);
        if (!expect_token(t, LEX_ID, nullptr, true, 63)) goto error_return;
        if (i == 0)
            pline = nth_pindly_entry(*pindly_tab, i);
        else
            pline = *pline + 1;
        pindly_tab->lines[*pline].out_name = lxr.buf;
        ctx->u_remember_pin(lxr.buf, 2);
    }

    if (!new_gen_output_models(lxr)) {
        const std::string* i_name = get_pindly_instance_name();
        err("ERROR generating models for pindly\n");
        if (i_name) err(tprintf("ERROR in instance %s\n", i_name->c_str()));
        goto error_return;
    }
    gen_pindly_buffers();
    cleanup_pindly_tab();
    current_lexer = nullptr;
    set_pindly_instance_name(nullptr);
    return true;

error_return:
    cleanup_pindly_tab();
    current_lexer = nullptr;
    set_pindly_instance_name(nullptr);
    return false;
}

// ---------------------------------------------------------------------------
// BehavioralTranslator interface
// ---------------------------------------------------------------------------

LogicexpTranslator::LogicexpTranslator() : state_(std::make_unique<State>()) {}
LogicexpTranslator::~LogicexpTranslator() = default;

BehavioralResult LogicexpTranslator::logicexp(TranslationContext& ctx, const std::string& line,
                                              int optimize) {
    state_->ctx = &ctx;
    const bool ok = state_->f_logicexp(line, optimize);
    state_->ctx = nullptr;
    return ok ? BehavioralResult::Translated : BehavioralResult::Failed;
}

BehavioralResult LogicexpTranslator::pindly(TranslationContext& ctx, const std::string& line) {
    state_->ctx = &ctx;
    const bool ok = state_->f_pindly(line);
    state_->ctx = nullptr;
    return ok ? BehavioralResult::Translated : BehavioralResult::Failed;
}

std::unique_ptr<BehavioralTranslator> make_default_behavioral_translator() {
    return std::make_unique<LogicexpTranslator>();
}

}  // namespace neospice::udevices
