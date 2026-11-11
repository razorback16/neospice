/* DDT history behavior follows ngspice's parser/PTddt and PTF_DDT.
 * Copyright 1990 Regents of the University of California. All rights reserved.
 * Original parse-tree functions: Wayne A. Christopher, U. C. Berkeley CAD Group.
 * See NOTICE for the Berkeley SPICE terms and ngspice attribution.
 */
#include "devices/asrc/expression_ast.hpp"
#include "core/types.hpp"       // ParseError
#include "parser/tokenizer.hpp" // parse_spice_number
#include <algorithm>
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace neospice {
namespace asrc {

namespace {

// ngspice 47 AlmostEqualUlps (maths/misc/equality.c).
bool almost_equal_ulps(double a, double b, int max_ulps) {
    if (a == b) return true;
    std::int64_t a_int, b_int;
    std::memcpy(&a_int, &a, sizeof a_int);
    std::memcpy(&b_int, &b, sizeof b_int);
    if (a_int < 0) a_int = std::numeric_limits<std::int64_t>::min() - a_int;
    if (b_int < 0) b_int = std::numeric_limits<std::int64_t>::min() - b_int;
    const std::int64_t diff = a_int - b_int;
    return (diff < 0 ? -diff : diff) <= max_ulps;
}

// ngspice 47 PTpower (spicelib/parser/ptfuncs.c), the pow() function. It has
// no compatibility gate: a zero base gives 0, and a negative base gives
// pow(a, round(b)) for an integer exponent and 0 otherwise.
double pt_power(double a, double b) {
    if (a == 0) return 0.0;
    if (a > 0) return std::pow(a, b);
    if (almost_equal_ulps(std::nearbyint(b), b, 10))
        return std::pow(a, std::round(b));
    return 0.0;
}

// ngspice 47 PTpowerH, the ^ and ** operator, outside HSPICE compatibility
// (neospice has no hs mode). Unlike PTpower, a zero base gives pow(0, b).
double pt_power_h(double a, double b) {
    if (a >= 0) return std::pow(a, b);
    if (almost_equal_ulps(std::nearbyint(b), b, 10))
        return std::pow(a, std::round(b));
    return 0.0;
}

// The value of ngspice 47's PSpice-mode macro (frontend/inpcompat.c)
//   .func limit(x, a, b) { ternary_fcn(a > b, max(min(x, a), b),
//                                      max(min(x, b), a)) }
// with PTmin/PTmax. Bounds may be given in either order.
double limit_value(double x, double a, double b) {
    auto pt_min = [](double p, double q) { return p > q ? q : p; };
    auto pt_max = [](double p, double q) { return p > q ? p : q; };
    return (a - b > 0.0) ? pt_max(pt_min(x, a), b)
                         : pt_max(pt_min(x, b), a);
}

// ngspice 47 PTexp (spicelib/parser/ptfuncs.c) with EXPARGMAX 14 and EXPMAX
// 1202604.284 (include/ngspice/inpptree.h). Under newcompat.ps the
// exponential continues linearly above 14; in every mode an argument above
// 227.9559242 gives 1e99. `ps_mode` is newcompat.ps.
constexpr double kExpArgMax = 14.0;
constexpr double kExpMax = 1202604.284;
// M_LOG10E (include/ngspice/defines.h CONSTlog10e).
constexpr double kLog10E = 0.43429448190325182765;
double pt_exp(double arg, bool ps_mode) {
    if (ps_mode && arg > kExpArgMax)
        return kExpMax * (arg - kExpArgMax + 1.0);
    if (arg > 227.9559242) return 1e99;
    return std::exp(arg);
}

// Attempt to evaluate a parsed sub-AST to a constant. Succeeds only when the
// subtree contains no run-time variable references (V()/I()/TIME/TEMPER/HERTZ/
// branch currents) — i.e. pure numeric/arithmetic/function expressions, which
// includes NEGATE(const), unary '+', and param-folded arithmetic such as
// `1.63m - 1e-05`. Returns true and writes `out` on success; false if any
// VARIABLE node (or an unsupported stateful node) is encountered.
//
// PWL/TABLE breakpoints must be compile-time constants. PSpice vendor models
// commonly write them as `-100m`, `+50m`, or `{1.63m - IEE}` (param-folded),
// which the grammar parses into NEGATE/ADD/SUB-of-constants rather than a bare
// CONSTANT; folding here accepts those while still rejecting any breakpoint
// that genuinely depends on a node voltage or simulation variable.
bool try_fold_constant(const ASTNode* node, double& out, bool ps_mode) {
    if (!node) return false;
    double a = 0.0, b = 0.0, c = 0.0;
    switch (node->type) {
    case NodeType::CONSTANT:
        out = node->value;
        return true;
    case NodeType::NEGATE:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = -a; return true;
    case NodeType::LOGICAL_NOT:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = (a != 0.0) ? 0.0 : 1.0; return true;
    case NodeType::ADD:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = a + b; return true;
    case NodeType::SUB:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = a - b; return true;
    case NodeType::MUL:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = a * b; return true;
    case NodeType::DIV:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = a / b; return true;
    case NodeType::POW:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = pt_power_h(a, b); return true;
    case NodeType::POW_FN:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = pt_power(a, b); return true;
    case NodeType::ABS:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = std::fabs(a); return true;
    case NodeType::SQRT:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = std::sqrt(a); return true;
    case NodeType::EXP:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = pt_exp(a, ps_mode); return true;
    case NodeType::LOG:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = std::log(a); return true;
    case NodeType::LOG10:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = std::log10(a); return true;
    case NodeType::MIN:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = std::min(a, b); return true;
    case NodeType::MAX:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->right.get(), b, ps_mode)) return false;
        out = std::max(a, b); return true;
    case NodeType::SGN:
        if (!try_fold_constant(node->left.get(), a, ps_mode)) return false;
        out = (a > 0.0) ? 1.0 : (a < 0.0 ? -1.0 : 0.0); return true;
    case NodeType::LIMIT:
        if (!try_fold_constant(node->left.get(), a, ps_mode) ||
            !try_fold_constant(node->mid.get(), b, ps_mode) ||
            !try_fold_constant(node->right.get(), c, ps_mode)) return false;
        out = limit_value(a, b, c); return true;
    default:
        return false;  // VARIABLE / stateful / unsupported — not a constant
    }
}

}  // namespace

// ===========================================================================
// ExpressionParser
// ===========================================================================

ExpressionParser::ExpressionParser(const std::string& expr,
                                   std::vector<VarRef>& var_refs,
                                   bool ps_mode)
    : expr_(expr), var_refs_(var_refs), ps_mode_(ps_mode)
{
    // PSpice uses curly braces as expression delimiters interchangeably
    // with parentheses (e.g. LIMIT{x,0,1}, PWR({param},2)).
    std::replace(expr_.begin(), expr_.end(), '{', '(');
    std::replace(expr_.begin(), expr_.end(), '}', ')');
    // Build initial var_map from any pre-existing var_refs
    for (size_t i = 0; i < var_refs_.size(); ++i) {
        var_map_[var_key(var_refs_[i])] = static_cast<int>(i);
    }
}

