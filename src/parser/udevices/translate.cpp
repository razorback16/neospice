// Generation of the XSPICE cards and the per-instance entry points.
// Port of ngspice 47 frontend/udevices.c:1805-1827, 1872-2820, 4134-4620.

#include "parser/udevices/internal.hpp"

#include <cctype>
#include <cstring>

namespace neospice::udevices {

using namespace detail;

// udevices.c:1805-1827
std::string TranslationContext::new_inverter(const std::string& iname, const std::string& node,
                                             Xlator& xlp) {
    /* Return the name of the output of the new inverter */
    const std::string instance_name = tprintf("a%s_%s", iname.c_str(), node.c_str());
    const std::string not_node = tprintf("not_%s", instance_name.c_str());
    check_name_unused(not_node);
    const std::string tmp = tprintf("%s  %s  %s  d_zero_inv99", instance_name.c_str(),
                                    node.c_str(), not_node.c_str());
    /* instantiate the new inverter */
    /* e.g. au5_s1bar  s1bar  not_au5_s1bar  d_zero_inv99 */
    add_xlator(xlp, create_xlate_translated(tmp));
    /* the name of the inverter output */
    return tprintf("not_a%s_%s", iname.c_str(), node.c_str());
}

// udevices.c:1872-1982
std::optional<Xlator> TranslationContext::gen_dff_instance(const DffInstance* ip, int withinv) {
    if (!ip) return std::nullopt;
    const std::string& itype = ip->hdrp.instance_type;
    const std::string& iname = ip->hdrp.instance_name;
    const int num_gates = ip->num_gates;
    const auto& darr = ip->d_in;
    const auto& qarr = ip->q_out;
    const auto& qbarr = ip->qb_out;
    std::string preb = ip->prebar;
    std::string clrb = ip->clrbar;
    bool need_preb_inv = false, need_clrb_inv = false;

    Xlator xxp;
    if (eq(preb, "$d_hi") || eq(preb, "$d_nc")) {
        preb = "NULL";
    } else {
        add_input_pin(preb);
        need_preb_inv = true;
        if (withinv) preb = new_inverter(iname, preb, xxp);
    }

    if (eq(clrb, "$d_hi") || eq(clrb, "$d_nc")) {
        clrb = "NULL";
    } else {
        add_input_pin(clrb);
        need_clrb_inv = true;
        if (withinv) clrb = new_inverter(iname, clrb, xxp);
    }

    const std::string& clk = ip->clk;
    add_input_pin(clk);
    const std::string& tmodel = ip->tmodel;
    /* model name, same for each dff */
    const std::string modelnm = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    for (int i = 0; i < num_gates; i++) {
        std::string tmpdstr;
        std::string qout = qarr[i];
        if (eq(qout, "$d_nc")) {
            qout = "NULL";
        } else {
            add_output_pin(qout);
        }
        std::string qbout = qbarr[i];
        if (eq(qbout, "$d_nc")) {
            qbout = "NULL";
        } else {
            add_output_pin(qbout);
        }
        add_input_pin(darr[i]);
        const std::string instance_name = tprintf("a%s_%d", iname.c_str(), i);
        if (withinv) {
            const std::string s1 =
                tprintf("%s  %s  %s  %s  %s  %s  %s  %s", instance_name.c_str(), darr[i].c_str(),
                        clk.c_str(), preb.c_str(), clrb.c_str(), qout.c_str(), qbout.c_str(),
                        modelnm.c_str());
            add_xlator(xxp, create_xlate_instance(s1, " d_dff", tmodel, modelnm));
        } else {
            if (need_preb_inv) {
                tmpdstr += tprintf("%s  %s  %s  ~%s", instance_name.c_str(), darr[i].c_str(),
                                   clk.c_str(), preb.c_str());
            } else {
                tmpdstr += tprintf("%s  %s  %s  %s", instance_name.c_str(), darr[i].c_str(),
                                   clk.c_str(), preb.c_str());
            }
            if (need_clrb_inv) {
                tmpdstr += tprintf(" ~%s %s %s %s", clrb.c_str(), qout.c_str(), qbout.c_str(),
                                   modelnm.c_str());
            } else {
                tmpdstr += tprintf(" %s %s %s %s", clrb.c_str(), qout.c_str(), qbout.c_str(),
                                   modelnm.c_str());
            }
            add_xlator(xxp, create_xlate_instance(tmpdstr, " d_dff", tmodel, modelnm));
        }
    }
    if (!gen_timing_model(tmodel, "ueff", "d_dff", modelnm, xxp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s d_dff\n", tmodel.c_str(),
                    modelnm.c_str()));
    }
    if (withinv) {
        if (need_preb_inv || need_clrb_inv) add_zero_delay_inverter_model_ = true;
    }
    return xxp;
}

