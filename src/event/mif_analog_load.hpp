// The analog side of a hybrid XSPICE instance: MIFsetup and MIFload of
// ngspice 47 (xspice/mif/mifsetup.c, mifload.c) for one MifInstance, and the
// analog state services of cm.c (cm_analog_alloc, cm_analog_get_ptr,
// cm_analog_not_converged).
//
// ngspice calls MIFload once per code-model type; it loops over the
// instances of that type. neospice loads devices one by one, so one
// MifAnalogLoad is the per-instance body of that loop, and the two pieces
// of MIFload and CKTload that act once per type or once per load take
// flags from the caller:
//   - LoadInputs::type_leader: the instance is the first of its code-model
//     type in the device load order. Only it sets g_mif_info anal_init at
//     the top of MIFload (mifload.c:176-180). Within one MIFload the
//     cm_data copy of anal_init equals the global (both start equal and
//     only MIFauto_partial clears them, together), so the other instances
//     read the global.
//   - LoadInputs::pass_trailer: the instance is the last hybrid in the load
//     order. After it, the end of CKTload clears g_mif_info init and
//     anal_init (cktload.c:96-102). No MIF instance loads after it in the
//     same CKTload, and the only readers of the two flags are MIF loads.
//
// State layout (mifsetup.c:275-284, cm.c:107-141): one old-input double per
// analog input port, in connection/port order, then for each block the
// model declares (EventModel::analog_state_layout) floor(bytes/8)+1
// doubles. ngspice appends the blocks to CKTstates when the INIT call
// allocates them; here they are reserved before the run and the INIT call's
// cm_analog_alloc claims them. The transient INIT copy (mifload.c:264-273)
// copies only the model's bytes of each allocated block.
#pragma once

#include "core/matrix.hpp"
#include "event/kernel.hpp"
#include "event/model.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace neospice::event {

// ckt->enh->conv_limit (include/ngspice/enh.h), defaults from CKTinit
// (spicelib/devices/cktinit.c:119-121). `.options convlimit`, `convstep`
// and `convabsstep` set it (cktsopt.c:226-238); the owner of the run
// passes it to every hybrid of the circuit.
struct EnhConvLimit {
    bool enabled = true;
    double step = 0.25;
    double abs_step = 0.1;
};

// Mif_Cntl_Src_Type_t (miftypes.h) and MIFget_cntl_src_type (mifutil.c).
enum class MifCntlSrcType { Vcvs, Vcis, Icvs, Icis, MinusOne };
MifCntlSrcType mif_cntl_src_type(MifPortType in_type, MifPortType out_type);

// The analog nodes of one port, given by the caller: equation indices
// (0-based, -1 for ground). A MIF_VSOURCE_CURRENT input names a voltage
// source elsewhere; `vsource_branch` returns its branch equation
// (CKTfndBranch, mifsetup.c:369-377), -1 when it does not exist.
struct MifAnalogPort {
    int32_t pos_node = -1;
    int32_t neg_node = -1;
    std::function<int32_t()> vsource_branch;
};

class MifAnalogLoad final : public MifAnalogState {
public:
    // `ports[i][j]` for connection i, port j; event ports are ignored.
    // `conv_limit` may be null (CKTinit defaults); it must outlive this.
    MifAnalogLoad(EventKernel& kernel, MifInstance& inst,
                  std::vector<std::vector<MifAnalogPort>> ports,
                  const EnhConvLimit* conv_limit = nullptr);
    ~MifAnalogLoad() override;
    MifAnalogLoad(const MifAnalogLoad&) = delete;
    MifAnalogLoad& operator=(const MifAnalogLoad&) = delete;

    EventKernel& kernel() const { return kernel_; }
    MifInstance& instance() { return inst_; }
    const MifInstance& instance() const { return inst_; }

    // ---- MIFsetup (mifsetup.c:244-457)
    // Number of current equations CKTmkCur creates for the instance.
    int32_t num_branches() const;
    // CKTmkCur in MIFsetup order (mifsetup.c:301-380); throws when a
    // vsource current input names no source.
    void assign_branches(int32_t& next);
    // The equation of each created branch, in creation order.
    const std::vector<int32_t>& branches() const { return branch_list_; }
    // TSTALLOC / CTSTALLOC order (mifsetup.c:301-457).
    void stamp_pattern(SparsityBuilder& builder) const;
    void assign_offsets(const SparsityPattern& pattern);
    // The node equations the instance touches (analog ports), for
    // Device::external_nodes.
    std::vector<int32_t> analog_nodes() const;

    // ---- state vectors
    int32_t num_states() const { return num_states_; }
    void bind_states(double* state0, double* state1, double* state2, double* state3,
                     int32_t base);
    // Absolute indices (base + local) of the doubles holding non-numeric data.
    void non_numeric_states(std::vector<int32_t>& out, int32_t base) const;

