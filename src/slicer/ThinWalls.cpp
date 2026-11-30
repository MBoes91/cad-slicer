#include "slicer/ThinWalls.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace fw {

namespace {

struct Raster {
    int nx = 0, ny = 0;
    double x0 = 0, y0 = 0, res = 0.05;
    std::vector<uint8_t> in;   // 1 = innerhalb
    std::vector<float> dist;   // Abstand zum Rand in mm
    uint8_t at(int x, int y) const { return x < 0 || y < 0 || x >= nx || y >= ny ? 0 : in[static_cast<size_t>(y) * nx + x]; }
    Vec2 pos(int x, int y) const { return {x0 + (x + 0.5) * res, y0 + (y + 0.5) * res}; }
};

void rasterize(const std::vector<Polygon2>& areas, Raster& r)
{
    r.in.assign(static_cast<size_t>(r.nx) * r.ny, 0);
    std::vector<double> xs;
    for (int y = 0; y < r.ny; ++y) {
        const double py = r.y0 + (y + 0.5) * r.res;
        xs.clear();
        for (const auto& poly : areas) {
            const size_t n = poly.size();
            for (size_t i = 0; i < n; ++i) {
                const Vec2& a = poly[i];
                const Vec2& b = poly[(i + 1) % n];
                if ((a.y <= py) == (b.y <= py)) continue;
                xs.push_back(a.x + (py - a.y) / (b.y - a.y) * (b.x - a.x));
            }
        }
        std::sort(xs.begin(), xs.end());
        for (size_t k = 0; k + 1 < xs.size(); k += 2) {
            const int xa = std::max(0, static_cast<int>(std::ceil((xs[k] - r.x0) / r.res - 0.5)));
            const int xb = std::min(r.nx - 1, static_cast<int>(std::floor((xs[k + 1] - r.x0) / r.res - 0.5)));
            for (int x = xa; x <= xb; ++x) r.in[static_cast<size_t>(y) * r.nx + x] = 1;
        }
    }
}

// Abstand zum naechsten Aussenpixel (Zwei-Pass-Chamfer mit 1 und Wurzel 2)
void distanceTransform(Raster& r)
{
    const float big = 1e9f, d1 = 1.0f, d2 = 1.41421356f;
    r.dist.assign(r.in.size(), big);
    auto D = [&](int x, int y) -> float {
        if (x < 0 || y < 0 || x >= r.nx || y >= r.ny) return 0.0f;
        return r.dist[static_cast<size_t>(y) * r.nx + x];
    };
    for (size_t i = 0; i < r.in.size(); ++i)
        if (!r.in[i]) r.dist[i] = 0;
    for (int y = 0; y < r.ny; ++y)
        for (int x = 0; x < r.nx; ++x) {
            float& d = r.dist[static_cast<size_t>(y) * r.nx + x];
            if (d == 0) continue;
            d = std::min({d, D(x - 1, y) + d1, D(x, y - 1) + d1, D(x - 1, y - 1) + d2, D(x + 1, y - 1) + d2});
        }
    for (int y = r.ny - 1; y >= 0; --y)
        for (int x = r.nx - 1; x >= 0; --x) {
            float& d = r.dist[static_cast<size_t>(y) * r.nx + x];
            if (d == 0) continue;
            d = std::min({d, D(x + 1, y) + d1, D(x, y + 1) + d1, D(x + 1, y + 1) + d2, D(x - 1, y + 1) + d2});
        }
    // Pixelmitte bis Rand: halbes Pixel abziehen, in mm umrechnen
    for (auto& d : r.dist) d = d > 0 ? (d - 0.25f) * static_cast<float>(r.res) : 0.0f;
}

// Zhang-Suen-Verduennung auf ein Pixel breite Linien
std::vector<uint8_t> thin(const Raster& r)
{
    std::vector<uint8_t> s = r.in;
    const int nx = r.nx, ny = r.ny;
    auto P = [&](int x, int y) -> int { return x < 0 || y < 0 || x >= nx || y >= ny ? 0 : s[static_cast<size_t>(y) * nx + x]; };
    bool changed = true;
    std::vector<size_t> del;
    while (changed) {
        changed = false;
        for (int pass = 0; pass < 2; ++pass) {
            del.clear();
            for (int y = 0; y < ny; ++y)
                for (int x = 0; x < nx; ++x) {
                    if (!s[static_cast<size_t>(y) * nx + x]) continue;
                    const int p2 = P(x, y - 1), p3 = P(x + 1, y - 1), p4 = P(x + 1, y), p5 = P(x + 1, y + 1);
                    const int p6 = P(x, y + 1), p7 = P(x - 1, y + 1), p8 = P(x - 1, y), p9 = P(x - 1, y - 1);
                    const int b = p2 + p3 + p4 + p5 + p6 + p7 + p8 + p9;
                    if (b < 2 || b > 6) continue;
                    const int seq[9] = {p2, p3, p4, p5, p6, p7, p8, p9, p2};
                    int a = 0;
                    for (int k = 0; k < 8; ++k) a += seq[k] == 0 && seq[k + 1] == 1;
                    if (a != 1) continue;
                    if (pass == 0 ? (p2 * p4 * p6 != 0 || p4 * p6 * p8 != 0) : (p2 * p4 * p8 != 0 || p2 * p6 * p8 != 0)) continue;
                    del.push_back(static_cast<size_t>(y) * nx + x);
                }
            for (size_t i : del) s[i] = 0;
            changed = changed || !del.empty();
        }
    }
    return s;
}

double perpDist(const Vec2& p, const Vec2& a, const Vec2& b)
{
    const double dx = b.x - a.x, dy = b.y - a.y, l = std::hypot(dx, dy);
    if (l < 1e-12) return std::hypot(p.x - a.x, p.y - a.y);
    return std::abs((p.x - a.x) * dy - (p.y - a.y) * dx) / l;
}

void simplify(const ThinLine& in, size_t a, size_t b, double tol, std::vector<bool>& keep)
{
    if (b <= a + 1) return;
    double best = -1;
    size_t idx = a;
    for (size_t i = a + 1; i < b; ++i) {
        const double d = perpDist(in.points[i], in.points[a], in.points[b]);
        // Breitenwechsel zaehlen mit: dort einen Punkt behalten
        const double t = static_cast<double>(i - a) / static_cast<double>(b - a);
        const double dw = std::abs(in.width[i] - (in.width[a] + t * (in.width[b] - in.width[a])));
        const double score = std::max(d, dw * 0.5);
        if (score > best) { best = score; idx = i; }
    }
    if (best > tol) {
        keep[idx] = true;
        simplify(in, a, idx, tol, keep);
        simplify(in, idx, b, tol, keep);
    }
}

} // namespace