// udevices.c:1984-2101
std::optional<Xlator> TranslationContext::gen_jkff_instance(const JkffInstance* ip, int withinv) {
    if (!ip) return std::nullopt;
    const std::string& itype = ip->hdrp.instance_type;
    const std::string& iname = ip->hdrp.instance_name;
    const int num_gates = ip->num_gates;
    const auto& jarr = ip->j_in;
    const auto& karr = ip->k_in;
    const auto& qarr = ip->q_out;
    const auto& qbarr = ip->qb_out;
    std::string preb = ip->prebar;
    std::string clrb = ip->clrbar;
    bool need_preb_inv = false, need_clrb_inv = false;

    Xlator xxp;
    if (eq(preb, "$d_hi") || eq(preb, "$d_nc")) {
        preb = "NULL";
    } else {
        add_input_pin(preb);
        need_preb_inv = true;
        if (withinv) preb = new_inverter(iname, preb, xxp);
    }

    if (eq(clrb, "$d_hi") || eq(clrb, "$d_nc")) {
        clrb = "NULL";
    } else {
        add_input_pin(clrb);
        need_clrb_inv = true;
        if (withinv) clrb = new_inverter(iname, clrb, xxp);
    }

    /* require a positive edge clock */
    std::string clkb = ip->clkbar;
    add_input_pin(clkb);
    if (withinv) clkb = new_inverter(iname, clkb, xxp);

    const std::string& tmodel = ip->tmodel;
    /* model name, same for each jkff */
    const std::string modelnm = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    for (int i = 0; i < num_gates; i++) {
        std::string tmpdstr;
        std::string qout = qarr[i];
        if (eq(qout, "$d_nc")) {
            qout = "NULL";
        } else {
            add_output_pin(qout);
        }
        std::string qbout = qbarr[i];
        if (eq(qbout, "$d_nc")) {
            qbout = "NULL";
        } else {
            add_output_pin(qbout);
        }
        add_input_pin(jarr[i]);
        add_input_pin(karr[i]);
        const std::string instance_name = tprintf("a%s_%d", iname.c_str(), i);
        if (withinv) {
            const std::string s1 = tprintf(
                "%s  %s  %s  %s  %s  %s  %s  %s  %s", instance_name.c_str(), jarr[i].c_str(),
                karr[i].c_str(), clkb.c_str(), preb.c_str(), clrb.c_str(), qout.c_str(),
                qbout.c_str(), modelnm.c_str());
            add_xlator(xxp, create_xlate_instance(s1, " d_jkff", tmodel, modelnm));
        } else {
            if (need_preb_inv) {
                tmpdstr += tprintf("%s  %s  %s  ~%s  ~%s", instance_name.c_str(),
                                   jarr[i].c_str(), karr[i].c_str(), clkb.c_str(), preb.c_str());
            } else {
                tmpdstr += tprintf("%s  %s  %s  ~%s  %s", instance_name.c_str(), jarr[i].c_str(),
                                   karr[i].c_str(), clkb.c_str(), preb.c_str());
            }
            if (need_clrb_inv) {
                tmpdstr += tprintf(" ~%s  %s  %s  %s", clrb.c_str(), qout.c_str(), qbout.c_str(),
                                   modelnm.c_str());
            } else {
                tmpdstr += tprintf(" %s  %s  %s  %s", clrb.c_str(), qout.c_str(), qbout.c_str(),
                                   modelnm.c_str());
            }
            add_xlator(xxp, create_xlate_instance(tmpdstr, " d_jkff", tmodel, modelnm));
        }
    }
    if (!gen_timing_model(tmodel, "ueff", "d_jkff", modelnm, xxp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s d_jkff\n", tmodel.c_str(),
                    modelnm.c_str()));
    }
    if (withinv) add_zero_delay_inverter_model_ = true;
    return xxp;
}

// udevices.c:2103-2216
std::optional<Xlator> TranslationContext::gen_dltch_instance(const DltchInstance* ip,
                                                             int withinv) {
    if (!ip) return std::nullopt;
    const std::string& itype = ip->hdrp.instance_type;
    const std::string& iname = ip->hdrp.instance_name;
    const int num_gates = ip->num_gates;
    const auto& darr = ip->d_in;
    const auto& qarr = ip->q_out;
    const auto& qbarr = ip->qb_out;
    std::string preb = ip->prebar;
    std::string clrb = ip->clrbar;
    bool need_preb_inv = false, need_clrb_inv = false;

    Xlator xxp;
    if (eq(preb, "$d_hi") || eq(preb, "$d_nc")) {
        preb = "NULL";
    } else {
        add_input_pin(preb);
        need_preb_inv = true;
        if (withinv) preb = new_inverter(iname, preb, xxp);
    }

    if (eq(clrb, "$d_hi") || eq(clrb, "$d_nc")) {
        clrb = "NULL";
    } else {
        add_input_pin(clrb);
        need_clrb_inv = true;
        if (withinv) clrb = new_inverter(iname, clrb, xxp);
    }
    const std::string& gate = ip->gate;
    add_input_pin(gate);
    const std::string& tmodel = ip->tmodel;
    /* model name, same for each latch */
    const std::string modelnm = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    for (int i = 0; i < num_gates; i++) {
        const std::string& qout = qarr[i];
        const std::string instance_name = tprintf("a%s_%d", iname.c_str(), i);
        std::string s3;
        if (eq(qout, "$d_nc")) {
            /* NULL not allowed??? */
            s3 = tprintf("nco_%s_%d", iname.c_str(), i);
            check_name_unused(s3);
        } else {
            add_output_pin(qout);
            s3 = qout;
        }
        std::string s1;
        if (withinv) {
            s1 = tprintf("%s  %s  %s  %s  %s  %s", instance_name.c_str(), darr[i].c_str(),
                         gate.c_str(), preb.c_str(), clrb.c_str(), s3.c_str());
        } else {
            if (need_preb_inv) {
                if (need_clrb_inv) {
                    s1 = tprintf("%s  %s  %s  ~%s  ~%s %s", instance_name.c_str(),
                                 darr[i].c_str(), gate.c_str(), preb.c_str(), clrb.c_str(),
                                 s3.c_str());
                } else {
                    s1 = tprintf("%s  %s  %s  ~%s  %s  %s", instance_name.c_str(),
                                 darr[i].c_str(), gate.c_str(), preb.c_str(), clrb.c_str(),
                                 s3.c_str());
                }
            } else if (need_clrb_inv) {
                s1 = tprintf("%s  %s  %s  %s  ~%s  %s", instance_name.c_str(), darr[i].c_str(),
                             gate.c_str(), preb.c_str(), clrb.c_str(), s3.c_str());
            } else {
                s1 = tprintf("%s  %s  %s  %s  %s  %s", instance_name.c_str(), darr[i].c_str(),
                             gate.c_str(), preb.c_str(), clrb.c_str(), s3.c_str());
            }
        }
        add_input_pin(darr[i]);
        const std::string& qbout = qbarr[i];
        if (eq(qbout, "$d_nc")) {
            /* NULL not allowed??? */
            s3 = tprintf("ncn_%s_%d", iname.c_str(), i);
            check_name_unused(s3);
        } else {
            add_output_pin(qbout);
            s3 = qbout;
        }
        const std::string s2 = tprintf("  %s  %s", s3.c_str(), modelnm.c_str());
        add_xlator(xxp, create_xlate_instance(s1 + s2, " d_dlatch", tmodel, modelnm));
    }
    if (!gen_timing_model(tmodel, "ugff", "d_dlatch", modelnm, xxp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s d_dlatch\n", tmodel.c_str(),
                    modelnm.c_str()));
    }
    if (withinv) {
        if (need_preb_inv || need_clrb_inv) add_zero_delay_inverter_model_ = true;
    }
    return xxp;
}

