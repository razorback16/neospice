/**********
Approximate minimum degree (AMD) ordering.

Port of SuiteSparse AMD (amd_order, amd_valid, amd_preprocess, amd_aat,
amd_1, amd_2, amd_postorder, amd_post_tree) for 32-bit indices, with the
default controls (dense = 10 * sqrt(n), aggressive absorption on). The
statistics-only Info output and debug checks are omitted; the ordering is
unchanged.

AMD, Copyright (c) 1996-2022, Timothy A. Davis, Patrick R. Amestoy, and
Iain S. Duff. All Rights Reserved. SPDX-License-Identifier: BSD-3-Clause.
See NOTICE and CREDITS.md for the full license text.
**********/

#include "core/amd.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace neospice {

namespace {

using Int = int32_t;
using UInt = uint32_t;

constexpr Int EMPTY = -1;
constexpr Int FLIP(Int i) { return -i - 2; }

constexpr double kDefaultDense = 10.0;
constexpr bool kDefaultAggressive = true;

enum class Validity { kOk, kJumbled, kInvalid };

// amd_valid: column pointers monotone, row indices in range. Unsorted or
// duplicate row indices are acceptable but require preprocessing.
Validity amd_valid(Int n, const Int* Ap, const Int* Ai) {
    if (Ap[0] != 0 || Ap[n] < 0) return Validity::kInvalid;
    Validity result = Validity::kOk;
    for (Int j = 0; j < n; ++j) {
        const Int p1 = Ap[j], p2 = Ap[j + 1];
        if (p1 > p2) return Validity::kInvalid;
        Int ilast = EMPTY;
        for (Int p = p1; p < p2; ++p) {
            const Int i = Ai[p];
            if (i < 0 || i >= n) return Validity::kInvalid;
            if (i <= ilast) result = Validity::kJumbled;
            ilast = i;
        }
    }
    return result;
}

// amd_preprocess: R = pattern of A' with sorted, unique row indices.
void amd_preprocess(Int n, const Int* Ap, const Int* Ai, Int* Rp, Int* Ri,
                    Int* W, Int* Flag) {
    for (Int i = 0; i < n; ++i) {
        W[i] = 0;
        Flag[i] = EMPTY;
    }
    for (Int j = 0; j < n; ++j) {
        const Int p2 = Ap[j + 1];
        for (Int p = Ap[j]; p < p2; ++p) {
            const Int i = Ai[p];
            if (Flag[i] != j) {
                W[i]++;
                Flag[i] = j;
            }
        }
    }
    Rp[0] = 0;
    for (Int i = 0; i < n; ++i) Rp[i + 1] = Rp[i] + W[i];
    for (Int i = 0; i < n; ++i) {
        W[i] = Rp[i];
        Flag[i] = EMPTY;
    }
    for (Int j = 0; j < n; ++j) {
        const Int p2 = Ap[j + 1];
        for (Int p = Ap[j]; p < p2; ++p) {
            const Int i = Ai[p];
            if (Flag[i] != j) {
                Ri[W[i]++] = j;
                Flag[i] = j;
            }
        }
    }
}

// amd_aat: Len[k] = number of off-diagonal entries in column k of A+A'.
// Returns nnz(A+A') excluding the diagonal. Tp is workspace.
size_t amd_aat(Int n, const Int* Ap, const Int* Ai, Int* Len, Int* Tp) {
    for (Int k = 0; k < n; ++k) {
        Tp[k] = EMPTY;
        Len[k] = 0;
    }
    for (Int k = 0; k < n; ++k) {
        const Int p1 = Ap[k], p2 = Ap[k + 1];
        Int p;
        for (p = p1; p < p2;) {
            // Entry A(j,k) in the strictly upper triangular part.
            const Int j = Ai[p];
            if (j < k) {
                Len[j]++;
                Len[k]++;
                p++;
            } else if (j == k) {
                p++;
                break;
            } else {
                break;
            }
            // Scan the lower triangular part of column j up to row k.
            const Int pj2 = Ap[j + 1];
            Int pj;
            for (pj = Tp[j]; pj < pj2;) {
                const Int i = Ai[pj];
                if (i < k) {
                    Len[i]++;
                    Len[j]++;
                    pj++;
                } else if (i == k) {
                    pj++;
                    break;
                } else {
                    break;
                }
            }
            Tp[j] = pj;
        }
        Tp[k] = p;
    }
    // Remaining lower triangular entries with no upper counterpart.
    for (Int j = 0; j < n; ++j) {
        for (Int pj = Tp[j]; pj < Ap[j + 1]; ++pj) {
            const Int i = Ai[pj];
            Len[i]++;
            Len[j]++;
        }
    }
    size_t nzaat = 0;
    for (Int k = 0; k < n; ++k) nzaat += static_cast<size_t>(Len[k]);
    return nzaat;
}

Int clear_flag(Int wflg, Int wbig, Int* W, Int n) {
    if (wflg < 2 || wflg >= wbig) {
        for (Int x = 0; x < n; ++x)
            if (W[x] != 0) W[x] = 1;
        wflg = 2;
    }
    // At this point W[0..n-1] < wflg holds.
    return wflg;
}

Int amd_post_tree(Int root, Int k, Int* Child, const Int* Sibling, Int* Order,
                  Int* Stack) {
    Int head = 0;
    Stack[0] = root;
    while (head >= 0) {
        const Int i = Stack[head];
        if (Child[i] != EMPTY) {
            // Push the children in reverse order so the first is on top.
            for (Int f = Child[i]; f != EMPTY; f = Sibling[f]) head++;
            Int h = head;
            for (Int f = Child[i]; f != EMPTY; f = Sibling[f]) Stack[h--] = f;
            Child[i] = EMPTY;
        } else {
            head--;
            Order[i] = k++;
        }
    }
    return k;
}

// amd_postorder: postorder the assembly tree, placing each node's largest
// child (by front size) last.
void amd_postorder(Int nn, const Int* Parent, const Int* Nv, const Int* Fsize,
                   Int* Order, Int* Child, Int* Sibling, Int* Stack) {
    for (Int j = 0; j < nn; ++j) {
        Child[j] = EMPTY;
        Sibling[j] = EMPTY;
    }
    for (Int j = nn - 1; j >= 0; --j) {
        if (Nv[j] > 0) {
            const Int parent = Parent[j];
            if (parent != EMPTY) {
                Sibling[j] = Child[parent];
                Child[parent] = j;
            }
        }
    }
    for (Int i = 0; i < nn; ++i) {
        if (Nv[i] > 0 && Child[i] != EMPTY) {
            Int fprev = EMPTY, maxfrsize = EMPTY, bigfprev = EMPTY, bigf = EMPTY;
            for (Int f = Child[i]; f != EMPTY; f = Sibling[f]) {
                const Int frsize = Fsize[f];
                if (frsize >= maxfrsize) {
                    maxfrsize = frsize;
                    bigfprev = fprev;
                    bigf = f;
                }
                fprev = f;
            }
            const Int fnext = Sibling[bigf];
            if (fnext != EMPTY) {
                // Move the biggest child to the end of the list.
                if (bigfprev == EMPTY)
                    Child[i] = fnext;
                else
                    Sibling[bigfprev] = fnext;
                Sibling[bigf] = EMPTY;
                Sibling[fprev] = bigf;
            }
        }
    }
    for (Int i = 0; i < nn; ++i) Order[i] = EMPTY;
    Int k = 0;
    for (Int i = 0; i < nn; ++i)
        if (Parent[i] == EMPTY && Nv[i] > 0)
            k = amd_post_tree(i, k, Child, Sibling, Order, Stack);
}

// amd_2: the quotient-graph approximate minimum degree algorithm. On input,
// Iw[Pe[i] .. Pe[i]+Len[i]-1] holds the pattern of row/column i of A+A'
// (no diagonal), Iw has iwlen entries and pfree marks its first free slot.
// On output, Last[k] = i means row/column i is the k-th pivot.
void amd_2(Int n, Int* Pe, Int* Iw, Int* Len, Int iwlen, Int pfree, Int* Nv,
           Int* Next, Int* Last, Int* Head, Int* Elen, Int* Degree, Int* W) {
    Int deg, degme, dext, lemax, e, elenme, eln, i, ilast, inext, j, jlast,
        jnext, k, knt1, knt2, knt3, lenj, ln, me, mindeg, nel, nleft, nvi, nvj,
        nvpiv, slenme, wbig, we, wflg, wnvi, ok, dense;
    UInt hash;
    Int p, p1, p2, p3, p4, pdst, pend, pj, pme, pme1, pme2, pn, psrc;

    me = EMPTY;
    mindeg = 0;
    nel = 0;
    lemax = 0;

    // Rows/columns with more than `dense` entries are ordered last.
    dense = static_cast<Int>(kDefaultDense * std::sqrt(static_cast<double>(n)));
    dense = std::max<Int>(16, dense);
    dense = std::min(n, dense);

    // ---- Initialize degree lists and eliminate dense and empty rows ----
    for (i = 0; i < n; ++i) {
        Last[i] = EMPTY;
        Head[i] = EMPTY;
        Next[i] = EMPTY;
        Nv[i] = 1;
        W[i] = 1;
        Elen[i] = 0;
        Degree[i] = Len[i];
    }
    wbig = std::numeric_limits<Int>::max() - n;
    wflg = clear_flag(0, wbig, W, n);

    for (i = 0; i < n; ++i) {
        deg = Degree[i];
        if (deg == 0) {
            // Empty row/column: eliminate now as a singleton element.
            Elen[i] = FLIP(1);
            nel++;
            Pe[i] = EMPTY;
            W[i] = 0;
        } else if (deg > dense) {
            // Dense row/column: absorbed into the root of the tree at the end.
            Nv[i] = 0;
            Elen[i] = EMPTY;
            nel++;
            Pe[i] = EMPTY;
        } else {
            inext = Head[deg];
            if (inext != EMPTY) Last[inext] = i;
            Next[i] = inext;
            Head[deg] = i;
        }
    }

    // ---- Main loop: eliminate one supervariable per iteration ----
    while (nel < n) {
        // Pivot: a variable of minimum approximate degree.
        for (deg = mindeg; deg < n; ++deg) {
            me = Head[deg];
            if (me != EMPTY) break;
        }
        mindeg = deg;
        inext = Next[me];
        if (inext != EMPTY) Last[inext] = EMPTY;
        Head[deg] = inext;

        elenme = Elen[me];
        nvpiv = Nv[me];
        nel += nvpiv;

        // Construct the new element Lme in place or at the end of Iw.
        Nv[me] = -nvpiv;
        degme = 0;

        if (elenme == 0) {
            // Construct Lme in place from the variables adjacent to me.
            pme1 = Pe[me];
            pme2 = pme1 - 1;
            for (p = pme1; p <= pme1 + Len[me] - 1; ++p) {
                i = Iw[p];
                nvi = Nv[i];
                if (nvi > 0) {
                    degme += nvi;
                    Nv[i] = -nvi;
                    Iw[++pme2] = i;
                    ilast = Last[i];
                    inext = Next[i];
                    if (inext != EMPTY) Last[inext] = ilast;
                    if (ilast != EMPTY)
                        Next[ilast] = inext;
                    else
                        Head[Degree[i]] = inext;
                }
            }
        } else {
            // Construct Lme at the end of Iw from me's elements and variables.
            p = Pe[me];
            pme1 = pfree;
            slenme = Len[me] - elenme;
            for (knt1 = 1; knt1 <= elenme + 1; ++knt1) {
                if (knt1 > elenme) {
                    e = me;
                    pj = p;
                    ln = slenme;
                } else {
                    e = Iw[p++];
                    pj = Pe[e];
                    ln = Len[e];
                }
                for (knt2 = 1; knt2 <= ln; ++knt2) {
                    i = Iw[pj++];
                    nvi = Nv[i];
                    if (nvi > 0) {
                        if (pfree >= iwlen) {
                            // Out of space: compress Iw.
                            Pe[me] = p;
                            Len[me] -= knt1;
                            if (Len[me] == 0) Pe[me] = EMPTY;
                            Pe[e] = pj;
                            Len[e] = ln - knt2;
                            if (Len[e] == 0) Pe[e] = EMPTY;
                            for (j = 0; j < n; ++j) {
                                pn = Pe[j];
                                if (pn >= 0) {
                                    Pe[j] = Iw[pn];
                                    Iw[pn] = FLIP(j);
                                }
                            }
                            psrc = 0;
                            pdst = 0;
                            pend = pme1 - 1;
                            while (psrc <= pend) {
                                j = FLIP(Iw[psrc++]);
                                if (j >= 0) {
                                    Iw[pdst] = Pe[j];
                                    Pe[j] = pdst++;
                                    lenj = Len[j];
                                    for (knt3 = 0; knt3 <= lenj - 2; ++knt3)
                                        Iw[pdst++] = Iw[psrc++];
                                }
                            }
                            // Move the partial Lme to the end of the used space.
                            p1 = pdst;
                            for (psrc = pme1; psrc <= pfree - 1; ++psrc)
                                Iw[pdst++] = Iw[psrc];
                            pme1 = p1;
                            pfree = pdst;
                            pj = Pe[e];
                            p = Pe[me];
                        }
                        degme += nvi;
                        Nv[i] = -nvi;
                        Iw[pfree++] = i;
                        ilast = Last[i];
                        inext = Next[i];
                        if (inext != EMPTY) Last[inext] = ilast;
                        if (ilast != EMPTY)
                            Next[ilast] = inext;
                        else
                            Head[Degree[i]] = inext;
                    }
                }
                if (e != me) {
                    // Absorb element e into me.
                    Pe[e] = FLIP(me);
                    W[e] = 0;
                }
            }
            pme2 = pfree - 1;
        }

        Degree[me] = degme;
        Pe[me] = pme1;
        Len[me] = pme2 - pme1 + 1;
        Elen[me] = FLIP(nvpiv + degme);

        // ---- Compute |Le \ Lme| for all elements Le adjacent to Lme ----
        wflg = clear_flag(wflg, wbig, W, n);
        for (pme = pme1; pme <= pme2; ++pme) {
            i = Iw[pme];
            eln = Elen[i];
            if (eln > 0) {
                nvi = -Nv[i];
                wnvi = wflg - nvi;
                for (p = Pe[i]; p <= Pe[i] + eln - 1; ++p) {
                    e = Iw[p];
                    we = W[e];
                    if (we >= wflg)
                        we -= nvi;
                    else if (we != 0)
                        we = Degree[e] + wnvi;
                    W[e] = we;
                }
            }
        }

        // ---- Degree update and element absorption ----
        for (pme = pme1; pme <= pme2; ++pme) {
            i = Iw[pme];
            p1 = Pe[i];
            p2 = p1 + Elen[i] - 1;
            pn = p1;
            hash = 0;
            deg = 0;
            if (kDefaultAggressive) {
                for (p = p1; p <= p2; ++p) {
                    e = Iw[p];
                    we = W[e];
                    if (we != 0) {
                        dext = we - wflg;
                        if (dext > 0) {
                            deg += dext;
                            Iw[pn++] = e;
                            hash += static_cast<UInt>(e);
                        } else {
                            // Aggressive absorption: e is a subset of Lme.
                            Pe[e] = FLIP(me);
                            W[e] = 0;
                        }
                    }
                }
            } else {
                for (p = p1; p <= p2; ++p) {
                    e = Iw[p];
                    we = W[e];
                    if (we != 0) {
                        dext = we - wflg;
                        deg += dext;
                        Iw[pn++] = e;
                        hash += static_cast<UInt>(e);
                    }
                }
            }
            Elen[i] = pn - p1 + 1;

            // Scan the variables in the list of i.
            p3 = pn;
            p4 = p1 + Len[i];
            for (p = p2 + 1; p < p4; ++p) {
                j = Iw[p];
                nvj = Nv[j];
                if (nvj > 0) {
                    deg += nvj;
                    Iw[pn++] = j;
                    hash += static_cast<UInt>(j);
                }
            }

            if (Elen[i] == 1 && p3 == pn) {
                // Mass elimination: i is adjacent only to me.
                Pe[i] = FLIP(me);
                nvi = -Nv[i];
                degme -= nvi;
                nvpiv += nvi;
                nel += nvi;
                Nv[i] = 0;
                Elen[i] = EMPTY;
            } else {
                Degree[i] = std::min(Degree[i], deg);
                // Add me to the list of i and place i in a hash bucket.
                Iw[pn] = Iw[p3];
                Iw[p3] = Iw[p1];
                Iw[p1] = me;
                Len[i] = pn - p1 + 1;
                hash = hash % static_cast<UInt>(n);
                j = Head[hash];
                if (j <= EMPTY) {
                    // Degree list is empty; hash head is FLIP(j).
                    Next[i] = FLIP(j);
                    Head[hash] = FLIP(i);
                } else {
                    // Degree list is in use; Last[Head[hash]] is the hash head.
                    Next[i] = Last[j];
                    Last[j] = i;
                }
                Last[i] = static_cast<Int>(hash);
            }
        }

        Degree[me] = degme;

        // Clear the counter array W[e] for all elements.
        lemax = std::max(lemax, degme);
        wflg += lemax;
        wflg = clear_flag(wflg, wbig, W, n);

        // ---- Supervariable detection ----
        for (pme = pme1; pme <= pme2; ++pme) {
            i = Iw[pme];
            if (Nv[i] < 0) {
                hash = static_cast<UInt>(Last[i]);
                j = Head[hash];
                if (j == EMPTY) {
                    i = EMPTY;
                } else if (j < EMPTY) {
                    i = FLIP(j);
                    Head[hash] = EMPTY;
                } else {
                    i = Last[j];
                    Last[j] = EMPTY;
                }
                while (i != EMPTY && Next[i] != EMPTY) {
                    ln = Len[i];
                    eln = Elen[i];
                    for (p = Pe[i] + 1; p <= Pe[i] + ln - 1; ++p) W[Iw[p]] = wflg;
                    jlast = i;
                    j = Next[i];
                    while (j != EMPTY) {
                        ok = (Len[j] == ln) && (Elen[j] == eln);
                        for (p = Pe[j] + 1; ok && p <= Pe[j] + ln - 1; ++p)
                            if (W[Iw[p]] != wflg) ok = 0;
                        if (ok) {
                            // j is indistinguishable from i: absorb it.
                            Pe[j] = FLIP(i);
                            Nv[i] += Nv[j];
                            Nv[j] = 0;
                            Elen[j] = EMPTY;
                            j = Next[j];
                            Next[jlast] = j;
                        } else {
                            jlast = j;
                            j = Next[j];
                        }
                    }
                    wflg++;
                    i = Next[i];
                }
            }
        }

        // ---- Finalize the new element and restore degree lists ----
        p = pme1;
        nleft = n - nel;
        for (pme = pme1; pme <= pme2; ++pme) {
            i = Iw[pme];
            nvi = -Nv[i];
            if (nvi > 0) {
                Nv[i] = nvi;
                deg = Degree[i] + degme - nvi;
                deg = std::min(deg, nleft - nvi);
                inext = Head[deg];
                if (inext != EMPTY) Last[inext] = i;
                Next[i] = inext;
                Last[i] = EMPTY;
                Head[deg] = i;
                mindeg = std::min(mindeg, deg);
                Degree[i] = deg;
                Iw[p++] = i;
            }
        }
        Nv[me] = nvpiv;
        Len[me] = p - pme1;
        if (Len[me] == 0) {
            // No variables left in Lme: me is a root of the tree.
            Pe[me] = EMPTY;
            W[me] = 0;
        }
        if (elenme != 0) pfree = p;
    }

    // ---- Postordering ----
    for (i = 0; i < n; ++i) Pe[i] = FLIP(Pe[i]);
    for (i = 0; i < n; ++i) Elen[i] = FLIP(Elen[i]);

    // Point each absorbed variable directly at its principal element.
    for (i = 0; i < n; ++i) {
        if (Nv[i] == 0) {
            j = Pe[i];
            if (j == EMPTY) continue;  // dense variable
            while (Nv[j] == 0) j = Pe[j];
            e = j;
            j = i;
            while (Nv[j] == 0) {
                jnext = Pe[j];
                Pe[j] = e;
                j = jnext;
            }
        }
    }

    amd_postorder(n, Pe, Nv, Elen, W, Head, Next, Last);

    // Compute the output permutation.
    for (k = 0; k < n; ++k) {
        Head[k] = EMPTY;
        Next[k] = EMPTY;
    }
    for (e = 0; e < n; ++e) {
        k = W[e];
        if (k != EMPTY) Head[k] = e;
    }
    nel = 0;
    for (k = 0; k < n; ++k) {
        e = Head[k];
        if (e == EMPTY) break;
        Next[e] = nel;
        nel += Nv[e];
    }
    for (i = 0; i < n; ++i) {
        if (Nv[i] == 0) {
            e = Pe[i];
            if (e != EMPTY) {
                Next[i] = Next[e];
                Next[e]++;
            } else {
                Next[i] = nel++;  // dense variables are ordered last
            }
        }
    }
    for (i = 0; i < n; ++i) {
        k = Next[i];
        Last[k] = i;
    }
}

// amd_1: build the pattern of A+A' (no diagonal) in a workspace with elbow
// room, then order it with amd_2.
void amd_1(Int n, const Int* Ap, const Int* Ai, Int* P, Int* Pinv, Int* Len,
           Int slen, Int* S) {
    const Int iwlen = slen - 6 * n;
    Int* s = S;
    Int* Pe = s;     s += n;
    Int* Nv = s;     s += n;
    Int* Head = s;   s += n;
    Int* Elen = s;   s += n;
    Int* Degree = s; s += n;
    Int* W = s;      s += n;
    Int* Iw = s;

    // Nv and W are free until amd_2 runs.
    Int* Sp = Nv;
    Int* Tp = W;
    Int pfree = 0;
    for (Int j = 0; j < n; ++j) {
        Pe[j] = pfree;
        Sp[j] = pfree;
        pfree += Len[j];
    }
    for (Int p = 0; p < iwlen; ++p) Iw[p] = EMPTY;

    for (Int k = 0; k < n; ++k) {
        const Int p1 = Ap[k], p2 = Ap[k + 1];
        Int p;
        for (p = p1; p < p2;) {
            const Int j = Ai[p];
            if (j < k) {
                Iw[Sp[j]++] = k;
                Iw[Sp[k]++] = j;
                p++;
            } else if (j == k) {
                p++;
                break;
            } else {
                break;
            }
            const Int pj2 = Ap[j + 1];
            Int pj;
            for (pj = Tp[j]; pj < pj2;) {
                const Int i = Ai[pj];
                if (i < k) {
                    Iw[Sp[i]++] = j;
                    Iw[Sp[j]++] = i;
                    pj++;
                } else if (i == k) {
                    pj++;
                    break;
                } else {
                    break;
                }
            }
            Tp[j] = pj;
        }
        Tp[k] = p;
    }
    for (Int j = 0; j < n; ++j) {
        for (Int pj = Tp[j]; pj < Ap[j + 1]; ++pj) {
            const Int i = Ai[pj];
            Iw[Sp[i]++] = j;
            Iw[Sp[j]++] = i;
        }
    }

    amd_2(n, Pe, Iw, Len, iwlen, pfree, Nv, Pinv, P, Head, Elen, Degree, W);
}

}  // namespace

