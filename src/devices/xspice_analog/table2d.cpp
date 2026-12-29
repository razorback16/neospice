// Translated from ngspice 47 src/xspice/icm/table/table2D/cfunc.mod
// (cm_table2D) and ifspec.ifs, with the support code of icm/table/support and
// icm/table/mada (table_support.cpp).
// 03 Nov 2015 Holger Vogt (GPL, ngspice team).
//
// A 2-D lookup table from a file. The value is the bilinear interpolation of
// the table, the partial derivatives come from the ENO interpolation, and
// outside the table the value is that of the nearest edge with the partial
// derivative ramped to zero over 12.5 percent of the edge interval. The file
// is read at the first call of the job, in the deck directory or in
// NGSPICE_INPUT_DIR.
//
// File format: the lines starting with * are comments; then the number of x
// values, the number of y values, the x values on one line, the y values on one
// line, and one line of x values per y.
//
// Differences from 47, which has undefined behavior in these cases and does not
// run on to a result: a file with fewer than the four header lines, a table
// smaller than the interpolation order needs (its first dimension needs `order`
// values, the second 2*order-2) and a file with more data rows than the table
// has end the run with a message (cm_cexit(1)). A comment as the last line of
// the file ends the table early as in 47: the run goes on with the model
// outputs left at zero.
#include "devices/xspice_analog/table_support.hpp"
#include "devices/xspice_analog/xspice_analog.hpp"
#include "event/model.hpp"

#include <cstdio>
#include <memory>
#include <string>

