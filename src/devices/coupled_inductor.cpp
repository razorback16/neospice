#include "devices/coupled_inductor.hpp"
#include "core/circuit.hpp"
#include <span>
#include <cmath>
#include <stdexcept>

namespace neospice {

CoupledInductor::CoupledInductor(std::string name, Inductor* l1, Inductor* l2, double coupling)
    : Device(std::move(name)), l1_(l1), l2_(l2), coupling_(coupling)
{
    if (!l1 || !l2)
        throw std::invalid_argument("CoupledInductor: null inductor pointer");
    // ngspice 47 takes any coefficient (mutparam.c). MUTtemp only reports
    // |k| > 1 as part of its inductive-system check.
    compute_mutual();
    // indload.c mutual loop: each inductor's flux gains M times the
    // partner's branch current.
    l1_->add_mutual(&mutual_, l2_);
    l2_->add_mutual(&mutual_, l1_);
}

void CoupledInductor::compute_mutual() {
    // muttemp.c
    const double ind1 = l1_->induct();
    const double ind2 = l2_->induct();
    mutual_ = coupling_ * std::sqrt(std::fabs(ind1 * ind2));
}

void CoupledInductor::process_temperature(double /*sim_temp*/, double /*sim_tnom*/) {
    compute_mutual();
}

void CoupledInductor::stamp_pattern(SparsityBuilder& builder) const {
    int32_t br1 = l1_->branch_index();
    int32_t br2 = l2_->branch_index();
    if (br1 < 0 || br2 < 0) {
        throw std::logic_error("CoupledInductor::stamp_pattern called before inductors have branch indices");
    }
    builder.add(br1, br2);
    builder.add(br2, br1);
}

void CoupledInductor::assign_offsets(const SparsityPattern& pattern) {
    int32_t br1 = l1_->branch_index();
    int32_t br2 = l2_->branch_index();
    off_br1_br2_ = pattern.offset(br1, br2);
    off_br2_br1_ = pattern.offset(br2, br1);
}

void CoupledInductor::evaluate(const std::vector<double>& /*voltages*/,
                                NumericMatrix& mat, std::span<double> /*rhs*/) {
    // indload.c stamps the mutual term in every mode. CKTag[0] is 0 outside
    // a transient time point (dctran.c and optran.c clear it).
    const IntegratorCtx* ic = tls_integrator_ctx;
    if (!ic) return;
    add_if_valid(mat, off_br1_br2_, -mutual_ * ic->ag[0]);
    add_if_valid(mat, off_br2_br1_, -mutual_ * ic->ag[0]);
}

void CoupledInductor::ac_stamp(const std::vector<double>& /*voltages*/,
                                NumericMatrix& G, NumericMatrix& C) {
    (void)G;
    // mutacld.c: the imaginary parts at (br1, br2) and (br2, br1) take
    // -omega * M, i.e. -M in the C matrix.
    add_if_valid(C, off_br1_br2_, -mutual_);
    add_if_valid(C, off_br2_br1_, -mutual_);
}

} // namespace neospice
