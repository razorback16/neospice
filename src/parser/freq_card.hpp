#pragma once
#include <optional>
#include <string>

namespace neospice {

// An E or G card with a FREQ table, read the way ngspice 47 replace_freq
// (frontend/inpcom.c) reads it:
//
//   E1 n1 [n2] FREQ {expression} [=] [MAG|DB|RAD|DEG|R_I ...] values ...
//
// The card is read as one lowercase statement. n2 is empty when FREQ follows
// the first node directly. `in` names the input of the A instance when the
// expression is a bare identifier or v(node[,node]); otherwise it is empty and
// the expression drives a B source.
struct FreqCard {
    std::string name_rest;   // card name without its designator letter
    std::string n1;
    std::string n2;          // empty: single-ended output
    std::string expr;        // text after '{' up to the first '}'
    std::string in;          // input node text, or empty
    bool diff = false;       // input is v(n1,n2)
    bool ri = false;
    bool rad = false;
    bool db = true;
    std::string list;        // the value list, minus its last character; a
                             // {...} group in it is evaluated by numparam
};

// `text` is the whole card as one string (any case). It is read as 47 holds
// it when replace_freq runs: inp_remove_ws has dropped the white space around
// '=' and inp_fix_param_values has braced the value of each assignment, so
// "{v(a)} = ( 0, 13, 0) ( 1k, 12, 0)" has the list "{( 0, 13, 0)} ( 1k, 12, 0"
// and "{v(a)}=(0,13,0) ..." is left alone. Returns nullopt when replace_freq
// leaves the card alone.
std::optional<FreqCard> parse_freq_card(const std::string& text);

} // namespace neospice