// udevices.c:2218-2334
std::optional<Xlator> TranslationContext::gen_srff_instance(const SrffInstance* srffp,
                                                            int withinv) {
    if (!srffp) return std::nullopt;
    const std::string& itype = srffp->hdrp.instance_type;
    const std::string& iname = srffp->hdrp.instance_name;
    const int num_gates = srffp->num_gates;
    const auto& sarr = srffp->s_in;
    const auto& rarr = srffp->r_in;
    const auto& qarr = srffp->q_out;
    const auto& qbarr = srffp->qb_out;
    std::string preb = srffp->prebar;
    std::string clrb = srffp->clrbar;
    bool need_preb_inv = false, need_clrb_inv = false;

    Xlator xxp;
    if (eq(preb, "$d_hi") || eq(preb, "$d_nc")) {
        preb = "NULL";
    } else {
        add_input_pin(preb);
        need_preb_inv = true;
        if (withinv) preb = new_inverter(iname, preb, xxp);
    }

    if (eq(clrb, "$d_hi") || eq(clrb, "$d_nc")) {
        clrb = "NULL";
    } else {
        add_input_pin(clrb);
        need_clrb_inv = true;
        if (withinv) clrb = new_inverter(iname, clrb, xxp);
    }
    const std::string& gate = srffp->gate;
    add_input_pin(gate);
    const std::string& tmodel = srffp->tmodel;
    /* model name, same for each latch */
    const std::string modelnm = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    for (int i = 0; i < num_gates; i++) {
        const std::string& qout = qarr[i];
        const std::string instance_name = tprintf("a%s_%d", iname.c_str(), i);
        add_input_pin(sarr[i]);
        add_input_pin(rarr[i]);
        std::string s3;
        if (eq(qout, "$d_nc")) {
            /* NULL not allowed??? */
            s3 = tprintf("nco_%s_%d", iname.c_str(), i);
            check_name_unused(s3);
        } else {
            add_output_pin(qout);
            s3 = qout;
        }
        std::string s1;
        if (withinv) {
            s1 = tprintf("%s  %s  %s  %s  %s  %s  %s", instance_name.c_str(), sarr[i].c_str(),
                         rarr[i].c_str(), gate.c_str(), preb.c_str(), clrb.c_str(), s3.c_str());
        } else {
            if (need_preb_inv) {
                if (need_clrb_inv) {
                    s1 = tprintf("%s  %s  %s  %s  ~%s  ~%s  %s", instance_name.c_str(),
                                 sarr[i].c_str(), rarr[i].c_str(), gate.c_str(), preb.c_str(),
                                 clrb.c_str(), s3.c_str());
                } else {
                    s1 = tprintf("%s  %s  %s  %s  ~%s  %s  %s", instance_name.c_str(),
                                 sarr[i].c_str(), rarr[i].c_str(), gate.c_str(), preb.c_str(),
                                 clrb.c_str(), s3.c_str());
                }
            } else if (need_clrb_inv) {
                s1 = tprintf("%s  %s  %s  %s  %s  ~%s  %s", instance_name.c_str(),
                             sarr[i].c_str(), rarr[i].c_str(), gate.c_str(), preb.c_str(),
                             clrb.c_str(), s3.c_str());
            } else {
                s1 = tprintf("%s  %s  %s  %s  %s  %s  %s", instance_name.c_str(),
                             sarr[i].c_str(), rarr[i].c_str(), gate.c_str(), preb.c_str(),
                             clrb.c_str(), s3.c_str());
            }
        }

        const std::string& qbout = qbarr[i];
        if (eq(qbout, "$d_nc")) {
            /* NULL not allowed??? */
            s3 = tprintf("ncn_%s_%d", iname.c_str(), i);
            check_name_unused(s3);
        } else {
            add_output_pin(qbout);
            s3 = qbout;
        }
        const std::string s2 = tprintf("  %s  %s", s3.c_str(), modelnm.c_str());
        add_xlator(xxp, create_xlate_instance(s1 + s2, " d_srlatch", tmodel, modelnm));
    }
    if (!gen_timing_model(tmodel, "ugff", "d_srlatch", modelnm, xxp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s d_srlatch\n", tmodel.c_str(),
                    modelnm.c_str()));
    }
    if (withinv) {
        if (need_preb_inv || need_clrb_inv) add_zero_delay_inverter_model_ = true;
    }
    return xxp;
}