std::vector<ThinLine> medialLines(const std::vector<Polygon2>& areas, double minWidth, double maxWidth, double minLength)
{
    std::vector<ThinLine> out;
    if (areas.empty()) return out;
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (const auto& p : areas)
        for (const auto& v : p) {
            x0 = std::min(x0, v.x); y0 = std::min(y0, v.y);
            x1 = std::max(x1, v.x); y1 = std::max(y1, v.y);
        }
    if (x1 <= x0 || y1 <= y0) return out;
    Raster r;
    r.res = std::max(0.015, maxWidth / 28.0);
    // Groesse begrenzen
    while ((x1 - x0) / r.res * (y1 - y0) / r.res > 4e6) r.res *= 1.5;
    r.x0 = x0 - 2 * r.res;
    r.y0 = y0 - 2 * r.res;
    r.nx = static_cast<int>(std::ceil((x1 - x0) / r.res)) + 4;
    r.ny = static_cast<int>(std::ceil((y1 - y0) / r.res)) + 4;
    rasterize(areas, r);
    distanceTransform(r);
    const std::vector<uint8_t> sk = thin(r);
    const int nx = r.nx, ny = r.ny;
    auto S = [&](int x, int y) { return x >= 0 && y >= 0 && x < nx && y < ny && sk[static_cast<size_t>(y) * nx + x]; };
    static const int DX[8] = {1, 1, 0, -1, -1, -1, 0, 1}, DY[8] = {0, 1, 1, 1, 0, -1, -1, -1};
    auto degree = [&](int x, int y) {
        int n = 0;
        for (int k = 0; k < 8; ++k) n += S(x + DX[k], y + DY[k]);
        return n;
    };
    std::vector<uint8_t> visited(sk.size(), 0);
    auto idx = [&](int x, int y) { return static_cast<size_t>(y) * nx + x; };
    auto node = [&](int x, int y) { const int d = degree(x, y); return d != 2; };

    auto emit = [&](const std::vector<std::pair<int, int>>& px, bool closed) {
        if (px.size() < 2) return;
        ThinLine l;
        for (const auto& [x, y] : px) {
            l.points.push_back(r.pos(x, y));
            l.width.push_back(static_cast<float>(std::clamp(2.0 * r.dist[idx(x, y)], minWidth, maxWidth)));
        }
        if (closed) {
            l.points.push_back(l.points.front());
            l.width.push_back(l.width.front());
        }
        double len = 0;
        for (size_t i = 1; i < l.points.size(); ++i) len += std::hypot(l.points[i].x - l.points[i - 1].x, l.points[i].y - l.points[i - 1].y);
        if (len < minLength) return;
        // Zu schmale Stellen (unter der halben Mindestbreite) gar nicht drucken
        double maxRaw = 0;
        for (const auto& [x, y] : px) maxRaw = std::max(maxRaw, 2.0 * r.dist[idx(x, y)]);
        if (maxRaw < 0.5 * minWidth) return;
        std::vector<bool> keep(l.points.size(), false);
        keep.front() = keep.back() = true;
        simplify(l, 0, l.points.size() - 1, r.res * 0.75, keep);
        ThinLine s;
        for (size_t i = 0; i < l.points.size(); ++i)
            if (keep[i]) { s.points.push_back(l.points[i]); s.width.push_back(l.width[i]); }
        out.push_back(std::move(s));
    };

    // Von Endpunkten und Verzweigungen aus entlang der Linien laufen
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            if (!S(x, y) || !node(x, y) || degree(x, y) == 0) continue;
            for (int k = 0; k < 8; ++k) {
                int cx = x + DX[k], cy = y + DY[k];
                if (!S(cx, cy) || visited[idx(cx, cy)]) continue;
                if (node(cx, cy)) {
                    // zwei Knoten direkt nebeneinander: nur einmal verbinden
                    if (idx(cx, cy) < idx(x, y)) continue;
                    emit({{x, y}, {cx, cy}}, false);
                    continue;
                }
                std::vector<std::pair<int, int>> px = {{x, y}};
                int px0 = x, py0 = y;
                while (true) {
                    px.push_back({cx, cy});
                    if (node(cx, cy)) break;
                    visited[idx(cx, cy)] = 1;
                    int nxp = -1, nyp = -1;
                    for (int j = 0; j < 8; ++j) {
                        const int tx = cx + DX[j], ty = cy + DY[j];
                        if (!S(tx, ty) || (tx == px0 && ty == py0)) continue;
                        if (!node(tx, ty) && visited[idx(tx, ty)]) continue;
                        nxp = tx; nyp = ty;
                        if (node(tx, ty)) break;
                    }
                    if (nxp < 0) break;
                    px0 = cx; py0 = cy;
                    cx = nxp; cy = nyp;
                }
                emit(px, false);
            }
        }
    // Geschlossene Ringe ohne Knoten
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x) {
            if (!S(x, y) || visited[idx(x, y)] || node(x, y)) continue;
            std::vector<std::pair<int, int>> px;
            int cx = x, cy = y, px0 = -1, py0 = -1;
            while (true) {
                visited[idx(cx, cy)] = 1;
                px.push_back({cx, cy});
                int nxp = -1, nyp = -1;
                for (int j = 0; j < 8; ++j) {
                    const int tx = cx + DX[j], ty = cy + DY[j];
                    if (!S(tx, ty) || (tx == px0 && ty == py0) || visited[idx(tx, ty)]) continue;
                    nxp = tx; nyp = ty;
                    break;
                }
                if (nxp < 0) break;
                px0 = cx; py0 = cy;
                cx = nxp; cy = nyp;
            }
            emit(px, true);
        }
    return out;
}

} // namespace fw
