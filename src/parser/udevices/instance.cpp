// Instance classification and parsing of U cards.
// Port of ngspice 47 frontend/udevices.c:1256-1803 and 3491-4132.

#include "parser/udevices/internal.hpp"

#include <cstdlib>
#include <cstring>

namespace neospice::udevices {

using namespace detail;

namespace detail {

// udevices.c:1257-1262
bool is_tristate_buf_array(const std::string& itype) {
    if (eq(itype, "buf3a")) return true;
    if (eq(itype, "inv3a")) return true;
    return false;
}

// udevices.c:1264-1270
bool is_tristate_xor_array(const std::string& itype) {
    /* xor/nxor have vector inputs */
    if (eq(itype, "xor3a")) return true;
    if (eq(itype, "nxor3a")) return true;
    return false;
}

// udevices.c:1272-1279
bool is_tristate_vector_array(const std::string& itype) {
    if (eq(itype, "and3a")) return true;
    if (eq(itype, "nand3a")) return true;
    if (eq(itype, "or3a")) return true;
    if (eq(itype, "nor3a")) return true;
    return false;
}

// udevices.c:1281-1287
bool is_tristate_array(const std::string& itype) {
    if (is_tristate_buf_array(itype)) return true;
    if (is_tristate_vector_array(itype)) return true;
    if (is_tristate_xor_array(itype)) return true;
    return false;
}

// udevices.c:1289-1294
bool is_buf_tristate(const std::string& itype) {
    if (eq(itype, "buf3")) return true;
    if (eq(itype, "inv3")) return true;
    return false;
}

// udevices.c:1296-1302
bool is_xor_tristate(const std::string& itype) {
    /* xor/nxor have vector inputs */
    if (eq(itype, "xor3")) return true;
    if (eq(itype, "nxor3")) return true;
    return false;
}

// udevices.c:1304-1311
bool is_vector_tristate(const std::string& itype) {
    if (eq(itype, "and3")) return true;
    if (eq(itype, "nand3")) return true;
    if (eq(itype, "or3")) return true;
    if (eq(itype, "nor3")) return true;
    return false;
}

// udevices.c:1313-1319
bool is_tristate(const std::string& itype) {
    if (is_buf_tristate(itype)) return true;
    if (is_vector_tristate(itype)) return true;
    if (is_xor_tristate(itype)) return true;
    return false;
}

// udevices.c:1321-1328
bool is_vector_gate_array(const std::string& itype) {
    if (eq(itype, "anda")) return true;
    if (eq(itype, "nanda")) return true;
    if (eq(itype, "ora")) return true;
    if (eq(itype, "nora")) return true;
    return false;
}

// udevices.c:1330-1335
bool is_buf_gate_array(const std::string& itype) {
    if (eq(itype, "bufa")) return true;
    if (eq(itype, "inva")) return true;
    return false;
}

// udevices.c:1337-1343
bool is_xor_gate_array(const std::string& itype) {
    /* xor/nxor have vector inputs */
    if (eq(itype, "xora")) return true;
    if (eq(itype, "nxora")) return true;
    return false;
}

// udevices.c:1345-1351
bool is_gate_array(const std::string& itype) {
    if (is_vector_gate_array(itype)) return true;
    if (is_buf_gate_array(itype)) return true;
    if (is_xor_gate_array(itype)) return true;
    return false;
}

// udevices.c:1353-1360
bool is_vector_gate(const std::string& itype) {
    if (eq(itype, "nand")) return true;
    if (eq(itype, "and")) return true;
    if (eq(itype, "nor")) return true;
    if (eq(itype, "or")) return true;
    return false;
}

// udevices.c:1362-1367
bool is_buf_gate(const std::string& itype) {
    if (eq(itype, "inv")) return true;
    if (eq(itype, "buf")) return true;
    return false;
}

// udevices.c:1369-1375
bool is_xor_gate(const std::string& itype) {
    /* xor/nxor have vector inputs */
    if (eq(itype, "xor")) return true;
    if (eq(itype, "nxor")) return true;
    return false;
}

// udevices.c:1377-1383
bool is_gate(const std::string& itype) {
    if (is_vector_gate(itype)) return true;
    if (is_buf_gate(itype)) return true;
    if (is_xor_gate(itype)) return true;
    return false;
}

// udevices.c:1385-1392
bool is_compound_gate(const std::string& itype) {
    if (eq(itype, "aoi")) return true;
    if (eq(itype, "ao")) return true;
    if (eq(itype, "oa")) return true;
    if (eq(itype, "oai")) return true;
    return false;
}

// udevices.c:1394-1419
bool has_vector_inputs(const std::string& itype) {
    const char c = itype.empty() ? '\0' : itype[0];
    switch (c) {
    case 'a': {
        if (itype.compare(0, 3, "and") == 0) return true;
        break;
    }
    case 'n': {
        if (itype.compare(0, 4, "nand") == 0) return true;
        if (itype.compare(0, 3, "nor") == 0) return true;
        if (itype.compare(0, 4, "nxor") == 0) return true;
        break;
    }
    case 'o': {
        if (itype.compare(0, 2, "or") == 0) return true;
        break;
    }
    case 'x': {
        if (itype.compare(0, 3, "xor") == 0) return true;
        break;
    }
    default:
        break;
    }
    return false;
}

// udevices.c:1756-1803
std::optional<InstanceHdr> create_instance_header(const std::string& line) {
    InstanceHdr hdr;
    hdr.num1 = -1;
    hdr.num2 = -1;
    StrTok st(line);
    /* instance name */
    auto tok = st.next();
    if (!tok) return std::nullopt;
    hdr.instance_name = *tok;
    /* instance type */
    tok = st.next();
    if (!tok) return std::nullopt;
    const std::size_t p1 = tok->find('(');
    if (p1 != std::string::npos) {
        /* ...(n1,n2) or ...(n1) */
        hdr.instance_type = tok->substr(0, p1);
        const std::size_t p3 = tok->find(',');
        if (p3 != std::string::npos) {
            hdr.num1 = static_cast<int>(std::strtol(tok->c_str() + p1 + 1, nullptr, 10));
            hdr.num2 = static_cast<int>(std::strtol(tok->c_str() + p3 + 1, nullptr, 10));
        } else {
            hdr.num1 = static_cast<int>(std::strtol(tok->c_str() + p1 + 1, nullptr, 10));
        }
    } else {
        hdr.instance_type = *tok;
    }
    return hdr;
}

// udevices.c:4119-4132
std::size_t skip_past_words(const std::string& start, int count) {
    if (count < 1) return 0;
    std::size_t p1 = skip_ws(start, 0);
    for (int i = 0; i < count; i++) {
        p1 = skip_non_ws(start, p1);
        p1 = skip_ws(start, p1);
    }
    return p1;
}

}  // namespace detail

// udevices.c:3491-3578
std::optional<DffInstance> TranslationContext::add_dff_inout_timing_model(const InstanceHdr& hdr,
                                                                          const std::string& start) {
    const int num_gates = hdr.num1;
    bool compat = true;

    if (num_gates < 1) return std::nullopt;
    DffInstance dffip;
    dffip.hdrp = hdr;
    dffip.num_gates = num_gates;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<DffInstance> {
        err("ERROR parsing dff\n");
        return std::nullopt;
    };
    /* prebar, clrbar, clk */
    auto tok = st.next();
    if (!tok) return bail_out();
    dffip.prebar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    dffip.clrbar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    dffip.clk = *tok;
    /* d inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dffip.d_in.push_back(get_name_hilo(*tok));
    }
    /* q_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dffip.q_out.push_back(*tok);
    }
    /* qb_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dffip.qb_out.push_back(*tok);
    }
    /* timing model */
    tok = st.next();
    if (!tok) return bail_out();
    dffip.tmodel = *tok;

    /* Reject incompatible inputs */
    for (int i = 0; i < num_gates; i++) {
        if (eq(dffip.d_in[i], "$d_nc")) {
            err("ERROR incompatible dff d input $d_nc\n");
            compat = false;
            break;
        }
    }
    if (eq(dffip.clk, "$d_nc")) {
        err("ERROR incompatible dff clk $d_nc\n");
        compat = false;
    }
    if (compat) return dffip;
    return std::nullopt;
}

// udevices.c:3580-3667
std::optional<DltchInstance> TranslationContext::add_dltch_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const int num_gates = hdr.num1;
    bool compat = true;