// udevices.c:2336-2486
std::optional<Xlator> TranslationContext::gen_compound_instance(const CompoundInstance* compi) {
    const char* outgate = nullptr;
    const char* ingates = nullptr;
    const char* logic_val = nullptr;
    std::optional<std::string> high_name, low_name;

    if (!compi) return std::nullopt;
    const std::string& itype = compi->hdrp.instance_type;
    const std::string& inst = compi->hdrp.instance_name;
    if (eq(itype, "aoi")) {
        outgate = "d_nor";
        ingates = "d_and";
        logic_val = "$d_hi";
    } else if (eq(itype, "ao")) {
        outgate = "d_or";
        ingates = "d_and";
        logic_val = "$d_hi";
    } else if (eq(itype, "oai")) {
        outgate = "d_nand";
        ingates = "d_or";
        logic_val = "$d_lo";
    } else if (eq(itype, "oa")) {
        outgate = "d_and";
        ingates = "d_or";
        logic_val = "$d_lo";
    } else {
        return std::nullopt;
    }
    const auto& inarr = compi->inputs;
    const int width = compi->width;
    const int num_gates = compi->num_gates;
    const std::string& output = compi->output;
    const std::string& tmodel = compi->tmodel;
    const std::string model_name = tprintf("d_%s_%s", inst.c_str(), itype.c_str());
    std::vector<std::string> connector(static_cast<std::size_t>(num_gates));
    Xlator xxp;
    int k = 0;
    for (int i = 0; i < num_gates; i++) {
        std::string tmp_dstr;
        int num_ins_kept = 0;
        /* $d_hi AND gate inputs are ignored */
        /* $d_lo OR gate inputs are ignored */
        for (int j = 0; j < width; j++) {
            if (!eq(inarr[k], logic_val)) {
                num_ins_kept++;
                if (eq(inarr[k], "$d_hi")) {
                    /* This must be a 1 input on an OR gate of oa/oai */
                    if (!high_name) high_name = get_name_hilo("$d_hi");
                    tmp_dstr += tprintf(" %s", high_name->c_str());
                } else if (eq(inarr[k], "$d_lo")) {
                    /* This must be a 0 input on an AND gate of ao/aoi */
                    if (!low_name) low_name = get_name_hilo("$d_lo");
                    tmp_dstr += tprintf(" %s", low_name->c_str());
                } else {
                    tmp_dstr += tprintf(" %s", inarr[k].c_str());
                    add_input_pin(inarr[k]);
                }
            }
            k++;
        }
        if (num_ins_kept >= 2) {
            connector[i] = tprintf("con_%s_%d", inst.c_str(), i);
            check_name_unused(connector[i]);
            const std::string instance_name = tprintf("a%s_%d", inst.c_str(), i);
            const std::string new_inst =
                tprintf("%s [%s ] %s %s", instance_name.c_str(), tmp_dstr.c_str(),
                        connector[i].c_str(), model_name.c_str());
            add_xlator(xxp, create_xlate_translated(new_inst));
        } else if (num_ins_kept == 1) {
            /*
              connector[i] is the remaining input connected
              directly to the OR/NOR, AND/NAND final gate.
            */
            connector[i] = tmp_dstr;
        } else {
            if (eq(std::string(ingates), "d_or")) {
                /* Current oa/oai input OR gate has all 0 inputs, so drive 0 */
                if (!low_name) low_name = get_name_hilo("$d_lo");
                connector[i] = *low_name;
            } else {
                /* Current ao/aoi input AND gate has all 1 inputs, so drive 1 */
                if (!high_name) high_name = get_name_hilo("$d_hi");
                connector[i] = *high_name;
            }
        }
    }
    /* .model statement for the input gates */
    const std::string zero_delay_str = get_zero_rise_fall();
    add_xlator(xxp, create_xlate_translated(tprintf(".model %s %s%s", model_name.c_str(), ingates,
                                                    zero_delay_str.c_str())));

    /* Final OR/NOR, AND/NAND gate */
    const std::string final_model_name = tprintf("%s_out", model_name.c_str());
    std::string tmp_dstr;
    for (int i = 0; i < num_gates; i++) tmp_dstr += tprintf(" %s", connector[i].c_str());
    /* instance statement for the final gate */
    add_output_pin(output);
    const std::string instance_name = tprintf("a%s_out", inst.c_str());
    add_xlator(xxp, create_xlate_translated(tprintf("%s [%s ] %s %s", instance_name.c_str(),
                                                    tmp_dstr.c_str(), output.c_str(),
                                                    final_model_name.c_str())));
    /* timing model for output gate */
    if (!gen_timing_model(tmodel, "ugate", outgate, final_model_name, xxp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s %s\n", tmodel.c_str(),
                    final_model_name.c_str(), outgate));
    }
    return xxp;
}

