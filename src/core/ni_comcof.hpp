// SPDX-License-Identifier: BSD-3-Clause
// See NOTICE and CREDITS.md for full attribution.
//
// Gear coefficients of ngspice 47's NIcomCof (src/maths/ni/nicomcof.c).
#pragma once

#include "core/types.hpp"

namespace neospice {

/// Sets ctx.ag for the Gear method from ctx.order, ctx.delta and
/// ctx.delta_old. The elimination runs in nicomcof.c's operation order: the
/// closed form of order 2 differs from it in the last digits, which is enough
/// to change the time points of a long run.
inline void gear_coefficients(IntegratorCtx& ctx) {
    constexpr int kMaxOrder = 6;
    const int order = ctx.order < 1 ? 1 : (ctx.order > kMaxOrder ? kMaxOrder : ctx.order);
    double mat[kMaxOrder + 1][kMaxOrder + 1];

    for (double& a : ctx.ag) a = 0.0;
    ctx.ag[1] = -1 / ctx.delta;

    // Corrector matrix, from (sum of h's)/h(final).
    for (int i = 0; i <= order; ++i) mat[0][i] = 1;
    for (int i = 1; i <= order; ++i) mat[i][0] = 0;
    double arg = 0;
    for (int i = 1; i <= order; ++i) {
        arg += ctx.delta_old[i - 1];
        double arg1 = 1;
        for (int j = 1; j <= order; ++j) {
            arg1 *= arg / ctx.delta;
            mat[j][i] = arg1;
        }
    }
    // LU decomposition; the first column is 1 0 0 ..., so row 0 is skipped.
    for (int i = 1; i <= order; ++i) {
        for (int j = i + 1; j <= order; ++j) {
            mat[j][i] /= mat[i][i];
            for (int k = i + 1; k <= order; ++k) mat[j][k] -= mat[j][i] * mat[i][k];
        }
    }
    // Forward substitution.
    for (int i = 1; i <= order; ++i)
        for (int j = i + 1; j <= order; ++j) ctx.ag[j] = ctx.ag[j] - mat[j][i] * ctx.ag[i];
    // Backward substitution.
    ctx.ag[order] /= mat[order][order];
    for (int i = order - 1; i >= 0; --i) {
        for (int j = i + 1; j <= order; ++j) ctx.ag[i] = ctx.ag[i] - mat[i][j] * ctx.ag[j];
        ctx.ag[i] /= mat[i][i];
    }
}

} // namespace neospice
