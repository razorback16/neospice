// MifAnalogLoad (event/mif_analog_load.hpp): the MIFsetup/MIFload adapter
// of ngspice 47 (xspice/mif/mifsetup.c, mifload.c) on scripted code models.
#include <gtest/gtest.h>

#include "core/matrix.hpp"
#include "event/kernel.hpp"
#include "event/mif_analog_load.hpp"
#include "event/model.hpp"
#include "event/types.hpp"

#include <cstdint>
#include <cstring>
#include <functional>
#include <span>
#include <vector>

using namespace neospice;
using namespace neospice::event;

namespace {

constexpr long kDcop = ckt_mode::kDcOp;
constexpr long kInitJct = ckt_mode::kInitJct;
constexpr long kInitFloat = ckt_mode::kInitFloat;
constexpr long kTran = ckt_mode::kTran;
constexpr long kInitTran = ckt_mode::kInitTran;

struct Seen {
    double in = 0.0;
    bool init = false;
    bool anal_init = false;
};

class LambdaModel final : public EventModel {
public:
    std::function<void(CallContext&)> fn;
    std::vector<AnalogStateBlock> layout;
    void call(CallContext& ctx) const override { fn(ctx); }
    std::vector<AnalogStateBlock> analog_state_layout(const MifInstance&) const override {
        return layout;
    }
};

class PertSink final : public EventTraceSink {
public:
    std::vector<int> perts;
    void analog_call(const EventKernel&, const MifInstance&, const MifCircuitData&, long,
                     int pert) override {
        perts.push_back(pert);
    }
};

MifPortData port(MifPortType t, const char* s) {
    MifPortData p;
    p.type = t;
    p.type_str = s;
    return p;
}

MifConnData connection(const char* name, bool in, bool out, std::vector<MifPortData> ports) {
    MifConnData c;
    c.name = name;
    c.is_null = ports.empty();
    c.is_input = in;
    c.is_output = out;
    c.size = static_cast<int>(ports.size());
    c.port = std::move(ports);
    return c;
}

// One instance with conn 0 an analog input and conn 1 an analog output of
// the given types, nodes: input + at 0, output + at 1, ground otherwise.
struct Bench {
    NodeTypeRegistry types;
    EventKernel kernel{types};
    LambdaModel model;
    MifInstance inst;
    std::unique_ptr<MifAnalogLoad> load;
    std::unique_ptr<SparsityPattern> pattern;
    std::unique_ptr<NumericMatrix> mat;
    std::vector<double> rhs;
    std::vector<double> s[4];
    int32_t size = 2;

    Bench(MifPortType in_type, const char* in_s, MifPortType out_type, const char* out_s,
          const EnhConvLimit* limit = nullptr, std::vector<AnalogStateBlock> layout = {}) {
        model.layout = std::move(layout);
        inst.name = "a1";
        inst.model = &model;
        inst.analog = true;
        inst.conn.push_back(connection("in", true, false, {port(in_type, in_s)}));
        inst.conn.push_back(connection("out", false, true, {port(out_type, out_s)}));
        std::vector<std::vector<MifAnalogPort>> ports(2);
        ports[0].push_back({0, -1, {}});
        ports[1].push_back({1, -1, {}});
        load = std::make_unique<MifAnalogLoad>(kernel, inst, std::move(ports), limit);
    }

    void finish() {
        int32_t next = 2;
        load->assign_branches(next);
        size = next;
        SparsityBuilder b(size);
        load->stamp_pattern(b);
        pattern = std::make_unique<SparsityPattern>(b.build());
        load->assign_offsets(*pattern);
        mat = std::make_unique<NumericMatrix>(*pattern);
        for (auto& v : s) v.assign(static_cast<std::size_t>(load->num_states()), 0.0);
        load->bind_states(s[0].data(), s[1].data(), s[2].data(), s[3].data(), 0);
    }