// udevices.c:2488-2820
std::optional<Xlator> TranslationContext::gen_gate_instance(const GateInstance* gip) {
    const char* xspice = nullptr;
    bool vector = false, tristate_gate = false, simple_gate = false;
    bool tristate_array = false;
    bool add_tristate = false;
    const char* startvec = nullptr;
    const char* endvec = nullptr;
    const int withinv = ps_with_tri_inverters_;
    bool inv3_to_buf3 = false;
    bool inv3a_to_buf3a = false;

    if (!gip) return std::nullopt;
    const std::string& itype = gip->hdrp.instance_type;
    const std::string& iname = gip->hdrp.instance_name;
    const auto& inarr = gip->inputs;
    const auto& outarr = gip->outputs;
    const int width = gip->width;
    const int num_gates = gip->num_gates;
    const int num_ins = gip->num_ins;
    const int num_outs = gip->num_outs;
    const std::optional<std::string>& enable = gip->enable;
    const std::string& tmodel = gip->tmodel;
    vector = has_vector_inputs(itype);
    for (int i = 0; i < num_ins; i++) add_input_pin(inarr[i]);
    if (enable) add_input_pin(*enable);
    if (is_tristate(itype) || is_tristate_array(itype)) {
        for (int i = 0; i < num_outs; i++) {
            add_tristate_pin(outarr[i]);
            add_output_pin(outarr[i]);
        }
    } else {
        for (int i = 0; i < num_outs; i++) add_output_pin(outarr[i]);
    }

    if (num_gates == 1) {
        std::string inst_begin;
        std::string input_dstr;
        simple_gate = is_gate(itype);
        tristate_gate = is_tristate(itype);
        if (!simple_gate && !tristate_gate) return std::nullopt;

        inv3_to_buf3 = (!withinv && eq(itype, "inv3"));
        add_tristate = false;
        xspice = find_xspice_for_delay(itype);
        if (tristate_gate) {
            if (!eq(itype, "buf3")) {
                if (inv3_to_buf3) {
                    add_tristate = false;
                } else {
                    add_tristate = true;
                }
            }
        }
        Xlator xxp;
        /* Now build the instance name and inputs section */
        if (vector) {
            startvec = "[";
            endvec = " ]";
        } else {
            startvec = "";
            endvec = "";
        }
        /* inputs */
        for (int i = 0; i < width; i++) {
            /* Note that width == 1 for inv3/buf3 */
            input_dstr += tprintf(" %s", inarr[i].c_str());
        }
        /* instance name and inputs */
        /* add the tristate enable if required on original */
        if (enable) {
            if (!add_tristate) {
                if (inv3_to_buf3) {
                    inst_begin = tprintf("a%s %s ~%s %s  %s", iname.c_str(), startvec,
                                         input_dstr.c_str(), endvec, enable->c_str());
                } else {
                    inst_begin = tprintf("a%s %s%s%s  %s", iname.c_str(), startvec,
                                         input_dstr.c_str(), endvec, enable->c_str());
                }
            } else {
                inst_begin = tprintf("a%s %s%s%s", iname.c_str(), startvec, input_dstr.c_str(),
                                     endvec);
            }
        } else {
            inst_begin =
                tprintf("a%s %s%s%s", iname.c_str(), startvec, input_dstr.c_str(), endvec);
        }

        /* keep a copy of the model name of original gate */
        std::string modelnm;
        if (inv3_to_buf3) {
            modelnm = tprintf("d_a%s_%s", iname.c_str(), "buf3");
        } else {
            modelnm = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
        }

        if (!add_tristate) {
            /* add output + model name  => translated instance */
            const std::string instance_stmt =
                tprintf("%s %s %s", inst_begin.c_str(), outarr[0].c_str(), modelnm.c_str());
            if (inv3_to_buf3) xspice = find_xspice_for_delay("buf3");
            add_xlator(xxp, create_xlate_instance(instance_stmt, xspice, tmodel, modelnm));
            if (simple_gate) {
                if (!gen_timing_model(tmodel, "ugate", xspice, modelnm, xxp)) {
                    out(tprintf("WARNING unable to find tmodel %s for %s %s\n", tmodel.c_str(),
                                modelnm.c_str(), xspice));
                }
            } else { /* must be tristate gate buf3 */
                if (!gen_timing_model(tmodel, "utgate", xspice, modelnm, xxp)) {
                    out(tprintf("WARNING unable to find tmodel %s for %s %s\n", tmodel.c_str(),
                                modelnm.c_str(), xspice));
                }
            }
        } else {
            const std::string connector =
                tprintf("con_a%s_%s", iname.c_str(), outarr[0].c_str());
            /*
             Use connector as original gate output and tristate input;
             tristate has original gate output and utgate delay;
             original gate has zero delay timing model.
            */
            check_name_unused(connector);
            std::string new_stmt =
                tprintf("%s %s %s", inst_begin.c_str(), connector.c_str(), modelnm.c_str());
            add_xlator(xxp, create_xlate_instance(new_stmt, xspice, "", modelnm));
            /* new model statement e.g.   .model d_au2nand3 d_nand */
            const std::string zero_rise_fall = get_zero_rise_fall();
            new_stmt = tprintf(".model %s %s%s", modelnm.c_str(), xspice, zero_rise_fall.c_str());
            add_xlator(xxp, create_xlate_translated(new_stmt));
            /* now the added tristate */
            /* model name of added tristate */
            const std::string new_model_nm = tprintf("d_a%s_tribuf", iname.c_str());
            new_stmt = tprintf("a%s_tri %s %s %s %s", iname.c_str(), connector.c_str(),
                               enable ? enable->c_str() : "(null)", outarr[0].c_str(),
                               new_model_nm.c_str());
            add_xlator(xxp, create_xlate_instance(new_stmt, "d_tristate", tmodel, new_model_nm));
            if (!gen_timing_model(tmodel, "utgate", "d_tristate", new_model_nm, xxp)) {
                out(tprintf("WARNING unable to find tmodel %s for %s %s\n", tmodel.c_str(),
                            new_model_nm.c_str(), xspice));
            }
        }
        return xxp;

    } else {  // start of array of gates
        std::string input_dstr;
        /* arrays of gates */
        tristate_array = is_tristate_array(itype);

        inv3a_to_buf3a = (!withinv && eq(itype, "inv3a"));
        add_tristate = false;
        xspice = find_xspice_for_delay(itype);
        if (tristate_array) {
            if (eq(itype, "buf3a")) {
                add_tristate = false;
            } else if (inv3a_to_buf3a) {
                xspice = find_xspice_for_delay("buf3a");
                add_tristate = false;
            } else {
                add_tristate = true;
            }
        }
        Xlator xxp;
        int k = 0;
        std::optional<std::string> connector;
        if (vector) {
            startvec = "[";
            endvec = " ]";
        } else {
            startvec = "";
            endvec = "";
        }
        /*
         model name, same for all primary gates
         Note that for arrays of tristate gates, other than buf3a, the
         primary gates have zero delay models and utgate delay is added
         to the model of a trailing tristate buffer.
        */
        std::string primary_model;
        if (inv3a_to_buf3a) {
            primary_model = tprintf("d_a%s_%s", iname.c_str(), "buf3a");
        } else {
            primary_model = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
        }
        for (int i = 0; i < num_gates; i++) {  // start of for each gate
            /* inputs */
            input_dstr.clear();
            for (int j = 0; j < width; j++) {
                /* inputs for primary gate */
                if (inv3a_to_buf3a && j == 0) {
                    /* width must be 1 */
                    input_dstr += tprintf(" ~%s", inarr[k].c_str());
                } else {
                    input_dstr += tprintf(" %s", inarr[k].c_str());
                }
                k++;
            }
            std::string s1;
            /* create new instance name for primary gate */
            if (enable) {
                if (!add_tristate) {
                    /* primary gate instance name + inputs + enable */
                    /* this is the buf3a case */
                    s1 = tprintf("a%s_%d %s%s%s  %s", iname.c_str(), i, startvec,
                                 input_dstr.c_str(), endvec, enable->c_str());
                } else {
                    /* primary gate instance name + inputs */
                    /* enable is added later to trailing tristate buffer */
                    s1 = tprintf("a%s_%d %s%s%s", iname.c_str(), i, startvec, input_dstr.c_str(),
                                 endvec);
                    /* connector if required for tristate */
                    connector = tprintf("con_a%s_%d_%s", iname.c_str(), i, outarr[i].c_str());
                    check_name_unused(*connector);
                }
            } else {
                /* primary gate instance name + inputs */
                s1 = tprintf("a%s_%d %s%s%s", iname.c_str(), i, startvec, input_dstr.c_str(),
                             endvec);
            }
            /* output of primary gate */
            std::string s2;
            if (add_tristate) {
                s2 = tprintf(" %s %s", connector ? connector->c_str() : "(null)",
                             primary_model.c_str());
            } else {
                s2 = tprintf(" %s %s", outarr[i].c_str(), primary_model.c_str());
            }
            /*
             translated instance name + inputs + outputs of a primary gate
             for buf3a the enable is also included
            */
            const std::string s3 = s1 + s2;

            if (add_tristate) {
                add_xlator(xxp, create_xlate_instance(s3, xspice, "", primary_model));
            } else {
                add_xlator(xxp, create_xlate_instance(s3, xspice, tmodel, primary_model));
            }

            if (!add_tristate) {
                if (tristate_array) {
                    if (i == 0 && !gen_timing_model(tmodel, "utgate", xspice, primary_model, xxp)) {
                        out(tprintf("WARNING unable to find tmodel %s for %s %s\n",
                                    tmodel.c_str(), primary_model.c_str(), xspice));
                    }
                } else {
                    if (i == 0 && !gen_timing_model(tmodel, "ugate", xspice, primary_model, xxp)) {
                        out(tprintf("WARNING unable to find tmodel %s for %s %s\n",
                                    tmodel.c_str(), primary_model.c_str(), xspice));
                    }
                }
            }

            if (add_tristate) {
                if (i == 0) {
                    /* Zero delay model for all original array instances */
                    const std::string zero_delay_str = get_zero_rise_fall();
                    add_xlator(xxp, create_xlate_translated(tprintf(".model %s %s%s",
                                                                    primary_model.c_str(), xspice,
                                                                    zero_delay_str.c_str())));
                }
                /* model name of added tristate */
                const std::string modname = tprintf("d_a%s_tribuf", iname.c_str());
                /*
                 instance name of added tristate, connector,
                 enable, original primary gate output, timing model.
                */
                const std::string instance_name = tprintf("a%s_%d_tri", iname.c_str(), i);
                const std::string str1 =
                    tprintf("%s %s %s %s %s", instance_name.c_str(),
                            connector ? connector->c_str() : "(null)",
                            enable ? enable->c_str() : "(null)", outarr[i].c_str(),
                            modname.c_str());
                add_xlator(xxp, create_xlate_instance(str1, "d_tristate", tmodel, modname));
                if (i == 0 && !gen_timing_model(tmodel, "utgate", "d_tristate", modname, xxp)) {
                    out(tprintf("WARNING unable to find tmodel %s for %s %s\n", tmodel.c_str(),
                                modname.c_str(), "d_tristate"));
                }
                connector.reset();
            }
        }  // end of for each gate
        return xxp;
    }  // end of array of gates
}

