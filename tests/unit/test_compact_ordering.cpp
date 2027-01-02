// Ordering on compact arrays (src/solver/order.cpp) takes the pivots of the linked
// lists of Sparse 1.3 and gives factors with the same bits.
#include "solver/matrix.hpp"
#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <utility>
#include <vector>

using neospice::solver::SparseError;
using neospice::solver::SparseMatrix;

namespace {

using Places = std::vector<std::pair<int32_t, int32_t>>;

struct Kind {
    double density = 0.1;
    double missing_diagonal = 0.0;
    double zero = 0.0;      // share of elements with the value 0
    double tiny = 0.0;      // share of diagonals of 1e-15
    double not_a_number = 0.0;
    bool few_values = false;  // equal magnitudes, so that ties decide
    double large = 0.0;       // share of elements 10,000 times larger
};

Places random_places(std::mt19937& random, int n, const Kind& kind) {
    std::uniform_real_distribution<double> chance(0.0, 1.0);
    Places places;
    for (int32_t i = 1; i <= n; ++i)
        for (int32_t j = 1; j <= n; ++j)
            if (i == j ? chance(random) >= kind.missing_diagonal : chance(random) < kind.density)
                places.emplace_back(i, j);
    return places;
}

std::vector<double> random_values(std::mt19937& random, const Places& places, const Kind& kind) {
    std::uniform_real_distribution<double> chance(0.0, 1.0), value(-2.0, 2.0);
    std::uniform_int_distribution<int> small(1, 3);
    std::vector<double> values;
    for (const auto& [row, col] : places) {
        double v = kind.few_values ? small(random) * (chance(random) < 0.5 ? -1.0 : 1.0) : value(random);
        if (row == col && !kind.few_values) v *= 3.0;
        if (chance(random) < kind.large) v *= 1e4;
        if (row == col && chance(random) < kind.tiny) v = 1e-15;
        if (chance(random) < kind.zero) v = 0.0;
        if (chance(random) < kind.not_a_number) v = std::numeric_limits<double>::quiet_NaN();
        values.push_back(v);
    }
    return values;
}

// One matrix, ordered by the lists or on compact arrays.
struct Subject {
    SparseMatrix matrix;
    std::vector<double*> elements;

    Subject(int n, const Places& places, bool compact) : matrix(n, false) {
        matrix.set_real();
        matrix.set_compact_ordering_from(compact ? 1 : std::numeric_limits<int32_t>::max());
        for (const auto& [row, col] : places) elements.push_back(matrix.get_element(row, col));
    }
    void load(const std::vector<double>& values) {
        matrix.clear_for_load();
        for (std::size_t k = 0; k < values.size(); ++k) *elements[k] = values[k];
    }
    std::vector<double> solve(bool transposed) {
        const auto n = static_cast<std::size_t>(matrix.size());
        std::vector<double> b(n + 1), x(n + 1, 0.0);
        for (std::size_t i = 1; i <= n; ++i) b[i] = 1.0 + static_cast<double>(i % 5);
        if (transposed) matrix.solve_transposed(b.data(), x.data());
        else matrix.solve(b.data(), x.data());
        return x;
    }
};

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::memcmp(&a[i], &b[i], sizeof(double)) != 0 && !(std::isnan(a[i]) && std::isnan(b[i])))
            return false;
    return true;
}

// Returns whether both were factored.
bool expect_same(Subject& lists, Subject& compact, SparseError a, SparseError b) {
    EXPECT_EQ(static_cast<int>(a), static_cast<int>(b));
    EXPECT_EQ(lists.matrix.int_to_ext_rows(), compact.matrix.int_to_ext_rows());
    EXPECT_EQ(lists.matrix.int_to_ext_cols(), compact.matrix.int_to_ext_cols());
    EXPECT_EQ(lists.matrix.element_count(), compact.matrix.element_count());
    EXPECT_EQ(lists.matrix.fillin_count(), compact.matrix.fillin_count());
    EXPECT_EQ(lists.matrix.where_singular(), compact.matrix.where_singular());
    if (is_fatal(a) || is_fatal(b)) return false;
    for (bool transposed : {false, true})
        EXPECT_TRUE(same_bits(lists.solve(transposed), compact.solve(transposed)));
    return true;
}