namespace neospice::xspice_analog {

namespace {

using event::Analysis;
using event::CallContext;
using namespace table;

// ifspec.ifs: connection, parameter and static variable positions.
constexpr int kInx = 0;
constexpr int kIny = 1;
constexpr int kOut = 2;
constexpr int kOrder = 0;
constexpr int kVerbose = 1;
constexpr int kOffset = 2;
constexpr int kGain = 3;
constexpr int kFile = 4;
constexpr int kLocdata = 0;

// How quickly partial derivative ramps to zero at boundary.
constexpr double kRampWidth = 0.125;

// Table2_Data_t.
struct Table2Data {
    int ix = 0;  // size of array in x
    int iy = 0;  // size of array in y
    Eno2 newtable;
    std::vector<double> xcol;
    std::vector<double> ycol;
    Table2 table;  // f(xi, yj) as table[j][i]
};

// Finds difference between column values.
double get_local_diff(int n, const std::vector<double>& col, int ind) {
    const auto at = [&](int i) { return col[static_cast<std::size_t>(i)]; };
    if (ind >= n - 1) return at(n - 1) - at(n - 2);
    if (ind <= 0) return at(1) - at(0);
    return 0.5 * (at(ind + 1) - at(ind - 1));
}

// init_local_data. Null after the "Not enough data" message, which does not
// end the run.
std::shared_ptr<Table2Data> init_local_data(CallContext& ctx, const std::string& filename,
                                            int interporder) {
    const auto fail = [&](const std::string& message) {
        ctx.message_send(message);
        ctx.cm_cexit(1);
    };
    const TableFile file = read_table_file(ctx, filename);

    auto loc = std::make_shared<Table2Data>();
    int ix = 0;
    int iy = 0;
    double tmp;
    int lLineCount = 0;
    bool header_done = false;
    LineReader reader(file);
    const auto to_int = [](double v) {
        return v > -2147483648.0 && v < 2147483648.0 ? static_cast<int>(v) : -1;
    };

    while (!reader.at_end()) {
        const std::string line = reader.next();
        lLineCount++;
        /* continue if comment or empty */
        if (line[0] == '*' || line[0] == '\n') {
            lLineCount--; /* we count only real lines */
            continue;
        }

        if (lLineCount == 1) {
            cnv_get_spice_value(line.c_str(), &tmp);
            loc->ix = ix = to_int(tmp);
            if (ix < 0) fail("Unable to allocate row structure.");
            loc->xcol.assign(static_cast<std::size_t>(ix), 0.0);
        } else if (lLineCount == 2) {
            cnv_get_spice_value(line.c_str(), &tmp);
            loc->iy = iy = to_int(tmp);
            if (iy < 0) fail("Unable to allocate column structure.");
            loc->ycol.assign(static_cast<std::size_t>(iy), 0.0);
        } else if (lLineCount == 3) {
            const char* p = line.c_str();
            std::string token;
            int i = 0;
            while (cnv_gettok(p, token)) {
                if (i == ix) fail("Too many numbers in x row.");
                cnv_get_spice_value(token.c_str(), &loc->xcol[static_cast<std::size_t>(i++)]);
            }
            if (i < ix) fail("Not enough numbers in x row.");
        } else if (lLineCount == 4) {
            const char* p = line.c_str();
            std::string token;
            int i = 0;
            while (cnv_gettok(p, token)) {
                if (i == iy) fail("Too many numbers in y row.");
                cnv_get_spice_value(token.c_str(), &loc->ycol[static_cast<std::size_t>(i++)]);
            }
            if (i < iy) fail("Not enough numbers in y row.");
            /* jump out of while loop to read in the table */
            header_done = true;
            break;
        }
    }
    /* generate table core */
    /* boundary limits set to param 'order' aren't recognized,
       so limit them here */
    if (interporder < 2) {
        ctx.message_send("Parameter Order=" + std::to_string(interporder) +
                         " not possible, set to minimum value 2");
        interporder = 2;
    }
    /* int order : interpolation order,
       int n1, int n2 : data dimensions */
    std::string error;
    if (!Eno2::init(loc->newtable, interporder, ix, iy, error)) {
        ctx.message_send(error);
        fail("eno2 initialization failure.");
    }
    // 47 goes on with the sizes it has and arrays without values.
    if (!header_done) fail("Not enough data in file " + filename);

    /* create table_data in memory */
    /* data [n2][n1] */
    loc->table.assign(static_cast<std::size_t>(iy),
                      std::vector<double>(static_cast<std::size_t>(ix), 0.0));

    /* continue reading f(x,y) values from cFile */
    lLineCount = 0;
    while (!reader.at_end()) { /* Read until reaching null char */
        const std::string line = reader.next();
        lLineCount++; /* Increment the line counter */
        /* continue if comment or empty */
        if (line[0] == '*' || line[0] == '\0') {
            if (reader.consumed() >= file.length) {
                ctx.message_send("Not enough data in file " + filename);
                return nullptr;
            }
            lLineCount--; /* we count only real lines */
            continue;
        }
        // 47 writes past the end of the table here.
        if (lLineCount > iy) fail("Too many rows in file " + filename + ".");
        const char* p = line.c_str();
        std::string token;
        int i = 0;
        while (cnv_gettok(p, token)) {
            double tmpval;
            if (i == ix) fail("Too many numbers in y row no. " + std::to_string(lLineCount) + ".");

            /* read table core from cFile, fill local static table
             * structure table_data */
            cnv_get_spice_value(token.c_str(), &tmpval);
            loc->table[static_cast<std::size_t>(lLineCount - 1)][static_cast<std::size_t>(i++)] =
                tmpval;
        }
        if (i < ix) fail("Not enough numbers in y row no. " + std::to_string(lLineCount) + ".");
    } /* end of loop over characters read from file */

    /* fill table data into eno2 structure */
    loc->newtable.set(loc->table);
    return loc;
}

class Table2D final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        int xind, yind;
        double xval, yval, xoff, yoff, xdiff, ydiff, xramp, yramp;
        double derivval[2], outval;

        if (ctx.init()) {
            auto data = init_local_data(ctx, ctx.param_string(kFile), ctx.param_int(kOrder));
            ctx.static_var_inst(kLocdata).storage = data;
        }

        /* return immediately if there was an initialization error */
        Table2Data* loc = static_cast<Table2Data*>(ctx.static_var_inst(kLocdata).storage.get());
        if (loc == nullptr) return;

        /* get input x, y;
           find corresponding indices;
           get x and y offsets;
           call interpolation functions with value and derivative */
        xval = ctx.input(kInx);
        yval = ctx.input(kIny);

        const auto xcol = [&](int i) { return loc->xcol[static_cast<std::size_t>(i)]; };
        const auto ycol = [&](int i) { return loc->ycol[static_cast<std::size_t>(i)]; };