    void run(long mode, std::vector<double> rhs_old, Analysis anal = Analysis::Dc,
             double time = 0.0, double delta = 0.0) {
        kernel.mif().circuit.anal_type = anal;
        mat->clear();
        rhs.assign(static_cast<std::size_t>(size), 0.0);
        rhs_old.resize(static_cast<std::size_t>(size), 0.0);
        MifAnalogLoad::LoadInputs in;
        in.mode = mode;
        in.time = time;
        in.delta_old[0] = delta;
        load->load(in, rhs_old, *mat, rhs);
    }

    double at(int32_t r, int32_t c) const { return mat->value(pattern->offset(r, c)); }
};

TEST(MifAnalogLoad, AutoPartialSequenceAndVcvsStamp) {
    Bench b(MifPortType::Voltage, "v", MifPortType::Voltage, "v");
    std::vector<Seen> seen;
    b.model.fn = [&](CallContext& ctx) {
        seen.push_back({ctx.input(0), ctx.init(), ctx.new_timepoint()});
        double x = ctx.input(0);
        ctx.output(1) = 2.0 * x * x;
        ctx.analog_auto_partial();
    };
    b.finish();
    PertSink sink;
    b.kernel.set_trace_sink(&sink);
    ASSERT_EQ(b.load->num_branches(), 1);
    const int32_t br = b.load->branches()[0];
    EXPECT_EQ(br, 2);

    // INITJCT: the input is 0; first call has init and anal_init set.
    b.run(kDcop | kInitJct, {0.7, 0.0});
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[0].in, 0.0);
    EXPECT_TRUE(seen[0].init);
    EXPECT_TRUE(seen[0].anal_init);
    EXPECT_EQ(seen[1].in, 1.0e-6);  // perturbed, flags cleared (mifload.c:733-739)
    EXPECT_FALSE(seen[1].init);
    EXPECT_FALSE(seen[1].anal_init);
    EXPECT_EQ(seen[2].in, 0.0);     // final nominal call
    EXPECT_FALSE(seen[2].init);
    EXPECT_EQ(sink.perts, (std::vector<int>{-1, 0, -2}));
    // The trailer cleared the global flags at the end of the load.
    EXPECT_FALSE(b.kernel.mif().circuit.anal_init);
    EXPECT_FALSE(b.kernel.mif().circuit.init);

    // INITFLOAT with the input at 0.05 (inside the 0.1 limit).
    seen.clear();
    sink.perts.clear();
    b.run(kDcop | kInitFloat, {0.05, 0.0});
    ASSERT_EQ(seen.size(), 3u);
    EXPECT_EQ(seen[0].in, 0.05);
    EXPECT_FALSE(seen[0].init);
    EXPECT_FALSE(seen[0].anal_init);
    const double x = 0.05;
    const double eps = 1.0e-6;
    const double partial = (2.0 * (x + eps) * (x + eps) - 2.0 * x * x) / eps;
    EXPECT_EQ(b.inst.conn[1].port[0].partial[0][0], partial);
    EXPECT_EQ(b.inst.conn[1].port[0].output_rvalue, 2.0 * x * x);
    // VCVS: branch rows/cols +-1, -partial at (branch, ctl+), rhs.
    EXPECT_EQ(b.at(1, br), 1.0);
    EXPECT_EQ(b.at(br, 1), 1.0);
    EXPECT_EQ(b.at(br, 0), -partial);
    EXPECT_EQ(b.rhs[static_cast<std::size_t>(br)], 2.0 * x * x - partial * x);
    EXPECT_EQ(b.load->noncon(), 0);
    // The old input of state 0 holds the used input.
    EXPECT_EQ(b.s[0][static_cast<std::size_t>(b.load->old_input_slot(0, 0))], 0.05);
}

