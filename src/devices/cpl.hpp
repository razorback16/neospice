#pragma once
#include "devices/device.hpp"
#include "parser/model_cards.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace neospice {

/// The CPL model parameters (ngspice 47 cpl/cplmpar.c). The matrices are
/// given per unit length as the upper triangle, row by row. CPLsetup requires
/// every parameter.
struct CplModel {
    std::string name;
    std::vector<double> r, l, g, c;
    double length = 0.0;
    bool length_given = false;
};

/// Converts a .model card of type CPL, or of type TXL for a Y card that runs
/// as a line of dimension 1. Throws UnsupportedInputError for a model with
/// TEMPER expressions.
CplModel to_cpl_model(const ModelCard& card);

/// Coupled lossy transmission lines (P element with a CPL model), translated
/// from ngspice 47 spicelib/devices/cpl. The history of the lines, a list of
/// global nodes and the work arrays in the C code, belongs to the instance and
/// starts empty at every transient run.
class CplLine : public Device {
public:
    /// MAX_CP_TX_LINES of cpldefs.h.
    static constexpr int max_dimension = 8;

    /// `length` overrides the model length when `length_given`. Throws
    /// ParseError for the parameter sets CPLsetup refuses.
    CplLine(std::string name, std::vector<int32_t> pos, std::vector<int32_t> neg,
            bool length_given, double length, std::shared_ptr<const CplModel> model);

    NgspiceDeviceType ngspice_device_type() const override { return NgspiceDeviceType::cpl; }
    std::string device_type() const override { return "P"; }
    bool has_trunc() const override { return false; }
    std::vector<int32_t> external_nodes() const override;
    int32_t extra_vars() const override { return 2 * dim_; }
    void assign_branch_index(int32_t& next) override;
    std::vector<std::pair<std::string, int32_t>> published_port_currents() const override;
    std::vector<std::string> output_currents() const override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                  std::span<double> rhs) override;
    void start_transient() override;
    const char* no_ac_load_reason() const override;

    int dimension() const { return dim_; }
    double length() const { return length_; }
    const CplModel& model() const { return *model_; }
    /// Delay of a mode in seconds.
    double delay(int mode) const { return taul_[static_cast<std::size_t>(mode)] * 1e-12; }

private:
    using Row = std::array<double, max_dimension>;
    using Square = std::array<Row, max_dimension>;

    // TMS (cpldefs.h) without its convolutions: h(s) = aten + sum c/(s - x),
    // with a pair of conjugate poles in terms 1 and 2 when `pair`.
    struct Transfer {
        bool pair = false;
        double aten = 0.0;
        double sum = 0.0;  // h1C, h2C, h3C: the sum of the residues
        std::array<double, 3> c{}, x{};
    };
    struct Convolution {
        std::array<double, 3> i{}, o{};
    };
    // The part of CPLine that changes during a run.
    struct State {
        bool ext = false;  // a delayed point lies in the current step
        Row ratio{};
        std::vector<Convolution> h1, h2, h3;
        std::vector<std::array<double, 3>> h1e;
        int64_t vi_head = 0;  // number of the first history point in use
    };
    // Times and delays are in picoseconds.
    struct Point {
        int64_t time = 0;
        Row v_i{}, v_o{}, i_i{}, i_o{};
    };
    // The history one delay of each mode before two times.
    struct Delayed {
        Square v1_i, v2_i, i1_i, i2_i, v1_o, v2_o, i1_o, i2_o;
    };
    struct Setup;

    std::size_t at2(int i, int j) const { return static_cast<std::size_t>(i * dim_ + j); }
    std::size_t at3(int i, int j, int k) const {
        return static_cast<std::size_t>((i * dim_ + j) * dim_ + k);
    }
    void reset() override;
    void start(const std::vector<double>& voltages);
    void copy_state(State& to, const State& from);
    void update_cnv(double h);
    void update_delayed_cnv(double h);
    bool delayed_values(int64_t t1, int64_t t2, State& cp, Delayed& d, Row& ratio) const;
    bool right_consts(State& cp, int64_t t, int64_t time, double h, double h1, Row& ff, Row& gg,
                      Row& ratio);
    const Point& point(int64_t k) const { return history_[static_cast<std::size_t>(k - base_)]; }
    int64_t tail() const { return base_ + static_cast<int64_t>(history_.size()) - 1; }

    int dim_;
    std::vector<int32_t> pos_, neg_;
    double length_;
    std::shared_ptr<const CplModel> model_;
    std::vector<int32_t> ibr1_, ibr2_;

    // The lines as ReadCpL leaves them.
    Row dc_resistance_{};
    Row taul_{};
    std::vector<Transfer> h1_;       // [equation][node]
    std::vector<Transfer> h2_, h3_;  // [equation][node][mode]
    bool complete_ = true;  // no transfer function is missing (a null TMS in 47)

    State cp_, cp2_;  // at the last history point, and at the current iterate
    Row dc1_{}, dc2_{};        // voltages before time 0
    Row dc_i1_{}, dc_i2_{};    // currents before time 0
    Row node_v_i_{}, node_v_o_{};    // NODE V of the ends
    Row node_dv_i_{}, node_dv_o_{};  // NODE dv, V/ps
    std::deque<Point> history_;
    int64_t base_ = 0;  // number of history_[0]

    std::vector<MatrixOffset> ibr1_ibr1_, ibr2_ibr2_, pos_ibr1_, neg_ibr2_;
    std::vector<MatrixOffset> pos_pos_, neg_neg_, neg_pos_, pos_neg_;
    std::vector<MatrixOffset> ibr1_pos_, ibr2_neg_, ibr1_neg_, ibr2_pos_, ibr1_ibr2_, ibr2_ibr1_;
};

} // namespace neospice