// Order, factor again with other values, and order again from the step where a
// reused pivot is too small. Returns how many of the three were factored.
int compare(unsigned seed, int n, const Kind& kind, bool preorder = false) {
    std::mt19937 random(seed);
    const Places places = random_places(random, n, kind);
    Subject lists(n, places, false), compact(n, places, true);
    int factored = 0;
    for (int pass = 0; pass < 3; ++pass) {
        Kind now = kind;
        if (pass == 2) now.tiny = 0.2;
        const auto values = random_values(random, places, now);
        SparseError result[2];
        int k = 0;
        for (Subject* s : {&lists, &compact}) {
            s->load(values);
            if (pass == 0 && preorder) s->matrix.mna_preorder();
            result[k++] = pass == 1 ? s->matrix.factor()
                                    : s->matrix.order_and_factor(nullptr, 1e-3, 1e-13, true);
        }
        factored += expect_same(lists, compact, result[0], result[1]);
        if (testing::Test::HasFailure()) {
            ADD_FAILURE() << "seed " << seed << " size " << n << " pass " << pass;
            return factored;
        }
    }
    return factored;
}

int compare_many(const Kind& kind, bool preorder = false) {
    int factored = 0;
    for (unsigned seed = 0; seed < 400 && !testing::Test::HasFailure(); ++seed)
        factored += compare(seed, 2 + static_cast<int>(seed % 59), kind, preorder);
    return factored;
}

}  // namespace

TEST(CompactOrdering, RandomMatrices) {
    EXPECT_GT(compare_many({.density = 0.02}), 1000);
    EXPECT_GT(compare_many({.density = 0.08}), 1000);
    EXPECT_GT(compare_many({.density = 0.4}), 1000);
}

TEST(CompactOrdering, TiesAndExactZeros) {
    EXPECT_GT(compare_many({.density = 0.06, .few_values = true}), 600);
    EXPECT_GT(compare_many({.density = 0.10, .zero = 0.2, .few_values = true}), 300);
    // The quick search finds no diagonal pivot, so the two slower ones run.
    EXPECT_GT(compare_many({.density = 0.10, .few_values = true, .large = 0.1}), 600);
    EXPECT_GT(compare_many({.density = 0.15, .missing_diagonal = 0.5, .few_values = true, .large = 0.3}), 300);
}

TEST(CompactOrdering, MissingAndTinyDiagonals) {
    EXPECT_GT(compare_many({.density = 0.10, .missing_diagonal = 0.3}), 300);
    EXPECT_GT(compare_many({.density = 0.10, .missing_diagonal = 0.3, .few_values = true}, true), 300);
    EXPECT_GT(compare_many({.density = 0.10, .tiny = 0.3}), 600);
    EXPECT_GT(compare_many({.density = 0.30, .missing_diagonal = 1.0}), 300);
}

TEST(CompactOrdering, SingularMatrices) {
    compare_many({.density = 0.02, .missing_diagonal = 0.5});
    compare_many({.density = 0.02, .zero = 0.5});
}

TEST(CompactOrdering, NotANumber) {
    compare_many({.density = 0.10, .not_a_number = 0.02});
    compare_many({.density = 0.10, .missing_diagonal = 0.2, .not_a_number = 0.05, .few_values = true});
}

// order_and_factor() keeps good pivots. After a factor() it tests them on the packed
// arrays, without one on the lists.
TEST(CompactOrdering, ReusedPivotsAreTestedAsOnTheLists) {
    int kept = 0, renewed = 0;
    for (const double large : {0.0, 0.02, 0.3})
        for (unsigned seed = 0; seed < 300; ++seed) {
            const Kind kind{.density = 0.08, .not_a_number = seed % 10 == 0 ? 0.01 : 0.0, .large = large};
            std::mt19937 random(seed);
            const int n = 2 + static_cast<int>(seed % 59);
            const Places places = random_places(random, n, kind);
            const auto first = random_values(random, places, {}), second = random_values(random, places, kind);
            Subject lists(n, places, false), packed(n, places, false);
            SparseError result[2];
            int k = 0;
            std::vector<int32_t> rows;
            for (Subject* s : {&lists, &packed}) {
                s->load(first);
                ASSERT_FALSE(is_fatal(s->matrix.order_and_factor(nullptr, 1e-3, 1e-13, true)));
                rows = s->matrix.int_to_ext_rows();
                if (s == &packed) {
                    s->load(first);
                    ASSERT_FALSE(is_fatal(s->matrix.factor()));
                }
                s->load(second);
                result[k++] = s->matrix.order_and_factor(nullptr, 1e-3, 1e-13, true);
            }
            (rows == packed.matrix.int_to_ext_rows() ? kept : renewed)++;
            expect_same(lists, packed, result[0], result[1]);
            ASSERT_FALSE(HasFailure()) << "seed " << seed << " large " << large;
        }
    EXPECT_GT(kept, 200);
    EXPECT_GT(renewed, 50);
}
