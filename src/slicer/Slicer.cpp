#include "slicer/Slicer.h"
#include "slicer/GcodeWriter.h"
#include "slicer/ThinWalls.h"

#include <clipper.hpp>

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Mat.hxx>
#include <Bnd_Box.hxx>
#include <Standard_Failure.hxx>

#include <algorithm>
#include <cmath>
#include <map>
#include <iomanip>
#include <sstream>

namespace fw {

namespace {

using ClipperLib::IntPoint;
using ClipperLib::Path;
using ClipperLib::Paths;

constexpr double kScale = 1000.0; // Clipper rechnet ganzzahlig in Mikrometern

Path toPath(const Polygon2& poly)
{
    Path p;
    p.reserve(poly.size());
    for (const auto& v : poly)
        p.emplace_back(std::llround(v.x * kScale), std::llround(v.y * kScale));
    return p;
}

Polygon2 toPoly(const Path& p)
{
    Polygon2 poly;
    poly.reserve(p.size());
    for (const auto& v : p) poly.push_back({v.X / kScale, v.Y / kScale});
    return poly;
}

Paths offset(const Paths& in, double deltaMm)
{
    Paths out;
    ClipperLib::ClipperOffset co(2.0, 0.25 * kScale / 100.0);
    co.AddPaths(in, ClipperLib::jtMiter, ClipperLib::etClosedPolygon);
    co.Execute(out, deltaMm * kScale);
    return out;
}

Paths boolean(const Paths& a, const Paths& b, ClipperLib::ClipType type)
{
    Paths out;
    ClipperLib::Clipper c;
    c.AddPaths(a, ClipperLib::ptSubject, true);
    c.AddPaths(b, ClipperLib::ptClip, true);
    c.Execute(type, out, ClipperLib::pftNonZero, ClipperLib::pftNonZero);
    return out;
}

// Parallele Fuellinien im Abstand spacing unter dem Winkel angleDeg,
// beschnitten auf die Region. Das Linienraster ist global ausgerichtet,
// damit duenne Fuellung ueber die Schichten fluchtet.
std::vector<Polygon2> lineFill(const Paths& region, double spacing, double angleDeg, double phase = 0)
{
    std::vector<Polygon2> result;
    if (region.empty() || spacing <= 0) return result;

    const double a = angleDeg * M_PI / 180.0;
    const double ca = std::cos(a), sa = std::sin(a);

    // Region um -a drehen, dann waagrechte Linien erzeugen
    Paths rotated;
    ClipperLib::cInt minX = 0, maxX = 0, minY = 0, maxY = 0;
    bool first = true;
    for (const auto& p : region) {
        Path rp;
        for (const auto& v : p) {
            const double x = v.X, y = v.Y;
            IntPoint q(std::llround(x * ca + y * sa), std::llround(-x * sa + y * ca));
            if (first) { minX = maxX = q.X; minY = maxY = q.Y; first = false; }
            minX = std::min(minX, q.X); maxX = std::max(maxX, q.X);
            minY = std::min(minY, q.Y); maxY = std::max(maxY, q.Y);
            rp.push_back(q);
        }
        rotated.push_back(rp);
    }

    const double step = spacing * kScale;
    const double ph = std::fmod(phase * kScale, step);
    Paths lines;
    for (double y = std::ceil((minY - ph) / step) * step + ph; y <= maxY; y += step) {
        const auto yi = static_cast<ClipperLib::cInt>(std::llround(y));
        lines.push_back({IntPoint(minX - 10, yi), IntPoint(maxX + 10, yi)});
    }

    ClipperLib::Clipper c;
    c.AddPaths(lines, ClipperLib::ptSubject, false);
    c.AddPaths(rotated, ClipperLib::ptClip, true);
    ClipperLib::PolyTree tree;
    c.Execute(ClipperLib::ctIntersection, tree, ClipperLib::pftNonZero, ClipperLib::pftNonZero);
    Paths open;
    ClipperLib::OpenPathsFromPolyTree(tree, open);

    for (const auto& p : open) {
        Polygon2 poly;
        for (const auto& v : p) {
            const double x = v.X, y = v.Y;
            poly.push_back({(x * ca - y * sa) / kScale, (x * sa + y * ca) / kScale});
        }
        if (poly.size() >= 2) result.push_back(std::move(poly));
    }
    return result;
}

// Offene Linien (Raumkoordinaten in mm) auf die Region beschneiden
std::vector<Polygon2> clipOpen(const std::vector<Polygon2>& lines, const Paths& region)
{
    std::vector<Polygon2> result;
    if (lines.empty() || region.empty()) return result;
    Paths open;
    for (const auto& l : lines)
        if (l.size() >= 2) open.push_back(toPath(l));
    ClipperLib::Clipper c;
    c.AddPaths(open, ClipperLib::ptSubject, false);
    c.AddPaths(region, ClipperLib::ptClip, true);
    ClipperLib::PolyTree tree;
    c.Execute(ClipperLib::ctIntersection, tree, ClipperLib::pftNonZero, ClipperLib::pftNonZero);
    Paths out;
    ClipperLib::OpenPathsFromPolyTree(tree, out);
    for (const auto& p : out) {
        Polygon2 poly = toPoly(p);
        if (poly.size() >= 2) result.push_back(std::move(poly));
    }
    return result;
}

void regionBounds(const Paths& region, double& x0, double& y0, double& x1, double& y1)
{
    x0 = y0 = 1e300;
    x1 = y1 = -1e300;
    for (const auto& p : region)
        for (const auto& v : p) {
            x0 = std::min(x0, v.X / kScale); x1 = std::max(x1, v.X / kScale);
            y0 = std::min(y0, v.Y / kScale); y1 = std::max(y1, v.Y / kScale);
        }
}

// Gyroid: sin(X)cos(Y) + sin(Y)cos(Z) + sin(Z)cos(X) = 0 mit Zellgroesse 'cell' (mm).
// Fuer jede Hoehe ist das eine Schar geschwungener Kurven; je Kurve wird y(x) geschlossen geloest.
// Offene Linie vereinfachen (Douglas-Peucker): Punkte weglassen, die weniger als tol von der Sehne abweichen
void simplifyOpenRec(const Polygon2& in, size_t a, size_t b, double tol, std::vector<bool>& keep)
{
    if (b <= a + 1) return;
    const Vec2 A = in[a], B = in[b];
    const double dx = B.x - A.x, dy = B.y - A.y, len = std::hypot(dx, dy);
    double best = -1;
    size_t idx = a;
    for (size_t i = a + 1; i < b; ++i) {
        const double d = len > 1e-12 ? std::abs((in[i].x - A.x) * dy - (in[i].y - A.y) * dx) / len
                                     : std::hypot(in[i].x - A.x, in[i].y - A.y);
        if (d > best) { best = d; idx = i; }
    }
    if (best <= tol) return;
    keep[idx] = true;
    simplifyOpenRec(in, a, idx, tol, keep);
    simplifyOpenRec(in, idx, b, tol, keep);
}

Polygon2 simplifyOpen(const Polygon2& in, double tol)
{
    if (in.size() < 3) return in;
    std::vector<bool> keep(in.size(), false);
    keep.front() = keep.back() = true;
    simplifyOpenRec(in, 0, in.size() - 1, tol, keep);
    Polygon2 out;
    for (size_t i = 0; i < in.size(); ++i)
        if (keep[i]) out.push_back(in[i]);
    return out;
}

std::vector<Polygon2> gyroidFill(const Paths& region, double cell, double z)
{
    std::vector<Polygon2> lines;
    if (region.empty() || cell <= 0) return lines;
    double x0, y0, x1, y1;
    regionBounds(region, x0, y0, x1, y1);
    const double k = 2 * M_PI / cell;
    const double Z = z * k;
    const double sz = std::sin(Z), cz = std::cos(Z);
    // Bei |cos Z| klein laufen die Kurven eher in y-Richtung: dann x und y tauschen
    const bool swap = std::abs(cz) < std::abs(sz);
    const double u0 = swap ? y0 : x0, u1 = swap ? y1 : x1, v0 = swap ? x0 : y0, v1 = swap ? x1 : y1;
    const double du = cell / 48.0;
    const int jFrom = static_cast<int>(std::floor(v0 / cell)) - 1, jTo = static_cast<int>(std::ceil(v1 / cell)) + 1;
    for (int j = jFrom; j <= jTo; ++j) {
        for (int branch = -1; branch <= 1; branch += 2) {
            Polygon2 cur;
            double lastV = 0;
            for (double u = std::floor(u0 / du) * du - du; u <= u1 + du; u += du) {
                const double U = u * k;
                // Normalform: a cos V + b sin V + c = 0
                // ohne Tausch (X = U, gesucht Y = V): sin U cos V + cos Z sin V + sin Z cos U
                // mit Tausch (Y = U, gesucht X = V):  sin Z cos V + cos U sin V + sin U cos Z
                const double a = swap ? sz : std::sin(U);
                const double b = swap ? std::cos(U) : cz;
                const double c = swap ? std::sin(U) * cz : sz * std::cos(U);
                const double r = std::hypot(a, b);
                bool ok = r > 1e-9 && std::abs(c) <= r;
                double V = 0;
                if (ok) {
                    const double phi = std::atan2(b, a);
                    V = phi + branch * std::acos(std::clamp(-c / r, -1.0, 1.0)) + 2 * M_PI * j;
                }
                const double v = V / k;
                if (ok && !cur.empty() && std::abs(v - lastV) > cell / 4) ok = false; // Sprung: Kurve neu beginnen
                if (!ok) {
                    if (cur.size() >= 2) lines.push_back(std::move(cur));
                    cur.clear();
                    if (r > 1e-9 && std::abs(c) <= r) { cur.push_back(swap ? Vec2{v, u} : Vec2{u, v}); lastV = v; }
                    continue;
                }
                cur.push_back(swap ? Vec2{v, u} : Vec2{u, v});
                lastV = v;
            }
            if (cur.size() >= 2) lines.push_back(std::move(cur));
        }
    }
    // Fein abgetastet, aber fuer den G-Code genuegen wenige Punkte (sonst viele MB und ruckelnde Fahrt)
    for (auto& l : lines) l = simplifyOpen(l, 0.025);
    return clipOpen(lines, region);
}

// Wabe: Zickzack-Reihen mit flachen Stuecken; benachbarte Reihen liegen an den flachen Stuecken
// eine Linienbreite nebeneinander, zusammen ergeben sie Sechsecke (in jeder Schicht gleich).
std::vector<Polygon2> honeycombFill(const Paths& region, double side, double w)
{
    std::vector<Polygon2> lines;
    if (region.empty() || side <= 0) return lines;
    double x0, y0, x1, y1;
    regionBounds(region, x0, y0, x1, y1);
    const double h = side * std::sqrt(3.0) / 2.0;
    const double pitch = 2 * h + w;     // Abstand gleichartiger Reihen
    const double period = 3 * side;
    const double xs = std::floor(x0 / period) * period - period;
    for (double y = std::floor(y0 / pitch) * pitch - pitch; y <= y1 + pitch; y += pitch) {
        // Reihe A (Grundlinie y, Spitzen nach oben) und Reihe B (gespiegelt darueber)
        for (int row = 0; row < 2; ++row) {
            Polygon2 l;
            const double base = row == 0 ? y : y + pitch;
            const double tip = row == 0 ? y + h : y + pitch - h - w;
            for (double x = xs; x <= x1 + period; x += period) {
                l.push_back({x, base});
                l.push_back({x + side, base});
                l.push_back({x + 1.5 * side, tip});
                l.push_back({x + 2.5 * side, tip});
            }
            l.push_back({std::ceil((x1 + period - xs) / period) * period + xs, base});
            lines.push_back(std::move(l));
        }
    }
    return clipOpen(lines, region);
}

// Kubisch: drei Linienscharen (60° versetzt), die mit der Hoehe wandern und so schraeg stehende Wuerfel bilden
std::vector<Polygon2> cubicFill(const Paths& region, double spacing, double angleDeg, double z)
{
    std::vector<Polygon2> lines;
    const double shift = z / std::sqrt(2.0);
    for (int k = 0; k < 3; ++k) {
        auto l = lineFill(region, spacing, angleDeg + 60.0 * k, shift);
        lines.insert(lines.end(), std::make_move_iterator(l.begin()), std::make_move_iterator(l.end()));
    }
    return lines;
}

double dist2(const Vec2& a, const Vec2& b)
{
    return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
}

// Ordnet offene Linien gierig nach kuerzestem Leerweg (inkl. Umdrehen).
void orderLines(std::vector<Polygon2>& lines, Vec2 pos)
{
    std::vector<Polygon2> ordered;
    ordered.reserve(lines.size());
    std::vector<bool> used(lines.size(), false);
    for (size_t n = 0; n < lines.size(); ++n) {
        size_t best = 0; bool rev = false; double bestD = 1e300;
        for (size_t i = 0; i < lines.size(); ++i) {
            if (used[i]) continue;
            const double d1 = dist2(pos, lines[i].front()), d2 = dist2(pos, lines[i].back());
            if (d1 < bestD) { bestD = d1; best = i; rev = false; }
            if (d2 < bestD) { bestD = d2; best = i; rev = true; }
        }
        used[best] = true;
        Polygon2 l = std::move(lines[best]);
        if (rev) std::reverse(l.begin(), l.end());
        pos = l.back();
        ordered.push_back(std::move(l));
    }
    lines = std::move(ordered);
}

// Dreht eine geschlossene Kontur so, dass sie am Punkt naechst pos beginnt.
void rotateLoopTo(Polygon2& loop, const Vec2& pos)
{
    size_t best = 0; double bestD = 1e300;
    for (size_t i = 0; i < loop.size(); ++i) {
        const double d = dist2(loop[i], pos);
        if (d < bestD) { bestD = d; best = i; }
    }
    std::rotate(loop.begin(), loop.begin() + static_cast<long>(best), loop.end());
}

// Startpunkt hinten (groesstes Y, bei Gleichstand kleinstes X)
void rotateLoopToRear(Polygon2& loop)
{
    size_t best = 0;
    for (size_t i = 1; i < loop.size(); ++i)
        if (loop[i].y > loop[best].y + 1e-6 || (std::abs(loop[i].y - loop[best].y) <= 1e-6 && loop[i].x < loop[best].x))
            best = i;
    std::rotate(loop.begin(), loop.begin() + static_cast<long>(best), loop.end());
}

// Naht in eine Ecke legen: Innenecken zuerst, dann scharfe Aussenecken; nahe an der Naht der Schicht darunter
void rotateLoopToCorner(Polygon2& loop, const std::vector<Vec2>& prevSeams, double w)
{
    const size_t n = loop.size();
    if (n < 3) return;
    double area = 0;
    for (size_t i = 0; i < n; ++i) area += loop[i].x * loop[(i + 1) % n].y - loop[(i + 1) % n].x * loop[i].y;
    const bool ccw = area > 0;
    size_t best = 0;
    double bestScore = 1e300;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = loop[(i + n - 1) % n];
        const Vec2& b = loop[i];
        const Vec2& c = loop[(i + 1) % n];
        const double ux = b.x - a.x, uy = b.y - a.y, vx = c.x - b.x, vy = c.y - b.y;
        const double lu = std::hypot(ux, uy), lv = std::hypot(vx, vy);
        if (lu < 1e-9 || lv < 1e-9) continue;
        const double cross = (ux * vy - uy * vx) / (lu * lv);
        const double dot = (ux * vx + uy * vy) / (lu * lv);
        const double turn = std::atan2(cross, dot); // >0 Linkskurve
        const bool concave = ccw ? turn < 0 : turn > 0;
        // Kurze Stuecke an Rundungen zaehlen kaum als Ecke
        const double sharp = std::abs(turn) * std::min(1.0, std::min(lu, lv) / (2 * w));
        double score = -(concave ? 1.6 : 1.0) * sharp;
        if (!prevSeams.empty()) {
            double d = 1e300;
            for (const auto& p : prevSeams) d = std::min(d, dist2(p, b));
            score += 0.08 * std::min(std::sqrt(d), 20.0);
        }
        if (score < bestScore) { bestScore = score; best = i; }
    }
    std::rotate(loop.begin(), loop.begin() + static_cast<long>(best), loop.end());
}

// Naht an einer zufaelligen Stelle des Umfangs (reproduzierbar je Schicht und Schleife)
void rotateLoopRandom(Polygon2& loop, unsigned seed)
{
    const size_t n = loop.size();
    if (n < 2) return;
    double total = 0;
    for (size_t i = 0; i < n; ++i) total += std::sqrt(dist2(loop[i], loop[(i + 1) % n]));
    seed = seed * 1103515245u + 12345u;
    seed ^= seed >> 13;
    seed *= 2654435761u;
    double t = (seed % 100000u) / 100000.0 * total;
    for (size_t i = 0; i < n; ++i) {
        const Vec2 a = loop[i], b = loop[(i + 1) % n];
        const double l = std::sqrt(dist2(a, b));
        if (t <= l) {
            const double f = l > 1e-12 ? t / l : 0;
            const Vec2 p{a.x + (b.x - a.x) * f, a.y + (b.y - a.y) * f};
            size_t start = i + 1;
            if (f > 1e-6 && f < 1 - 1e-6) loop.insert(loop.begin() + static_cast<long>(i + 1), p);
            else start = f <= 1e-6 ? i : (i + 1) % n;
            std::rotate(loop.begin(), loop.begin() + static_cast<long>(start % loop.size()), loop.end());
            return;
        }
        t -= l;
    }
}

// Fuzzy Skin: Punkte im Abstand ~pointDist einfuegen und zufaellig entlang der Normalen verschieben
Polygon2 fuzzLoop(const Polygon2& loop, double thickness, double pointDist, unsigned& seed)
{
    const size_t n = loop.size();
    if (n < 3) return loop;
    double area = 0;
    for (size_t i = 0; i < n; ++i) area += loop[i].x * loop[(i + 1) % n].y - loop[(i + 1) % n].x * loop[i].y;
    const double side = area > 0 ? 1.0 : -1.0; // Aussennormale links/rechts je nach Umlaufsinn
    auto rnd = [&seed] {
        seed = seed * 1664525u + 1013904223u;
        return (seed >> 8) / 16777216.0;
    };
    Polygon2 out;
    double carry = rnd() * pointDist;
    for (size_t i = 0; i < n; ++i) {
        const Vec2& a = loop[i];
        const Vec2& b = loop[(i + 1) % n];
        const double dx = b.x - a.x, dy = b.y - a.y, len = std::hypot(dx, dy);
        if (len < 1e-9) continue;
        const double nx = side * dy / len, ny = -side * dx / len;
        double t = carry;
        while (t < len) {
            const double off = (rnd() - 0.5) * thickness;
            out.push_back({a.x + dx * t / len + nx * off, a.y + dy * t / len + ny * off});
            t += pointDist * (0.5 + rnd());
        }
        carry = t - len;
    }
    return out.size() >= 3 ? out : loop;
}

Paths outerOnly(const Paths& in)
{
    Paths out;
    for (const auto& p : in) if (ClipperLib::Orientation(p)) out.push_back(p);
    return out;
}

bool insideRegion(const Paths& region, const Vec2& v)
{
    const IntPoint pt(std::llround(v.x * kScale), std::llround(v.y * kScale));
    int count = 0;
    for (const auto& p : region)
        if (ClipperLib::PointInPolygon(pt, p) != 0) ++count;
    return count % 2 == 1;
}

// Zerlegt eine Flaeche in zusammenhaengende Inseln (Aussenkontur mit ihren Loechern).
std::vector<Paths> islands(const Paths& area)
{
    std::vector<Paths> out;
    ClipperLib::Clipper c;
    c.AddPaths(area, ClipperLib::ptSubject, true);
    ClipperLib::PolyTree tree;
    c.Execute(ClipperLib::ctUnion, tree, ClipperLib::pftNonZero, ClipperLib::pftNonZero);
    std::vector<const ClipperLib::PolyNode*> stack;
    for (const auto* child : tree.Childs) stack.push_back(child);
    while (!stack.empty()) {
        const auto* node = stack.back();
        stack.pop_back();
        Paths island{node->Contour};
        for (const auto* hole : node->Childs) {
            island.push_back(hole->Contour);
            for (const auto* inner : hole->Childs) stack.push_back(inner);
        }
        out.push_back(std::move(island));
    }
    return out;
}

// Richtung fuer eine Bruecke: die Linien sollen moeglichst an beiden Enden aufliegen
// und dabei moeglichst kurz sein.
double bridgeAngle(const Paths& island, const Paths& support, double w)
{
    double bestAngle = 0, bestScore = -1, bestLen = 1e300;
    for (int k = 0; k < 12; ++k) {
        const double a = k * 15.0;
        const auto lines = lineFill(island, 2 * w, a);
        if (lines.empty()) continue;
        double total = 0, anchored = 0;
        for (const auto& l : lines) {
            const double len = std::sqrt(dist2(l.front(), l.back()));
            total += len;
            if (insideRegion(support, l.front()) && insideRegion(support, l.back())) anchored += len;
        }
        const double score = anchored / total;
        const double meanLen = total / static_cast<double>(lines.size());
        if (score > bestScore + 0.02 || (std::abs(score - bestScore) <= 0.02 && meanLen < bestLen)) {
            bestScore = score; bestLen = meanLen; bestAngle = a;
        }
    }
    return bestAngle;
}

void addLoops(std::vector<ToolPath>& out, const Paths& paths, PathType type)
{
    for (const auto& p : paths)
        if (p.size() >= 3) out.push_back({type, toPoly(p), true});
}

// Leerfahrt von a nach b innerhalb der Flaeche comb: gerade, wenn moeglich, sonst an den
// Konturen entlang um Loecher und Einbuchtungen herum. Liefert false, wenn das nicht geht
// (Punkte ausserhalb, in verschiedenen Inseln oder unklare Schnitte).
bool combRoute(const Paths& comb, const std::vector<Polygon2>& loops, const Vec2& a, const Vec2& b, std::vector<Vec2>& route)
{
    route.clear();
    if (comb.empty() || !insideRegion(comb, a) || !insideRegion(comb, b)) return false;
    struct Hit { double t; size_t loop, edge; Vec2 p; };
    std::vector<Hit> hits;
    const double dx = b.x - a.x, dy = b.y - a.y;
    for (size_t li = 0; li < loops.size(); ++li) {
        const Polygon2& L = loops[li];
        const size_t m = L.size();
        for (size_t k = 0; k < m; ++k) {
            const Vec2& p = L[k];
            const Vec2& q = L[(k + 1) % m];
            const double ex = q.x - p.x, ey = q.y - p.y;
            const double den = dx * ey - dy * ex;
            if (std::abs(den) < 1e-12) continue;
            const double t = ((p.x - a.x) * ey - (p.y - a.y) * ex) / den;
            const double u = ((p.x - a.x) * dy - (p.y - a.y) * dx) / den;
            if (t > 1e-9 && t < 1 - 1e-9 && u >= 0 && u < 1)
                hits.push_back({t, li, k, {a.x + dx * t, a.y + dy * t}});
        }
    }
    if (hits.empty()) { route.push_back(b); return true; }
    if (hits.size() % 2 != 0) return false;
    std::sort(hits.begin(), hits.end(), [](const Hit& h1, const Hit& h2) { return h1.t < h2.t; });
    for (size_t h = 0; h < hits.size(); h += 2) {
        const Hit& out = hits[h];
        const Hit& in = hits[h + 1];
        if (out.loop != in.loop) return false;
        const Polygon2& L = loops[out.loop];
        const size_t m = L.size();
        route.push_back(out.p);
        if (out.edge != in.edge) {
            // Vorwaerts: Ecken edge+1 .. in.edge, rueckwaerts: Ecken edge .. in.edge+1
            std::vector<Vec2> fwd, bwd;
            for (size_t k = (out.edge + 1) % m;; k = (k + 1) % m) { fwd.push_back(L[k]); if (k == in.edge) break; }
            for (size_t k = out.edge;; k = (k + m - 1) % m) { bwd.push_back(L[k]); if (k == (in.edge + 1) % m) break; }
            auto length = [&](const std::vector<Vec2>& pts) {
                double s = std::sqrt(dist2(out.p, pts.front())) + std::sqrt(dist2(pts.back(), in.p));
                for (size_t k = 1; k < pts.size(); ++k) s += std::sqrt(dist2(pts[k - 1], pts[k]));
                return s;
            };
            const auto& best = length(fwd) <= length(bwd) ? fwd : bwd;
            route.insert(route.end(), best.begin(), best.end());
        }
        route.push_back(in.p);
    }
    route.push_back(b);
    return true;
}

// Schichtgrenzen fuer variable Schichthoehe. Je Hoehe wird die flachste schraege Flaeche
// gesucht; die Stufe h * |nz| darf die erlaubte Abweichung nicht ueberschreiten.
std::vector<double> adaptiveTops(const std::vector<Triangle>& tris, double sizeZ, const PrinterProfile& pp)
{
    const double hMin = std::max(0.02, std::min(pp.adaptiveMinHeight, pp.adaptiveMaxHeight));
    const double hMax = std::max(hMin, pp.adaptiveMaxHeight);
    const double bin = 0.01;
    const size_t nb = static_cast<size_t>(std::ceil(sizeZ / bin)) + 2;
    std::vector<float> steep(nb, 0.0f); // groesstes |nz| schraeger Flaechen je Hoehenabschnitt
    for (const auto& t : tris) {
        const double ux = t.v[1][0] - t.v[0][0], uy = t.v[1][1] - t.v[0][1], uz = t.v[1][2] - t.v[0][2];
        const double vx = t.v[2][0] - t.v[0][0], vy = t.v[2][1] - t.v[0][1], vz = t.v[2][2] - t.v[0][2];
        const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        const double len = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (len < 1e-12) continue;
        const double a = std::abs(nz) / len;
        if (a > 0.995) continue; // waagrechte Flaechen liegen ohnehin auf einer Schichtgrenze
        const double z0 = std::min({t.v[0][2], t.v[1][2], t.v[2][2]}), z1 = std::max({t.v[0][2], t.v[1][2], t.v[2][2]});
        const size_t b0 = static_cast<size_t>(std::max(0.0, z0 / bin)), b1 = std::min(nb - 1, static_cast<size_t>(std::max(0.0, z1 / bin)));
        for (size_t b = b0; b <= b1; ++b) steep[b] = std::max(steep[b], static_cast<float>(a));
    }
    auto maxIn = [&](double za, double zb) {
        const size_t b0 = std::min(nb - 1, static_cast<size_t>(std::max(0.0, za / bin)));
        const size_t b1 = std::min(nb - 1, static_cast<size_t>(std::max(0.0, zb / bin)));
        float m = 0;
        for (size_t b = b0; b <= b1; ++b) m = std::max(m, steep[b]);
        return static_cast<double>(m);
    };
    auto heightFor = [&](double a) { return a < 1e-6 ? hMax : std::min(hMax, std::max(hMin, pp.adaptiveDeviation / a)); };

    std::vector<double> tops;
    double z = std::min(pp.firstLayerHeight, sizeZ);
    tops.push_back(z);
    double last = pp.firstLayerHeight;
    while (z < sizeZ - 1e-6) {
        double h = heightFor(maxIn(z, z + hMax));
        h = heightFor(maxIn(z, z + h));          // schmaleres Fenster pruefen
        h = std::min(h, last * 1.5);             // sanfte Uebergaenge
        h = std::max(hMin, h);
        // Rest nicht zu duenn werden lassen; die letzte Schicht endet genau oben
        if (sizeZ - z <= h + hMin * 0.5) {
            h = sizeZ - z;
            if (h < hMin - 1e-9 && tops.size() > 1 && last + h <= hMax + 1e-9) { tops.back() = sizeZ; break; } // Rest an die letzte Schicht
        }
        if (h < 1e-3) break;
        z += h;
        tops.push_back(z);
        last = h;
    }
    return tops;
}

// --- Baumstuetzen ----------------------------------------------------------------
struct TreeNode {
    double x, y, r;
};

Path circlePath(double x, double y, double r)
{
    Path p;
    const int seg = std::max(8, std::min(32, static_cast<int>(r * 8)));
    for (int k = 0; k < seg; ++k) {
        const double a = 2 * M_PI * k / seg;
        p.emplace_back(std::llround((x + r * std::cos(a)) * kScale), std::llround((y + r * std::sin(a)) * kScale));
    }
    return p;
}

bool insidePaths(const Paths& ps, double x, double y)
{
    const IntPoint q(std::llround(x * kScale), std::llround(y * kScale));
    int inside = 0;
    for (const auto& p : ps) {
        const int r = ClipperLib::PointInPolygon(q, p);
        if (r == 0) continue;
        inside += ClipperLib::Orientation(p) ? 1 : -1;
    }
    return inside > 0;
}

// Naechster Punkt auf dem Rand der Flaechen (mm)
bool nearestOnBoundary(const Paths& ps, double x, double y, double& ox, double& oy)
{
    double best = 1e100;
    for (const auto& p : ps)
        for (size_t i = 0; i < p.size(); ++i) {
            const double ax = p[i].X / kScale, ay = p[i].Y / kScale;
            const double bx = p[(i + 1) % p.size()].X / kScale, by = p[(i + 1) % p.size()].Y / kScale;
            const double dx = bx - ax, dy = by - ay;
            const double l2 = dx * dx + dy * dy;
            double t = l2 > 0 ? ((x - ax) * dx + (y - ay) * dy) / l2 : 0;
            t = std::clamp(t, 0.0, 1.0);
            const double px = ax + t * dx, py = ay + t * dy;
            const double d = (px - x) * (px - x) + (py - y) * (py - y);
            if (d < best) { best = d; ox = px; oy = py; }
        }
    return best < 1e99;
}

// Stuetzflaechen je Schicht als Baum: Kontaktpunkte unter den Ueberhaengen, Aeste wachsen nach unten
// zusammen, weichen dem Teil aus und enden auf dem Bett (oder auf dem Teil, wenn erlaubt).
std::vector<Paths> treeSupport(const std::vector<Paths>& overhang, const std::vector<Paths>& region,
                               const std::vector<Paths>& below, const std::vector<double>& heights,
                               const PrinterProfile& pp, bool plateOnly, size_t gap)
{
    const size_t n = region.size();
    std::vector<Paths> out(n);
    std::vector<TreeNode> nodes;
    const double tipR = std::max(0.2, pp.treeTipDiameter / 2);
    const double maxR = std::max(tipR, pp.treeMaxDiameter / 2);
    const double tanA = std::tan(std::clamp(pp.treeBranchAngle, 5.0, 80.0) * M_PI / 180.0);
    const double grid = std::max(2.0, 4.0 * tipR + 1.5);
    const double xy = pp.supportXYDistance;
    for (size_t jj = n; jj-- > 0;) {
        // neue Kontaktpunkte und Dach (volle Flaeche direkt unter dem Ueberhang)
        const size_t src = jj + 1 + gap;
        if (src < n && !overhang[src].empty()) {
            out[jj] = boolean(out[jj], overhang[src], ClipperLib::ctUnion);
            for (const auto& poly : overhang[src]) {
                if (!ClipperLib::Orientation(poly)) continue;
                ClipperLib::cInt x0 = poly[0].X, x1 = x0, y0 = poly[0].Y, y1 = y0;
                for (const auto& v : poly) { x0 = std::min(x0, v.X); x1 = std::max(x1, v.X); y0 = std::min(y0, v.Y); y1 = std::max(y1, v.Y); }
                const double gx0 = std::floor(x0 / kScale / grid) * grid, gy0 = std::floor(y0 / kScale / grid) * grid;
                bool any = false;
                for (double gx = gx0; gx <= x1 / kScale; gx += grid)
                    for (double gy = gy0; gy <= y1 / kScale; gy += grid)
                        if (insidePaths(overhang[src], gx, gy)) { nodes.push_back({gx, gy, tipR}); any = true; }
                if (!any) {
                    // kleine Flaeche: Mitte des Rahmens bzw. erster Punkt
                    const double cx = (x0 + x1) / 2.0 / kScale, cy = (y0 + y1) / 2.0 / kScale;
                    if (insidePaths(overhang[src], cx, cy)) nodes.push_back({cx, cy, tipR});
                    else nodes.push_back({poly[0].X / kScale, poly[0].Y / kScale, tipR});
                }
            }
        }
        if (nodes.empty()) continue;
        const double step = heights[jj] * tanA;
        // zusammenwachsen: zum naechsten Nachbarn ziehen, bei Beruehrung vereinen
        std::vector<bool> dead(nodes.size(), false);
        for (size_t a = 0; a < nodes.size(); ++a) {
            if (dead[a]) continue;
            double best = 1e100;
            size_t bi = a;
            for (size_t b = 0; b < nodes.size(); ++b) {
                if (b == a || dead[b]) continue;
                const double d = std::hypot(nodes[b].x - nodes[a].x, nodes[b].y - nodes[a].y);
                if (d < best) { best = d; bi = b; }
            }
            if (bi == a) continue;
            TreeNode& A = nodes[a];
            TreeNode& B = nodes[bi];
            if (best <= std::max(step, 0.5 * (A.r + B.r))) {
                const double wa = A.r * A.r, wb = B.r * B.r;
                A.x = (A.x * wa + B.x * wb) / (wa + wb);
                A.y = (A.y * wa + B.y * wb) / (wa + wb);
                A.r = std::min(maxR, std::sqrt(wa + wb));
                dead[bi] = true;
            } else if (best < 20.0) {
                const double t = std::min(step, best / 2) / best;
                A.x += (B.x - A.x) * t;
                A.y += (B.y - A.y) * t;
            }
        }
        std::vector<TreeNode> next;
        // Ausweichbereiche nach Radius (0,5 mm Stufen) zwischenspeichern
        std::map<int, Paths> avoidCache;
        const Paths& obstacle = plateOnly ? below[jj] : region[jj];
        Paths obstacleAll = plateOnly ? boolean(below[jj], region[jj], ClipperLib::ctUnion) : region[jj];
        for (size_t a = 0; a < nodes.size(); ++a) {
            if (dead[a]) continue;
            TreeNode nd = nodes[a];
            nd.r = std::min(maxR, nd.r + heights[jj] * 0.05);
            if (!plateOnly && insidePaths(region[jj], nd.x, nd.y)) continue; // steht auf dem Teil
            const int key = static_cast<int>(std::ceil(nd.r * 2));
            auto it = avoidCache.find(key);
            if (it == avoidCache.end()) it = avoidCache.emplace(key, offset(obstacleAll, xy + key / 2.0)).first;
            if (insidePaths(it->second, nd.x, nd.y)) {
                double ox, oy;
                if (nearestOnBoundary(it->second, nd.x, nd.y, ox, oy)) {
                    const double dx = ox - nd.x, dy = oy - nd.y, d = std::hypot(dx, dy);
                    if (d > 1e-9) { nd.x = ox + dx / d * 0.05; nd.y = oy + dy / d * 0.05; }
                }
                // eingeschlossen (nur vom Bett): Ast aufgeben
                if (plateOnly && insidePaths(obstacle, nd.x, nd.y)) continue;
            }
            next.push_back(nd);
        }
        nodes.swap(next);
        Paths circles;
        for (const auto& nd : nodes) circles.push_back(circlePath(nd.x, nd.y, nd.r));
        if (!circles.empty()) {
            Paths u = boolean(circles, Paths{}, ClipperLib::ctUnion);
            out[jj] = boolean(out[jj], u, ClipperLib::ctUnion);
        }
        out[jj] = boolean(out[jj], offset(region[jj], xy), ClipperLib::ctDifference);
    }
    return out;
}

} // namespace