// udevices.c:4134-4176
std::optional<Xlator> TranslationContext::translate_pull(const InstanceHdr& hdr,
                                                         const std::string& start) {
    const std::string& itype = hdr.instance_type;
    const std::string& iname = hdr.instance_name;
    const int numpulls = hdr.num1;
    std::optional<Xlator> xp(std::in_place);
    /* pull devices do not have a timing model, just need the xspice name */
    const char* xspice = find_xspice_for_delay(itype);
    StrTok st(start);
    const std::string model_name = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    for (int i = 0; i < numpulls; i++) {
        auto tok = st.next();
        if (!tok) return std::nullopt;
        add_xlator(*xp, create_xlate_translated(
                            tprintf("a%s_%d %s %s", iname.c_str(), i, tok->c_str(),
                                    model_name.c_str())));
    }
    add_xlator(*xp, create_xlate_translated(
                        tprintf(".model %s %s(load = 1pf)", model_name.c_str(), xspice)));
    return xp;
}

// udevices.c:4178-4232
std::optional<Xlator> TranslationContext::translate_dlyline(const InstanceHdr& hdr,
                                                            const std::string& start) {
    const std::string& itype = hdr.instance_type;
    const std::string& iname = hdr.instance_name;
    const std::string model_name = tprintf("d_a%s_%s", iname.c_str(), itype.c_str());
    std::string statement;
    StrTok st(start);

    /* input name */
    auto tok = st.next();
    if (!tok) {
        err("ERROR input missing from dlyline\n");
        return std::nullopt;
    }
    statement += tprintf("a%s %s", iname.c_str(), tok->c_str());

    /* output name */
    tok = st.next();
    if (!tok) {
        err("ERROR output missing from dlyline\n");
        return std::nullopt;
    }
    statement += tprintf(" %s %s", tok->c_str(), model_name.c_str());

    Xlator xp;
    add_xlator(xp, create_xlate_translated(statement));

    /* tmodel */
    auto tmodel = st.next();
    if (!tmodel) {
        err("ERROR timing model missing from dlyline\n");
        return std::nullopt;
    }
    if (!gen_timing_model(*tmodel, "udly", "d_buffer", model_name, xp)) {
        out(tprintf("WARNING unable to find tmodel %s for %s dlyline\n", tmodel->c_str(),
                    model_name.c_str()));
    }
    return xp;
}