void ExpressionParser::skip_ws() {
    while (pos_ < expr_.size() &&
           std::isspace(static_cast<unsigned char>(expr_[pos_])))
        ++pos_;
}

char ExpressionParser::peek() {
    skip_ws();
    return pos_ < expr_.size() ? expr_[pos_] : '\0';
}

char ExpressionParser::advance() {
    skip_ws();
    return pos_ < expr_.size() ? expr_[pos_++] : '\0';
}

bool ExpressionParser::match(char c) {
    if (peek() == c) { ++pos_; return true; }
    return false;
}

bool ExpressionParser::match(const std::string& s) {
    skip_ws();
    if (pos_ + s.size() <= expr_.size()) {
        for (size_t i = 0; i < s.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(expr_[pos_ + i])) !=
                std::tolower(static_cast<unsigned char>(s[i])))
                return false;
        }
        pos_ += s.size();
        return true;
    }
    return false;
}

std::string ExpressionParser::var_key(const VarRef& ref) {
    std::string k;
    switch (ref.kind) {
    case VarKind::NODE_VOLTAGE:
        k = "V(" + ref.name1 + ")";
        break;
    case VarKind::DIFF_VOLTAGE:
        k = "V(" + ref.name1 + "," + ref.name2 + ")";
        break;
    case VarKind::BRANCH_CURRENT:
        k = "I(" + ref.name1 + ")";
        break;
    }
    // Lowercase for case-insensitive matching
    std::transform(k.begin(), k.end(), k.begin(), ::tolower);
    return k;
}

int ExpressionParser::get_or_add_var(const VarRef& ref) {
    std::string k = var_key(ref);
    auto it = var_map_.find(k);
    if (it != var_map_.end()) return it->second;
    int idx = static_cast<int>(var_refs_.size());
    var_refs_.push_back(ref);
    var_map_[k] = idx;
    return idx;
}

std::unique_ptr<ASTNode> ExpressionParser::parse() {
    skip_ws();
    auto root = parse_ternary();
    skip_ws();
    if (pos_ < expr_.size()) {
        throw ParseError("ASRC expression: unexpected character '" +
                         std::string(1, expr_[pos_]) + "' at position " +
                         std::to_string(pos_));
    }
    return root;
}