struct Cancelled {};

gp_Vec bedPlacement(const TopoDS_Shape& body, const PrinterProfile& pp, double offX, double offY)
{
    Bnd_Box box;
    BRepBndLib::AddOptimal(body, box, Standard_False, Standard_False);
    if (box.IsVoid()) return {};
    double x0, y0, z0, x1, y1, z1;
    box.Get(x0, y0, z0, x1, y1, z1);
    return gp_Vec(pp.bedX / 2 + offX - (x0 + x1) / 2, pp.bedY / 2 + offY - (y0 + y1) / 2, -z0);
}

namespace {
SliceResult sliceImpl(const TopoDS_Shape& bodyIn, const PrinterProfile& pp, const ProgressFn& progress,
                      const std::vector<PrintModifier>& modifiers, double offX, double offY);
}

TopoDS_Shape scaleShape(const TopoDS_Shape& shape, double fx, double fy, double fz)
{
    if (shape.IsNull()) return shape;
    if (std::abs(fx - fy) < 1e-12 && std::abs(fx - fz) < 1e-12) {
        if (std::abs(fx - 1) < 1e-12) return shape;
        gp_Trsf t;
        t.SetScale(gp_Pnt(0, 0, 0), fx);
        return BRepBuilderAPI_Transform(shape, t, true).Shape();
    }
    gp_GTrsf g;
    g.SetVectorialPart(gp_Mat(fx, 0, 0, 0, fy, 0, 0, 0, fz));
    BRepBuilderAPI_GTransform gt(shape, g, true);
    return gt.Shape();
}