// udevices.c:4234-4278
std::optional<Xlator> TranslationContext::translate_ff_latch(const InstanceHdr& hdr,
                                                             const std::string& start) {
    /* If OK return Xlatorp else return NULL */
    const int withinv = ps_with_inverters_;
    const std::string& itype = hdr.instance_type;
    if (eq(itype, "dff")) {
        auto dffp = add_dff_inout_timing_model(hdr, start);
        if (dffp) return gen_dff_instance(&*dffp, withinv);
    } else if (eq(itype, "jkff")) {
        auto jkffp = add_jkff_inout_timing_model(hdr, start);
        if (jkffp) return gen_jkff_instance(&*jkffp, withinv);
    } else if (eq(itype, "srff")) {
        auto srffp = add_srff_inout_timing_model(hdr, start);
        if (srffp) return gen_srff_instance(&*srffp, withinv);
    } else if (eq(itype, "dltch")) {
        auto dltchp = add_dltch_inout_timing_model(hdr, start);
        if (dltchp) return gen_dltch_instance(&*dltchp, withinv);
    } else {
        return std::nullopt;
    }
    return std::nullopt;
}

// udevices.c:4280-4314
std::optional<Xlator> TranslationContext::translate_gate(const InstanceHdr& hdr,
                                                         const std::string& start) {
    /* If OK return Xlatorp else return NULL */
    const std::string& itype = hdr.instance_type;
    if (is_gate(itype) || is_tristate(itype)) {
        auto igatep = add_gate_inout_timing_model(hdr, start);
        if (igatep) return gen_gate_instance(&*igatep);
    } else if (is_gate_array(itype) || is_tristate_array(itype)) {
        auto igatep = add_array_inout_timing_model(hdr, start);
        if (igatep) return gen_gate_instance(&*igatep);
    } else if (is_compound_gate(itype)) {
        auto compi = add_compound_inout_timing_model(hdr, start);
        if (compi) return gen_compound_instance(&*compi);
    } else {
        return std::nullopt;
    }
    return std::nullopt;
}

// udevices.c:4316-4359
bool TranslationContext::u_check_instance(const std::string& line) {
    /*
     Check to see if the U* instance is a type which can be translated.
     An X* instance of a subckt is allowed.
     Return TRUE if it can be translated
    */
    if (ciprefix("x", line)) return true;
    auto hdr = create_instance_header(line);
    if (!hdr) return false;
    const std::string& itype = hdr->instance_type;
    const char* xspice = find_xspice_for_delay(itype);
    if (!xspice) {
        if (eq(itype, "logicexp") || eq(itype, "pindly") || eq(itype, "constraint")) {
            return true;
        }
        if (ps_udevice_msgs_ >= 1) {
            if (current_subckt_ && subckt_msg_count_ == 0) {
                out(tprintf("\nWARNING in %s\n", current_subckt_->c_str()));
            }
            subckt_msg_count_++;
            out("WARNING ");
            out(tprintf("Instance %s type %s is not supported\n", hdr->instance_name.c_str(),
                        itype.c_str()));
            if (ps_udevice_msgs_ >= 2) out(tprintf("%s\n", line.c_str()));
        }
        return false;
    }
    return true;
}

// udevices.c:4361-4387
void TranslationContext::u_subckt_line(const std::string& subckt_line) {
    /* If the .subckt line contains "optional:", then assume this
       refers to dpwr & dgnd or vdd & vss.
       Save the names of those subcircuits without "optional:"
    */
    if (!ciprefix(".subckt", subckt_line)) return;
    if (subckt_line.find("optional:") == std::string::npos) {
        StrTok st(subckt_line);
        auto tok = st.next();  // .subckt
        if (tok) {
            tok = st.next();  // subcircuit name
            if (tok) add_xsubckt_name(*tok);
        }
    }
}

// udevices.c:4389-4412
bool TranslationContext::subcircuit_has_no_optional(const std::string& str) const {
    /* str is the X* subcircuit instance line
       Return NAME_ENTRY for matching subcircuit with no optional:
    */
    if (xsubckt_names_list_.empty()) return false;
    for (const auto& name : xsubckt_names_list_.names()) {
        const std::size_t pos = str.find(name);
        if (pos != std::string::npos) {
            StrTok st(str.substr(pos));
            auto tok = st.next();  // subcircuit name in X* instance
            if (tok && *tok == name) return true;
        }
    }
    return false;
}

