// Translated from ngspice 47 src/xspice/icm/table/table3D/cfunc.mod
// (cm_table3D) and ifspec.ifs, with the support code of icm/table/support and
// icm/table/mada (table_support.cpp).
// 08 Nov 2015 Holger Vogt (GPL, ngspice team).
//
// A 3-D lookup table from a file, as table2d with one more input. The file has
// the three sizes (x, y, z) on their own lines, the x, y and z values on one
// line each, and then for every z a block of one line of x values per y.
//
// Differences from 47: the AC gain of the z input is stored for inz; 47 stores
// it for iny (a copy of the line above) and leaves inz without an AC gain, so
// an AC analysis in 47 loses the y gain and the z gain. A table smaller than
// the interpolation order needs (its first dimension needs `order` values, the
// others 2*order-2) or a file with fewer than the six header lines ends the run
// with a message (47 has undefined behavior there).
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
constexpr int kInz = 2;
constexpr int kOut = 3;
constexpr int kOrder = 0;
constexpr int kVerbose = 1;
constexpr int kOffset = 2;
constexpr int kGain = 3;
constexpr int kFile = 4;
constexpr int kLocdata = 0;

// How quickly partial derivative ramps to zero at boundary.
constexpr double kRampWidth = 0.125;

// Table3_Data_t.
struct Table3Data {
    int ix = 0;
    int iy = 0;
    int iz = 0;
    Eno3 newtable;
    std::vector<double> xcol;
    std::vector<double> ycol;
    std::vector<double> zcol;
    Table3 table;  // f(xi, yj, zk) as table[k][j][i]
};

double get_local_diff(int n, const std::vector<double>& col, int ind) {
    const auto at = [&](int i) { return col[static_cast<std::size_t>(i)]; };
    if (ind >= n - 1) return at(n - 1) - at(n - 2);
    if (ind <= 0) return at(1) - at(0);
    return 0.5 * (at(ind + 1) - at(ind - 1));
}