SliceResult slice(const TopoDS_Shape& bodyRaw, const PrinterProfile& pp, const ProgressFn& progress,
                  const std::vector<PrintModifier>& modsRaw, double offX, double offY)
{
    const double fx = pp.scaleX / 100.0, fy = pp.scaleY / 100.0, fz = pp.scaleZ / 100.0;
    if (std::abs(fx - 1) < 1e-9 && std::abs(fy - 1) < 1e-9 && std::abs(fz - 1) < 1e-9)
        return sliceImpl(bodyRaw, pp, progress, modsRaw, offX, offY);
    // Massstab: Teil und Modifikatoren um den Ursprung skalieren, danach normal slicen
    TopoDS_Shape scaled;
    try {
        scaled = scaleShape(bodyRaw, fx, fy, fz);
    } catch (...) {
        SliceResult r;
        r.error = "Maßstab konnte nicht angewendet werden";
        return r;
    }
    std::vector<PrintModifier> mods = modsRaw;
    for (auto& m : mods) {
        m.cx *= fx; m.cy *= fy; m.cz *= fz;
        m.sx *= m.shape == PrintModifier::Shape::Box ? fx : std::max(fx, fy);
        m.sy *= fy; m.sz *= fz;
    }
    return sliceImpl(scaled, pp, progress, mods, offX, offY);
}

