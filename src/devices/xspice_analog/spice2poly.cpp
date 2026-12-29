// Translated from ngspice 47 src/xspice/icm/spice2poly/icm_spice2poly/cfunc.mod
// (spice2poly) and ifspec.ifs, for an A card of the model. The SPICE2 POLY
// sources (E, F, G, H) are built by their own devices (spice2poly.hpp).
// Public Domain - Georgia Tech Research Corporation (XSPICE).
//
// Polynomial source: the output is the polynomial of the inputs with the
// coefficients of the SPICE 2G6 order (NXTPWR), times `m`. The DC partials are
// kept for the AC gains.
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <memory>
#include <vector>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kIn = 0;
constexpr int kOut = 1;
constexpr int kCoef = 0;
constexpr int kM = 1;
constexpr int kAcgains = 0;

/* Function evterm computes the value of x**n */
double evterm(double x, int n) {
    double product; /* Temporary accumlator for forming the product */

    product = 1.0;
    while (n > 0) {
        product *= x;
        n--;
    }

    return (product);
}

/* A literal translation of subroutine NXTPWR in SPICE 2G6 (the goto code of
   47, in its order). */
#define PWRSEQ(x) pwrseq[x - 1]

void nxtpwr(int* pwrseq, /* Array of exponents */
            int pdim) {
    int i;
    int k;
    int km1;
    int psum;

    if (pdim == 1) goto stmt80;
    k = pdim;
stmt10:
    if (PWRSEQ(k) != 0) goto stmt20;
    k = k - 1;
    if (k != 0) goto stmt10;
    goto stmt80;
stmt20:
    if (k == pdim) goto stmt30;
    PWRSEQ(k) = PWRSEQ(k) - 1;
    PWRSEQ(k + 1) = PWRSEQ(k + 1) + 1;
    goto stmt100;
stmt30:
    km1 = k - 1;
    for (i = 1; i <= km1; i++)
        if (PWRSEQ(i) != 0) goto stmt50;
    /*stmt40:*/ PWRSEQ(1) = PWRSEQ(pdim) + 1;
    PWRSEQ(pdim) = 0;
    goto stmt100;
stmt50:
    psum = 1;
    k = pdim;
stmt60:
    if (PWRSEQ(k - 1) >= 1) goto stmt70;
    psum = psum + PWRSEQ(k);
    PWRSEQ(k) = 0;
    k = k - 1;
    goto stmt60;
stmt70:
    PWRSEQ(k) = PWRSEQ(k) + psum;
    PWRSEQ(k - 1) = PWRSEQ(k - 1) - 1;
    goto stmt100;
stmt80:
    PWRSEQ(1) = PWRSEQ(1) + 1;

stmt100:
    return;
}
#undef PWRSEQ

class Spice2poly final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        int num_inputs; /* Number of inputs to model */
        int num_coefs;  /* Number of coefficients */

        int i; /* Counter */
        int j; /* Counter */
        int k; /* Counter */

        double sum;     /* Temporary for accumulating sum of terms */
        double product; /* Temporary for accumulating product */

        double mult; /* multplicator for G and F sources */

        /* Get number of input values */
        num_inputs = ctx.port_size(kIn);

        mult = ctx.param_real(kM);

        /* If this is the first call to the model, allocate the static variable */
        /* array */
        if (ctx.init()) {
            event::MifInstVarData& p = ctx.static_var_inst(kAcgains);
            p.size = num_inputs;
            p.element.assign(static_cast<std::size_t>(num_inputs), event::MifValue{});
            for (i = 0; i < num_inputs; i++) ctx.static_var(kAcgains, i).rvalue = 0.0;
        }

        /* If analysis type is AC, use the previously computed DC partials */
        /* for the AC gains */
        if (ctx.analysis() == Analysis::Ac) {
            for (i = 0; i < num_inputs; i++) {
                ctx.ac_gain(kOut, 0, kIn, i) = {ctx.static_var(kAcgains, i).rvalue, 0.0};
            }
            return;
        }

        /* Get input values and coefficients to local storage for faster access */
        std::vector<double> in(static_cast<std::size_t>(num_inputs));
        for (i = 0; i < num_inputs; i++) in[static_cast<std::size_t>(i)] = ctx.input(kIn, i);

        num_coefs = ctx.param_size(kCoef);

        std::vector<double> coef(static_cast<std::size_t>(num_coefs));
        for (i = 0; i < num_coefs; i++) coef[static_cast<std::size_t>(i)] = ctx.param_real(kCoef, i);

        /* Allocate the array of exponents used in computing the poly terms */
        std::vector<int> exp(static_cast<std::size_t>(num_inputs));

        /* Initialize the exponents to zeros */
        for (i = 0; i < num_inputs; i++) exp[static_cast<std::size_t>(i)] = 0;

        /* Compute the output of the source by summing the required products */
        for (i = 1, sum = coef[0]; i < num_coefs; i++) {
            /* Get the list of powers for the product terms in this term of the sum */
            nxtpwr(exp.data(), num_inputs);

            /* Form the product of the inputs taken to the required powers */
            for (j = 0, product = 1.0; j < num_inputs; j++)
                product *= evterm(in[static_cast<std::size_t>(j)], exp[static_cast<std::size_t>(j)]);

            /* Add the product times the appropriate coefficient into the sum */
            sum += coef[static_cast<std::size_t>(i)] * product;
        }
        ctx.output(kOut) = sum * mult;

        /* Compute and output the partials for each input */
        for (i = 0; i < num_inputs; i++) {
            /* Reinitialize the exponent list to zeros */
            for (j = 0; j < num_inputs; j++) exp[static_cast<std::size_t>(j)] = 0;

            /* Compute the partials by summing the required products */
            for (j = 1, sum = 0.0; j < num_coefs; j++) {
                /* Get the list of powers for the product terms in this term of the sum */
                nxtpwr(exp.data(), num_inputs);

                /* If power for input for which partial is being evaluated */
                /* is zero, the term is a constant, so the partial is zero */
                if (exp[static_cast<std::size_t>(i)] == 0) continue;

                /* Form the product of the inputs taken to the required powers */
                for (k = 0, product = 1.0; k < num_inputs; k++) {
                    const std::size_t ku = static_cast<std::size_t>(k);
                    /* If input is not the one for which the partial is being taken */
                    /* take the term to the specified exponent */
                    if (k != i)
                        product *= evterm(in[ku], exp[ku]);
                    /* else, take the derivative of this term as n*x**(n-1) */
                    else
                        product *= exp[ku] * evterm(in[ku], exp[ku] - 1);
                }

                /* Add the product times the appropriate coefficient into the sum */
                sum += coef[static_cast<std::size_t>(j)] * product;
            }

            ctx.partial(kOut, 0, kIn, i) = sum * mult;

            /* If this is DC analysis, save the partial for use as AC gain */
            /* value in an AC analysis */
            if (ctx.analysis() == Analysis::Dc) ctx.static_var(kAcgains, i).rvalue = sum * mult;
        }
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_spice2poly() { return std::make_unique<Spice2poly>(); }

}  // namespace neospice::xspice_analog