    if (num_gates < 1) return std::nullopt;
    DltchInstance dlp;
    dlp.hdrp = hdr;
    dlp.num_gates = num_gates;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<DltchInstance> {
        err("ERROR parsing dltch\n");
        return std::nullopt;
    };
    /* prebar, clrbar, clk(gate) */
    auto tok = st.next();
    if (!tok) return bail_out();
    dlp.prebar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    dlp.clrbar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    dlp.gate = get_name_hilo(*tok);

    /* d inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dlp.d_in.push_back(get_name_hilo(*tok));
    }
    /* q_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dlp.q_out.push_back(*tok);
    }
    /* qb_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        dlp.qb_out.push_back(*tok);
    }
    /* timing model */
    tok = st.next();
    if (!tok) return bail_out();
    dlp.tmodel = *tok;

    /* Reject incompatible inputs */
    for (int i = 0; i < num_gates; i++) {
        if (eq(dlp.d_in[i], "$d_nc")) {
            err("ERROR incompatible dltch d input $d_nc\n");
            compat = false;
            break;
        }
    }
    if (eq(dlp.gate, "$d_nc")) {
        err("ERROR incompatible dltch gate $d_nc\n");
        compat = false;
    }
    if (compat) return dlp;
    return std::nullopt;
}

// udevices.c:3669-3765
std::optional<JkffInstance> TranslationContext::add_jkff_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const int num_gates = hdr.num1;
    bool compat = true;

    if (num_gates < 1) return std::nullopt;
    JkffInstance jkffip;
    jkffip.hdrp = hdr;
    jkffip.num_gates = num_gates;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<JkffInstance> {
        err("ERROR parsing jkff\n");
        return std::nullopt;
    };
    /* prebar, clrbar, clkbar */
    auto tok = st.next();
    if (!tok) return bail_out();
    jkffip.prebar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    jkffip.clrbar = *tok;
    tok = st.next();
    if (!tok) return bail_out();
    jkffip.clkbar = *tok;
    /* j inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        jkffip.j_in.push_back(get_name_hilo(*tok));
    }
    /* k inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        jkffip.k_in.push_back(get_name_hilo(*tok));
    }
    /* q_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        jkffip.q_out.push_back(*tok);
    }
    /* qb_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        jkffip.qb_out.push_back(*tok);
    }
    /* timing model */
    tok = st.next();
    if (!tok) return bail_out();
    jkffip.tmodel = *tok;

    /* Reject incompatible inputs */
    for (int i = 0; i < num_gates; i++) {
        if (eq(jkffip.j_in[i], "$d_nc") || eq(jkffip.k_in[i], "$d_nc")) {
            err("ERROR incompatible jkff j/k input $d_nc\n");
            compat = false;
            break;
        }
    }
    if (eq(jkffip.clkbar, "$d_nc")) {
        err("ERROR incompatible jkff clkbar $d_nc\n");
        compat = false;
    }
    if (compat) return jkffip;
    return std::nullopt;
}

