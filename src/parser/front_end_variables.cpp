// Typed front-end variables (see front_end_variables.hpp).

#include "parser/front_end_variables.hpp"

#include <cctype>
#include <cmath>

namespace neospice {

namespace {

// get_decimal_number (numparse.c:175-235).
int get_decimal_number(const char** p_str, double* p_val) {
    double sign = 1.0; /* default sign multiplier if missing is 1.0 */
    const char* p_cur = *p_str;
    char ch_cur = *p_cur; /* 1st char */
    bool f_is_integer = true; /* assume integer */

    /* Test for a sign */
    if (ch_cur == '+') { /* Advance position in string. Sign unchanged */
        ch_cur = *++p_cur;
    } else if (ch_cur == '-') { /* Advance position in string. Sign = -1 */
        ch_cur = *++p_cur;
        sign = -1.0;
    }

    /* Ensure string either starts with a digit or a decimal point followed
     * by a digit */
    if ((!std::isdigit(static_cast<unsigned char>(ch_cur)) && ch_cur != '.') ||
        ((ch_cur == '.') && !std::isdigit(static_cast<unsigned char>(p_cur[1])))) {
        return -1;
    }

    double val = 0.0;
    for (;; p_cur++) {
        const unsigned int digit = static_cast<unsigned int>(*p_cur) - static_cast<unsigned int>('0');
        if (digit > 9) { /* not digit */
            break;
        }
        val = val * 10.0 + static_cast<double>(digit);
    }

    /* Handle fraction, if any */
    if (*p_cur == '.') {
        const char* p0 = ++p_cur; /* start of fraction */
        double numerator = 0.0;

        /* Not an integer expression (even if no fraction after the '.') */
        f_is_integer = false;

        /* Add the fractional part of the number */
        for (;; p_cur++) {
            const unsigned int digit =
                static_cast<unsigned int>(*p_cur) - static_cast<unsigned int>('0');
            if (digit > 9) { /* not digit */
                val += numerator * std::pow(10, static_cast<double>(p0 - p_cur));
                break;
            }
            numerator = numerator * 10.0 + static_cast<double>(digit);
        }
    }

    *p_val = sign * val;
    *p_str = p_cur;
    return static_cast<int>(f_is_integer);
}

}  // namespace

// numparse.c:40-160 with whole = FALSE and ft_strictnumparse = FALSE.
int set_value_numparse(const std::string& text, double& value) {
    double mant;
    double expo;
    const char* p_cur = text.c_str(); /* position in string */

    /* Parse the mantissa (or decimal number if no exponent) */
    if (get_decimal_number(&p_cur, &mant) < 0) {
        return -1;
    }

    /* Now look for the scale factor or the exponent (can't have both). */
    switch (*p_cur) {
    case 'e':
    case 'E':
        ++p_cur;
        if (get_decimal_number(&p_cur, &expo) < 0) {
            expo = 0.0;
            --p_cur; /* The "E" was not part of the number */
        }
        break;
    case 't':
    case 'T':
        expo = 12.0;
        ++p_cur;
        break;
    case 'g':
    case 'G':
        expo = 9.0;
        ++p_cur;
        break;
    case 'k':
    case 'K':
        expo = 3.0;
        ++p_cur;
        break;
    case 'u':
    case 'U':
        expo = -6.0;
        ++p_cur;
        break;
    case 'n':
    case 'N':
        expo = -9.0;
        ++p_cur;
        break;
    case 'p':
    case 'P':
        expo = -12.0;
        ++p_cur;
        break;
    case 'f':
    case 'F':
        expo = -15.0;
        ++p_cur;
        break;
    case 'a':
    case 'A':
        expo = -18.0;
        ++p_cur;
        break;
    case 'm':
    case 'M': {
        char ch_cur;
        /* Can be either m, mil, or meg. */
        if (((ch_cur = p_cur[1]) == 'e' || ch_cur == 'E') &&
            (((ch_cur = p_cur[2]) == 'g') || ch_cur == 'G')) {
            expo = 6.0;
            p_cur += 3;
        } else if (((ch_cur = p_cur[1]) == 'i' || ch_cur == 'I') &&
                   (((ch_cur = p_cur[2]) == 'l') || ch_cur == 'L')) {
            expo = -6.0;
            mant *= 25.4;
            p_cur += 3;
        } else { /* plain m for milli */
            expo = -3.0;
            ++p_cur;
        }
        break;
    }
    default:
        expo = 0.0;
    }

    const double val = mant * (expo == 0.0 ? 1.0 : std::pow(10.0, expo));
    value = val;
    /* Test if the number can be represented as an intger */
    return static_cast<double>(static_cast<int>(val)) == val;
}

// cp_setparse (variable.c:457-543) for one `name=value`: a value in double
// quotes is a string, otherwise ft_numparse decides. A value in parentheses
// is a list (variable.c:468-520): its words, split at white space outside
// double quotes, each typed the same way.
FrontEndVariable set_command_value(const std::string& value) {
    if (value.size() >= 2 && value.front() == '(' && value.back() == ')') {
        FrontEndVariable list;
        list.type = FrontEndVariable::Type::List;
        const std::string inner = value.substr(1, value.size() - 2);
        std::size_t i = 0;
        while (i < inner.size()) {
            while (i < inner.size() && std::isspace(static_cast<unsigned char>(inner[i]))) ++i;
            if (i >= inner.size()) break;
            std::string word;
            if (inner[i] == '"') {
                const std::size_t close = inner.find('"', i + 1);
                const std::size_t end = close == std::string::npos ? inner.size() : close + 1;
                word = inner.substr(i, end - i);
                i = end;
            } else {
                while (i < inner.size() && !std::isspace(static_cast<unsigned char>(inner[i])))
                    word += inner[i++];
            }
            list.list.push_back(set_command_value(word));
        }
        return list;
    }
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
        return FrontEndVariable::string(value.substr(1, value.size() - 2));
    double dbl_val = 0.0;
    switch (set_value_numparse(value, dbl_val)) {
    case 0: /* CP_REAL */
        return FrontEndVariable::real_number(dbl_val);
    case +1: /* CP_NUM */
        return FrontEndVariable::number(static_cast<int>(dbl_val));
    default: /* CP_STRING */
        return FrontEndVariable::string(value);
    }
}

std::string apply_set_assignment(FrontEndVariables& vars, const std::string& assignment) {
    const std::size_t eq = assignment.find('=');
    if (eq == std::string::npos) {
        vars[assignment] = FrontEndVariable::boolean();
        return assignment;
    }
    const std::string name = assignment.substr(0, eq);
    vars[name] = set_command_value(assignment.substr(eq + 1));
    return name;
}

// main.c:984-999.
std::string apply_define_option(FrontEndVariables& vars, const std::string& assignment) {
    const std::size_t eq = assignment.find('=');
    if (eq == std::string::npos) { /* no assignment */
        vars[assignment] = FrontEndVariable::boolean();
        return assignment;
    }
    const std::string name = assignment.substr(0, eq);
    vars[name] = FrontEndVariable::string(assignment.substr(eq + 1));
    return name;
}

}  // namespace neospice