TEST(MifAnalogLoad, CurrentInputPerturbationIsPicoamp) {
    Bench b(MifPortType::Current, "i", MifPortType::Voltage, "v");
    std::vector<double> ins;
    b.model.fn = [&](CallContext& ctx) {
        ins.push_back(ctx.input(0));
        ctx.output(1) = 3.0 * ctx.input(0);
        ctx.analog_auto_partial();
    };
    b.finish();
    // MIFsetup walks the connections in order: the input's ibranch first.
    ASSERT_EQ(b.load->num_branches(), 2);
    const int32_t ib = b.load->branches()[0];
    const int32_t br = b.load->branches()[1];
    std::vector<double> rhs_old(4, 0.0);
    rhs_old[static_cast<std::size_t>(ib)] = 0.02;
    b.run(kDcop | kInitFloat, rhs_old);
    ASSERT_EQ(ins.size(), 3u);
    EXPECT_EQ(ins[0], 0.02);
    EXPECT_EQ(ins[1], 0.02 + 1.0e-12);
    // Input current branch: +-1 in the input node rows/cols.
    EXPECT_EQ(b.at(0, ib), 1.0);
    EXPECT_EQ(b.at(ib, 0), 1.0);
    // ICVS: -partial at (branch, ibranch).
    const double partial = (3.0 * (0.02 + 1.0e-12) - 3.0 * 0.02) / 1.0e-12;
    EXPECT_EQ(b.at(br, ib), -partial);
}

TEST(MifAnalogLoad, ConvergenceLimiting) {
    Bench b(MifPortType::Voltage, "v", MifPortType::Current, "i");
    std::vector<double> ins;
    b.model.fn = [&](CallContext& ctx) {
        ins.push_back(ctx.input(0));
        ctx.output(1) = 0.0;
    };
    b.finish();
    // abs_step 0.1 from 0, then max(|0.1|*0.25, 0.1), then 25 % of 0.4.
    b.run(kDcop | kInitFloat, {1.0});
    EXPECT_EQ(b.load->noncon(), 1);
    b.run(kDcop | kInitFloat, {1.0});
    b.run(kDcop | kInitFloat, {1.0});
    b.run(kDcop | kInitFloat, {1.0});
    b.run(kDcop | kInitFloat, {1.0});
    b.run(kDcop | kInitFloat, {1.0});
    EXPECT_EQ(ins, (std::vector<double>{0.1, 0.2, 0.30000000000000004, 0.4, 0.5, 0.625}));
    // Within the limit: no clipping, no noncon.
    b.run(kDcop | kInitFloat, {0.7});
    EXPECT_EQ(ins.back(), 0.7);
    EXPECT_EQ(b.load->noncon(), 0);
    // INITJCT reads 0 without limiting.
    b.run(kDcop | kInitJct, {5.0});
    EXPECT_EQ(ins.back(), 0.0);
    EXPECT_EQ(b.load->noncon(), 0);

    EnhConvLimit off;
    off.enabled = false;
    Bench c(MifPortType::Voltage, "v", MifPortType::Current, "i", &off);
    std::vector<double> ins2;
    c.model.fn = [&](CallContext& ctx) { ins2.push_back(ctx.input(0)); };
    c.finish();
    c.run(kDcop | kInitFloat, {1.0});
    EXPECT_EQ(ins2.back(), 1.0);
    EXPECT_EQ(c.load->noncon(), 0);
}

TEST(MifAnalogLoad, VcisStampsAndNotConverged) {
    Bench b(MifPortType::Voltage, "v", MifPortType::Current, "i");
    b.model.fn = [&](CallContext& ctx) {
        ctx.output(1) = 0.5;
        ctx.partial(1, 0, 0, 0) = 2.0;
        ctx.analog_not_converged();
    };
    b.finish();
    EXPECT_EQ(b.load->num_branches(), 0);
    b.run(kDcop | kInitFloat, {0.05, 0.0});
    // Output current: -out into the + node; VCIS g stamps and rhs.
    EXPECT_EQ(b.at(1, 0), 2.0);
    EXPECT_EQ(b.rhs[1], -0.5 + 2.0 * 0.05);
    EXPECT_EQ(b.load->noncon(), 1);
}