namespace {
SliceResult sliceImpl(const TopoDS_Shape& bodyIn, const PrinterProfile& pp, const ProgressFn& progress,
                      const std::vector<PrintModifier>& modifiers, double offX, double offY)
{
    SliceResult res;
    auto report = [&](double f) {
        if (progress && !progress(std::min(1.0, std::max(0.0, f)))) throw Cancelled{};
    };
    if (bodyIn.IsNull()) { res.error = "Kein Koerper zum Slicen vorhanden"; return res; }

    try {
        // --- Teil auf dem Bett platzieren ------------------------------------
        Bnd_Box box;
        BRepBndLib::AddOptimal(bodyIn, box, Standard_False, Standard_False);
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        res.sizeX = x1 - x0; res.sizeY = y1 - y0; res.sizeZ = z1 - z0;
        const double margin = pp.brimWidth + (pp.skirtLoops > 0 ? pp.skirtDistance + pp.skirtLoops * pp.lineWidth : 0.0);
        if (res.sizeX + 2 * margin > pp.bedX || res.sizeY + 2 * margin > pp.bedY || res.sizeZ > pp.maxZ) {
            std::ostringstream s;
            s << std::fixed << std::setprecision(1) << "Teil (" << res.sizeX << " x " << res.sizeY << " x " << res.sizeZ
              << " mm) passt nicht in den Bauraum (" << pp.bedX << " x " << pp.bedY << " x " << pp.maxZ << " mm)";
            res.error = s.str();
            return res;
        }
        {
            // Verschobenes Teil muss mitsamt Rand auf dem Bett bleiben
            const double cx = pp.bedX / 2 + offX, cy = pp.bedY / 2 + offY;
            if (cx - res.sizeX / 2 < margin - 1e-6 || cx + res.sizeX / 2 > pp.bedX - margin + 1e-6
                || cy - res.sizeY / 2 < margin - 1e-6 || cy + res.sizeY / 2 > pp.bedY - margin + 1e-6) {
                res.error = "Teil ragt an dieser Position ueber den Rand des Druckbetts";
                return res;
            }
        }
        gp_Trsf move;
        const gp_Vec shift(pp.bedX / 2 + offX - (x0 + x1) / 2, pp.bedY / 2 + offY - (y0 + y1) / 2, -z0);
        move.SetTranslation(shift);

        // Grundriss eines Modifikators in Hoehe z (Bettkoordinaten); leer, wenn ausserhalb
        auto footprint = [&](const PrintModifier& m, double z) {
            Paths out;
            const double cz = m.cz + shift.Z();
            if (z < cz - m.sz / 2 || z > cz + m.sz / 2) return out;
            const double cx = m.cx + shift.X(), cy = m.cy + shift.Y();
            Polygon2 poly;
            if (m.shape == PrintModifier::Shape::Box) {
                poly = {{cx - m.sx / 2, cy - m.sy / 2}, {cx + m.sx / 2, cy - m.sy / 2},
                        {cx + m.sx / 2, cy + m.sy / 2}, {cx - m.sx / 2, cy + m.sy / 2}};
            } else {
                const int segs = 64;
                for (int k = 0; k < segs; ++k) {
                    const double a = 2 * M_PI * k / segs;
                    poly.push_back({cx + m.sx / 2 * std::cos(a), cy + m.sx / 2 * std::sin(a)});
                }
            }
            out.push_back(toPath(poly));
            return out;
        };
        auto roleFootprint = [&](PrintModifier::Role role, double z) {
            Paths all;
            for (const auto& m : modifiers)
                if (m.role == role) all = boolean(all, footprint(m, z), ClipperLib::ctUnion);
            return all;
        };
        const TopoDS_Shape body = BRepBuilderAPI_Transform(bodyIn, move, true).Shape();

        report(0.0);
        const std::vector<Triangle> tris = triangulate(body);
        if (tris.empty()) { res.error = "Triangulierung fehlgeschlagen"; return res; }

        // --- Schichtkonturen ----------------------------------------------------
        std::vector<double> tops;
        if (pp.adaptiveLayers && res.sizeZ >= pp.firstLayerHeight) {
            tops = adaptiveTops(tris, res.sizeZ, pp);
        } else {
            for (double z = pp.firstLayerHeight; z <= res.sizeZ + 1e-6; z += pp.layerHeight) tops.push_back(z);
        }
        if (tops.empty()) { res.error = "Teil ist niedriger als eine Schicht"; return res; }

        const size_t n = tops.size();
        std::vector<double> heights(n);
        for (size_t i = 0; i < n; ++i) heights[i] = i == 0 ? tops[0] : tops[i] - tops[i - 1];
        std::vector<Paths> region(n);
        for (size_t i = 0; i < n; ++i) {
            report(0.05 + 0.30 * static_cast<double>(i) / static_cast<double>(n));
            const double zMid = tops[i] - heights[i] / 2.0;
            Paths raw;
            for (const auto& loop : sliceAt(tris, zMid)) raw.push_back(toPath(loop));
            ClipperLib::Clipper c;
            c.AddPaths(raw, ClipperLib::ptSubject, true);
            c.Execute(ClipperLib::ctUnion, region[i], ClipperLib::pftEvenOdd, ClipperLib::pftEvenOdd);
            ClipperLib::CleanPolygons(region[i], 0.005 * kScale);
        }

        // --- Massgenauigkeit: Elefantenfuss, Lochkorrektur, Aussenmasse -------------
        // 'geom' behaelt die echten Konturen fuer Vergleiche zwischen Schichten (Ueberhang, Stuetzen, Deckschichten)
        const std::vector<Paths> geom = region;
        for (size_t i = 0; i < n; ++i) {
            const double delta = pp.xyCompensation - (i == 0 ? pp.elephantFoot : 0.0);
            Paths holes;
            if (std::abs(pp.holeExpansion) > 1e-9) {
                for (const auto& path : region[i]) {
                    const double a = ClipperLib::Area(path) / (kScale * kScale);
                    if (a >= 0) continue; // Aussenkontur
                    const double dia = std::sqrt(4 * -a / M_PI);
                    if (dia > pp.holeMaxDiameter) continue;
                    Path h = path;
                    ClipperLib::ReversePath(h);
                    holes.push_back(h);
                }
            }
            if (std::abs(delta) < 1e-9 && holes.empty()) continue;
            Paths r = std::abs(delta) > 1e-9 ? offset(region[i], delta) : region[i];
            if (!holes.empty()) {
                // Endgroesse des Lochs: Original + Lochkorrektur - delta ('r' hat das Loch schon um -delta veraendert)
                const Paths want = offset(holes, pp.holeExpansion - delta);
                if (pp.holeExpansion > 0) {
                    r = boolean(r, want, ClipperLib::ctDifference);
                } else {
                    // Loch soll kleiner werden: Ring zwischen gewuenschtem und jetzigem Loch auffuellen
                    const Paths now = offset(holes, -delta);
                    r = boolean(r, boolean(now, want, ClipperLib::ctDifference), ClipperLib::ctUnion);
                }
            }
            ClipperLib::CleanPolygons(r, 0.005 * kScale);
            region[i] = r;
        }

        const double w = pp.lineWidth;
        std::vector<Paths> inner(n);
        for (size_t i = 0; i < n; ++i)
            inner[i] = offset(region[i], -(pp.perimeters * w - pp.infillOverlap * w));

        // --- Stuetzbereiche ----------------------------------------------------------
        std::vector<Paths> support(n);
        const auto mode = static_cast<SupportMode>(pp.supportMode);
        const bool hasEnforcer = std::any_of(modifiers.begin(), modifiers.end(),
            [](const PrintModifier& m) { return m.role == PrintModifier::Role::SupportEnforcer; });
        if ((mode != SupportMode::None || hasEnforcer) && n > 1) {
            const double tanA = std::tan(pp.supportAngle * M_PI / 180.0);
            // Ueberhang je Schicht: was nicht von der Schicht darunter (plus erlaubtem Versatz) getragen wird
            std::vector<Paths> overhang(n);
            for (size_t i = 1; i < n; ++i) {
                Paths o = boolean(region[i], offset(geom[i - 1], heights[i] * tanA), ClipperLib::ctDifference);
                // Kleinstflaechen und Kanten-Artefakte entfernen
                o = offset(offset(o, -w / 2), w / 2);
                Paths big;
                for (auto& p : o)
                    if (std::abs(ClipperLib::Area(p)) / (kScale * kScale) >= pp.supportMinArea) big.push_back(p);
                overhang[i] = mode == SupportMode::None ? Paths{} : big;
                // Erzwungene Stuetzen: jede nach unten zeigende Flaeche im Modifikator
                const double zMid = tops[i] - heights[i] / 2;
                Paths forced = roleFootprint(PrintModifier::Role::SupportEnforcer, zMid);
                if (!forced.empty()) {
                    forced = boolean(boolean(region[i], geom[i - 1], ClipperLib::ctDifference), forced, ClipperLib::ctIntersection);
                    overhang[i] = boolean(overhang[i], forced, ClipperLib::ctUnion);
                }
            }
            const size_t gap = static_cast<size_t>(std::max(0, pp.supportZGapLayers));
            Paths carry;
            std::vector<Paths> below(n);
            for (size_t j = 1; j < n; ++j)
                below[j] = boolean(below[j - 1], geom[j - 1], ClipperLib::ctUnion);
            if (pp.supportType == 1) {
                report(0.40);
                support = treeSupport(overhang, region, below, heights, pp, mode == SupportMode::BuildPlateOnly, gap);
                for (size_t jj = 0; jj < n; ++jj) {
                    const double zMid = tops[jj] - heights[jj] / 2;
                    const Paths blocked = roleFootprint(PrintModifier::Role::SupportBlocker, zMid);
                    if (!blocked.empty()) support[jj] = boolean(support[jj], blocked, ClipperLib::ctDifference);
                }
            }
            for (size_t jj = n; pp.supportType != 1 && jj-- > 0;) {
                report(0.35 + 0.15 * static_cast<double>(n - jj) / static_cast<double>(n));
                const size_t src = jj + 1 + gap;
                if (src < n && !overhang[src].empty())
                    carry = boolean(carry, overhang[src], ClipperLib::ctUnion);
                if (carry.empty()) continue;
                // Stuetze endet, wo sie auf dem Teil aufsetzt
                carry = boolean(carry, region[jj], ClipperLib::ctDifference);
                Paths s = boolean(carry, offset(region[jj], pp.supportXYDistance), ClipperLib::ctDifference);
                if (mode == SupportMode::BuildPlateOnly) {
                    s = boolean(s, below[jj], ClipperLib::ctDifference);
                    carry = boolean(carry, below[jj], ClipperLib::ctDifference);
                }
                const double zMid = tops[jj] - heights[jj] / 2;
                const Paths blocked = roleFootprint(PrintModifier::Role::SupportBlocker, zMid);
                if (!blocked.empty()) {
                    s = boolean(s, blocked, ClipperLib::ctDifference);
                    Paths keep;
                    for (auto& p : s)
                        if (std::abs(ClipperLib::Area(p)) / (kScale * kScale) >= pp.supportMinArea) keep.push_back(p);
                    s = keep;
                }
                support[jj] = s;
            }
        }

        // --- Werkzeugwege je Schicht -------------------------------------------
        res.layers.resize(n);
        for (size_t i = 0; i < n; ++i) {
            report(0.50 + 0.30 * static_cast<double>(i) / static_cast<double>(n));
            SlicedLayer& L = res.layers[i];
            L.z = tops[i];
            L.height = heights[i];

            if (i == 0) {
                const int brimLoops = static_cast<int>(std::lround(pp.brimWidth / w));
                for (int k = 0; k < brimLoops; ++k)
                    addLoops(L.paths, outerOnly(offset(region[0], w / 2 + k * w)), PathType::Brim);
                for (int k = pp.skirtLoops - 1; k >= 0; --k)
                    addLoops(L.paths, outerOnly(offset(region[0], brimLoops * w + pp.skirtDistance + k * w)),
                             PathType::Skirt);
            }

            // Waende von innen nach aussen
            // Duenne Stellen (schmaler als zwei Linien) abtrennen: dort eine Mittellinie mit passender Breite
            Paths wallSrc = region[i];
            if (pp.thinWalls && pp.perimeters > 0) {
                const Paths open = offset(offset(region[i], -w), w);
                Paths thinArea = boolean(region[i], open, ClipperLib::ctDifference);
                thinArea = offset(offset(thinArea, -0.01), 0.01);
                if (!thinArea.empty()) {
                    bool any = false;
                    for (auto& isl : islands(thinArea)) {
                        double area = 0;
                        for (const auto& p : isl) area += ClipperLib::Area(p);
                        area /= kScale * kScale;
                        if (area < pp.thinMinWidth * w) continue;
                        std::vector<Polygon2> polys;
                        for (const auto& p : isl) polys.push_back(toPoly(p));
                        for (auto& tl : medialLines(polys, pp.thinMinWidth, 2 * w, w)) {
                            ToolPath tp{PathType::ThinWall, std::move(tl.points), false};
                            tp.width = std::move(tl.width);
                            L.paths.push_back(std::move(tp));
                            any = true;
                        }
                    }
                    if (any) wallSrc = open;
                }
            }
            for (int k = pp.perimeters - 1; k >= 0; --k)
                addLoops(L.paths, offset(wallSrc, -(w / 2 + k * w)),
                         k == 0 ? PathType::OuterWall : PathType::InnerWall);
            if (pp.fuzzySkin && i > 0) {
                unsigned seed = static_cast<unsigned>(i) * 2654435761u + 17u;
                for (auto& tp : L.paths) {
                    if (tp.type != PathType::OuterWall || !tp.closed) continue;
                    double a = 0;
                    const size_t m = tp.points.size();
                    for (size_t k = 0; k < m; ++k) a += tp.points[k].x * tp.points[(k + 1) % m].y - tp.points[(k + 1) % m].x * tp.points[k].y;
                    if (a < 0 && !pp.fuzzyHoles) continue; // Loch (im Uhrzeigersinn)
                    tp.points = fuzzLoop(tp.points, pp.fuzzyThickness, std::max(0.1, pp.fuzzyPointDist), seed);
                }
            }

            // Massive Bereiche: nicht von allen Nachbarschichten ueberdeckt
            Paths covered;
            bool firstCover = true;
            auto cover = [&](long j) {
                const Paths& other = (j < 0 || j >= static_cast<long>(n)) ? Paths{} : geom[j];
                if (firstCover) { covered = other; firstCover = false; }
                else covered = boolean(covered, other, ClipperLib::ctIntersection);
            };
            for (int k = 1; k <= pp.bottomLayers; ++k) cover(static_cast<long>(i) - k);
            for (int k = 1; k <= pp.topLayers; ++k) cover(static_cast<long>(i) + k);

            Paths solid = firstCover ? Paths{} : boolean(inner[i], covered, ClipperLib::ctDifference);
            Paths sparse = boolean(inner[i], solid, ClipperLib::ctDifference);
            const double angle = pp.infillAngle + ((i % 2 == 0) ? 0.0 : 90.0);

            // Bruecken: massive Flaechen ueber Luft (nicht von der Schicht darunter getragen)
            if (pp.bridgeDetect && i > 0 && !solid.empty()) {
                Paths air = boolean(region[i], geom[i - 1], ClipperLib::ctDifference);
                air = offset(offset(air, -w), w); // schmale Kantenreste ignorieren
                if (!air.empty()) {
                    // Etwas in die Auflage hinein verlaengern, damit die Faeden verankert sind
                    const Paths area = boolean(solid, offset(air, 2 * w), ClipperLib::ctIntersection);
                    Paths used;
                    for (auto& isl : islands(area)) {
                        double a = 0;
                        for (const auto& p : isl) a += ClipperLib::Area(p);
                        if (std::abs(a) / (kScale * kScale) < 4.0) continue;
                        const double ang = bridgeAngle(isl, geom[i - 1], w);
                        for (auto& l : lineFill(isl, w, ang))
                            L.paths.push_back({PathType::Bridge, std::move(l), false});
                        used.insert(used.end(), isl.begin(), isl.end());
                    }
                    if (!used.empty()) solid = boolean(solid, used, ClipperLib::ctDifference);
                }
            }
            for (auto& l : lineFill(solid, w, angle))
                L.paths.push_back({PathType::Solid, std::move(l), false});
            auto fillSparse = [&](const Paths& area, double density, int pattern) {
                if (area.empty() || density <= 0.001) return;
                std::vector<Polygon2> infill;
                if (density >= 0.999) {
                    infill = lineFill(area, w, angle);
                } else if (static_cast<InfillPattern>(pattern) == InfillPattern::Grid) {
                    infill = lineFill(area, 2 * w / density, pp.infillAngle);
                    auto cross = lineFill(area, 2 * w / density, pp.infillAngle + 90.0);
                    infill.insert(infill.end(), cross.begin(), cross.end());
                } else if (static_cast<InfillPattern>(pattern) == InfillPattern::Gyroid) {
                    infill = gyroidFill(area, 2.35 * w / density, tops[i] - L.height / 2);
                } else if (static_cast<InfillPattern>(pattern) == InfillPattern::Honeycomb) {
                    infill = honeycombFill(area, 1.54 * w / density, w);
                } else if (static_cast<InfillPattern>(pattern) == InfillPattern::Cubic) {
                    infill = cubicFill(area, 3 * w / density, pp.infillAngle, tops[i] - L.height / 2);
                } else {
                    infill = lineFill(area, w / density, angle);
                }
                for (auto& l : infill) L.paths.push_back({PathType::Infill, std::move(l), false});
            };
            // Infill-Zonen (in Reihenfolge) schneiden ihren Bereich aus der normalen Fuellung
            const double zMid = tops[i] - L.height / 2;
            for (const auto& m : modifiers) {
                if (m.role != PrintModifier::Role::InfillZone || sparse.empty()) continue;
                const Paths fp = footprint(m, zMid);
                if (fp.empty()) continue;
                const Paths zone = boolean(sparse, fp, ClipperLib::ctIntersection);
                sparse = boolean(sparse, fp, ClipperLib::ctDifference);
                fillSparse(zone, m.infillDensity, m.infillPattern);
            }
            fillSparse(sparse, pp.infillDensity, pp.infillPattern);

            // Glaetten: Oberseiten (nicht von der naechsten Schicht bedeckt) eng nachfahren
            const auto ironing = static_cast<IroningMode>(pp.ironingMode);
            if (ironing != IroningMode::Off && pp.ironingSpacing > 0.01) {
                Paths top = i + 1 < n ? boolean(region[i], region[i + 1], ClipperLib::ctDifference) : region[i];
                if (ironing == IroningMode::TopmostOnly) {
                    // Nur Flaechen, ueber denen nichts mehr gedruckt wird
                    for (size_t j = i + 1; j < n && !top.empty(); ++j) top = boolean(top, geom[j], ClipperLib::ctDifference);
                }
                top = offset(offset(top, -w), w / 2); // schmale Raender weglassen, innerhalb der Aussenwand bleiben
                Paths big;
                for (auto& isl : islands(top)) {
                    double a = 0;
                    for (const auto& p : isl) a += ClipperLib::Area(p);
                    if (std::abs(a) / (kScale * kScale) >= 1.0) big.insert(big.end(), isl.begin(), isl.end());
                }
                for (auto& l : lineFill(big, pp.ironingSpacing, angle + 90.0))
                    L.paths.push_back({PathType::Ironing, std::move(l), false});
            }
        }

        // --- Stuetzen fuellen (Linien in gleicher Richtung, damit sie sich stapeln)
        for (size_t i = 0; i < n; ++i) {
            if (support[i].empty()) continue;
            if (pp.supportType == 1) {
                // Baum: Aussenkontur jedes Asts, innen duenn gefuellt
                for (const auto& p : offset(support[i], -w / 2)) {
                    if (std::abs(ClipperLib::Area(p)) / (kScale * kScale) < 0.05) continue;
                    res.layers[i].paths.push_back({PathType::Support, toPoly(p), true});
                }
                for (auto& l : lineFill(offset(support[i], -w), w / std::max(0.05, pp.supportDensity), 0.0))
                    res.layers[i].paths.push_back({PathType::Support, std::move(l), false});
                continue;
            }
            for (auto& l : lineFill(support[i], w / std::max(0.05, pp.supportDensity), 0.0))
                res.layers[i].paths.push_back({PathType::Support, std::move(l), false});
        }

        // --- Hoehen-Ereignisse den Schichten zuordnen ------------------------------
        {
            std::vector<HeightEvent> events = pp.events;
            std::stable_sort(events.begin(), events.end(),
                             [](const HeightEvent& a, const HeightEvent& b) { return a.z < b.z; });
            size_t next = 0;
            for (size_t i = 0; i < n && next < events.size(); ++i) {
                const double bottom = tops[i] - res.layers[i].height;
                while (next < events.size() && events[next].z <= bottom + 1e-6)
                    res.layers[i].events.push_back(events[next++]);
            }
            for (; next < events.size(); ++next) {
                std::ostringstream s;
                s << std::fixed << std::setprecision(2) << heightEventName(events[next].type)
                  << " bei Z = " << events[next].z << " mm liegt über dem Teil und wird ignoriert";
                res.warnings.push_back(s.str());
            }
        }

        // --- Vasenmodus: ab den Bodenschichten nur die groesste Aussenwand -------
        const size_t vaseStart = static_cast<size_t>(std::max(1, pp.bottomLayers));
        if (pp.vaseMode) {
            bool several = false;
            for (size_t i = vaseStart; i < n; ++i) {
                SlicedLayer& L = res.layers[i];
                int best = -1, loops = 0;
                double bestLen = 0;
                for (size_t k = 0; k < L.paths.size(); ++k) {
                    const ToolPath& tp = L.paths[k];
                    if (tp.type != PathType::OuterWall || !tp.closed) continue;
                    ++loops;
                    double len = 0;
                    for (size_t j = 0; j < tp.points.size(); ++j) len += std::sqrt(dist2(tp.points[j], tp.points[(j + 1) % tp.points.size()]));
                    if (len > bestLen) { bestLen = len; best = static_cast<int>(k); }
                }
                several = several || loops > 1;
                std::vector<ToolPath> keep;
                if (best >= 0) keep.push_back(L.paths[static_cast<size_t>(best)]);
                L.paths = std::move(keep);
            }
            if (several)
                res.warnings.push_back("Vasenmodus: Das Teil hat in manchen Schichten mehrere Konturen (z. B. Loecher oder getrennte Teile). "
                                       "Gedruckt wird jeweils nur die groesste Aussenwand.");
        }

        // --- G-Code --------------------------------------------------------------
        GcodeWriter g(pp);
        g.comment("Erzeugt mit FormWerk");
        {
            std::ostringstream s;
            if (pp.adaptiveLayers)
                s << std::fixed << std::setprecision(2) << "Variable Schichthoehe: " << pp.adaptiveMinHeight << " bis "
                  << pp.adaptiveMaxHeight << " mm, Schichten: " << n;
            else
                s << std::fixed << std::setprecision(2) << "Schichthoehe: " << pp.layerHeight << " mm, Schichten: " << n;
            g.comment(s.str());
        }
        g.startGcode();
        g.comment("LAYER_COUNT:" + std::to_string(n));

        std::vector<Vec2> prevSeams; // Nahtpunkte der Schicht darunter (fuer "In Ecken")
        for (size_t i = 0; i < n; ++i) {
            report(0.80 + 0.20 * static_cast<double>(i) / static_cast<double>(n));
            SlicedLayer& L = res.layers[i];
            g.comment("LAYER:" + std::to_string(i));
            for (const auto& e : L.events) {
                if (e.type == HeightEventType::FilamentChange) {
                    if (res.colors.empty()) res.colors.push_back({pp.startColor, 0, 0});
                    res.colors.back().grams = g.filamentUsedMm(); // vorlaeufig: Stand in mm, unten umgerechnet
                    res.colors.push_back({e.color.empty() ? std::string("#888888") : e.color, static_cast<int>(i), 0});
                }
                g.heightEvent(e);
            }
            if (i == 1) {
                if (pp.nozzleTemp != pp.nozzleTempFirstLayer) g.raw("M104 S" + std::to_string(pp.nozzleTemp));
                if (pp.bedTemp != pp.bedTempFirstLayer) g.raw("M140 S" + std::to_string(pp.bedTemp));
            }
            const bool vase = pp.vaseMode && i >= vaseStart;
            // Im Vasenmodus beginnt die Spirale auf der Hoehe der Schicht darunter und steigt waehrend der Runde an
            const double vaseFrom = i > 0 ? res.layers[i - 1].z : 0.0;
            if (!vase) {
                g.retract();
                g.moveZ(L.z);
            } else if (i == vaseStart) {
                g.retract();
                g.moveZ(vaseFrom);
            }
            if (static_cast<int>(i) + 1 == pp.fanFromLayer) g.setFan(pp.fanPercent);

            // Reihenfolge innerhalb der Typen nach Leerweg optimieren
            std::vector<ToolPath> ordered;
            Vec2 pos{g.x(), g.y()};
            const std::vector<PathType> order = pp.outerWallFirst
                ? std::vector<PathType>{PathType::Skirt, PathType::Brim, PathType::OuterWall, PathType::ThinWall, PathType::InnerWall, PathType::Bridge, PathType::Solid, PathType::Infill, PathType::Support, PathType::Ironing}
                : std::vector<PathType>{PathType::Skirt, PathType::Brim, PathType::InnerWall, PathType::OuterWall, PathType::ThinWall, PathType::Bridge, PathType::Solid, PathType::Infill, PathType::Support, PathType::Ironing};
            const auto seamMode = static_cast<SeamPosition>(pp.seamPosition);
            std::vector<Vec2> seamsHere;
            for (PathType t : order) {
                if (t == PathType::ThinWall) {
                    // Offene Linien mit Breite je Punkt: gierig nach Leerweg ordnen, beim Umdrehen die Breiten mitdrehen
                    std::vector<ToolPath> thinPaths;
                    for (auto& tp : L.paths)
                        if (tp.type == t) thinPaths.push_back(tp);
                    std::vector<bool> usedT(thinPaths.size(), false);
                    for (size_t c = 0; c < thinPaths.size(); ++c) {
                        size_t best = 0; bool rev = false; double bestD = 1e300;
                        for (size_t j = 0; j < thinPaths.size(); ++j) {
                            if (usedT[j]) continue;
                            const double d0 = dist2(pos, thinPaths[j].points.front()), d1 = dist2(pos, thinPaths[j].points.back());
                            if (d0 < bestD) { bestD = d0; best = j; rev = false; }
                            if (d1 < bestD) { bestD = d1; best = j; rev = true; }
                        }
                        usedT[best] = true;
                        ToolPath tp = std::move(thinPaths[best]);
                        if (rev) {
                            std::reverse(tp.points.begin(), tp.points.end());
                            std::reverse(tp.width.begin(), tp.width.end());
                        }
                        pos = tp.points.back();
                        ordered.push_back(std::move(tp));
                    }
                    continue;
                }
                const bool isWall = t == PathType::OuterWall || t == PathType::InnerWall;
                std::vector<Polygon2> loops, lines;
                for (auto& tp : L.paths)
                    if (tp.type == t) (tp.closed ? loops : lines).push_back(tp.points);
                std::vector<bool> used(loops.size(), false);
                for (size_t c = 0; c < loops.size(); ++c) {
                    size_t best = 0; double bestD = 1e300;
                    for (size_t j = 0; j < loops.size(); ++j) {
                        if (used[j]) continue;
                        for (const auto& v : loops[j]) {
                            const double d = dist2(v, pos);
                            if (d < bestD) { bestD = d; best = j; }
                        }
                    }
                    used[best] = true;
                    if (isWall && seamMode == SeamPosition::Rear) rotateLoopToRear(loops[best]);
                    else if (isWall && seamMode == SeamPosition::Corner) rotateLoopToCorner(loops[best], prevSeams, w);
                    else if (isWall && seamMode == SeamPosition::Random)
                        rotateLoopRandom(loops[best], static_cast<unsigned>(i * 7919 + ordered.size() * 104729 + c));
                    else if (isWall && seamMode == SeamPosition::Point) rotateLoopTo(loops[best], {pp.seamX, pp.seamY});
                    else rotateLoopTo(loops[best], pos);
                    if (isWall) seamsHere.push_back(loops[best].front());
                    pos = loops[best].front();
                    ordered.push_back({t, loops[best], true});
                }
                orderLines(lines, pos);
                if (!lines.empty()) pos = lines.back().back();
                for (auto& l : lines) ordered.push_back({t, std::move(l), false});
            }
            L.paths = std::move(ordered);
            prevSeams = std::move(seamsHere);

            // Ueberhaenge: Wandabschnitte ausserhalb der (um den erlaubten Versatz erweiterten) Schicht darunter
            if (pp.overhangDetect && i > 0) {
                const double allowed = L.height * std::tan(std::min(89.0, pp.overhangAngle) * M_PI / 180.0);
                const Paths supported = offset(geom[i - 1], allowed - w / 2);
                const Paths zone = boolean(offset(region[i], w), supported, ClipperLib::ctDifference);
                if (!zone.empty()) {
                    for (auto& tp : L.paths) {
                        if (tp.type != PathType::OuterWall && tp.type != PathType::InnerWall) continue;
                        // Lange Abschnitte unterteilen, damit nur der ueberhaengende Teil langsam wird
                        Polygon2 pts;
                        const size_t m = tp.points.size();
                        for (size_t k = 0; k < m; ++k) {
                            const Vec2& a = tp.points[k];
                            pts.push_back(a);
                            if (k + 1 == m && !tp.closed) break;
                            const Vec2& b = tp.points[(k + 1) % m];
                            const int parts = static_cast<int>(std::sqrt(dist2(a, b)) / 1.0);
                            for (int s = 1; s < parts; ++s) {
                                const double t = static_cast<double>(s) / parts;
                                pts.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
                            }
                        }
                        const size_t segs = tp.closed ? pts.size() : pts.size() - 1;
                        std::vector<unsigned char> flags(segs, 0);
                        bool any = false;
                        for (size_t k = 0; k < segs; ++k) {
                            const Vec2& a = pts[k];
                            const Vec2& b = pts[(k + 1) % pts.size()];
                            if (insideRegion(zone, {(a.x + b.x) / 2, (a.y + b.y) / 2})) { flags[k] = 1; any = true; }
                        }
                        if (any) { tp.points = std::move(pts); tp.overhang = std::move(flags); }
                    }
                }
            }

            // Combing: Fahrbereich knapp innerhalb der Aussenkontur
            Paths comb;
            std::vector<Polygon2> combLoops;
            if (pp.combing) {
                comb = offset(region[i], -0.3 * w);
                ClipperLib::CleanPolygons(comb, 0.05 * kScale);
                for (const auto& c : comb) combLoops.push_back(toPoly(c));
            }
            std::vector<Vec2> route;
            auto travelTo = [&](const Vec2& target) {
                const Vec2 from{g.x(), g.y()};
                if (dist2(from, target) < 1e-8) return;
                if (!comb.empty() && combRoute(comb, combLoops, from, target, route)) {
                    double len = 0;
                    Vec2 prev = from;
                    for (const auto& v : route) { len += std::sqrt(dist2(prev, v)); prev = v; }
                    // Lange Wege im Teil: trotzdem zurueckziehen, aber innen bleiben
                    const bool longWay = pp.combMaxNoRetract > 0 && len > pp.combMaxNoRetract;
                    if (longWay) g.retract();
                    std::vector<std::pair<double, double>> via;
                    for (const auto& v : route) via.emplace_back(v.x, v.y);
                    g.travelInside(via);
                    Polygon2 t{from};
                    t.insert(t.end(), route.begin(), route.end());
                    L.travels.push_back(std::move(t));
                    L.travelRetract.push_back(longWay ? 1 : 0);
                    return;
                }
                g.travel(target.x, target.y);
                L.travels.push_back({from, target});
                L.travelRetract.push_back(std::sqrt(dist2(from, target)) > pp.retractMinTravel ? 1 : 0);
            };

            auto speedFor = [&](PathType t) {
                double speed = pp.printSpeed;
                switch (t) {
                case PathType::OuterWall: case PathType::ThinWall: speed = pp.outerWallSpeed; break;
                case PathType::InnerWall: speed = pp.innerWallSpeed; break;
                case PathType::Solid: speed = pp.topBottomSpeed; break;
                case PathType::Skirt: case PathType::Brim: speed = pp.firstLayerSpeed; break;
                case PathType::Infill: speed = pp.printSpeed; break;
                case PathType::Support: speed = pp.supportSpeed; break;
                case PathType::Bridge: speed = pp.bridgeSpeed; break;
                case PathType::Ironing: speed = pp.ironingSpeed; break;
                }
                if (i == 0) speed = std::min(speed, pp.firstLayerSpeed);
                return speed;
            };
            auto segSpeed = [&](const ToolPath& tp, size_t k, double speed) {
                return k < tp.overhang.size() && tp.overhang[k] ? std::min(speed, pp.overhangSpeed) : speed;
            };
            // Mindestschichtzeit: Druckzeit der Schicht schaetzen und alle Druckwege gleichmaessig verlangsamen
            double slow = 1.0;
            if (pp.minLayerTime > 0 && i > 0) {
                double t = 0;
                for (const auto& tp : L.paths) {
                    const double v = speedFor(tp.type);
                    const size_t m = tp.points.size();
                    const size_t segs = tp.closed ? m : m - 1;
                    for (size_t k = 0; k < segs; ++k)
                        t += std::sqrt(dist2(tp.points[k], tp.points[(k + 1) % m])) / segSpeed(tp, k, v);
                }
                if (t > 1e-6 && t < pp.minLayerTime) {
                    slow = t / pp.minLayerTime;
                    std::ostringstream s;
                    s << std::fixed << std::setprecision(1) << "Mindestschichtzeit: " << t << " s -> " << pp.minLayerTime
                      << " s, Geschwindigkeit " << std::setprecision(0) << slow * 100 << " %";
                    g.comment(s.str());
                }
            }
            L.slowdown = slow;
            auto slowed = [&](double v) { return slow >= 1.0 ? v : std::max(std::min(v, pp.minPrintSpeed), v * slow); };

            PathType current = PathType::Infill;
            bool firstPath = true;
            int restoreFan = -1;
            int overhangFan = -1; // Lueftereinstellung vor dem aktuellen Ueberhang
            for (const auto& tp : L.paths) {
                if (firstPath || tp.type != current) {
                    static const char* names[] = {"SKIRT", "WALL-OUTER", "WALL-INNER", "SKIN", "FILL", "SKIRT", "SUPPORT", "BRIDGE", "IRONING", "WALL-OUTER"};
                    g.comment(std::string("TYPE:") + names[static_cast<int>(tp.type)]);
                    if (tp.type == PathType::Bridge && g.fan() != pp.bridgeFan) {
                        restoreFan = g.fan();
                        g.setFan(pp.bridgeFan);
                    } else if (tp.type != PathType::Bridge && restoreFan >= 0) {
                        g.setFan(restoreFan);
                        restoreFan = -1;
                    }
                    current = tp.type;
                    firstPath = false;
                }
                const double speed = speedFor(tp.type);
                const double flow = tp.type == PathType::Bridge ? pp.bridgeFlowPercent / 100.0
                                   : tp.type == PathType::Ironing ? pp.ironingFlowPercent / 100.0 : 1.0;

                // Skirt/Brim liegen ausserhalb des Teils: normale Leerfahrt
                if (tp.type == PathType::Skirt || tp.type == PathType::Brim) {
                    if (dist2({g.x(), g.y()}, tp.points.front()) > 1e-8 && g.x() > -999) {
                        L.travels.push_back({{g.x(), g.y()}, tp.points.front()});
                        L.travelRetract.push_back(1);
                    }
                    g.travel(tp.points.front().x, tp.points.front().y);
                } else {
                    travelTo(tp.points.front());
                }
                const size_t m = tp.points.size();
                const size_t segs = tp.closed ? m : m - 1;
                // Vasenmodus: Z waechst entlang der Runde von der Schicht darunter bis zu dieser Schicht
                const bool spiral = vase && tp.type == PathType::OuterWall;
                double loopLen = 0, done = 0;
                if (spiral)
                    for (size_t k = 0; k < segs; ++k) loopLen += std::sqrt(dist2(tp.points[k], tp.points[(k + 1) % m]));
                for (size_t k = 0; k < segs; ++k) {
                    if (spiral && loopLen > 1e-9) {
                        const Vec2& b = tp.points[(k + 1) % m];
                        done += std::sqrt(dist2(tp.points[k], b));
                        g.extrudeToZ(b.x, b.y, vaseFrom + (L.z - vaseFrom) * done / loopLen, slowed(speed), L.height);
                        continue;
                    }
                    const bool over = k < tp.overhang.size() && tp.overhang[k];
                    if (over && overhangFan < 0) {
                        overhangFan = g.fan();
                        if (overhangFan != pp.overhangFan) g.setFan(pp.overhangFan);
                    } else if (!over && overhangFan >= 0) {
                        if (g.fan() != overhangFan) g.setFan(overhangFan);
                        overhangFan = -1;
                    }
                    const Vec2& b = tp.points[(k + 1) % m];
                    double segFlow = flow;
                    if (tp.width.size() == m) segFlow *= 0.5 * (tp.width[k] + tp.width[(k + 1) % m]) / w;
                    g.extrudeTo(b.x, b.y, slowed(segSpeed(tp, k, speed)), L.height, segFlow);
                }
                if (overhangFan >= 0) {
                    if (g.fan() != overhangFan) g.setFan(overhangFan);
                    overhangFan = -1;
                }
            }
            if (restoreFan >= 0) g.setFan(restoreFan);
        }
        g.endGcode();

        res.filamentMm = g.filamentUsedMm();
        res.estimatedSeconds = g.estimatedSeconds();
        const double areaMm2 = M_PI * pp.filamentDiameter * pp.filamentDiameter / 4.0;
        res.filamentGrams = res.filamentMm * areaMm2 / 1000.0 * pp.filamentDensity;
        res.filamentCost = res.filamentGrams / 1000.0 * pp.filamentCostPerKg;
        if (!res.colors.empty()) {
            // Zaehlerstaende (mm) in Gramm je Abschnitt umrechnen
            const double gPerMm = areaMm2 / 1000.0 * pp.filamentDensity;
            double prev = 0;
            for (size_t k = 0; k < res.colors.size(); ++k) {
                const double mark = k + 1 < res.colors.size() ? res.colors[k].grams : res.filamentMm;
                res.colors[k].grams = (mark - prev) * gPerMm;
                prev = mark;
            }
        }
        std::ostringstream header;
        header << std::fixed << std::setprecision(0) << ";TIME:" << res.estimatedSeconds << '\n'
               << std::setprecision(4) << ";Filament used: " << res.filamentMm / 1000.0 << "m\n";
        res.gcode = header.str() + g.str();
        res.ok = true;
    } catch (const Cancelled&) {
        res = SliceResult{};
        res.cancelled = true;
        res.error = "Abgebrochen";
    } catch (const Standard_Failure& e) {
        res.error = std::string("Geometriefehler: ") + (e.GetMessageString() ? e.GetMessageString() : "");
    } catch (const std::exception& e) {
        res.error = e.what();
    }
    return res;
}

} // namespace

} // namespace fw