        /* check table ranges */
        if (xval < xcol(0) || xval > xcol(loc->ix - 1)) {
            /* x input out of region: use nearest point in region, ramping
             * partial derivative to zero at edge.
             */
            if (ctx.param_int(kVerbose) > 0) ctx.message_send(exceed(xval, 'x'));
            if (xval < xcol(0)) {
                xramp = 1 - ((xcol(0) - xval) / (kRampWidth * (xcol(1) - xcol(0))));
                if (xramp < 0.0) xramp = 0.0;
                xval = xcol(0);
            } else {
                xramp = 1 - ((xval - xcol(loc->ix - 1)) /
                             (kRampWidth * (xcol(loc->ix - 1) - xcol(loc->ix - 2))));
                if (xramp < 0.0) xramp = 0.0;
                xval = xcol(loc->ix - 1);
            }
        } else {
            xramp = 1.0;
        }
        if (yval < ycol(0) || yval > ycol(loc->iy - 1)) {
            if (ctx.param_int(kVerbose) > 0) ctx.message_send(exceed(yval, 'y'));
            if (yval < ycol(0)) {
                yramp = 1 - ((ycol(0) - yval) / (kRampWidth * (ycol(1) - ycol(0))));
                if (yramp < 0.0) yramp = 0.0;
                yval = ycol(0);
            } else {
                yramp = 1 - ((yval - ycol(loc->iy - 1)) /
                             (kRampWidth * (ycol(loc->iy - 1) - ycol(loc->iy - 2))));
                if (yramp < 0.0) yramp = 0.0;
                yval = ycol(loc->iy - 1);
            }
        } else {
            yramp = 1.0;
        }

        /*** find indices where interpolation will be done ***/
        /* something like binary search to get the index */
        xind = findCrossOver(loc->xcol.data(), loc->ix, xval);
        xoff = xval - xcol(xind);
        yind = findCrossOver(loc->ycol.data(), loc->iy, yval);
        yoff = yval - ycol(yind);

        /* Find local difference around index of independent row and
         * column values */
        xdiff = get_local_diff(loc->ix, loc->xcol, xind);
        ydiff = get_local_diff(loc->iy, loc->ycol, yind);

        /* Essentially non-oscillatory (ENO) interpolation to obtain the derivatives only.
           Using outval for now yields ngspice op non-convergence */
        loc->newtable.apply(xind, yind,  /* grid location */
                            xoff, yoff,  /* offset from grid */
                            &outval,     /* output data value */
                            derivval,    /* output derivatives [2] */
                            Der::Der     /* what to compute [FUNC, DER, BOTH] */
        );

        /* xind may become too large when xval == xcol[loc->ix - 1] */
        if (xind == loc->ix - 1) {
            --xind;
            xoff += xcol(xind + 1) - xcol(xind);
        }
        if (yind == loc->iy - 1) {
            --yind;
            yoff += ycol(yind + 1) - ycol(yind);
        }

        /* Overwrite outval from sf_eno2_apply by bilinear interpolation */
        outval = BilinearInterpolation(xoff / (xcol(xind + 1) - xcol(xind)),
                                       yoff / (ycol(yind + 1) - ycol(yind)), xind, yind,
                                       loc->table);

        if (ctx.analysis() != Analysis::Ac) {
            double xderiv, yderiv, outv;
            outv = ctx.param_real(kOffset) + ctx.param_real(kGain) * outval;
            ctx.output(kOut) = outv;
            xderiv = xramp * ctx.param_real(kGain) * derivval[0] / xdiff;
            ctx.partial(kOut, 0, kInx, 0) = xderiv;
            yderiv = yramp * ctx.param_real(kGain) * derivval[1] / ydiff;
            ctx.partial(kOut, 0, kIny, 0) = yderiv;

            if (ctx.param_int(kVerbose) > 1) {
                char buf[512];
                std::snprintf(buf, sizeof(buf),
                              "\nI: %g, xval: %g, yval: %g, xderiv: %g, yderiv: %g", outv, xval,
                              yval, xderiv, yderiv);
                ctx.message_send(buf);
            }
        } else {
            ctx.ac_gain(kOut, 0, kInx, 0) = {xramp * ctx.param_real(kGain) * derivval[0] / xdiff,
                                             0.0};
            ctx.ac_gain(kOut, 0, kIny, 0) = {yramp * ctx.param_real(kGain) * derivval[1] / ydiff,
                                             0.0};
        }
    }

private:
    static std::string exceed(double value, char axis) {
        char buf[256];
        std::snprintf(buf, sizeof(buf),
                      "%c value %g exceeds table limits,\n  please enlarge range of your table.",
                      axis, value);
        return buf;
    }
};

}  // namespace

std::unique_ptr<event::EventModel> make_table2d() { return std::make_unique<Table2D>(); }

}  // namespace neospice::xspice_analog