// udevices.c:3767-3866
std::optional<SrffInstance> TranslationContext::add_srff_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const int num_gates = hdr.num1;
    bool compat = true;

    if (num_gates < 1) return std::nullopt;
    SrffInstance srffp;
    srffp.hdrp = hdr;
    srffp.num_gates = num_gates;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<SrffInstance> {
        err("ERROR parsing srff\n");
        return std::nullopt;
    };

    /* prebar, clrbar, gate */
    auto tok = st.next();
    if (!tok) return bail_out();
    srffp.prebar = *tok;

    tok = st.next();
    if (!tok) return bail_out();
    srffp.clrbar = *tok;

    tok = st.next();
    if (!tok) return bail_out();
    srffp.gate = get_name_hilo(*tok);

    /* s inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        srffp.s_in.push_back(get_name_hilo(*tok));
    }
    /* r inputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        srffp.r_in.push_back(get_name_hilo(*tok));
    }
    /* q_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        srffp.q_out.push_back(*tok);
    }
    /* qb_out outputs */
    for (int i = 0; i < num_gates; i++) {
        tok = st.next();
        if (!tok) return bail_out();
        srffp.qb_out.push_back(*tok);
    }
    /* timing model */
    tok = st.next();
    if (!tok) return bail_out();
    srffp.tmodel = *tok;

    /* Reject incompatible inputs */
    for (int i = 0; i < num_gates; i++) {
        if (eq(srffp.s_in[i], "$d_nc") || eq(srffp.r_in[i], "$d_nc")) {
            err("ERROR incompatible srff s/r input $d_nc\n");
            compat = false;
            break;
        }
    }
    if (eq(srffp.gate, "$d_nc")) { /* d_srff clk cannot be null */
        err("ERROR incompatible srff gate $d_nc\n");
        compat = false;
    }
    if (compat) return srffp;
    return std::nullopt;
}

// udevices.c:3868-3930
std::optional<CompoundInstance> TranslationContext::add_compound_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const std::string& itype = hdr.instance_type;
    const int n1 = hdr.num1, n2 = hdr.num2;
    int inwidth, numgates;

    if (is_compound_gate(itype)) {
        inwidth = n1;
        numgates = n2;
        if (inwidth < 2 || numgates < 1) return std::nullopt;
    } else {
        return std::nullopt;
    }
    CompoundInstance compi;
    compi.hdrp = hdr;
    compi.num_gates = numgates;
    compi.width = inwidth;
    compi.num_ins = numgates * inwidth;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<CompoundInstance> {
        err("ERROR parsing compound instance\n");
        return std::nullopt;
    };
    /* all the inputs, inwidth inputs per gate */
    for (int i = 0; i < numgates; i++) {
        for (int j = 0; j < inwidth; j++) {
            auto tok = st.next();
            if (!tok) return bail_out();
            compi.inputs.push_back(*tok);
        }
    }
    /* one output */
    auto tok = st.next();
    if (!tok) return bail_out();
    compi.output = *tok;
    /* timing model */
    tok = st.next();
    if (!tok) return bail_out();
    compi.tmodel = *tok;
    return compi;
}

