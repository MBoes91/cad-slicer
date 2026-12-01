#include "core/Lithophane.h"
#include "core/ThreeMF.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fw {

namespace {

// Bild bilinear an der Stelle (u, v) in Pixeln abtasten
double sample(const std::vector<double>& g, int cols, int rows, double u, double v)
{
    u = std::clamp(u, 0.0, cols - 1.0);
    v = std::clamp(v, 0.0, rows - 1.0);
    const int x0 = static_cast<int>(u), y0 = static_cast<int>(v);
    const int x1 = std::min(x0 + 1, cols - 1), y1 = std::min(y0 + 1, rows - 1);
    const double fx = u - x0, fy = v - y0;
    auto at = [&](int x, int y) { return g[static_cast<size_t>(y) * static_cast<size_t>(cols) + static_cast<size_t>(x)]; };
    return (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) + (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
}

} // namespace

TopoDS_Shape makeLithophane(const std::vector<double>& gray, int cols, int rows, const LithophaneOptions& opt, int* triangles)
{
    if (cols < 2 || rows < 2 || gray.size() < static_cast<size_t>(cols) * static_cast<size_t>(rows))
        throw std::runtime_error("Das Bild ist leer");
    const double res = std::max(0.1, opt.resolution);
    const double imgW = std::max(5.0, opt.width);
    const double imgH = imgW * (rows - 1) / std::max(1, cols - 1);
    const double frame = std::max(0.0, opt.frame);
    const double W = imgW + 2 * frame, H = imgH + 2 * frame;
    const int nx = std::max(2, static_cast<int>(std::lround(W / res)) + 1);
    const int ny = std::max(2, static_cast<int>(std::lround(H / res)) + 1);
    const double tMin = std::max(0.2, std::min(opt.minThickness, opt.maxThickness));
    const double tMax = std::max(tMin + 0.1, opt.maxThickness);

    // Dicke je Rasterpunkt (j = 0 unten, Bildzeile 0 oben)
    std::vector<double> t(static_cast<size_t>(nx) * static_cast<size_t>(ny));
    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) {
            const double x = W * i / (nx - 1), y = H * j / (ny - 1);
            double th = tMax; // Rahmen
            if (x >= frame - 1e-9 && x <= frame + imgW + 1e-9 && y >= frame - 1e-9 && y <= frame + imgH + 1e-9) {
                double lum = sample(gray, cols, rows, (x - frame) / imgW * (cols - 1), (1.0 - (y - frame) / imgH) * (rows - 1));
                if (opt.invert) lum = 1.0 - lum;
                th = opt.mode == LithophaneOptions::Mode::Lithophane ? tMin + (1.0 - lum) * (tMax - tMin) : tMin + lum * (tMax - tMin);
            }
            t[static_cast<size_t>(j) * static_cast<size_t>(nx) + static_cast<size_t>(i)] = th;
        }
    }

    // Abbildung (x, y, Hoehe ueber der Rueckseite) -> Raum. Gebogen: Bogen um eine Achse parallel zu Y,
    // Bildseite aussen; die Rueckseite liegt auf dem Radius R.
    const double angle = std::clamp(opt.curveAngle, 0.0, 360.0) * M_PI / 180.0;
    const bool curved = angle > 1e-6;
    const double R = curved ? W / angle : 0;
    auto place = [&](double x, double y, double h, std::vector<double>& out) {
        if (!curved) {
            out.insert(out.end(), {x, y, h});
            return;
        }
        // Mitte des Bogens oben (Scheitel bei x = W/2)
        const double a = (x - W / 2) / R;
        const double r = R + h;
        out.insert(out.end(), {r * std::sin(a), y, r * std::cos(a) - R});
    };

    std::vector<double> xyz;
    std::vector<int> tri;
    xyz.reserve(static_cast<size_t>(nx) * static_cast<size_t>(ny) * 3 + static_cast<size_t>(2 * (nx + ny)) * 3);
    // Oberseite: volles Raster
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i)
            place(W * i / (nx - 1), H * j / (ny - 1), t[static_cast<size_t>(j) * static_cast<size_t>(nx) + static_cast<size_t>(i)], xyz);
    auto top = [&](int i, int j) { return j * nx + i; };
    for (int j = 0; j + 1 < ny; ++j)
        for (int i = 0; i + 1 < nx; ++i) {
            const int a = top(i, j), b = top(i + 1, j), c = top(i + 1, j + 1), d = top(i, j + 1);
            tri.insert(tri.end(), {a, b, c, a, c, d});
        }
    // Rueckseite: nur der Rand (Spalten unten/oben und die beiden Seitenkanten), Index je Randpunkt
    const int base = nx * ny;
    std::vector<int> back(static_cast<size_t>(nx) * static_cast<size_t>(ny), -1);
    auto backId = [&](int i, int j) {
        int& id = back[static_cast<size_t>(j) * static_cast<size_t>(nx) + static_cast<size_t>(i)];
        if (id < 0) {
            id = static_cast<int>(xyz.size() / 3);
            place(W * i / (nx - 1), H * j / (ny - 1), 0.0, xyz);
        }
        return id;
    };
    (void)base;
    // Rueckseite in Streifen je Spalte: Viereck (i,0)-(i+1,0)-(i+1,ny-1)-(i,ny-1), an den Enden zusaetzlich die Seitenpunkte
    for (int i = 0; i + 1 < nx; ++i) {
        const int a = backId(i, 0), b = backId(i + 1, 0), c = backId(i + 1, ny - 1), d = backId(i, ny - 1);
        // Normale nach unten (-Z): Umlaufsinn umgekehrt zur Oberseite
        if (i == 0) {
            // linke Kante: Faecher von b ueber alle Punkte (0, j)
            for (int j = 0; j + 1 < ny; ++j) tri.insert(tri.end(), {b, backId(0, j), backId(0, j + 1)});
            tri.insert(tri.end(), {b, d, c});
        } else if (i + 1 == nx - 1) {
            for (int j = 0; j + 1 < ny; ++j) tri.insert(tri.end(), {a, backId(nx - 1, j + 1), backId(nx - 1, j)});
            tri.insert(tri.end(), {a, d, c});
        } else {
            tri.insert(tri.end(), {a, c, b, a, d, c});
        }
    }
    if (nx == 2) throw std::runtime_error("Das Bild ist zu schmal");
    // Seitenwaende entlang des Randes
    for (int i = 0; i + 1 < nx; ++i) {
        // unten (j = 0)
        tri.insert(tri.end(), {top(i, 0), backId(i, 0), backId(i + 1, 0), top(i, 0), backId(i + 1, 0), top(i + 1, 0)});
        // oben (j = ny-1)
        tri.insert(tri.end(), {top(i + 1, ny - 1), backId(i + 1, ny - 1), backId(i, ny - 1), top(i + 1, ny - 1), backId(i, ny - 1), top(i, ny - 1)});
    }
    for (int j = 0; j + 1 < ny; ++j) {
        // links (i = 0)
        tri.insert(tri.end(), {top(0, j + 1), backId(0, j + 1), backId(0, j), top(0, j + 1), backId(0, j), top(0, j)});
        // rechts (i = nx-1)
        tri.insert(tri.end(), {top(nx - 1, j), backId(nx - 1, j), backId(nx - 1, j + 1), top(nx - 1, j), backId(nx - 1, j + 1), top(nx - 1, j + 1)});
    }
    if (triangles) *triangles = static_cast<int>(tri.size() / 3);
    return meshToSolid(xyz, tri);
}

} // namespace fw