// udevices.c:4414-4459
int TranslationContext::remove_optional(std::string& dstr, const std::string& line) const {
    /* Remove optional: DPWR, DGND, VDD, and VSS from X* subckt instances.
       The line string is all lower case.
       Return 0 when no removal was attempted.
    */
    if (!ps_global_tmodels_ || subcircuit_has_no_optional(line)) return 0;
    dstr.clear();
    std::size_t s = 0;
    bool was_space = false;
    auto at = [&](std::size_t i) { return i < line.size() ? line[i] : '\0'; };
    auto starts = [&](std::size_t i, const char* w) {
        return line.compare(i, std::strlen(w), w) == 0;
    };
    while (at(s)) {
        const char c = at(s);
        if (std::isalpha(static_cast<unsigned char>(c))) {
            if (was_space) {
                if (starts(s, "dpwr ")) {
                    s += 4;
                } else if (starts(s, "dgnd ")) {
                    s += 4;
                } else if (starts(s, "vdd ")) {
                    s += 3;
                } else if (starts(s, "vss ")) {
                    s += 3;
                } else {
                    dstr += c;
                    s++;
                }
                was_space = false;
            } else {
                dstr += c;
                s++;
            }
        } else {
            was_space = isspace_c(c);
            dstr += c;
            s++;
        }
    }
    return 1;
}

// udevices.c:4466-4592
bool TranslationContext::u_process_instance(const std::string& nline) {
    /* Return TRUE if ok */
    if (ciprefix("x", nline)) {
        /* Usually an X* instance of a subckt is translated unchanged */
        /* If ps_global_tmodels!=0, then dpwr, dgnd, vdd, vss maybe removed */
        std::string dstr;
        XlateData xdp;
        if (remove_optional(dstr, nline)) {
            xdp = create_xlate_translated(dstr);
        } else {
            xdp = create_xlate_translated(nline);
        }
        Xlator xlp;
        add_xlator(xlp, std::move(xdp));
        if (translated_p_) append_xlator(*translated_p_, xlp);
        if (ps_ports_and_pins_ & 4) out(tprintf("TRANS_IN  %s\n", nline.c_str()));
        return true;
    }
    auto hdr = create_instance_header(nline);
    if (!hdr) return false;
    const std::string itype = hdr->instance_type;
    const char* xspice = find_xspice_for_delay(itype);
    if (!xspice) {
        if (eq(itype, "logicexp") || eq(itype, "pindly")) {
            const bool is_logicexp = eq(itype, "logicexp");
            if (ps_ports_and_pins_ & 4) out(tprintf("TRANS_IN  %s\n", nline.c_str()));
            const BehavioralResult r =
                is_logicexp ? behavioral_->logicexp(*this, nline, ps_scan_gates_optimize_)
                            : behavioral_->pindly(*this, nline);
            if (r == BehavioralResult::NotTranslated) {
                // Not ngspice behaviour: the hook has no translator yet. The
                // pass continues so the other instances print what they
                // print; the driver leaves the subcircuit untranslated.
                behavioral_pending_ = true;
                return true;
            }
            const bool behav_ret = r == BehavioralResult::Translated;
            if (!behav_ret && current_subckt_) {
                err(tprintf("ERROR in %s\n", current_subckt_->c_str()));
            }
            if (!behav_ret && ps_udevice_exit_) {
                err(is_logicexp ? "ERROR bad syntax in logicexp\n" : "ERROR bad syntax in pindly\n");
                throw UdeviceExit{};
            }
            return behav_ret;
        } else if (eq(itype, "constraint")) {
            return true;
        } else {
            return false;
        }
    }
    if (ps_ports_and_pins_ & 4) out(tprintf("TRANS_IN  %s\n", nline.c_str()));
    /* Skip past instance name, type, pwr, gnd */
    const std::size_t p1 = skip_past_words(nline, 4);
    if (p1 >= nline.size()) return false;
    const std::string start = nline.substr(p1);
    std::optional<Xlator> xp;
    if (is_gate(itype) || is_gate_array(itype)) {
        xp = translate_gate(*hdr, start);
    } else if (is_tristate(itype) || is_tristate_array(itype)) {
        xp = translate_gate(*hdr, start);
    } else if (is_compound_gate(itype)) {
        xp = translate_gate(*hdr, start);
    } else if (eq(itype, "dff") || eq(itype, "jkff") || eq(itype, "dltch") ||
               eq(itype, "srff")) {
        xp = translate_ff_latch(*hdr, start);
    } else if (eq(itype, "pullup") || eq(itype, "pulldn")) {
        xp = translate_pull(*hdr, start);
    } else if (eq(itype, "dlyline")) {
        xp = translate_dlyline(*hdr, start);
    } else {
        if (ps_udevice_exit_) {
            if (current_subckt_) err(tprintf("ERROR in %s\n", current_subckt_->c_str()));
            err("ERROR unknown U* device\n");
            throw UdeviceExit{};
        }
        return false;
    }
    if (xp) {
        if (translated_p_) append_xlator(*translated_p_, *xp);
        return true;
    }
    if (current_subckt_) err(tprintf("ERROR in %s\n", current_subckt_->c_str()));
    err("ERROR U* device syntax error\n");
    err(tprintf("ERROR at line  \"%s\"\n", nline.c_str()));
    if (ps_udevice_exit_) throw UdeviceExit{};
    return false;
}

// udevices.c:4599-4620
bool TranslationContext::u_process_model_line(const std::string& line, bool global) {
    /* Translate a .model line to find the delays */
    /* Return TRUE if ok */
    if (line.compare(0, 7, ".model ") == 0) {
        if (ps_ports_and_pins_ & 4) out(tprintf("TRANS_IN  %s\n", line.c_str()));
        return u_process_model(line, line, global);
    }
    return false;
}

}  // namespace neospice::udevices