TEST(MifAnalogLoad, AnalogStateTransientCopyAndNonNumeric) {
    // 12 bytes: 12/8 + 1 = 2 doubles; double 1 of the block is non-numeric.
    Bench b(MifPortType::Voltage, "v", MifPortType::Voltage, "v", nullptr, {{0, 12, {1}}});
    std::vector<double> seen0;
    b.model.fn = [&](CallContext& ctx) {
        if (ctx.init()) {
            ctx.analog_alloc(0, 12);
            auto* p = static_cast<double*>(ctx.analog_get_ptr(0, 0));
            p[0] = 4.0;
            return;
        }
        auto* p = static_cast<double*>(ctx.analog_get_ptr(0, 0));
        seen0.push_back(p[0]);
        p[0] += 1.0;
    };
    b.finish();
    // 1 old input + 2 block doubles.
    EXPECT_EQ(b.load->num_states(), 3);
    std::vector<int32_t> nn;
    b.load->non_numeric_states(nn, 10);
    EXPECT_EQ(nn, (std::vector<int32_t>{12}));

    b.run(kDcop | kInitJct, {0.0, 0.0});  // INIT
    EXPECT_EQ(b.s[0][1], 4.0);
    b.run(kDcop | kInitFloat, {0.0, 0.0});
    EXPECT_EQ(seen0, (std::vector<double>{4.0}));
    EXPECT_EQ(b.s[0][1], 5.0);
    // The first transient load of a time point copies the block's bytes from
    // state 1 to state 0 (mifload.c:264-273), not the old inputs.
    b.s[1][0] = 9.0;
    b.s[1][1] = 40.0;
    const std::uint64_t src = 0x1111111122222222ULL, dst = 0x3333333344444444ULL;
    std::memcpy(&b.s[1][2], &src, 8);
    std::memcpy(&b.s[0][2], &dst, 8);
    b.run(kTran | kInitTran, {0.0, 0.0}, Analysis::Tran, 1e-9, 1e-9);
    EXPECT_EQ(seen0.back(), 40.0);
    // Bytes 8..11 of the block are copied, the rest of the last double not.
    std::uint64_t got = 0;
    std::memcpy(&got, &b.s[0][2], 8);
    EXPECT_EQ(got, 0x3333333322222222ULL);
    // INITTRAN reads the old input from state 1.
    EXPECT_EQ(b.inst.conn[0].port[0].input_rvalue, 9.0);
    EXPECT_EQ(b.s[0][0], 9.0);
    // Not the first load of the time point: no copy.
    b.s[1][1] = 100.0;
    b.run(kTran | kInitFloat, {0.0, 0.0}, Analysis::Tran, 1e-9, 1e-9);
    EXPECT_EQ(seen0.back(), 41.0);
}

TEST(MifAnalogLoad, TypeLeaderAndTrailer) {
    Bench b(MifPortType::Voltage, "v", MifPortType::Current, "i");
    std::vector<bool> anal_init;
    b.model.fn = [&](CallContext& ctx) { anal_init.push_back(ctx.new_timepoint()); };
    b.finish();
    b.kernel.mif().circuit.anal_type = Analysis::Dc;
    MifAnalogLoad::LoadInputs in;
    in.mode = kDcop | kInitJct;
    in.type_leader = false;
    in.pass_trailer = false;
    std::vector<double> rhs_old(2, 0.0), rhs(2, 0.0);
    // Not the leader: reads the global, which is clear.
    b.load->load(in, rhs_old, *b.mat, rhs);
    EXPECT_FALSE(anal_init.back());
    in.type_leader = true;
    b.load->load(in, rhs_old, *b.mat, rhs);
    EXPECT_TRUE(anal_init.back());
    // Not the trailer: the global stays set for the next instance.
    EXPECT_TRUE(b.kernel.mif().circuit.anal_init);
    in.type_leader = false;
    in.pass_trailer = true;
    b.load->load(in, rhs_old, *b.mat, rhs);
    EXPECT_TRUE(anal_init.back());
    EXPECT_FALSE(b.kernel.mif().circuit.anal_init);
}

}  // namespace
