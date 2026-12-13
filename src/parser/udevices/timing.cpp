// Timing models and delays.
// Port of ngspice 47 frontend/udevices.c:1829-1869 and 2822-3489.

#include "parser/udevices/internal.hpp"

#include <cstdlib>
#include <cstring>

namespace neospice::udevices {

using namespace detail;

namespace detail {

// udevices.c:2822-2849
void extract_model_param(const std::string& rem, const std::string& param_name,
                         std::string& buf) {
    /* Find the value of timing model parameter 'param_name'
       in the remainder of the .model line.
       Expect: param_name zero_or_more_ws '=' zero_or_more_ws value
    */
    buf.clear();
    std::size_t p1 = rem.find(param_name);
    if (p1 != std::string::npos) {
        p1 += param_name.size();
        p1 = skip_ws(rem, p1);
        if (p1 >= rem.size() || rem[p1] != '=') return;
        p1++;
        p1 = skip_ws(rem, p1);
        // The C loop has no end-of-string test (it reads past the NUL when
        // the value ends the line without ')'); the copy stops at the end.
        while (p1 < rem.size() && !isspace_c(rem[p1]) && rem[p1] != ')') {
            buf += rem[p1];
            p1++;
        }
    }
}

// udevices.c:2862-2909
TimingData create_min_typ_max(const std::string& prefix, const std::string& rem) {
    TimingData tdp;
    std::string buf;
    tdp.ave.reset();
    tdp.estimate = EST_UNK;

    extract_model_param(rem, prefix + "mn", buf);
    if (!buf.empty()) tdp.min = buf;

    extract_model_param(rem, prefix + "ty", buf);
    if (!buf.empty()) tdp.typ = buf;

    extract_model_param(rem, prefix + "mx", buf);
    if (!buf.empty()) tdp.max = buf;
    return tdp;
}

// udevices.c:3001-3017
const std::string* get_estimate(const TimingData& tdp) {
    /*
      Call after estimate_delay.
    */
    const std::optional<std::string>* p = nullptr;
    switch (tdp.estimate) {
    case EST_MIN: p = &tdp.min; break;
    case EST_TYP: p = &tdp.typ; break;
    case EST_MAX: p = &tdp.max; break;
    case EST_AVE: p = &tdp.ave; break;
    default: break;
    }
    if (p && *p) return &**p;
    return nullptr;
}

// udevices.c:3067-3071
std::string get_zero_rise_fall() {
    return tprintf("(inertial_delay=true rise_delay=1.0e-12 fall_delay=1.0e-12)");
}

}  // namespace detail

// "has a value" test of the delay code: p && strlen(p) > 0.
static bool has_text(const std::string* p) { return p && !p->empty(); }
static bool usable(const std::optional<std::string>& p) {
    return p && !p->empty() && (*p)[0] != '-';
}

// udevices.c:2911-2977
void TranslationContext::estimate_typ(TimingData& tdp) {
    const std::optional<std::string>& min = tdp.min;
    const std::optional<std::string>& typ = tdp.typ;
    const std::optional<std::string>& max = tdp.max;
    const std::string* tmpmax = nullptr;
    const std::string* tmpmin = nullptr;

    if (usable(typ)) {
        tdp.estimate = EST_TYP;
        return;
    }
    if (usable(max)) tmpmax = &*max;
    if (usable(min)) tmpmin = &*min;
    if (tmpmin && tmpmax) {
        if (!tmpmin->empty() && !tmpmax->empty()) {
            char* unitsmin_p = nullptr;
            char* unitsmax_p = nullptr;
            float valmin = std::strtof(tmpmin->c_str(), &unitsmin_p);
            float valmax = std::strtof(tmpmax->c_str(), &unitsmax_p);
            const std::string unitsmin = unitsmin_p;
            const std::string unitsmax = unitsmax_p;
            float average;
            if (unitsmin != unitsmax) {
                out(tprintf("WARNING estimate_typ units do not match"
                            " min %s max %s",
                            tmpmin->c_str(), tmpmax->c_str()));
                const char umin0 = unitsmin.empty() ? '\0' : unitsmin[0];
                const char umax0 = unitsmax.empty() ? '\0' : unitsmax[0];
                if (umin0 == umax0) {
                    average = (valmin + valmax) / (float)2.0;
                    tdp.ave = tprintf("%.2f%cs", average, umin0);
                } else if (umin0 == 'p' && umax0 == 'n') {
                    valmax = (float)1000.0 * valmax;
                    average = (valmin + valmax) / (float)2.0;
                    tdp.ave = tprintf("%.2fps", average);
                } else if (umin0 == 'n' && umax0 == 'p') {
                    tdp.ave = tprintf("%.2fns", valmin);
                } else {
                    tdp.ave = tprintf("%.2f%s", valmin, unitsmin.c_str());
                }
                const std::string* tmodel = get_current_tmodel();
                if (tmodel) {
                    out(tprintf(" using delay %s tmodel %s\n", tdp.ave->c_str(), tmodel->c_str()));
                } else {
                    out(tprintf(" using delay %s\n", tdp.ave->c_str()));
                }
            } else {
                average = (float)((valmin + valmax) / 2.0);
                tdp.ave = tprintf("%.2f%s", average, unitsmax.c_str());
            }
            tdp.estimate = EST_AVE;
            return;
        }
    } else if (tmpmax && !tmpmax->empty()) {
        tdp.estimate = EST_MAX;
        return;
    } else if (tmpmin && !tmpmin->empty()) {
        tdp.estimate = EST_MIN;
        return;
    } else {
        tdp.estimate = EST_UNK;
        return;
    }
    tdp.estimate = EST_UNK;
}

// udevices.c:2979-2999
void TranslationContext::estimate_delay(TimingData& tdp) {
    if (mntymx_shorter_.mntymx == 1) {  // use min delay
        if (usable(tdp.min)) {
            tdp.estimate = EST_MIN;
            return;
        }
    } else if (mntymx_shorter_.mntymx == 2) {  // use max delay
        if (usable(tdp.max)) {
            tdp.estimate = EST_MAX;
            return;
        }
    }
    // use typ delay
    estimate_typ(tdp);
}

// udevices.c:3019-3059
const std::string* TranslationContext::select_delay(const std::string* delay1,
                                                    const std::string* delay2) {
    /* Return the shorter or longer delay
       depending on the mntymx_shorter.shorter_delays setting
    */
    char* units1_p = nullptr;
    char* units2_p = nullptr;
    bool warns = false;

    const float val1 = std::strtof(delay1->c_str(), &units1_p);
    const float val2 = std::strtof(delay2->c_str(), &units2_p);
    if (std::strcmp(units1_p, units2_p) != 0) {
        out(tprintf("WARNING select_delay units do not match"
                    " min %s max %s",
                    delay1->c_str(), delay2->c_str()));
        warns = true;
        const std::string* tmodel = get_current_tmodel();
        if (tmodel) out(tprintf(" tmodel %s", tmodel->c_str()));
    }
    if (mntymx_shorter_.shorter_delays) {
        if (val1 <= val2) {
            if (warns) out(tprintf(" using delay %s\n", delay1->c_str()));
            return delay1;
        }
    } else {
        if (val1 >= val2) {
            if (warns) out(tprintf(" using delay %s\n", delay1->c_str()));
            return delay1;
        }
    }
    if (warns) out(tprintf(" using delay %s\n", delay2->c_str()));
    return delay2;
}

// udevices.c:3073-3104
std::string TranslationContext::get_delays_ugate(const std::string& rem) {
    std::string delays;
    TimingData tdp1 = create_min_typ_max("tplh", rem);
    estimate_delay(tdp1);
    const std::string* rising = get_estimate(tdp1);
    TimingData tdp2 = create_min_typ_max("tphl", rem);
    estimate_delay(tdp2);
    const std::string* falling = get_estimate(tdp2);
    const bool has_rising = has_text(rising);
    const bool has_falling = has_text(falling);
    if (has_rising) {
        if (has_falling) {
            delays = tprintf("(inertial_delay=true rise_delay = %s fall_delay = %s)",
                             rising->c_str(), falling->c_str());
        } else {
            delays = tprintf("(inertial_delay=true rise_delay = %s fall_delay = 1.0e-12)",
                             rising->c_str());
        }
    } else if (has_falling) {
        delays = tprintf("(inertial_delay=true rise_delay = 1.0e-12 fall_delay = %s)",
                         falling->c_str());
    } else {
        delays = get_zero_rise_fall();
    }
    return delays;
}

// udevices.c:3106-3124
std::string TranslationContext::get_delays_udly(const std::string& rem) {
    std::string delays;
    TimingData tdp1 = create_min_typ_max("dly", rem);
    estimate_delay(tdp1);
    const std::string* udelay = get_estimate(tdp1);
    if (udelay) {
        delays = tprintf("(inertial_delay=false rise_delay = %s fall_delay = %s)",
                         udelay->c_str(), udelay->c_str());
    } else {
        delays = tprintf("(inertial_delay=false rise_delay = 1.0e-12 fall_delay = 1.0e-12)");
    }
    return delays;
}

// udevices.c:3126-3212
std::string TranslationContext::get_delays_utgate(const std::string& rem) {
    /* Return estimate of tristate delay (delay = val3) */
    std::string delays;
    const bool use_zdelays = false;

    TimingData tdp1 = create_min_typ_max("tplh", rem);
    estimate_delay(tdp1);
    const std::string* rising = get_estimate(tdp1);
    TimingData tdp2 = create_min_typ_max("tphl", rem);
    estimate_delay(tdp2);
    const std::string* falling = get_estimate(tdp2);
    const bool has_rising = has_text(rising);
    const bool has_falling = has_text(falling);
    if (has_rising) {
        if (has_falling) {
            const std::string* select0 = select_delay(rising, falling);
            delays = tprintf("(inertial_delay=true delay = %s)", select0->c_str());
        } else {
            delays = tprintf("(inertial_delay=true delay = %s)", rising->c_str());
        }
    } else if (has_falling) {
        delays = tprintf("(inertial_delay=true delay = %s)", falling->c_str());
    } else if (use_zdelays || (ps_tpz_delays_ & 1)) {
        /* No lh/hl delays, so try the largest lz/hz/zl/zh delay */
        TimingData tdp3 = create_min_typ_max("tplz", rem);
        estimate_delay(tdp3);
        const std::string* tplz = get_estimate(tdp3);
        TimingData tdp4 = create_min_typ_max("tphz", rem);
        estimate_delay(tdp4);
        const std::string* tphz = get_estimate(tdp4);
        const std::string* select1 = nullptr;
        if (has_text(tplz)) {
            if (has_text(tphz)) {
                select1 = select_delay(tplz, tphz);
            } else {
                select1 = tplz;
            }
        } else if (has_text(tphz)) {
            select1 = tphz;
        }
        TimingData tdp5 = create_min_typ_max("tpzl", rem);
        estimate_delay(tdp5);
        const std::string* tpzl = get_estimate(tdp5);
        TimingData tdp6 = create_min_typ_max("tpzh", rem);
        estimate_delay(tdp6);
        const std::string* tpzh = get_estimate(tdp6);
        const std::string* select2 = nullptr;
        if (has_text(tpzl)) {
            if (has_text(tpzh)) {
                select2 = select_delay(tpzl, tpzh);
            } else {
                select2 = tpzl;
            }
        } else if (has_text(tpzh)) {
            select2 = tpzh;
        }
        const std::string* select3 = nullptr;
        if (select1) {
            if (select2) {
                select3 = select_delay(select1, select2);
            } else {
                select3 = select1;
            }
        } else if (select2) {
            select3 = select2;
        }
        if (select3) {
            delays = tprintf("(inertial_delay=true delay = %s)", select3->c_str());
        } else {
            delays = tprintf("(inertial_delay=true delay=1.0e-12)");
        }
    } else {  // Not use_zdelays or (ps_tpz_delays & 1)
        delays = tprintf("(inertial_delay=true delay=1.0e-12)");
    }
    return delays;
}

// udevices.c:3214-3278
std::string TranslationContext::get_delays_ueff(const std::string& rem) {
    std::string delays;
    TimingData tdp1 = create_min_typ_max("tpclkqlh", rem);
    estimate_delay(tdp1);
    const std::string* clkqrise = get_estimate(tdp1);
    TimingData tdp2 = create_min_typ_max("tpclkqhl", rem);
    estimate_delay(tdp2);
    const std::string* clkqfall = get_estimate(tdp2);
    TimingData tdp3 = create_min_typ_max("tppcqlh", rem);
    estimate_delay(tdp3);
    const std::string* pcqrise = get_estimate(tdp3);
    TimingData tdp4 = create_min_typ_max("tppcqhl", rem);
    estimate_delay(tdp4);
    const std::string* pcqfall = get_estimate(tdp4);
    const std::string* clkd = nullptr;
    if (has_text(clkqrise)) {
        if (has_text(clkqfall)) {
            clkd = select_delay(clkqrise, clkqfall);
        } else {
            clkd = clkqrise;
        }
    } else if (has_text(clkqfall)) {
        clkd = clkqfall;
    }
    const std::string* setd = nullptr;
    const std::string* resetd = nullptr;
    /* pcqrise is set_delay, pcqfall is reset_delay */
    if (has_text(pcqrise)) {
        if (has_text(pcqfall)) {
            setd = pcqrise;
            resetd = pcqfall;
        } else {
            setd = resetd = pcqrise;
        }
    } else if (has_text(pcqfall)) {
        setd = resetd = pcqfall;
    }
    if (clkd && setd) {
        delays = tprintf("(clk_delay = %s "
                         "set_delay = %s reset_delay = %s"
                         " rise_delay = 1.0ns fall_delay = 1.0ns)",
                         clkd->c_str(), setd->c_str(), resetd->c_str());
    } else if (clkd) {
        delays = tprintf("(clk_delay = %s"
                         " rise_delay = 1.0ns fall_delay = 1.0ns)",
                         clkd->c_str());
    } else if (setd) {
        delays = tprintf("(set_delay = %s reset_delay = %s"
                         " rise_delay = 1.0ns fall_delay = 1.0ns)",
                         setd->c_str(), resetd->c_str());
    } else {
        delays = tprintf("(rise_delay = 1.0ns fall_delay = 1.0ns)");
    }
    return delays;
}

// udevices.c:3280-3383
std::optional<std::string> TranslationContext::get_delays_ugff(const std::string& rem,
                                                               const std::string& d_name) {
    const char* dname;
    if (eq(d_name, "d_dlatch")) {
        dname = "data_delay";
    } else if (eq(d_name, "d_srlatch")) {
        dname = "sr_delay";
    } else {
        return std::nullopt;
    }
    TimingData tdp1 = create_min_typ_max("tpdqlh", rem);
    estimate_delay(tdp1);
    const std::string* tpdqlh = get_estimate(tdp1);
    TimingData tdp2 = create_min_typ_max("tpdqhl", rem);
    estimate_delay(tdp2);
    const std::string* tpdqhl = get_estimate(tdp2);
    TimingData tdp3 = create_min_typ_max("tpgqlh", rem);
    estimate_delay(tdp3);
    const std::string* tpgqlh = get_estimate(tdp3);
    TimingData tdp4 = create_min_typ_max("tpgqhl", rem);
    estimate_delay(tdp4);
    const std::string* tpgqhl = get_estimate(tdp4);
    TimingData tdp5 = create_min_typ_max("tppcqlh", rem);
    estimate_delay(tdp5);
    const std::string* tppcqlh = get_estimate(tdp5);
    TimingData tdp6 = create_min_typ_max("tppcqhl", rem);
    estimate_delay(tdp6);
    const std::string* tppcqhl = get_estimate(tdp6);
    const std::string* d_delay = nullptr;
    if (has_text(tpdqlh)) {
        if (has_text(tpdqhl)) {
            d_delay = select_delay(tpdqlh, tpdqhl);
        } else {
            d_delay = tpdqlh;
        }
    } else if (has_text(tpdqhl)) {
        d_delay = tpdqhl;
    }
    const std::string* enab = nullptr;
    if (has_text(tpgqlh)) {
        if (has_text(tpgqhl)) {
            enab = select_delay(tpgqlh, tpgqhl);
        } else {
            enab = tpgqlh;
        }
    } else if (has_text(tpgqhl)) {
        enab = tpgqhl;
    }
    std::optional<std::string> s1;
    if (enab) {
        if (d_delay) {
            s1 = tprintf("%s = %s enable_delay = %s", dname, d_delay->c_str(), enab->c_str());
        } else {
            s1 = tprintf("enable_delay = %s", enab->c_str());
        }
    } else {
        if (d_delay) s1 = tprintf("%s = %s", dname, d_delay->c_str());
    }
    const std::string* setd = nullptr;
    const std::string* resetd = nullptr;
    /* tppcqlh is set_delay, tppcqhl is reset_delay */
    if (has_text(tppcqlh)) {
        if (has_text(tppcqhl)) {
            setd = tppcqlh;
            resetd = tppcqhl;
        } else {
            setd = resetd = tppcqlh;
        }
    } else if (has_text(tppcqhl)) {
        setd = resetd = tppcqhl;
    }
    std::string s2;
    if (setd) {
        s2 = tprintf("set_delay = %s reset_delay = %s"
                     " rise_delay = 1.0ns fall_delay = 1.0ns",
                     setd->c_str(), resetd->c_str());
    } else {
        s2 = tprintf("rise_delay = 1.0ns fall_delay = 1.0ns");
    }
    if (s1) return tprintf("(%s %s)", s1->c_str(), s2.c_str());
    return tprintf("(%s)", s2.c_str());
}

// udevices.c:3385-3396
void TranslationContext::set_current_tmodel(const std::string* tmodel) {
    current_tmodel_.reset();
    if (tmodel) current_tmodel_ = *tmodel;
}

// udevices.c:3398-3401
const std::string* TranslationContext::get_current_tmodel() const {
    return current_tmodel_ ? &*current_tmodel_ : nullptr;
}

// udevices.c:3403-3470
bool TranslationContext::u_process_model(const std::string& nline, const std::string& original,
                                         bool global) {
    bool retval = true;

    StrTok st(nline);
    /* .model */
    auto tok = st.next(" \t");
    if (!tok) return false;
    /* model name */
    tok = st.next(" \t");
    if (!tok) return false;
    const std::string tmodel = *tok;
    set_current_tmodel(&tmodel);
    /* model utype */
    tok = st.next(" \t(");
    if (!tok) return false;
    const std::string utype = *tok;

    /* delay info */
    const std::size_t rpos = original.find('(');
    if (rpos != std::string::npos) {
        const std::string remainder = original.substr(rpos);
        if (eq(utype, "ugate")) {
            std::string delays = get_delays_ugate(remainder);
            add_delays_to_model_xlator(delays, utype, "", tmodel, global);
        } else if (eq(utype, "utgate")) {
            std::string delays = get_delays_utgate(remainder);
            add_delays_to_model_xlator(delays, utype, "", tmodel, global);
        } else if (eq(utype, "ueff")) {
            std::string delays = get_delays_ueff(remainder);
            add_delays_to_model_xlator(delays, utype, "", tmodel, global);
        } else if (eq(utype, "ugff")) {
            std::optional<std::string> delays = get_delays_ugff(remainder, "d_dlatch");
            add_delays_to_model_xlator(delays ? *delays : "", utype, "d_dlatch", tmodel, global);
            delays = get_delays_ugff(remainder, "d_srlatch");
            add_delays_to_model_xlator(delays ? *delays : "", utype, "d_srlatch", tmodel, global);
        } else if (eq(utype, "uio")) {
            /* skip uio models */
            retval = true;
        } else if (eq(utype, "udly")) {
            std::string delays = get_delays_udly(remainder);
            add_delays_to_model_xlator(delays, utype, "", tmodel, global);
        } else {
            retval = false;
        }
    } else {
        retval = false;
    }
    set_current_tmodel(nullptr);
    return retval;
}

// udevices.c:3472-3489
std::string TranslationContext::get_name_hilo(const std::string& tok_str) {
    if (eq(tok_str, "$d_hi")) {
        add_drive_hilo_ = true;
        return "hilo_drive___1";
    } else if (eq(tok_str, "$d_lo")) {
        add_drive_hilo_ = true;
        return "hilo_drive___0";
    }
    return tok_str;
}

// udevices.c:1829-1869
bool TranslationContext::gen_timing_model(const std::string& tmodel, const std::string& utype,
                                          const std::string& xspice, const std::string& newname,
                                          Xlator& xlp) {
    /*
      tmodel is the name of the pspice model of type utype.
      If the model is found in the model_xlatorp list, the delays are used.
      A new xspice model is created using newname and xspice(d_and etc.):
        .model <newname> <xspice>[<delays>]  where <delays> maybe zero/blank.
    */
    XlateData xin;
    if (eq(utype, "ugff")) {
        xin = create_xlate_model("", utype, xspice, tmodel);
    } else {
        xin = create_xlate_model("", utype, "", tmodel);
    }
    const XlateData* xout = find_in_model_xlator(xin, false);  // local timing model
    if (!xout) xout = find_in_model_xlator(xin, true);         // global timing model
    if (xout) {
        std::string s1;
        if (!xout->delays.empty()) {
            s1 = tprintf(".model %s %s%s", newname.c_str(), xspice.c_str(), xout->delays.c_str());
        } else {
            s1 = tprintf(".model %s %s", newname.c_str(), xspice.c_str());
        }
        add_xlator(xlp, create_xlate_translated(s1));
        return true;
    }
    missing_tmodel_ = true;
    return false;
}

}  // namespace neospice::udevices