std::shared_ptr<Table3Data> init_local_data(CallContext& ctx, const std::string& filename,
                                            int interporder) {
    const auto fail = [&](const std::string& message) {
        ctx.message_send(message);
        ctx.cm_cexit(1);
    };
    const TableFile file = read_table_file(ctx, filename);

    auto loc = std::make_shared<Table3Data>();
    int ix = 0;
    int iy = 0;
    int iz = 0;
    double tmp;
    int lLineCount = 0;
    bool header_done = false;
    LineReader reader(file);
    const auto to_int = [](double v) {
        return v > -2147483648.0 && v < 2147483648.0 ? static_cast<int>(v) : -1;
    };
    // Reads the numbers of one axis line into `col`.
    const auto read_axis = [&](const std::string& line, std::vector<double>& col, int n,
                               const char* axis) {
        const char* p = line.c_str();
        std::string token;
        int i = 0;
        while (cnv_gettok(p, token)) {
            if (i == n) fail(std::string("Too many numbers in ") + axis + " row.");
            cnv_get_spice_value(token.c_str(), &col[static_cast<std::size_t>(i++)]);
        }
        if (i < n) fail(std::string("Not enough numbers in ") + axis + " row.");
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
            cnv_get_spice_value(line.c_str(), &tmp);
            loc->iz = iz = to_int(tmp);
            if (iz < 0) fail("Unable to allocate \"z\" structure.");
            loc->zcol.assign(static_cast<std::size_t>(iz), 0.0);
        } else if (lLineCount == 4) {
            read_axis(line, loc->xcol, ix, "x");
        } else if (lLineCount == 5) {
            read_axis(line, loc->ycol, iy, "y");
        } else if (lLineCount == 6) {
            read_axis(line, loc->zcol, iz, "z");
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
       int n1, int n2, int n3 : data dimensions */
    std::string error;
    if (!Eno3::init(loc->newtable, interporder, ix, iy, iz, error)) {
        ctx.message_send(error);
        fail("eno3 initialization failure.");
    }
    // 47 goes on with the sizes it has and arrays without values.
    if (!header_done) fail("Not enough data in file " + filename);

    /* create table_data in memory */
    /* data [n3][n2][n1] */
    loc->table.assign(
        static_cast<std::size_t>(iz),
        std::vector<std::vector<double>>(static_cast<std::size_t>(iy),
                                         std::vector<double>(static_cast<std::size_t>(ix), 0.0)));

    /* continue reading f(x,y,z) values from cFile */
    for (int lTableCount = 0; lTableCount < iz; lTableCount++) {
        lLineCount = 0;
        while (lLineCount < iy) {
            const std::string line = reader.next();
            /* continue if comment or empty */
            if (line.empty() || line[0] == '*') {
                if (reader.consumed() >= file.length) fail("Not enough data in file " + filename);
                continue;
            }
            const char* p = line.c_str();
            std::string token;
            int i = 0;
            while (cnv_gettok(p, token)) {
                double tmpval;
                if (i == ix)
                    fail("Too many numbers in y row no. " + std::to_string(lLineCount) +
                         " of table " + std::to_string(lTableCount) + ".");

                /* read table core from cFile, fill local static table structure table_data */
                cnv_get_spice_value(token.c_str(), &tmpval);

                loc->table[static_cast<std::size_t>(lTableCount)]
                          [static_cast<std::size_t>(lLineCount)][static_cast<std::size_t>(i++)] =
                    tmpval;
            }
            if (i < ix)
                fail("Not enough numbers in y row no. " + std::to_string(lLineCount) +
                     " of table " + std::to_string(lTableCount) + ".");
            lLineCount++;
        }
    } /* end of loop over characters read from file */

    /* fill table data into eno3 structure */
    loc->newtable.set(loc->table);
    return loc;
}

class Table3D final : public event::EventModel {
public:
    void call(CallContext& ctx) const override {
        int xind, yind, zind;
        double xval, yval, zval, xoff, yoff, zoff, xdiff, ydiff, zdiff;
        double xramp, yramp, zramp;
        double derivval[3], outval;

        if (ctx.init()) {
            auto data = init_local_data(ctx, ctx.param_string(kFile), ctx.param_int(kOrder));
            ctx.static_var_inst(kLocdata).storage = data;
        }

        /* return immediately if there was an initialization error */
        Table3Data* loc = static_cast<Table3Data*>(ctx.static_var_inst(kLocdata).storage.get());
        if (loc == nullptr) return;

        /* get input x, y, z;
           find corresponding indices;
           get x and y offsets;
           call interpolation functions with value and derivative */
        xval = ctx.input(kInx);
        yval = ctx.input(kIny);
        zval = ctx.input(kInz);

        const auto xcol = [&](int i) { return loc->xcol[static_cast<std::size_t>(i)]; };
        const auto ycol = [&](int i) { return loc->ycol[static_cast<std::size_t>(i)]; };
        const auto zcol = [&](int i) { return loc->zcol[static_cast<std::size_t>(i)]; };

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
        if (zval < zcol(0) || zval > zcol(loc->iz - 1)) {
            if (ctx.param_int(kVerbose) > 0) ctx.message_send(exceed(zval, 'z'));
            if (zval < zcol(0)) {
                zramp = 1 - ((zcol(0) - zval) / (kRampWidth * (zcol(1) - zcol(0))));
                if (zramp < 0.0) zramp = 0.0;
                zval = zcol(0);
            } else {
                zramp = 1 - ((zval - zcol(loc->iz - 1)) /
                             (kRampWidth * (zcol(loc->iz - 1) - zcol(loc->iz - 2))));
                if (zramp < 0.0) zramp = 0.0;
                zval = zcol(loc->iz - 1);
            }
        } else {
            zramp = 1.0;
        }

        /*** find indices where interpolation will be done ***/
        /* something like binary search to get the index */
        xind = findCrossOver(loc->xcol.data(), loc->ix, xval);
        xoff = xval - xcol(xind);
        yind = findCrossOver(loc->ycol.data(), loc->iy, yval);
        yoff = yval - ycol(yind);
        zind = findCrossOver(loc->zcol.data(), loc->iz, zval);
        zoff = zval - zcol(zind);

        /* Find local difference around index of independent row and
         * column values */
        xdiff = get_local_diff(loc->ix, loc->xcol, xind);
        ydiff = get_local_diff(loc->iy, loc->ycol, yind);
        zdiff = get_local_diff(loc->iz, loc->zcol, zind);

        /* Essentially non-oscillatory (ENO) interpolation to obtain the derivatives only.
           Using outval for now yields ngspice op non-convergence */
        loc->newtable.apply(xind, yind, zind, /* grid location */
                            xoff, yoff, zoff, /* offset from grid */
                            &outval,          /* output data value */
                            derivval,         /* output derivatives [3] */
                            Der::Der          /* what to compute [FUNC, DER, BOTH] */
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
        if (zind == loc->iz - 1) {
            --zind;
            zoff += zcol(zind + 1) - zcol(zind);
        }

        /* overwrite outval from sf_eno3_apply by trilinear interpolation */
        outval = TrilinearInterpolation(xoff / (xcol(xind + 1) - xcol(xind)),
                                        yoff / (ycol(yind + 1) - ycol(yind)),
                                        zoff / (zcol(zind + 1) - zcol(zind)), xind, yind, zind,
                                        loc->table);

        if (ctx.analysis() != Analysis::Ac) {
            double xderiv, yderiv, zderiv, outv;
            outv = ctx.param_real(kOffset) + ctx.param_real(kGain) * outval;
            ctx.output(kOut) = outv;
            xderiv = xramp * ctx.param_real(kGain) * derivval[0] / xdiff;
            ctx.partial(kOut, 0, kInx, 0) = xderiv;
            yderiv = yramp * ctx.param_real(kGain) * derivval[1] / ydiff;
            ctx.partial(kOut, 0, kIny, 0) = yderiv;
            zderiv = zramp * ctx.param_real(kGain) * derivval[2] / zdiff;
            ctx.partial(kOut, 0, kInz, 0) = zderiv;

            if (ctx.param_int(kVerbose) > 1) {
                char buf[512];
                std::snprintf(buf, sizeof(buf),
                              "\nI: %g, xval: %g, yval: %g, zval: %g, "
                              "xderiv: %g, yderiv: %g, zderiv: %g",
                              outv, xval, yval, zval, xderiv, yderiv, zderiv);
                ctx.message_send(buf);
            }
        } else {
            ctx.ac_gain(kOut, 0, kInx, 0) = {xramp * ctx.param_real(kGain) * derivval[0] / xdiff,
                                             0.0};
            ctx.ac_gain(kOut, 0, kIny, 0) = {yramp * ctx.param_real(kGain) * derivval[1] / ydiff,
                                             0.0};
            // 47 stores this one for iny.
            ctx.ac_gain(kOut, 0, kInz, 0) = {zramp * ctx.param_real(kGain) * derivval[2] / zdiff,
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

std::unique_ptr<event::EventModel> make_table3d() { return std::make_unique<Table3D>(); }

}  // namespace neospice::xspice_analog