    // ---- MIFload
    struct LoadInputs {
        long mode = 0;               // CKTmode
        double time = 0.0;           // CKTtime
        double delta_old[7] = {0, 0, 0, 0, 0, 0, 0};  // CKTdeltaOld
        double temp = 300.15;        // CKTtemp, kelvin
        double step = 0.0;           // CKTstep
        double final_time = 0.0;     // CKTfinalTime
        double omega = 0.0;          // CKTomega
        bool type_leader = true;
        bool pass_trailer = true;
    };
    // The MIFload body for this instance (mifload.c:176-684). `rhs_old` is
    // the previous solution (0-based, ground not stored); `rhs` and `mat`
    // receive the loads. In AC analysis the real parts go to `mat` and the
    // imaginary parts to `imag` (dropped when it is null).
    void load(const LoadInputs& in, std::span<const double> rhs_old, NumericMatrix& mat,
              std::span<double> rhs, NumericMatrix* imag = nullptr);

    // CKTnoncon increments of the last load: inputs clipped by convergence
    // limiting and cm_analog_not_converged calls.
    int noncon() const { return noncon_; }

    // ---- MifAnalogState (cm.c)
    const char* alloc(int tag, int bytes) override;
    void* get_ptr(int tag, int timepoint, const char*& errmsg) override;
    void not_converged() override { ++noncon_; }

    // The local slot of a port's old input (-1 for non-analog inputs).
    int32_t old_input_slot(int conn, int port) const;

private:
    struct PortSmp {
        int32_t pos_node = -1;
        int32_t neg_node = -1;
        int32_t branch = -1;
        int32_t ibranch = -1;
        MatrixOffset pos_branch = -1, neg_branch = -1, branch_pos = -1, branch_neg = -1;
        MatrixOffset pos_ibranch = -1, neg_ibranch = -1, ibranch_pos = -1, ibranch_neg = -1;
        // input[k][l]: controlled-source entries for input port l of
        // connection k. e: {branch_poscntl, branch_negcntl}; f:
        // {pos_ibranchcntl, neg_ibranchcntl}; g: {pos_poscntl, pos_negcntl,
        // neg_poscntl, neg_negcntl}; h: {branch_ibranchcntl}.
        struct Cntl {
            MatrixOffset o[4] = {-1, -1, -1, -1};
        };
        std::vector<std::vector<Cntl>> input;
        int32_t old_input = -1;  // local state slot
        std::function<int32_t()> vsource_branch;
    };
    struct Block {
        AnalogStateBlock decl;
        int32_t doubles = 0;
        int32_t local = 0;     // first local slot
        bool allocated = false;
    };

    // The ports and port pairs load() works on, in the connection/port order
    // of MIFload. The instance's connections and port types are fixed after
    // MIFsetup, so assign_offsets() lists them once: a load then skips the
    // null ports, and the event ports that have no matrix entry.
    struct LoadPlan {
        struct Input {
            MifPortData* port;
            const PortSmp* smp;
        };
        struct Stamp {
            MifPortData* port;
            const PortSmp* smp;
            bool input_current;   // KCL/KVL of a current input
            bool output_voltage;  // KCL/KVL of a voltage output or a resistance
            bool output_current;  // current output or conductance
        };
        struct Pair {  // an analog output and an analog input
            const PortSmp* out;
            const PortSmp::Cntl* cntl;
            const MifPortData* input;
            double* partial;
            std::complex<double>* ac_gain;
            MifCntlSrcType src;
        };
        std::vector<Input> event_inputs;
        std::vector<Input> analog_inputs;
        std::vector<MifPortData*> analog_outputs;
        std::vector<Stamp> stamps;
        std::vector<Pair> pairs;
    };
    void build_load_plan();

    EventKernel& kernel_;
    MifInstance& inst_;
    const EnhConvLimit* conv_limit_;
    LoadPlan plan_;
    std::vector<std::vector<PortSmp>> smp_;
    std::vector<Block> blocks_;
    std::vector<int> allocated_;  // here->state[] in allocation order
    std::vector<int32_t> branch_list_;
    int32_t num_old_inputs_ = 0;
    int32_t num_states_ = 0;
    double* states_[4] = {nullptr, nullptr, nullptr, nullptr};
    int32_t base_ = 0;
    int noncon_ = 0;

    double* slot(int timepoint, int32_t local) const {
        return states_[timepoint] ? states_[timepoint] + base_ + local : nullptr;
    }
    void auto_partial(CallContext& ctx, long mode);
    void trace(CallContext& ctx, long mode, int pert);
};

}  // namespace neospice::event