// udevices.c:3932-4033
std::optional<GateInstance> TranslationContext::add_array_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const std::string& itype = hdr.instance_type;
    bool tristate = false;
    const int n1 = hdr.num1, n2 = hdr.num2;
    int inwidth, numgates;

    if (is_tristate_buf_array(itype)) {
        inwidth = 1;
        numgates = n1;
        if (numgates < 1) return std::nullopt;
        tristate = true;
    } else if (is_buf_gate_array(itype)) {
        inwidth = 1;
        numgates = n1;
        if (numgates < 1) return std::nullopt;
    } else if (is_vector_gate_array(itype)) {
        inwidth = n1;
        numgates = n2;
        if (inwidth < 2 || numgates < 1) return std::nullopt;
    } else if (is_tristate_vector_array(itype)) {
        inwidth = n1;
        numgates = n2;
        if (inwidth < 2 || numgates < 1) return std::nullopt;
        tristate = true;
    } else if (is_xor_gate_array(itype)) {
        inwidth = 2;
        numgates = n1;
        if (numgates < 1) return std::nullopt;
    } else if (is_tristate_xor_array(itype)) {
        inwidth = 2;
        numgates = n1;
        if (numgates < 1) return std::nullopt;
        tristate = true;
    } else {
        return std::nullopt;
    }
    GateInstance gip;
    gip.hdrp = hdr;
    gip.num_gates = numgates;
    gip.width = inwidth;
    gip.num_ins = numgates * inwidth;
    gip.num_outs = numgates;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<GateInstance> {
        err("ERROR parsing array of gates\n");
        return std::nullopt;
    };
    /*
     numgates gates, each gate has inwidth inputs and 1 output
     inputs first
    */
    for (int i = 0; i < numgates; i++) {
        for (int j = 0; j < inwidth; j++) {
            auto tok = st.next();
            if (!tok) return bail_out();
            gip.inputs.push_back(*tok);
        }
    }
    /* enable for tristate */
    if (tristate) {
        auto tok = st.next();
        if (!tok) return bail_out();
        gip.enable = *tok;
    }
    /* outputs next */
    for (int i = 0; i < numgates; i++) {
        auto tok = st.next();
        if (!tok) return bail_out();
        gip.outputs.push_back(*tok);
    }
    /* timing model last */
    auto tok = st.next();
    if (!tok) return bail_out();
    gip.tmodel = *tok;
    return gip;
}

// udevices.c:4035-4117
std::optional<GateInstance> TranslationContext::add_gate_inout_timing_model(
    const InstanceHdr& hdr, const std::string& start) {
    const std::string& itype = hdr.instance_type;
    const int n1 = hdr.num1;
    int inwidth;
    bool tristate = false;

    if (is_vector_gate(itype)) {
        inwidth = n1;
        if (inwidth < 2) return std::nullopt;
    } else if (is_vector_tristate(itype)) {
        inwidth = n1;
        if (inwidth < 2) return std::nullopt;
        tristate = true;
    } else if (is_buf_gate(itype)) {
        inwidth = 1;
    } else if (is_buf_tristate(itype)) {
        inwidth = 1;
        tristate = true;
    } else if (is_xor_gate(itype)) {
        inwidth = 2;
    } else if (is_xor_tristate(itype)) {
        inwidth = 2;
        tristate = true;
    } else {
        return std::nullopt;
    }
    GateInstance gip;
    gip.hdrp = hdr;
    gip.num_gates = 1;
    gip.width = inwidth;
    gip.num_ins = inwidth;
    gip.num_outs = 1;
    StrTok st(start);
    auto bail_out = [&]() -> std::optional<GateInstance> {
        err("ERROR parsing gate\n");
        return std::nullopt;
    };
    /* inputs */
    for (int i = 0; i < inwidth; i++) {
        auto tok = st.next();
        if (!tok) return bail_out();
        gip.inputs.push_back(*tok);
    }
    /* enable for tristate */
    if (tristate) {
        auto tok = st.next();
        if (!tok) return bail_out();
        gip.enable = *tok;
    }
    /* output */
    auto tok = st.next();
    if (!tok) return bail_out();
    gip.outputs.push_back(*tok);
    /* timing model last */
    tok = st.next();
    if (!tok) return bail_out();
    gip.tmodel = *tok;
    return gip;
}

}  // namespace neospice::udevices