// exp '?' exp ':' exp, as in ngspice 47 spicelib/parser/inpptree-parser.y:
// '?' ':' are %right and bind below TOK_OR, so the condition is a full
// logical_or expression and a ? b : c ? d : e is a ? b : (c ? d : e).  The
// middle operand sits between '?' and ':', so it is any expression.  47
// builds ternary_fcn(cond, a, b) (PT_TERN), which neospice represents as
// IF_FN: cond != 0 selects a, and the derivative is that of the selected
// branch (inpptree.c PTdifferentiate, ifeval.c PTeval).
std::unique_ptr<ASTNode> ExpressionParser::parse_ternary() {
    auto cond = parse_logical_or();
    skip_ws();
    if (pos_ >= expr_.size() || expr_[pos_] != '?') return cond;
    ++pos_;
    auto then_node = parse_ternary();
    skip_ws();
    if (pos_ >= expr_.size() || expr_[pos_] != ':')
        throw ParseError("ASRC expression: expected ':' after '?' at position " +
                         std::to_string(pos_));
    ++pos_;
    auto else_node = parse_ternary();
    auto node = std::make_unique<ASTNode>();
    node->type = NodeType::IF_FN;
    node->left = std::move(cond);
    node->mid = std::move(then_node);
    node->right = std::move(else_node);
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_logical_or() {
    auto node = parse_logical_xor();
    while (pos_ < expr_.size()) {
        skip_ws();
        if (pos_ >= expr_.size()) break;
        if (expr_[pos_] == '|') {
            ++pos_;
            auto rhs = parse_logical_xor();
            auto op = std::make_unique<ASTNode>();
            op->type = NodeType::LOGICAL_OR;
            op->left = std::move(node);
            op->right = std::move(rhs);
            node = std::move(op);
        } else {
            break;
        }
    }
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_logical_xor() {
    auto node = parse_logical_and();
    while (pos_ < expr_.size()) {
        skip_ws();
        if (pos_ >= expr_.size()) break;
        // '^' at this level is logical XOR. Note: '^' is also handled in
        // parse_power() (higher precedence), so in practice 'a^b' parses as
        // power.  XOR only fires when '^' appears between two already-reduced
        // relational/equality subexpressions that don't go through parse_power
        // again (rare in practice — users typically write '**' for power when
        // mixing with logical ops).
        if (expr_[pos_] == '^') {
            ++pos_;
            auto rhs = parse_logical_and();
            auto op = std::make_unique<ASTNode>();
            op->type = NodeType::LOGICAL_XOR;
            op->left = std::move(node);
            op->right = std::move(rhs);
            node = std::move(op);
        } else {
            break;
        }
    }
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_logical_and() {
    auto node = parse_equality();
    while (pos_ < expr_.size()) {
        skip_ws();
        if (pos_ >= expr_.size()) break;
        if (expr_[pos_] == '&') {
            ++pos_;
            auto rhs = parse_equality();
            auto op = std::make_unique<ASTNode>();
            op->type = NodeType::LOGICAL_AND;
            op->left = std::move(node);
            op->right = std::move(rhs);
            node = std::move(op);
        } else {
            break;
        }
    }
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_equality() {
    auto node = parse_relational();
    while (pos_ < expr_.size()) {
        skip_ws();
        if (pos_ >= expr_.size()) break;
        NodeType nt;
        int advance = 0;
        if (pos_ + 1 < expr_.size() && expr_[pos_] == '=' && expr_[pos_+1] == '=') {
            nt = NodeType::EQ; advance = 2;
        } else if (pos_ + 1 < expr_.size() && expr_[pos_] == '!' && expr_[pos_+1] == '=') {
            nt = NodeType::NE; advance = 2;
        } else {
            break;
        }
        pos_ += advance;
        auto rhs = parse_relational();
        auto op = std::make_unique<ASTNode>();
        op->type = nt;
        op->left = std::move(node);
        op->right = std::move(rhs);
        node = std::move(op);
    }
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_relational() {
    auto node = parse_additive();
    while (pos_ < expr_.size()) {
        skip_ws();
        if (pos_ >= expr_.size()) break;
        NodeType nt;
        int advance = 0;
        if (pos_ + 1 < expr_.size() && expr_[pos_] == '>' && expr_[pos_+1] == '=') {
            nt = NodeType::GE; advance = 2;
        } else if (pos_ + 1 < expr_.size() && expr_[pos_] == '<' && expr_[pos_+1] == '=') {
            nt = NodeType::LE; advance = 2;
        } else if (expr_[pos_] == '>') {
            nt = NodeType::GT; advance = 1;
        } else if (expr_[pos_] == '<') {
            nt = NodeType::LT; advance = 1;
        } else {
            break;
        }
        pos_ += advance;
        auto rhs = parse_additive();
        auto op = std::make_unique<ASTNode>();
        op->type = nt;
        op->left = std::move(node);
        op->right = std::move(rhs);
        node = std::move(op);
    }
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_additive() {
    auto left = parse_multiplicative();
    while (true) {
        char c = peek();
        if (c == '+') {
            ++pos_;
            auto right = parse_multiplicative();
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::ADD;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        } else if (c == '-') {
            ++pos_;
            auto right = parse_multiplicative();
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::SUB;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        } else {
            break;
        }
    }
    return left;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_multiplicative() {
    auto left = parse_power();
    while (true) {
        char c = peek();
        if (c == '*') {
            // Check for ** (power)
            if (pos_ + 1 < expr_.size() && expr_[pos_ + 1] == '*') break;
            ++pos_;
            auto right = parse_power();
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::MUL;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        } else if (c == '/') {
            ++pos_;
            auto right = parse_power();
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::DIV;
            node->left = std::move(left);
            node->right = std::move(right);
            left = std::move(node);
        } else {
            break;
        }
    }
    return left;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_power() {
    auto base = parse_unary();
    skip_ws();
    if (pos_ + 1 < expr_.size() && expr_[pos_] == '*' && expr_[pos_ + 1] == '*') {
        pos_ += 2;
        auto exp = parse_power();  // right-associative
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::POW;
        node->left = std::move(base);
        node->right = std::move(exp);
        return node;
    }
    // Also support ^ for power
    if (peek() == '^') {
        ++pos_;
        auto exp = parse_power();  // right-associative
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::POW;
        node->left = std::move(base);
        node->right = std::move(exp);
        return node;
    }
    return base;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_unary() {
    char c = peek();
    if (c == '+') { ++pos_; return parse_unary(); }
    if (c == '-') {
        ++pos_;
        auto operand = parse_unary();
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::NEGATE;
        node->left = std::move(operand);
        return node;
    }
    if (c == '~') {
        ++pos_;
        auto operand = parse_unary();
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::LOGICAL_NOT;
        node->left = std::move(operand);
        return node;
    }
    if (c == '!') {
        // '!' alone is logical NOT, but '!=' is not-equal — check next char
        skip_ws();
        if (pos_ + 1 < expr_.size() && expr_[pos_ + 1] == '=') {
            // This is '!=', not unary NOT — let parse_equality handle it
            return parse_primary();
        }
        ++pos_;
        auto operand = parse_unary();
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::LOGICAL_NOT;
        node->left = std::move(operand);
        return node;
    }
    return parse_primary();
}

std::unique_ptr<ASTNode> ExpressionParser::parse_primary() {
    skip_ws();
    if (pos_ >= expr_.size())
        throw ParseError("ASRC expression: unexpected end of expression");

    char c = expr_[pos_];

    // Parenthesized sub-expression
    if (c == '(') {
        ++pos_;
        auto inner = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing closing parenthesis");
        ++pos_;
        return inner;
    }

    // Number
    if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
        return parse_number();
    }

    // Identifier: V(), I(), function name, or named constant
    if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
        size_t start = pos_;
        while (pos_ < expr_.size() &&
               (std::isalnum(static_cast<unsigned char>(expr_[pos_])) ||
                expr_[pos_] == '_'))
            ++pos_;
        std::string name = expr_.substr(start, pos_ - start);
        std::string lname = name;
        std::transform(lname.begin(), lname.end(), lname.begin(), ::tolower);

        // V(node) or V(n1,n2) reference
        if (lname == "v") {
            return parse_voltage_ref();
        }
        // I(Vname) reference
        if (lname == "i") {
            return parse_current_ref();
        }

        // Named constants
        if (lname == "pi") {
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::CONSTANT;
            node->value = M_PI;
            return node;
        }
        if (lname == "e") {
            // Only treat as constant if NOT followed by '(' (function call)
            skip_ws();
            if (pos_ >= expr_.size() || expr_[pos_] != '(') {
                auto node = std::make_unique<ASTNode>();
                node->type = NodeType::CONSTANT;
                node->value = M_E;
                return node;
            }
            // Fall through to function parsing below
        }

        // TIME or time (simulation time variable) - treated as constant during
        // each evaluate call. We model it as variable index for now.
        if (lname == "time") {
            VarRef ref;
            ref.kind = VarKind::NODE_VOLTAGE;
            ref.name1 = "__time__";
            int idx = get_or_add_var(ref);
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::VARIABLE;
            node->var_idx = idx;
            return node;
        }

        // TEMPER / TEMP (simulation temperature in Celsius) - same sentinel
        // pattern as TIME. ngspice (inpcom.c) wraps a bare `temp` for numparam
        // so it resolves to the circuit temperature in degC, identical to
        // `temper`; vendor VALUE expressions (e.g. {DC+POL*DRIFT*(TEMP-27)})
        // rely on this. A user `.param temp=...` is resolved earlier on the
        // param path, so this alias only fires for the built-in temperature.
        if (lname == "temper" || lname == "temp") {
            VarRef ref;
            ref.kind = VarKind::NODE_VOLTAGE;
            ref.name1 = "__temper__";
            int idx = get_or_add_var(ref);
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::VARIABLE;
            node->var_idx = idx;
            return node;
        }

        // HERTZ (AC sweep frequency) - same sentinel pattern as TIME/TEMPER
        if (lname == "hertz") {
            VarRef ref;
            ref.kind = VarKind::NODE_VOLTAGE;
            ref.name1 = "__hertz__";
            int idx = get_or_add_var(ref);
            auto node = std::make_unique<ASTNode>();
            node->type = NodeType::VARIABLE;
            node->var_idx = idx;
            return node;
        }

        // Function call
        skip_ws();
        if (pos_ < expr_.size() && expr_[pos_] == '(') {
            ++pos_;  // consume '('
            return parse_function(lname);
        }

        // ngspice 47 inp_modify_exp (inpcom.c) wraps
        // every other identifier in braces for numparam, which fails the deck
        // with "Undefined parameter [name]" (xpressn.c fetchnumentry).
        throw ParseError("Undefined parameter [" + lname + "]");
    }

    throw ParseError("ASRC expression: unexpected character '" +
                     std::string(1, c) + "'");
}

std::unique_ptr<ASTNode> ExpressionParser::parse_voltage_ref() {
    skip_ws();
    if (pos_ >= expr_.size() || expr_[pos_] != '(')
        throw ParseError("ASRC expression: expected '(' after V");
    ++pos_;

    // Parse node name(s): V(node) or V(n1, n2)
    // Node names can contain alphanumeric, underscore, period, plus, minus
    // (PSpice models use names like V+_BUFFER, IN-BUFF)
    skip_ws();
    size_t start = pos_;
    while (pos_ < expr_.size() &&
           (std::isalnum(static_cast<unsigned char>(expr_[pos_])) ||
            expr_[pos_] == '_' || expr_[pos_] == '.' ||
            expr_[pos_] == '+' || expr_[pos_] == '-'))
        ++pos_;
    std::string node1 = expr_.substr(start, pos_ - start);
    if (node1.empty())
        throw ParseError("ASRC expression: empty node name in V()");

    // Lowercase for case-insensitive node matching
    std::transform(node1.begin(), node1.end(), node1.begin(), ::tolower);

    skip_ws();
    if (pos_ < expr_.size() && expr_[pos_] == ',') {
        // Differential: V(n1, n2)
        ++pos_;
        skip_ws();
        start = pos_;
        while (pos_ < expr_.size() &&
               (std::isalnum(static_cast<unsigned char>(expr_[pos_])) ||
                expr_[pos_] == '_' || expr_[pos_] == '.' ||
                expr_[pos_] == '+' || expr_[pos_] == '-'))
            ++pos_;
        std::string node2 = expr_.substr(start, pos_ - start);
        std::transform(node2.begin(), node2.end(), node2.begin(), ::tolower);

        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing ')' in V(n1,n2)");
        ++pos_;

        VarRef ref;
        ref.kind = VarKind::DIFF_VOLTAGE;
        ref.name1 = node1;
        ref.name2 = node2;
        int idx = get_or_add_var(ref);
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::VARIABLE;
        node->var_idx = idx;
        return node;
    }

    if (pos_ >= expr_.size() || expr_[pos_] != ')')
        throw ParseError("ASRC expression: missing ')' in V()");
    ++pos_;

    VarRef ref;
    ref.kind = VarKind::NODE_VOLTAGE;
    ref.name1 = node1;
    int idx = get_or_add_var(ref);
    auto node = std::make_unique<ASTNode>();
    node->type = NodeType::VARIABLE;
    node->var_idx = idx;
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_current_ref() {
    skip_ws();
    if (pos_ >= expr_.size() || expr_[pos_] != '(')
        throw ParseError("ASRC expression: expected '(' after I");
    ++pos_;

    skip_ws();
    size_t start = pos_;
    while (pos_ < expr_.size() &&
           (std::isalnum(static_cast<unsigned char>(expr_[pos_])) ||
            expr_[pos_] == '_' || expr_[pos_] == '.' ||
            expr_[pos_] == '+' || expr_[pos_] == '-'))
        ++pos_;
    std::string vsrc_name = expr_.substr(start, pos_ - start);
    if (vsrc_name.empty())
        throw ParseError("ASRC expression: empty source name in I()");

    // Lowercase
    std::transform(vsrc_name.begin(), vsrc_name.end(), vsrc_name.begin(), ::tolower);

    skip_ws();
    if (pos_ >= expr_.size() || expr_[pos_] != ')')
        throw ParseError("ASRC expression: missing ')' in I()");
    ++pos_;

    VarRef ref;
    ref.kind = VarKind::BRANCH_CURRENT;
    ref.name1 = vsrc_name;
    int idx = get_or_add_var(ref);
    auto node = std::make_unique<ASTNode>();
    node->type = NodeType::VARIABLE;
    node->var_idx = idx;
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_number() {
    size_t start = pos_;
    // Consume digits, decimal point, and exponent
    while (pos_ < expr_.size()) {
        char ch = expr_[pos_];
        if (std::isdigit(static_cast<unsigned char>(ch)) || ch == '.') {
            ++pos_;
        } else if ((ch == 'e' || ch == 'E') && pos_ > start) {
            ++pos_;
            // Optional sign after exponent
            if (pos_ < expr_.size() && (expr_[pos_] == '+' || expr_[pos_] == '-'))
                ++pos_;
        } else {
            break;
        }
    }

    // Consume an optional SPICE scale suffix (meg, mil, or t/g/k/m/u/n/p/f/a)
    // and then any trailing unit letters (V, A, s, F, H, Hz, Ohm, ...). We are
    // in a numeric token (it began with a digit or '.') and SPICE has no
    // implicit multiplication, so a trailing alpha run is always a scale suffix
    // and/or a unit: "800mV" -> 0.8, "5V" -> 5, "5meg" -> 5e6, "1.5s" -> 1.5.
    // The scale suffix is kept in the parsed substring; the unit letters are
    // discarded. ngspice 47 inp_modify_exp reads a B-source number with
    // INPevaluate, which knows mil (25.4e-6), so "2mil" is not 2m.
    size_t num_end = pos_;
    if (pos_ < expr_.size() && std::isalpha(static_cast<unsigned char>(expr_[pos_]))) {
        bool got_scale = false;
        if (pos_ + 3 <= expr_.size()) {
            std::string three = expr_.substr(pos_, 3);
            std::transform(three.begin(), three.end(), three.begin(), ::tolower);
            if (three == "meg" || three == "mil") { pos_ += 3; got_scale = true; }
        }
        if (!got_scale) {
            char ch = std::tolower(static_cast<unsigned char>(expr_[pos_]));
            if (ch == 't' || ch == 'g' || ch == 'k' || ch == 'm' ||
                ch == 'u' || ch == 'n' || ch == 'p' || ch == 'f' || ch == 'a') {
                ++pos_;
            }
        }
        num_end = pos_;  // numeric part (mantissa + scale) ends here
        // Discard any trailing unit letters.
        while (pos_ < expr_.size() &&
               std::isalpha(static_cast<unsigned char>(expr_[pos_])))
            ++pos_;
    }

    std::string numstr = expr_.substr(start, num_end - start);
    double val = parse_spice_number(numstr);

    auto node = std::make_unique<ASTNode>();
    node->type = NodeType::CONSTANT;
    node->value = val;
    return node;
}

std::unique_ptr<ASTNode> ExpressionParser::parse_function(const std::string& name) {
    // Parse argument list (already consumed '(')
    auto make_unary = [&](NodeType type) -> std::unique_ptr<ASTNode> {
        auto arg = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing ')' for function " + name);
        ++pos_;
        auto node = std::make_unique<ASTNode>();
        node->type = type;
        node->left = std::move(arg);
        return node;
    };

    auto make_binary = [&](NodeType type) -> std::unique_ptr<ASTNode> {
        auto arg1 = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ',')
            throw ParseError("ASRC expression: expected ',' in function " + name);
        ++pos_;
        auto arg2 = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing ')' for function " + name);
        ++pos_;
        auto node = std::make_unique<ASTNode>();
        node->type = type;
        node->left = std::move(arg1);
        node->right = std::move(arg2);
        return node;
    };

    auto make_ternary = [&](NodeType type) -> std::unique_ptr<ASTNode> {
        auto arg1 = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ',')
            throw ParseError("ASRC expression: expected ',' in function " + name);
        ++pos_;
        auto arg2 = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ',')
            throw ParseError("ASRC expression: expected second ',' in function " + name);
        ++pos_;
        auto arg3 = parse_ternary();
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing ')' for function " + name);
        ++pos_;
        auto node = std::make_unique<ASTNode>();
        node->type = type;
        node->left = std::move(arg1);
        node->mid = std::move(arg2);
        node->right = std::move(arg3);
        return node;
    };

    // Unary functions
    if (name == "sin")   return make_unary(NodeType::SIN);
    if (name == "cos")   return make_unary(NodeType::COS);
    if (name == "tan")   return make_unary(NodeType::TAN);
    if (name == "asin")  return make_unary(NodeType::ASIN);
    if (name == "acos")  return make_unary(NodeType::ACOS);
    if (name == "atan")  return make_unary(NodeType::ATAN);
    if (name == "exp")   return make_unary(NodeType::EXP);
    if (name == "log" || name == "ln")
                         return make_unary(NodeType::LOG);
    if (name == "log10") return make_unary(NodeType::LOG10);
    if (name == "sqrt")  return make_unary(NodeType::SQRT);
    if (name == "abs")   return make_unary(NodeType::ABS);
    if (name == "sinh")  return make_unary(NodeType::SINH);
    if (name == "cosh")  return make_unary(NodeType::COSH);
    if (name == "tanh")  return make_unary(NodeType::TANH);
    if (name == "acosh") return make_unary(NodeType::ACOSH);
    if (name == "asinh") return make_unary(NodeType::ASINH);
    if (name == "atanh") return make_unary(NodeType::ATANH);
    if (name == "sgn")   return make_unary(NodeType::SGN);
    if (name == "u" || name == "ustep" || name == "stp")
                         return make_unary(NodeType::USTEP);
    if (name == "uramp") return make_unary(NodeType::URAMP);
    if (name == "ceil")  return make_unary(NodeType::CEIL);
    if (name == "floor") return make_unary(NodeType::FLOOR);
    if (name == "nint")  return make_unary(NodeType::NINT);
    if (name == "db")    return make_unary(NodeType::DB);
    if (name == "ddt")   return make_unary(NodeType::DDT);

    // IDT(expr [, ic [, assert]]) — time integral with optional initial condition
    if (name == "idt") {
        auto arg = parse_ternary();
        double ic = 0.0;
        skip_ws();
        if (pos_ < expr_.size() && expr_[pos_] == ',') {
            ++pos_;
            auto ic_node = parse_ternary();
            if (ic_node->type != NodeType::CONSTANT)
                throw ParseError("ASRC expression: IDT initial condition must be constant");
            ic = ic_node->value;
            // Skip optional third argument (assert value, ignored per ngspice)
            skip_ws();
            if (pos_ < expr_.size() && expr_[pos_] == ',') {
                ++pos_;
                parse_ternary(); // parse and discard
            }
        }
        skip_ws();
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: missing ')' for IDT");
        ++pos_;
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::IDT;
        node->left = std::move(arg);
        node->value = ic;  // store IC in value field
        return node;
    }

    // Binary functions
    if (name == "atan2") return make_binary(NodeType::ATAN2);
    if (name == "pow")   return make_binary(NodeType::POW_FN);
    // ngspice 47 pspice_compat() (frontend/inpcompat.c) defines
    // `.func pwr(x, a) { pow(x, a) }` under newcompat.ps, so the call is
    // evaluated by PTpower. Outside ps mode pwr is the signed PTpwr builtin.
    if (name == "pwr")
        return make_binary(ps_mode_ ? NodeType::POW_FN : NodeType::PWR);
    if (name == "pwrs")  return make_binary(NodeType::PWRS);
    if (name == "min")   return make_binary(NodeType::MIN);
    if (name == "max")   return make_binary(NodeType::MAX);

    // Ternary functions
    if (name == "if" || name == "ternary_fcn")
                         return make_ternary(NodeType::IF_FN);
    if (name == "limit") return make_ternary(NodeType::LIMIT);

    if (name == "pwl" || name == "table") {
        auto x_arg = parse_ternary();
        std::vector<std::pair<double,double>> points;
        while (true) {
            skip_ws();
            if (pos_ < expr_.size() && expr_[pos_] == ')') break;
            if (!match(','))
                throw ParseError("ASRC expression: PWL: expected ','");
            auto x_node = parse_ternary();
            double x_val = 0.0;
            if (!try_fold_constant(x_node.get(), x_val, ps_mode_))
                throw ParseError("ASRC expression: PWL breakpoint x must be constant");
            skip_ws();
            if (!match(','))
                throw ParseError("ASRC expression: PWL: expected ',' between x,y pair");
            auto y_node = parse_ternary();
            double y_val = 0.0;
            if (!try_fold_constant(y_node.get(), y_val, ps_mode_))
                throw ParseError("ASRC expression: PWL breakpoint y must be constant");
            points.emplace_back(x_val, y_val);
        }
        if (pos_ >= expr_.size() || expr_[pos_] != ')')
            throw ParseError("ASRC expression: PWL: missing ')'");
        ++pos_;
        auto node = std::make_unique<ASTNode>();
        node->type = NodeType::PWL;
        node->left = std::move(x_arg);
        node->pwl_points = std::move(points);
        return node;
    }

    throw ParseError("ASRC expression: unknown function '" + name + "'");
}

// ===========================================================================
// CompiledExpression — compile + evaluate
// ===========================================================================

CompiledExpression CompiledExpression::compile(const std::string& expr,
                                               bool ps_mode) {
    CompiledExpression result;
    result.source_ = expr;
    result.ps_mode_ = ps_mode;

    // Strip optional surrounding braces
    std::string e = expr;
    // Trim whitespace
    while (!e.empty() && std::isspace(static_cast<unsigned char>(e.front()))) e.erase(0, 1);
    while (!e.empty() && std::isspace(static_cast<unsigned char>(e.back()))) e.pop_back();
    // Only when the first '{' is closed by the last '}': "{a}*v(x)/{b}" is
    // two brace groups, not one.
    if (e.size() >= 2 && e.front() == '{' && e.back() == '}') {
        int depth = 0;
        size_t close = std::string::npos;
        for (size_t k = 0; k < e.size(); ++k) {
            if (e[k] == '{') ++depth;
            else if (e[k] == '}' && --depth == 0) { close = k; break; }
        }
        if (close == e.size() - 1) e = e.substr(1, e.size() - 2);
    }

    ExpressionParser parser(e, result.var_refs_, ps_mode);
    result.root_ = parser.parse();
    return result;
}

double CompiledExpression::evaluate(const std::vector<double>& var_values,
                                    std::vector<double>& derivs) const {
    assert(static_cast<int>(var_values.size()) >= num_vars());
    idt_eval_idx_ = 0;  // reset IDT node counter for this evaluation
    auto dn = eval_node(root_.get(), var_values, num_vars(), true);
    derivs = std::move(dn.grad);
    return dn.val;
}

double CompiledExpression::evaluate(const std::vector<double>& var_values) const {
    assert(static_cast<int>(var_values.size()) >= num_vars());
    idt_eval_idx_ = 0;  // reset IDT node counter for this evaluation
    auto dn = eval_node(root_.get(), var_values, num_vars(), false);
    return dn.val;
}

// ---------------------------------------------------------------------------
// Forward-mode automatic differentiation via dual numbers
// ---------------------------------------------------------------------------

CompiledExpression::DualNumber
CompiledExpression::eval_node(const ASTNode* node,
                              const std::vector<double>& var_values,
                              int nv, bool need_grad) const {
    DualNumber result;
    if (need_grad) result.grad.assign(nv, 0.0);

    if (!node) {
        result.val = 0.0;
        return result;
    }

    switch (node->type) {

    case NodeType::CONSTANT:
        result.val = node->value;
        return result;

    case NodeType::VARIABLE: {
        int idx = node->var_idx;
        result.val = var_values[idx];
        if (need_grad) result.grad[idx] = 1.0;
        return result;
    }

    case NodeType::NEGATE: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = -a.val;
        if (need_grad) {
            for (int i = 0; i < nv; ++i) result.grad[i] = -a.grad[i];
        }
        return result;
    }

    case NodeType::ADD: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        result.val = a.val + b.val;
        if (need_grad) {
            for (int i = 0; i < nv; ++i) result.grad[i] = a.grad[i] + b.grad[i];
        }
        return result;
    }

    case NodeType::SUB: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        result.val = a.val - b.val;
        if (need_grad) {
            for (int i = 0; i < nv; ++i) result.grad[i] = a.grad[i] - b.grad[i];
        }
        return result;
    }

    case NodeType::MUL: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        result.val = a.val * b.val;
        if (need_grad) {
            // d(ab)/dx = a'b + ab'
            for (int i = 0; i < nv; ++i)
                result.grad[i] = a.grad[i] * b.val + a.val * b.grad[i];
        }
        return result;
    }

    case NodeType::DIV: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        // ngspice PTdivide adds PTfudge_factor (gmin*1e-20) to every
        // denominator.  Its derivative is a separately differentiated parse
        // tree, (a'b-b'a)/(b^2), whose division is fudged again; it is not the
        // mathematical derivative of the adjusted value.  Reproduce that
        // deliberately, especially the zero derivative of x/abs(x) at x=0.
        const double fudge = current_gmin_ * 1e-20;
        const double value_denom = b.val >= 0.0
            ? b.val + fudge : b.val - fudge;
        result.val = value_denom != 0.0
            ? a.val / value_denom : std::numeric_limits<double>::max();
        if (need_grad) {
            const double derivative_denom = b.val * b.val + fudge;
            for (int i = 0; i < nv; ++i)
                if (node->left->type == NodeType::VARIABLE &&
                    node->left->var_idx == i) {
                    double folded_denom = 0.0;
                    if (try_fold_constant(node->right.get(), folded_denom, ps_mode_)) {
                        // ngspice constructs and compresses a separate
                        // symbolic derivative tree.  For x/constant, dx/dx
                        // is fully constant-folded while PTfudge_factor is
                        // still zero, yielding exactly 1/constant rather than
                        // constant/(constant^2 + runtime_fudge).
                        result.grad[i] = 1.0 / folded_denom;
                        continue;
                    }
                    result.grad[i] = derivative_denom != 0.0
                        ? (a.grad[i] * b.val - a.val * b.grad[i])
                            / derivative_denom
                        : 0.0;
                } else {
                    result.grad[i] = derivative_denom != 0.0
                        ? (a.grad[i] * b.val - a.val * b.grad[i])
                            / derivative_denom
                        : 0.0;
                }
        }
        return result;
    }

    case NodeType::POW:
    case NodeType::POW_FN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        // ngspice 47: ^ and ** are PT_POWER evaluated by PTpowerH, pow() is
        // PTF_POW evaluated by PTpower (spicelib/parser/ptfuncs.c). Neither
        // takes the absolute value of a negative base.
        result.val = node->type == NodeType::POW ? pt_power_h(a.val, b.val)
                                                 : pt_power(a.val, b.val);
        if (need_grad) {
            // The derivative is a separate tree built by PTdifferentiate
            // (inpptree.c PT_POWER and PTF_POW). Its form depends on which
            // operand is a PT_CONSTANT parse node, and it evaluates the
            // derivative's pow() with PTpower whatever the operator was.
            const ASTNode* base = node->left.get();
            const ASTNode* expo = node->right.get();
            const double fudge = current_gmin_ * 1e-20;  // PTfudge_factor
            if (expo->type == NodeType::CONSTANT) {
                // b * pwr(a, b-1) * D(a). The pwr is PTpwr, which nudges a
                // zero base by PTfudge_factor for a negative exponent. That
                // keeps d(da**0.5) finite at the all-zero DC start (Infineon
                // OptiMOS3 J(...)). ngspice 47 applies the nudge under
                // newcompat.ps only; neospice applies it in every mode.
                const double e = expo->value - 1.0;
                double base_v = a.val;
                if (base_v == 0.0 && e < 0.0) base_v += fudge;
                const double pwr = base_v < 0.0 ? -std::pow(-base_v, e)
                                                : std::pow(base_v, e);
                const double coeff = expo->value * pwr;
                for (int i = 0; i < nv; ++i)
                    result.grad[i] = a.grad[i] == 0.0 ? 0.0
                                                      : coeff * a.grad[i];
            } else {
                // pow(a,b) * (b * D(a)/a + D(b) * log(abs(a))), with the
                // first term absent when a is a PT_CONSTANT. The division is
                // PTdivide (fudged denominator) and the log is PTlog.
                const double p = pt_power(a.val, b.val);
                const double abs_a = std::fabs(a.val);
                const double lg = abs_a == 0.0 ? -1e99 : std::log(abs_a);
                const double denom = a.val >= 0.0 ? a.val + fudge
                                                  : a.val - fudge;
                const bool const_base = base->type == NodeType::CONSTANT;
                for (int i = 0; i < nv; ++i) {
                    const bool da = !const_base && a.grad[i] != 0.0;
                    const bool db = b.grad[i] != 0.0;
                    if (!da && !db) { result.grad[i] = 0.0; continue; }
                    double sum = 0.0;
                    if (da)
                        sum += b.val * (denom != 0.0 ? a.grad[i] / denom
                                                     : HUGE_VAL);
                    if (db)
                        sum += b.grad[i] * lg;
                    result.grad[i] = p * sum;
                }
            }
        }
        return result;
    }

    // --- Unary functions ---

    case NodeType::SIN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::sin(a.val);
        if (need_grad) {
            double d = std::cos(a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::COS: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::cos(a.val);
        if (need_grad) {
            double d = -std::sin(a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::TAN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::tan(a.val);
        if (need_grad) {
            double c = std::cos(a.val);
            double d = 1.0 / (c * c);  // sec^2
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ASIN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::asin(a.val);
        if (need_grad) {
            double d = 1.0 / std::sqrt(1.0 - a.val * a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ACOS: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::acos(a.val);
        if (need_grad) {
            double d = -1.0 / std::sqrt(1.0 - a.val * a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ATAN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::atan(a.val);
        if (need_grad) {
            double d = 1.0 / (1.0 + a.val * a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::EXP: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = pt_exp(a.val, ps_mode_);
        if (need_grad) {
            // ngspice 47 PTdifferentiate PTF_EXP (inpptree.c): under
            // newcompat.ps the derivative is
            //   ternary_fcn(gt0(u - EXPARGMAX), EXPMAX, exp(u)),
            // otherwise exp(u); each exp is PTexp.
            const double d = (ps_mode_ && a.val - kExpArgMax > 0.0)
                ? kExpMax : pt_exp(a.val, ps_mode_);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::LOG: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        double safe_arg = std::max(std::abs(a.val), 1e-300);
        result.val = std::log(safe_arg);
        if (need_grad) {
            double d = 1.0 / safe_arg;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::LOG10: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        double safe_arg = std::max(std::abs(a.val), 1e-300);
        result.val = std::log10(safe_arg);
        if (need_grad) {
            // ngspice 47 PTdifferentiate PTF_LOG10 (inpptree.c) builds
            // M_LOG10E / u, evaluated by PTdivide with its fudged
            // denominator, times D(u). 1 / (u * ln 10) can differ from it
            // in the last bit.
            const double fudge = current_gmin_ * 1e-20;  // PTfudge_factor
            const double denom = a.val >= 0.0 ? a.val + fudge : a.val - fudge;
            const double d = denom != 0.0 ? kLog10E / denom : HUGE_VAL;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::SQRT: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::sqrt(std::abs(a.val));
        if (need_grad) {
            double d = (result.val > 0.0) ? 0.5 / result.val : 0.0;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ABS: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::abs(a.val);
        if (need_grad) {
            // Subgradient: sign(a); 0 at a=0
            double d = (a.val > 0.0) ? 1.0 : (a.val < 0.0) ? -1.0 : 0.0;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::SINH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::sinh(a.val);
        if (need_grad) {
            double d = std::cosh(a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::COSH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::cosh(a.val);
        if (need_grad) {
            double d = std::sinh(a.val);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::TANH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::tanh(a.val);
        if (need_grad) {
            double d = 1.0 - result.val * result.val;  // sech^2
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ACOSH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        double safe_arg = std::max(1.0, a.val);
        result.val = std::acosh(safe_arg);
        if (need_grad) {
            double denom = std::sqrt(a.val * a.val - 1.0);
            double d = (denom > 1e-300) ? 1.0 / denom : 0.0;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ASINH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::asinh(a.val);
        if (need_grad) {
            double d = 1.0 / std::sqrt(a.val * a.val + 1.0);
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::ATANH: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        double clamped = std::max(-0.9999, std::min(0.9999, a.val));
        result.val = std::atanh(clamped);
        if (need_grad) {
            double denom = 1.0 - a.val * a.val;
            double d = (std::abs(denom) > 1e-300) ? 1.0 / denom : 0.0;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::SGN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = (a.val > 0.0) ? 1.0 : ((a.val < 0.0) ? -1.0 : 0.0);
        // Derivative is 0 (piecewise constant)
        return result;
    }

    case NodeType::USTEP: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = (a.val >= 0.0) ? 1.0 : 0.0;
        // Derivative is 0 (piecewise constant)
        return result;
    }

    case NodeType::URAMP: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::max(0.0, a.val);
        if (need_grad) {
            double d = (a.val > 0.0) ? 1.0 : 0.0;
            for (int i = 0; i < nv; ++i) result.grad[i] = d * a.grad[i];
        }
        return result;
    }

    case NodeType::CEIL: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::ceil(a.val);
        // Derivative is 0 (piecewise constant)
        return result;
    }

    case NodeType::FLOOR: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::floor(a.val);
        // Derivative is 0 (piecewise constant)
        return result;
    }

    case NodeType::NINT: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        result.val = std::round(a.val);
        // Derivative is 0 (piecewise constant)
        return result;
    }

    case NodeType::DB: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        double abs_a = std::abs(a.val);
        double safe_a = std::max(abs_a, 1e-300);
        result.val = 20.0 * std::log10(safe_a);
        if (need_grad) {
            // d(20*log10(|x|))/dx = 20 / (x * ln(10))
            double denom = a.val * std::log(10.0);
            double df = (std::abs(denom) > 1e-300) ? 20.0 / denom : 0.0;
            for (int i = 0; i < nv; ++i)
                result.grad[i] = df * a.grad[i];
        }
        return result;
    }

    // --- Binary functions ---

    case NodeType::ATAN2: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        result.val = std::atan2(a.val, b.val);
        if (need_grad) {
            double r2 = a.val * a.val + b.val * b.val;
            double da = b.val / r2;
            double db = -a.val / r2;
            for (int i = 0; i < nv; ++i)
                result.grad[i] = da * a.grad[i] + db * b.grad[i];
        }
        return result;
    }

    case NodeType::MIN: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        // ngspice differentiates min(a,b) as (a-b < 0) ? a' : b'.
        // Equality therefore selects the second operand, which is important
        // at all-zero Newton starts in behavioral macromodels.
        if (a.val < b.val) {
            result.val = a.val;
            if (need_grad) result.grad = std::move(a.grad);
        } else {
            result.val = b.val;
            if (need_grad) result.grad = std::move(b.grad);
        }
        return result;
    }

    case NodeType::MAX: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        // ngspice uses (a-b > 0) ? a' : b'; equality selects b.
        if (a.val > b.val) {
            result.val = a.val;
            if (need_grad) result.grad = std::move(a.grad);
        } else {
            result.val = b.val;
            if (need_grad) result.grad = std::move(b.grad);
        }
        return result;
    }

    case NodeType::PWR: {
        // pwr(x,y) = sgn(x) * |x|^y
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        double abs_x = std::abs(a.val);
        double raw = std::pow(abs_x, b.val);
        result.val = std::copysign(raw, a.val);
        if (need_grad) {
            // d/dx[sgn(x)*|x|^y] = y * |x|^(y-1)   (sign-preserving)
            // ngspice's differentiated tree evaluates pwr(x,y-1), whose
            // PSpice zero/negative-exponent guard adds PTfudge_factor
            // (gmin*1e-20), not a simulator-tolerance-sized floor.
            const double derivative_base =
                (abs_x == 0.0 && b.val < 1.0) ? current_gmin_ * 1e-20 : abs_x;
            double da_coeff = b.val * std::pow(derivative_base, b.val - 1.0);
            if (!std::isfinite(da_coeff)) da_coeff = 0.0;
            // d/dy[sgn(x)*|x|^y] = sgn(x) * |x|^y * ln(|x|)
            double db_coeff = (abs_x > 0.0) ? raw * std::log(abs_x) : 0.0;
            double sign = (a.val >= 0.0) ? 1.0 : -1.0;
            for (int i = 0; i < nv; ++i)
                result.grad[i] = da_coeff * a.grad[i] + sign * db_coeff * b.grad[i];
        }
        return result;
    }

    case NodeType::PWRS: {
        // pwrs(x,y) = copysign(|x|^y, x)  — PSpice signed power
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        double abs_x = std::abs(a.val);
        double raw = std::pow(abs_x, b.val);
        result.val = std::copysign(raw, a.val);
        if (need_grad) {
            const double derivative_base =
                (abs_x == 0.0 && b.val < 1.0) ? current_gmin_ * 1e-20 : abs_x;
            double da_coeff = b.val * std::pow(derivative_base, b.val - 1.0);
            if (!std::isfinite(da_coeff)) da_coeff = 0.0;
            double db_coeff = (abs_x > 0.0) ? raw * std::log(abs_x) : 0.0;
            double sign = (a.val >= 0.0) ? 1.0 : -1.0;
            for (int i = 0; i < nv; ++i)
                result.grad[i] = da_coeff * a.grad[i] + sign * db_coeff * b.grad[i];
        }
        return result;
    }

    // --- Ternary ---

    case NodeType::IF_FN: {
        auto cond = eval_node(node->left.get(), var_values, nv, false);
        if (cond.val != 0.0) {
            auto then_val = eval_node(node->mid.get(), var_values, nv, need_grad);
            result.val = then_val.val;
            if (need_grad) result.grad = std::move(then_val.grad);
        } else {
            auto else_val = eval_node(node->right.get(), var_values, nv, need_grad);
            result.val = else_val.val;
            if (need_grad) result.grad = std::move(else_val.grad);
        }
        return result;
    }

    case NodeType::LIMIT: {
        // ngspice 47 pspice_compat() (frontend/inpcompat.c) defines
        //   .func limit(x, a, b) { ternary_fcn(a > b, max(min(x, a), b),
        //                                      max(min(x, b), a)) }
        // so the bounds may come in either order and their gradients carry
        // through. The ternary differentiates its arms, and min/max take the
        // second operand's gradient on a tie (inpptree.c PT_TERN, PTF_MIN,
        // PTF_MAX), exactly as the MIN and MAX nodes here do.
        auto x = eval_node(node->left.get(), var_values, nv, need_grad);
        auto a = eval_node(node->mid.get(), var_values, nv, need_grad);
        auto b = eval_node(node->right.get(), var_values, nv, need_grad);
        auto dual_min = [](DualNumber& p, DualNumber& q) -> DualNumber& {
            return p.val < q.val ? p : q;
        };
        auto dual_max = [](DualNumber& p, DualNumber& q) -> DualNumber& {
            return p.val > q.val ? p : q;
        };
        DualNumber& chosen = (a.val - b.val > 0.0)
            ? dual_max(dual_min(x, a), b)
            : dual_max(dual_min(x, b), a);
        result.val = chosen.val;
        if (need_grad) result.grad = std::move(chosen.grad);
        return result;
    }

    case NodeType::PWL: {
        auto x = eval_node(node->left.get(), var_values, nv, need_grad);
        const auto& pts = node->pwl_points;
        if (pts.empty()) return result;

        double xv = x.val;
        double yv = 0.0;
        double dydx = 0.0;

        // ngspice PTpwl / PTpwl_derivative (ptfuncs.c): bisection selects a
        // segment; arguments outside the table extrapolate along the end
        // segment, and the derivative is that segment's slope.
        const int last = static_cast<int>(pts.size()) - 1;
        if (last == 0) {
            yv = pts[0].second;
        } else {
            int k0 = 0, k1 = last;
            if (pts[0].first < pts[1].first) {
                while (k1 - k0 > 1) {
                    int k = (k0 + k1) / 2;
                    if (pts[k].first > xv) k1 = k; else k0 = k;
                }
            } else {
                while (k1 - k0 > 1) {
                    int k = (k0 + k1) / 2;
                    if (pts[k].first < xv) k1 = k; else k0 = k;
                }
            }
            yv = pts[k0].second + (pts[k1].second - pts[k0].second) *
                 (xv - pts[k0].first) / (pts[k1].first - pts[k0].first);
            // PTpwl_derivative always bisects as if abscissae increase.
            k0 = 0; k1 = last;
            while (k1 - k0 > 1) {
                int k = (k0 + k1) / 2;
                if (pts[k].first > xv) k1 = k; else k0 = k;
            }
            dydx = (pts[k1].second - pts[k0].second) /
                   (pts[k1].first - pts[k0].first);
        }

        result.val = yv;
        if (need_grad) {
            result.grad.resize(nv, 0.0);
            for (int i = 0; i < nv; ++i)
                result.grad[i] = dydx * x.grad[i];
        }
        return result;
    }

    // --- Time-domain functions (stateful) ---

    case NodeType::DDT: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        if (current_time_ == 0.0 || !transient_) {
            result.val = 0.0;
            return result;
        }
        auto& history = ddt_history_[node];
        if (current_time_ > history.time) {
            // ngspice PTddt divides by the preceding time interval, and
            // retains the first argument seen at a new time across Newton
            // iterations and backward retries. Its parse-tree Jacobian is 0.
            if (history.samples > 1)
                history.derivative = (a.val - history.value) /
                                     (history.time - history.previous_time);
            history.previous_time = history.time;
            history.time = current_time_;
            history.value = a.val;
            ++history.samples;
        }
        result.val = history.derivative;
        return result;
    }

    // --- Relational operators (return 1.0/0.0, derivative is 0) ---

    case NodeType::GT: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val > b.val) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::GE: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val >= b.val) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::LT: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val < b.val) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::LE: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val <= b.val) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::EQ: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val == b.val) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::NE: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val != b.val) ? 1.0 : 0.0;
        return result;
    }

    // --- Logical operators (nonzero = true, derivative is 0) ---

    case NodeType::LOGICAL_AND: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val != 0.0 && b.val != 0.0) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::LOGICAL_OR: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        result.val = (a.val != 0.0 || b.val != 0.0) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::LOGICAL_XOR: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        auto b = eval_node(node->right.get(), var_values, nv, false);
        bool ab = a.val != 0.0;
        bool bb = b.val != 0.0;
        result.val = (ab != bb) ? 1.0 : 0.0;
        return result;
    }
    case NodeType::LOGICAL_NOT: {
        auto a = eval_node(node->left.get(), var_values, nv, false);
        result.val = (a.val == 0.0) ? 1.0 : 0.0;
        return result;
    }

    case NodeType::IDT: {
        auto a = eval_node(node->left.get(), var_values, nv, need_grad);

        // Each IDT node gets a unique index within an evaluation pass
        int idt_idx = idt_eval_idx_++;
        if (idt_idx >= static_cast<int>(idt_accumulators_.size())) {
            idt_accumulators_.resize(idt_idx + 1, 0.0);
            idt_prev_arg_values_.resize(idt_idx + 1, 0.0);
            idt_has_prev_arg_.resize(idt_idx + 1, false);
            idt_committed_.resize(idt_idx + 1, 0.0);
            idt_committed_prev_arg_.resize(idt_idx + 1, 0.0);
            idt_committed_has_prev_.resize(idt_idx + 1, false);
            idt_initialized_.resize(idt_idx + 1, false);
        }

        // Initialize with IC on first call
        if (!idt_initialized_[idt_idx]) {
            idt_accumulators_[idt_idx] = node->value;  // IC
            idt_committed_[idt_idx] = node->value;
            idt_initialized_[idt_idx] = true;
        }

        double dt = current_dt_;
        // Start from committed value (not tentative) — critical for Newton convergence
        double integral = idt_committed_[idt_idx];
        if (dt > 0.0 && idt_committed_has_prev_[idt_idx]) {
            integral += 0.5 * (a.val + idt_committed_prev_arg_[idt_idx]) * dt;
        }
        idt_accumulators_[idt_idx] = integral;

        result.val = integral;

        // Gradient: d(IDT(f))/dx_i = 0.5 * dt * (df/dx_i)
        if (need_grad && dt > 0.0 && idt_committed_has_prev_[idt_idx]) {
            for (int i = 0; i < nv; ++i)
                result.grad[i] = 0.5 * dt * a.grad[i];
        }

        // Store current argument for next step's trapezoidal rule (tentative)
        idt_prev_arg_values_[idt_idx] = a.val;
        idt_has_prev_arg_[idt_idx] = true;

        return result;
    }

    } // switch

    // Should not reach here
    result.val = 0.0;
    return result;
}

} // namespace asrc
} // namespace neospice