std::vector<int32_t> amd_ordering(int32_t n, const int32_t* col_ptr,
                                  const int32_t* row_idx) {
    if (n <= 0) return {};
    const Int nz = col_ptr[n];
    if (static_cast<size_t>(n) >= std::numeric_limits<Int>::max() / sizeof(Int) ||
        static_cast<size_t>(nz) >= std::numeric_limits<Int>::max() / sizeof(Int))
        throw std::length_error("amd_ordering: matrix too large");
    const Validity status = amd_valid(n, col_ptr, row_idx);
    if (status == Validity::kInvalid)
        throw std::invalid_argument("amd_ordering: invalid CSC matrix");

    std::vector<Int> P(n), Len(n), Pinv(n);
    const Int* Cp = col_ptr;
    const Int* Ci = row_idx;
    std::vector<Int> Rp, Ri;
    if (status == Validity::kJumbled) {
        // Order the sorted, duplicate-free transpose instead; A+A' is the same.
        Rp.resize(static_cast<size_t>(n) + 1);
        Ri.resize(static_cast<size_t>(std::max<Int>(nz, 1)));
        amd_preprocess(n, col_ptr, row_idx, Rp.data(), Ri.data(), Len.data(),
                       Pinv.data());
        Cp = Rp.data();
        Ci = Ri.data();
    }

    const size_t nzaat = amd_aat(n, Cp, Ci, Len.data(), P.data());
    // Workspace: A+A' plus 20% elbow room plus 7n.
    const size_t slen = nzaat + nzaat / 5 + 7 * static_cast<size_t>(n);
    if (slen >= static_cast<size_t>(std::numeric_limits<Int>::max()))
        throw std::length_error("amd_ordering: workspace too large");
    std::vector<Int> S(slen);
    amd_1(n, Cp, Ci, P.data(), Pinv.data(), Len.data(), static_cast<Int>(slen),
          S.data());
    return P;
}

}  // namespace neospice
