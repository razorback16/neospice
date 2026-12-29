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

class Circuit;

/// The TXL model parameters (ngspice 47 txl/txlmpar.c). TXLsetup requires
/// every one of them.
struct TxlModel {
    std::string name;
    double r = 0.0, l = 0.0, g = 0.0, c = 0.0;  // per unit length
    double length = 0.0;
    bool r_given = false, l_given = false, g_given = false, c_given = false;
    bool length_given = false;
};

/// Converts a .model card of type TXL. Throws UnsupportedInputError for a
/// model with TEMPER expressions.
TxlModel to_txl_model(const ModelCard& card);

/// Single lossy transmission line (Y element with a TXL model), translated
/// from ngspice 47 spicelib/devices/txl. The history of the line, a list of
/// global nodes and scratch values in the C code, belongs to the instance and
/// starts empty at every transient run.
class TxlLine : public Device {
public:
    /// `length` overrides the model length when `length_given`. Throws
    /// ParseError for the parameter sets TXLsetup refuses.
    TxlLine(std::string name, int32_t pos, int32_t neg, bool length_given, double length,
            std::shared_ptr<const TxlModel> model);

    NgspiceDeviceType ngspice_device_type() const override { return NgspiceDeviceType::txl; }
    std::string device_type() const override { return "Y"; }
    bool has_trunc() const override { return false; }
    std::vector<int32_t> external_nodes() const override { return {pos_, neg_}; }
    int32_t extra_vars() const override { return 2; }
    void assign_branch_index(int32_t& next) override;
    std::vector<std::pair<std::string, int32_t>> published_port_currents() const override {
        return {{"#branch1", ibr1_}, {"#branch2", ibr2_}};
    }
    std::vector<std::string> output_currents() const override;
    void stamp_pattern(SparsityBuilder& builder) const override;
    void assign_offsets(const SparsityPattern& pattern) override;
    void evaluate(const std::vector<double>& voltages, NumericMatrix& mat,
                  std::span<double> rhs) override;
    void start_transient() override;
    const char* no_ac_load_reason() const override;

    double length() const { return length_; }
    const TxlModel& model() const { return *model_; }
    /// Delay of the line in seconds and whether it runs as a lossless line.
    double delay() const { return tx_.taul * 1e-12; }
    bool lossless() const { return tx_.lsl; }

private:
    struct Term {
        double c = 0.0, x = 0.0;
        double cnv_i = 0.0, cnv_o = 0.0;
    };
    // TXLine (txldefs.h). Times and the delay are in picoseconds.
    struct Line {
        bool lsl = false;    // lossless line
        bool ext = false;    // the delayed point lies in the current step
        double ratio = 0.0;
        double taul = 0.0;
        double sqtCdL = 0.0, h2_aten = 0.0, h3_aten = 0.0;
        double h1C = 0.0;
        std::array<double, 3> h1e{};
        bool ifImg = false;
        std::array<Term, 3> h1_term{}, h2_term{};
        std::array<Term, 6> h3_term{};
        int64_t vi_head = 0;  // number of the first history point in use
    };
    struct Point {
        int64_t time = 0;
        double v_i = 0.0, v_o = 0.0, i_i = 0.0, i_o = 0.0;
    };
    struct Setup;

    void copy_line(Line& to, const Line& from);
    void append_point(const std::vector<double>& voltages, int64_t time);
    void update_cnv(double h);
    void update_delayed_cnv(double h);
    bool delayed_values(int64_t t1, int64_t t2, Line& tx, double (&v)[8], double& ratio) const;
    bool right_consts(Line& tx, int64_t t, int64_t time, double h, double h1, double& ff,
                      double& gg, double& ratio);
    const Point& point(int64_t k) const { return history_[static_cast<std::size_t>(k - base_)]; }
    int64_t tail() const { return base_ + static_cast<int64_t>(history_.size()) - 1; }

    int32_t pos_, neg_;
    double length_;
    std::shared_ptr<const TxlModel> model_;
    int32_t ibr1_ = -1, ibr2_ = -1;

    Line setup_;      // the line as ReadTxL leaves it
    Line tx_, tx2_;   // at the last history point, and at the current iterate
    double dc1_ = 0.0, dc2_ = 0.0;        // voltages before time 0
    double dc_i1_ = 0.0, dc_i2_ = 0.0;    // currents before time 0
    double node_v_i_ = 0.0, node_v_o_ = 0.0;    // NODE V of the two ends
    double node_dv_i_ = 0.0, node_dv_o_ = 0.0;  // NODE dv, V/ps
    std::deque<Point> history_;
    int64_t base_ = 0;  // number of history_[0]

    MatrixOffset pos_pos_ = -1, pos_neg_ = -1, neg_pos_ = -1, neg_neg_ = -1;
    MatrixOffset ibr1_pos_ = -1, ibr2_neg_ = -1, neg_ibr2_ = -1, pos_ibr1_ = -1;
    MatrixOffset ibr1_ibr1_ = -1, ibr2_ibr2_ = -1, ibr1_neg_ = -1, ibr2_pos_ = -1;
    MatrixOffset ibr1_ibr2_ = -1, ibr2_ibr1_ = -1;
};

} // namespace neospice
