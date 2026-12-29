// Translated from ngspice 47 src/xspice/icm/analog/ota/cfunc.mod (cm_ota) and
// ifspec.ifs.
// Public Domain - 20 Mar 2026 Seth Hillbrand.
//
// Analog only: `inp` (%gd) and `out` (%g), both input and output. The noise
// call registers eight generators with cm_noise_add_source (MIFnoise,
// event/mif_noise.cpp).
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;
using event::MifNoiseSource;

// ifspec.ifs: connection and parameter positions.
constexpr int kInp = 0;
constexpr int kOut = 1;
constexpr int kGm = 0;
constexpr int kRout = 1;
constexpr int kRin = 2;
constexpr int kEn = 3;
constexpr int kInNoise = 4;
constexpr int kEnk = 5;
constexpr int kInk = 6;
constexpr int kIncm = 7;
constexpr int kIncmk = 8;

class Ota final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        const double gm_val = ctx.param_real(kGm);
        const double rout = ctx.param_real(kRout);
        const double rin = ctx.param_real(kRin);

        if (ctx.analysis() == Analysis::Noise) {
            noise(ctx, gm_val);
            return;
        }

        if (ctx.analysis() != Analysis::Ac) {
            const double v_in = ctx.input(kInp);
            const double v_out = ctx.input(kOut);

            ctx.output(kOut) = gm_val * v_in + v_out / rout;
            ctx.partial(kOut, 0, kInp, 0) = gm_val;
            ctx.partial(kOut, 0, kOut, 0) = 1.0 / rout;

            ctx.output(kInp) = v_in / rin;
            ctx.partial(kInp, 0, kInp, 0) = 1.0 / rin;
        } else {
            ctx.ac_gain(kOut, 0, kInp, 0) = {gm_val, 0.0};
            ctx.ac_gain(kOut, 0, kOut, 0) = {1.0 / rout, 0.0};
            ctx.ac_gain(kInp, 0, kInp, 0) = {1.0 / rin, 0.0};
        }
    }

private:
    static void noise(CallContext& ctx, double gm_val) {
        const int src_en_w = ctx.noise_add_source("en_white", kOut, 0, MifNoiseSource::Current);
        const int src_en_f = ctx.noise_add_source("en_flicker", kOut, 0, MifNoiseSource::Current);
        const int src_in_w = ctx.noise_add_source("in_white", kInp, 0, MifNoiseSource::Current);
        const int src_in_f = ctx.noise_add_source("in_flicker", kInp, 0, MifNoiseSource::Current);
        // Common-mode current noise: one source from each input pin to ground.
        const int src_icm_pw =
            ctx.noise_add_source("incm_p_white", kInp, 0, MifNoiseSource::CurrentPos);
        const int src_icm_pf =
            ctx.noise_add_source("incm_p_flicker", kInp, 0, MifNoiseSource::CurrentPos);
        const int src_icm_nw =
            ctx.noise_add_source("incm_n_white", kInp, 0, MifNoiseSource::CurrentNeg);
        const int src_icm_nf =
            ctx.noise_add_source("incm_n_flicker", kInp, 0, MifNoiseSource::CurrentNeg);

        if (ctx.noise_registering()) return;

        const double en = ctx.param_real(kEn);
        const double in_n = ctx.param_real(kInNoise);
        const double enk_val = ctx.param_real(kEnk);
        const double ink_val = ctx.param_real(kInk);
        const double incm = ctx.param_real(kIncm);
        const double incmk_val = ctx.param_real(kIncmk);
        const double f = ctx.noise_freq();

        // en at the output, as a current: (en gm)^2 A^2/Hz.
        ctx.noise_density(src_en_w) = en * en * gm_val * gm_val;
        ctx.noise_density(src_en_f) =
            (enk_val > 0 && f > 0) ? en * en * gm_val * gm_val * enk_val / f : 0.0;

        ctx.noise_density(src_in_w) = in_n * in_n;
        ctx.noise_density(src_in_f) = (ink_val > 0 && f > 0) ? in_n * in_n * ink_val / f : 0.0;

        const double incm_f = (incmk_val > 0 && f > 0) ? incm * incm * incmk_val / f : 0.0;
        ctx.noise_density(src_icm_pw) = incm * incm;
        ctx.noise_density(src_icm_pf) = incm_f;
        ctx.noise_density(src_icm_nw) = incm * incm;
        ctx.noise_density(src_icm_nf) = incm_f;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_ota() { return std::make_unique<Ota>(); }

}  // namespace neospice::xspice_analog
