#pragma once
#include <string>

namespace neospice {

inline std::string ascii_lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

// Find a result vector by name as ngspice 47 findvec does
// (frontend/vectors.c:183-201): the name, then "<kind>(name)", compared in
// lowercase.  Netlist names are lowercase (tokenize()); an exact match first
// keeps the names of a circuit built through the C++ API, which keep their
// case.
template <class Map>
typename Map::const_iterator find_signal(const Map& map, const char* kind,
                                         const std::string& name) {
    const std::string wrapped = std::string(kind) + "(" + name + ")";
    auto it = map.find(wrapped);
    if (it != map.end()) return it;
    it = map.find(name);
    if (it != map.end()) return it;
    it = map.find(ascii_lower(wrapped));
    if (it != map.end()) return it;
    return map.find(ascii_lower(name));
}

}  // namespace neospice
