#include "core/SketchOps.h"

#include <GCE2d_MakeSegment.hxx>
#include <Geom2dAPI_Interpolate.hxx>
#include <Geom2d_BSplineCurve.hxx>
#include <Geom2d_Circle.hxx>
#include <Geom2d_Ellipse.hxx>
#include <Geom2d_TrimmedCurve.hxx>
#include <TColgp_HArray1OfPnt2d.hxx>
#include <gp_Ax2d.hxx>
#include <gp_Elips2d.hxx>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>

namespace fw {

namespace {

constexpr double kEps = 1e-7;

double normAngle(double a)
{
    while (a < 0) a += 2 * M_PI;
    while (a >= 2 * M_PI) a -= 2 * M_PI;
    return a;
}

struct V2 { double x, y; };
V2 pt(const SketchGeometry& g, int i) { return {g.points[static_cast<size_t>(i)].x, g.points[static_cast<size_t>(i)].y}; }

// Einfache Kurvenstuecke fuer die Schnittberechnung
struct Prim {
    bool line = true;
    V2 a{0, 0}, b{0, 0};                // Strecke
    V2 c{0, 0}; double r = 0, a0 = 0, span = 2 * M_PI;   // Bogen (span = 2 pi: Vollkreis)
};

std::vector<Prim> primsOf(const SketchGeometry& g, int idx)
{
    const auto& e = g.entities[static_cast<size_t>(idx)];
    std::vector<Prim> out;
    if (e.type == SkType::Line) {
        Prim p; p.a = pt(g, e.p0); p.b = pt(g, e.p1);
        out.push_back(p);
    } else if (e.type == SkType::Circle || e.type == SkType::Arc) {
        Prim p; p.line = false; p.c = pt(g, e.p0); p.r = g.radius(idx);
        if (e.type == SkType::Arc) {
            const V2 s = pt(g, e.p1), t = pt(g, e.p2);
            p.a0 = std::atan2(s.y - p.c.y, s.x - p.c.x);
            p.span = normAngle(std::atan2(t.y - p.c.y, t.x - p.c.x) - p.a0);
            if (p.span < kEps) p.span = 2 * M_PI;
        }
        out.push_back(p);
    } else {
        const auto poly = entityPolyline(g, idx, 160);
        for (size_t i = 1; i < poly.size(); ++i) {
            Prim p; p.a = {poly[i - 1].first, poly[i - 1].second}; p.b = {poly[i].first, poly[i].second};
            out.push_back(p);
        }
    }
    return out;
}

bool onPrim(const Prim& p, const V2& q)
{
    if (p.line) {
        const double dx = p.b.x - p.a.x, dy = p.b.y - p.a.y, l2 = dx * dx + dy * dy;
        if (l2 < kEps * kEps) return false;
        const double t = ((q.x - p.a.x) * dx + (q.y - p.a.y) * dy) / l2;
        return t > -1e-9 && t < 1 + 1e-9;
    }
    if (p.span >= 2 * M_PI - 1e-12) return true;
    return normAngle(std::atan2(q.y - p.c.y, q.x - p.c.x) - p.a0) <= p.span + 1e-9;
}

// Schnitt der unbegrenzten Zielkurve (Gerade a-b bzw. Kreis c/r) mit einem begrenzten Kurvenstueck
std::vector<V2> intersect(const Prim& target, const Prim& cut)
{
    std::vector<V2> out;
    auto lineCircle = [&](V2 a, V2 b, V2 c, double r) {
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double fx = a.x - c.x, fy = a.y - c.y;
        const double A = dx * dx + dy * dy, B = 2 * (fx * dx + fy * dy), C = fx * fx + fy * fy - r * r;
        std::vector<std::pair<double, V2>> res;
        if (A < kEps * kEps) return res;
        double disc = B * B - 4 * A * C;
        if (disc < -1e-12) return res;
        disc = std::sqrt(std::max(0.0, disc));
        for (double t : {(-B - disc) / (2 * A), (-B + disc) / (2 * A)}) {
            res.push_back({t, {a.x + t * dx, a.y + t * dy}});
            if (disc < 1e-12) break;
        }
        return res;
    };
    if (target.line && cut.line) {
        const double d1x = target.b.x - target.a.x, d1y = target.b.y - target.a.y;
        const double d2x = cut.b.x - cut.a.x, d2y = cut.b.y - cut.a.y;
        const double den = d1x * d2y - d1y * d2x;
        if (std::abs(den) < 1e-12) return out;
        const double s = ((cut.a.x - target.a.x) * d1y - (cut.a.y - target.a.y) * d1x) / den;
        if (s < -1e-9 || s > 1 + 1e-9) return out;
        out.push_back({cut.a.x + s * d2x, cut.a.y + s * d2y});
    } else if (target.line) {
        for (const auto& [t, q] : lineCircle(target.a, target.b, cut.c, cut.r))
            if (onPrim(cut, q)) out.push_back(q);
    } else if (cut.line) {
        for (const auto& [t, q] : lineCircle(cut.a, cut.b, target.c, target.r))
            if (t > -1e-9 && t < 1 + 1e-9) out.push_back(q);
    } else {
        const double dx = cut.c.x - target.c.x, dy = cut.c.y - target.c.y;
        const double d = std::hypot(dx, dy);
        if (d < kEps || d > target.r + cut.r + 1e-9 || d < std::abs(target.r - cut.r) - 1e-9) return out;
        const double a = (target.r * target.r - cut.r * cut.r + d * d) / (2 * d);
        const double h = std::sqrt(std::max(0.0, target.r * target.r - a * a));
        const V2 m{target.c.x + a * dx / d, target.c.y + a * dy / d};
        for (double sgn : {1.0, -1.0}) {
            const V2 q{m.x + sgn * h * -dy / d, m.y + sgn * h * dx / d};
            if (onPrim(cut, q)) out.push_back(q);
            if (h < 1e-12) break;
        }
    }
    return out;
}

struct Cut { double param; V2 p; int entity; };

// Alle Schnittpunkte der unbegrenzten Zielkurve mit den uebrigen Entitaeten
std::vector<Cut> cutsOn(const SketchGeometry& g, int idx, const Prim& target, const std::function<double(const V2&)>& param)
{
    std::vector<Cut> out;
    for (size_t j = 0; j < g.entities.size(); ++j) {
        if (static_cast<int>(j) == idx) continue;
        for (const Prim& p : primsOf(g, static_cast<int>(j)))
            for (const V2& q : intersect(target, p)) out.push_back({param(q), q, static_cast<int>(j)});
    }
    return out;
}

// Punkt am Schnitt: vorhandenen Punkt der schneidenden Entitaet wiederverwenden, sonst neu (auf der Entitaet)
int pointAtCut(SketchGeometry& g, const Cut& c)
{
    const auto& e = g.entities[static_cast<size_t>(c.entity)];
    std::vector<int> cand{e.p0, e.p1, e.p2};
    cand.insert(cand.end(), e.pts.begin(), e.pts.end());
    for (int p : cand)
        if (p >= 0 && std::hypot(g.points[static_cast<size_t>(p)].x - c.p.x, g.points[static_cast<size_t>(p)].y - c.p.y) < 1e-6) return p;
    const int np = g.addPoint(c.p.x, c.p.y);
    if (isConstrainable(e)) {
        SkConstraint k{ConType::PointOnEntity, np, c.entity};
        if (g.canAdd(k)) g.addConstraint(k);
    }
    return np;
}

bool fail(std::string* error, const char* msg)
{
    if (error) *error = msg;
    return false;
}

Prim targetOf(const SketchGeometry& g, int idx)
{
    const auto& e = g.entities[static_cast<size_t>(idx)];
    Prim t;
    if (e.type == SkType::Line) { t.a = pt(g, e.p0); t.b = pt(g, e.p1); }
    else { t.line = false; t.c = pt(g, e.p0); t.r = g.radius(idx); }
    return t;
}

bool pointShared(const SketchGeometry& g, int entity, int p)
{
    for (size_t i = 0; i < g.entities.size(); ++i) {
        if (static_cast<int>(i) == entity) continue;
        const auto& e = g.entities[i];
        if (e.p0 == p || e.p1 == p || e.p2 == p || std::find(e.pts.begin(), e.pts.end(), p) != e.pts.end()) return true;
    }
    for (const auto& c : g.constraints)
        if (c.type == ConType::Coincident && (c.a == p || c.b == p)) return true;
    return false;
}

} // namespace

// --- Kurven ---------------------------------------------------------------------------

Handle(Geom2d_Curve) entityCurve2d(const SketchGeometry& g, const SkEntity& e)
{
    const auto P = [&](int i) { return gp_Pnt2d(g.points[static_cast<size_t>(i)].x, g.points[static_cast<size_t>(i)].y); };
    switch (e.type) {
    case SkType::Line:
        if (P(e.p0).Distance(P(e.p1)) < kEps) throw std::runtime_error("Linie mit Laenge 0");
        return Handle(Geom2d_Curve)(GCE2d_MakeSegment(P(e.p0), P(e.p1)).Value());
    case SkType::Circle:
        if (e.r < kEps) throw std::runtime_error("Kreis mit Radius 0");
        return new Geom2d_Circle(gp_Ax2d(P(e.p0), gp::DX2d()), e.r);
    case SkType::Arc: {
        const gp_Pnt2d c = P(e.p0), s = P(e.p1), t = P(e.p2);
        const double r = c.Distance(s);
        if (r < kEps) throw std::runtime_error("Bogen mit Radius 0");
        const double a0 = std::atan2(s.Y() - c.Y(), s.X() - c.X());
        double a1 = std::atan2(t.Y() - c.Y(), t.X() - c.X());
        while (a1 <= a0 + kEps) a1 += 2 * M_PI;
        return new Geom2d_TrimmedCurve(new Geom2d_Circle(gp_Ax2d(c, gp::DX2d()), r), a0, a1);
    }
    case SkType::Ellipse: {
        const gp_Pnt2d c = P(e.p0), m = P(e.p1);
        const double major = c.Distance(m), minor = std::abs(e.r);
        if (major < kEps || minor < kEps) throw std::runtime_error("Ellipse mit Radius 0");
        gp_Dir2d d(m.X() - c.X(), m.Y() - c.Y());
        if (minor > major) return new Geom2d_Ellipse(gp_Elips2d(gp_Ax2d(c, gp_Dir2d(-d.Y(), d.X())), minor, major));
        return new Geom2d_Ellipse(gp_Elips2d(gp_Ax2d(c, d), major, minor));
    }
    case SkType::Text:
        throw std::runtime_error("Text ist keine Kurve");
    case SkType::Spline: {
        const bool closed = e.pts.size() > 3 && e.pts.front() == e.pts.back();
        const size_t n = closed ? e.pts.size() - 1 : e.pts.size();
        if (n < 2) throw std::runtime_error("Spline braucht mindestens zwei Punkte");
        Handle(TColgp_HArray1OfPnt2d) arr = new TColgp_HArray1OfPnt2d(1, static_cast<int>(n));
        for (size_t i = 0; i < n; ++i) {
            arr->SetValue(static_cast<int>(i) + 1, P(e.pts[i]));
            if (i > 0 && P(e.pts[i]).Distance(P(e.pts[i - 1])) < kEps) throw std::runtime_error("Spline mit doppeltem Punkt");
        }
        Geom2dAPI_Interpolate in(arr, closed, 1e-7);
        in.Perform();
        if (!in.IsDone()) throw std::runtime_error("Spline konnte nicht berechnet werden");
        return Handle(Geom2d_Curve)(in.Curve());
    }
    }
    throw std::runtime_error("Unbekannte Skizzengeometrie");
}

std::vector<std::pair<double, double>> entityPolyline(const SketchGeometry& g, int entity, int samples)
{
    std::vector<std::pair<double, double>> out;
    const auto& e = g.entities[static_cast<size_t>(entity)];
    if (e.type == SkType::Line) {
        out.push_back({g.points[static_cast<size_t>(e.p0)].x, g.points[static_cast<size_t>(e.p0)].y});
        out.push_back({g.points[static_cast<size_t>(e.p1)].x, g.points[static_cast<size_t>(e.p1)].y});
        return out;
    }
    Handle(Geom2d_Curve) c;
    try { c = entityCurve2d(g, e); } catch (...) { return out; }
    const double u0 = c->FirstParameter(), u1 = c->LastParameter();
    const int n = e.type == SkType::Spline ? std::max(samples, 24 * static_cast<int>(e.pts.size())) : samples;
    for (int i = 0; i <= n; ++i) {
        const gp_Pnt2d p = c->Value(u0 + (u1 - u0) * i / n);
        out.push_back({p.X(), p.Y()});
    }
    return out;
}

// --- Stutzen und Dehnen -----------------------------------------------------------------

bool trimEntity(SketchGeometry& g, int idx, double x, double y, std::string* error)
{
    if (idx < 0 || idx >= static_cast<int>(g.entities.size())) return false;
    const SkEntity e = g.entities[static_cast<size_t>(idx)];
    if (!isConstrainable(e)) return fail(error, "Stutzen geht bei Linien, Kreisen und Bögen.");
    const Prim t = targetOf(g, idx);

    if (e.type == SkType::Line) {
        const double dx = t.b.x - t.a.x, dy = t.b.y - t.a.y, l2 = dx * dx + dy * dy;
        auto param = [&](const V2& q) { return ((q.x - t.a.x) * dx + (q.y - t.a.y) * dy) / l2; };
        const double tc = param({x, y});
        const Cut* lo = nullptr; const Cut* hi = nullptr;
        auto cuts = cutsOn(g, idx, t, param);
        for (const auto& c : cuts) {
            if (c.param < 1e-6 || c.param > 1 - 1e-6) continue;
            if (c.param < tc && (!lo || c.param > lo->param)) lo = &c;
            if (c.param > tc && (!hi || c.param < hi->param)) hi = &c;
        }
        if (!lo && !hi) { g.removeEntity(idx); g.solve(); return true; }
        const int oldP1 = e.p1;
        const int pl = lo ? pointAtCut(g, *lo) : -1;
        const int ph = hi ? pointAtCut(g, *hi) : -1;
        auto& en = g.entities[static_cast<size_t>(idx)];
        if (lo && hi) {
            en.p1 = pl;
            const int nl = g.addLine(ph, oldP1, e.construction);
            for (const auto& c : std::vector<SkConstraint>(g.constraints))
                if ((c.type == ConType::Horizontal || c.type == ConType::Vertical) && c.a == idx) {
                    SkConstraint k{c.type, nl};
                    if (g.canAdd(k)) g.addConstraint(k);
                }
        } else if (lo) {
            en.p1 = pl;
        } else {
            en.p0 = ph;
        }
    } else {
        const double a0 = e.type == SkType::Arc ? t.c.x * 0 + std::atan2(pt(g, e.p1).y - t.c.y, pt(g, e.p1).x - t.c.x) : 0.0;
        double span = 2 * M_PI;
        if (e.type == SkType::Arc) {
            span = normAngle(std::atan2(pt(g, e.p2).y - t.c.y, pt(g, e.p2).x - t.c.x) - a0);
            if (span < kEps) span = 2 * M_PI;
        }
        const double clickA = std::atan2(y - t.c.y, x - t.c.x);
        auto param = [&](const V2& q) { return normAngle(std::atan2(q.y - t.c.y, q.x - t.c.x) - a0); };
        auto cuts = cutsOn(g, idx, t, param);
        if (e.type == SkType::Circle) {
            // Vom Klick aus gegen den Uhrzeigersinn: erster Schnitt = Anfang, letzter = Ende des Rests
            const Cut* first = nullptr; const Cut* last = nullptr;
            double fr = 1e9, lr = -1;
            for (const auto& c : cuts) {
                const double rel = normAngle(c.param - normAngle(clickA));
                if (rel < 1e-9) continue;
                if (rel < fr) { fr = rel; first = &c; }
                if (rel > lr) { lr = rel; last = &c; }
            }
            if (!first || !last || std::abs(fr - lr) < 1e-9) {
                if (cuts.empty()) { g.removeEntity(idx); g.solve(); return true; }
                return fail(error, "Ein Kreis braucht zwei Schnittpunkte zum Stutzen.");
            }
            const int ps = pointAtCut(g, *first), pe = pointAtCut(g, *last);
            auto& en = g.entities[static_cast<size_t>(idx)];
            en.type = SkType::Arc;
            en.p1 = ps;
            en.p2 = pe;
            en.r = 0;
        } else {
            const double tc = std::min(param({x, y}), span);
            const Cut* lo = nullptr; const Cut* hi = nullptr;
            for (const auto& c : cuts) {
                if (c.param < 1e-6 || c.param > span - 1e-6) continue;
                if (c.param < tc && (!lo || c.param > lo->param)) lo = &c;
                if (c.param > tc && (!hi || c.param < hi->param)) hi = &c;
            }
            if (!lo && !hi) { g.removeEntity(idx); g.solve(); return true; }
            const int oldP2 = e.p2;
            const int pl = lo ? pointAtCut(g, *lo) : -1;
            const int ph = hi ? pointAtCut(g, *hi) : -1;
            auto& en = g.entities[static_cast<size_t>(idx)];
            if (lo && hi) {
                en.p2 = pl;
                g.addArc(e.p0, ph, oldP2, e.construction);
            } else if (lo) {
                en.p2 = pl;
            } else {
                en.p1 = ph;
            }
        }
    }
    g.purgeUnusedPoints();
    g.solve();
    return true;
}

bool extendEntity(SketchGeometry& g, int idx, double x, double y, std::string* error)
{
    if (idx < 0 || idx >= static_cast<int>(g.entities.size())) return false;
    const SkEntity e = g.entities[static_cast<size_t>(idx)];
    if (e.type != SkType::Line && e.type != SkType::Arc) return fail(error, "Dehnen geht bei Linien und Bögen.");
    const Prim t = targetOf(g, idx);
    int endPoint = -1;
    const Cut* best = nullptr;
    std::vector<Cut> cuts;
    if (e.type == SkType::Line) {
        const double dx = t.b.x - t.a.x, dy = t.b.y - t.a.y, l2 = dx * dx + dy * dy;
        auto param = [&](const V2& q) { return ((q.x - t.a.x) * dx + (q.y - t.a.y) * dy) / l2; };
        const bool atEnd = param({x, y}) > 0.5;
        endPoint = atEnd ? e.p1 : e.p0;
        cuts = cutsOn(g, idx, t, param);
        for (const auto& c : cuts) {
            const double beyond = atEnd ? c.param - 1 : -c.param;
            if (beyond < 1e-6) continue;
            if (!best || beyond < (atEnd ? best->param - 1 : -best->param)) best = &c;
        }
    } else {
        const V2 s = pt(g, e.p1), f = pt(g, e.p2);
        const double a0 = std::atan2(s.y - t.c.y, s.x - t.c.x), a1 = std::atan2(f.y - t.c.y, f.x - t.c.x);
        const double click = std::atan2(y - t.c.y, x - t.c.x);
        const bool atEnd = std::abs(std::remainder(click - a1, 2 * M_PI)) < std::abs(std::remainder(click - a0, 2 * M_PI));
        endPoint = atEnd ? e.p2 : e.p1;
        // Ueber das Ende hinaus: am Ende gegen, am Anfang im Uhrzeigersinn weiter
        auto param = [&](const V2& q) {
            const double a = std::atan2(q.y - t.c.y, q.x - t.c.x);
            return atEnd ? normAngle(a - a1) : normAngle(a0 - a);
        };
        const double span = normAngle(a1 - a0);
        cuts = cutsOn(g, idx, t, param);
        for (const auto& c : cuts) {
            if (c.param < 1e-6 || c.param > 2 * M_PI - span - 1e-6) continue;
            if (!best || c.param < best->param) best = &c;
        }
    }
    if (pointShared(g, idx, endPoint)) return fail(error, "Dieses Ende ist schon mit anderer Geometrie verbunden.");
    if (!best) return fail(error, "In dieser Richtung liegt keine Geometrie, bis zu der gedehnt werden kann.");
    const int target = pointAtCut(g, *best);
    auto& en = g.entities[static_cast<size_t>(idx)];
    for (int* p : {&en.p0, &en.p1, &en.p2})
        if (*p == endPoint) *p = target;
    g.purgeUnusedPoints();
    g.solve();
    return true;
}

// --- Versatz ------------------------------------------------------------------------------

namespace {

std::vector<int> pointClasses(const SketchGeometry& g)
{
    std::vector<int> parent(g.points.size());
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int i) { return parent[static_cast<size_t>(i)] == i ? i : parent[static_cast<size_t>(i)] = find(parent[static_cast<size_t>(i)]); };
    for (const auto& c : g.constraints)
        if (c.type == ConType::Coincident) parent[static_cast<size_t>(find(c.a))] = find(c.b);
    std::vector<int> out(g.points.size());
    for (size_t i = 0; i < out.size(); ++i) out[i] = find(static_cast<int>(i));
    return out;
}

// Anfangs- und Endpunkt einer offenen Kurve in Laufrichtung (Linie p0->p1, Bogen p1->p2)
std::pair<int, int> ends(const SkEntity& e)
{
    if (e.type == SkType::Arc) return {e.p1, e.p2};
    return {e.p0, e.p1};
}

} // namespace

std::vector<int> connectedChain(const SketchGeometry& g, int entity)
{
    const auto& start = g.entities[static_cast<size_t>(entity)];
    if (start.type == SkType::Circle || start.type == SkType::Ellipse || start.type == SkType::Text) return {entity};
    const auto cls = pointClasses(g);
    std::vector<int> out{entity};
    std::set<int> seen{entity};
    for (size_t k = 0; k < out.size(); ++k) {
        const auto [a, b] = ends(g.entities[static_cast<size_t>(out[k])]);
        for (size_t j = 0; j < g.entities.size(); ++j) {
            const auto& o = g.entities[j];
            if (seen.count(static_cast<int>(j)) || o.type == SkType::Circle || o.type == SkType::Ellipse || o.type == SkType::Text) continue;
            if (o.construction != start.construction) continue;
            const auto [c, d] = ends(o);
            const int ca = cls[static_cast<size_t>(a)], cb = cls[static_cast<size_t>(b)];
            if (cls[static_cast<size_t>(c)] == ca || cls[static_cast<size_t>(c)] == cb || cls[static_cast<size_t>(d)] == ca || cls[static_cast<size_t>(d)] == cb) {
                seen.insert(static_cast<int>(j));
                out.push_back(static_cast<int>(j));
            }
        }
    }
    return out;
}

std::vector<int> offsetChain(SketchGeometry& g, int entity, double x, double y, double distance, double* used, std::string* error)
{
    if (entity < 0 || entity >= static_cast<int>(g.entities.size())) return {};
    const SkEntity first = g.entities[static_cast<size_t>(entity)];
    if (first.type == SkType::Circle) {
        const V2 c = pt(g, first.p0);
        const double m = std::hypot(x - c.x, y - c.y);
        const double r = distance < 0 ? m : (m > first.r ? first.r + distance : first.r - distance);
        if (r < kEps) { fail(error, "Der Versatz ist größer als der Radius."); return {}; }
        if (used) *used = std::abs(r - first.r);
        return {g.addCircle(first.p0, r, first.construction)};
    }
    const auto chain = connectedChain(g, entity);
    for (int i : chain)
        if (g.entities[static_cast<size_t>(i)].type != SkType::Line && g.entities[static_cast<size_t>(i)].type != SkType::Arc) {
            fail(error, "Versatz geht bei Linien, Bögen und Kreisen.");
            return {};
        }
    const auto cls = pointClasses(g);
    auto C = [&](int p) { return cls[static_cast<size_t>(p)]; };

    // Kette in Laufrichtung ordnen
    std::map<int, int> degree;
    for (int i : chain) { const auto [a, b] = ends(g.entities[static_cast<size_t>(i)]); ++degree[C(a)]; ++degree[C(b)]; }
    int startEnt = entity, startNode = C(ends(first).first);
    bool open = false;
    for (int i : chain) {
        const auto [a, b] = ends(g.entities[static_cast<size_t>(i)]);
        if (degree[C(a)] == 1) { startEnt = i; startNode = C(a); open = true; break; }
        if (degree[C(b)] == 1) { startEnt = i; startNode = C(b); open = true; break; }
    }
    for (const auto& [n, d] : degree)
        if (d > 2) { fail(error, "Verzweigte Konturen lassen sich nicht versetzen."); return {}; }
    struct Seg { int ent; bool fwd; };
    std::vector<Seg> seq;
    std::set<int> usedEnt;
    int node = startNode, cur = startEnt;
    while (cur >= 0) {
        const auto [a, b] = ends(g.entities[static_cast<size_t>(cur)]);
        const bool fwd = C(a) == node;
        seq.push_back({cur, fwd});
        usedEnt.insert(cur);
        node = fwd ? C(b) : C(a);
        int next = -1;
        for (int i : chain) {
            if (usedEnt.count(i)) continue;
            const auto [c, d] = ends(g.entities[static_cast<size_t>(i)]);
            if (C(c) == node || C(d) == node) { next = i; break; }
        }
        cur = next;
    }
    const bool closed = !open && seq.size() > 1;

    // Geometrie je Stueck in Laufrichtung
    struct Geo { bool line; V2 s, e, c; double r; bool ccw; };
    auto geoOf = [&](const Seg& sg) {
        const auto& en = g.entities[static_cast<size_t>(sg.ent)];
        const auto [a, b] = ends(en);
        Geo o{en.type == SkType::Line, pt(g, sg.fwd ? a : b), pt(g, sg.fwd ? b : a), {0, 0}, 0, sg.fwd};
        if (!o.line) { o.c = pt(g, en.p0); o.r = g.radius(sg.ent); }
        return o;
    };
    // Normale links der Laufrichtung an einem Punkt
    auto leftNormal = [](const Geo& o, const V2& at) -> V2 {
        if (o.line) {
            const double dx = o.e.x - o.s.x, dy = o.e.y - o.s.y, l = std::hypot(dx, dy);
            return {-dy / l, dx / l};
        }
        const double rx = at.x - o.c.x, ry = at.y - o.c.y, l = std::hypot(rx, ry);
        return o.ccw ? V2{-rx / l, -ry / l} : V2{rx / l, ry / l};
    };

    // Seite und Abstand aus der Mausposition relativ zum angeklickten Stueck
    double d = distance;
    for (const auto& sg : seq) {
        if (sg.ent != entity) continue;
        const Geo o = geoOf(sg);
        double signedDist;
        if (o.line) {
            const V2 n = leftNormal(o, o.s);
            signedDist = (x - o.s.x) * n.x + (y - o.s.y) * n.y;
        } else {
            const double m = std::hypot(x - o.c.x, y - o.c.y);
            signedDist = o.ccw ? o.r - m : m - o.r;
        }
        d = distance < 0 ? signedDist : (signedDist < 0 ? -distance : distance);
    }
    if (std::abs(d) < kEps) { fail(error, "Abstand 0"); return {}; }
    if (used) *used = std::abs(d);

    // Versetzte Kurve als Ziel fuer die Eckpunkte
    auto offsetPrim = [&](const Geo& o) {
        Prim p;
        if (o.line) {
            const V2 n = leftNormal(o, o.s);
            p.a = {o.s.x + n.x * d, o.s.y + n.y * d};
            p.b = {o.e.x + n.x * d, o.e.y + n.y * d};
        } else {
            p.line = false;
            p.c = o.c;
            p.r = o.ccw ? o.r - d : o.r + d;
        }
        return p;
    };
    const size_t n = seq.size();
    std::vector<V2> junction(n + 1);
    for (size_t i = 0; i <= n; ++i) {
        const bool hasPrev = i > 0 || closed, hasNext = i < n || closed;
        const Geo prev = geoOf(seq[(i + n - 1) % n]);
        const Geo next = geoOf(seq[i % n]);
        if (i == n && closed) { junction[i] = junction[0]; continue; }
        const V2 P = i < n ? next.s : prev.e;
        const Geo& ref = hasPrev ? prev : next;
        const V2 nn = leftNormal(ref, P);
        V2 naive{P.x + nn.x * d, P.y + nn.y * d};
        if (hasPrev && hasNext) {
            const Prim a = offsetPrim(prev), b = offsetPrim(next);
            std::vector<V2> qs;
            if (a.line) {
                Prim bb = b;
                if (bb.line) { // zwei Geraden: unbegrenzt schneiden
                    const double d1x = a.b.x - a.a.x, d1y = a.b.y - a.a.y, d2x = bb.b.x - bb.a.x, d2y = bb.b.y - bb.a.y;
                    const double den = d1x * d2y - d1y * d2x;
                    if (std::abs(den) > 1e-12) {
                        const double s = ((bb.a.x - a.a.x) * d1y - (bb.a.y - a.a.y) * d1x) / den;
                        qs.push_back({bb.a.x + s * d2x, bb.a.y + s * d2y});
                    }
                } else {
                    qs = intersect(bb, Prim{true, {a.a.x - (a.b.x - a.a.x) * 1e3, a.a.y - (a.b.y - a.a.y) * 1e3},
                                            {a.b.x + (a.b.x - a.a.x) * 1e3, a.b.y + (a.b.y - a.a.y) * 1e3}});
                }
            } else {
                Prim bb = b;
                if (bb.line) {
                    const double ex = bb.b.x - bb.a.x, ey = bb.b.y - bb.a.y;
                    bb.a = {bb.a.x - ex * 1e3, bb.a.y - ey * 1e3};
                    bb.b = {bb.b.x + ex * 1e3, bb.b.y + ey * 1e3};
                }
                qs = intersect(a, bb);
            }
            double bestD = 3 * std::abs(d) + 1e-6;
            for (const V2& q : qs) {
                const double dd = std::hypot(q.x - naive.x, q.y - naive.y);
                if (dd < bestD) { bestD = dd; naive = q; }
            }
        }
        junction[i] = naive;
    }

    // Neue Punkte und Entitaeten
    std::vector<int> jp(n + 1);
    for (size_t i = 0; i < n; ++i) jp[i] = g.addPoint(junction[i].x, junction[i].y);
    jp[n] = closed ? jp[0] : g.addPoint(junction[n].x, junction[n].y);
    std::vector<int> out;
    for (size_t i = 0; i < n; ++i) {
        const Seg& sg = seq[i];
        const SkEntity en = g.entities[static_cast<size_t>(sg.ent)];
        if (en.type == SkType::Line) {
            const int nl = g.addLine(jp[i], jp[i + 1], en.construction);
            SkConstraint par{ConType::Parallel, sg.ent, nl};
            if (g.canAdd(par)) g.addConstraint(par);
            out.push_back(nl);
        } else {
            const double r = std::hypot(junction[i].x - g.points[static_cast<size_t>(en.p0)].x, junction[i].y - g.points[static_cast<size_t>(en.p0)].y);
            if (r < 1e-6) { fail(error, "Der Versatz ist größer als ein Bogenradius."); return {}; }
            out.push_back(sg.fwd ? g.addArc(en.p0, jp[i], jp[i + 1], en.construction) : g.addArc(en.p0, jp[i + 1], jp[i], en.construction));
        }
    }
    g.solve();
    return out;
}

// --- Kopieren: Spiegeln und Muster ------------------------------------------------------------

namespace {

std::vector<int> copyEntities(SketchGeometry& g, const std::vector<int>& ents, const std::function<V2(const V2&)>& map,
                              bool flips, const std::function<bool(const V2&)>& keepPoint = {}, double rotateDeg = 0)
{
    std::map<int, int> pm;
    auto P = [&](int p) {
        if (p < 0) return p;
        auto it = pm.find(p);
        if (it != pm.end()) return it->second;
        const V2 q = pt(g, p);
        if (keepPoint && keepPoint(q)) return pm[p] = p;
        const V2 m = map(q);
        const int np = g.addPoint(m.x, m.y);
        g.points[static_cast<size_t>(np)].center = g.points[static_cast<size_t>(p)].center;
        return pm[p] = np;
    };
    std::vector<int> out;
    for (int i : ents) {
        SkEntity e = g.entities[static_cast<size_t>(i)];
        e.p0 = P(e.p0); e.p1 = P(e.p1); e.p2 = P(e.p2);
        for (int& p : e.pts) p = P(p);
        if (flips && e.type == SkType::Arc) std::swap(e.p1, e.p2);
        if (e.type == SkType::Text) e.angle += rotateDeg;   // Text bleibt beim Spiegeln lesbar
        g.entities.push_back(e);
        out.push_back(static_cast<int>(g.entities.size()) - 1);
    }
    return out;
}

} // namespace

std::vector<int> mirrorEntities(SketchGeometry& g, const std::vector<int>& ents, int mirrorLine)
{
    const auto& l = g.entities[static_cast<size_t>(mirrorLine)];
    if (l.type != SkType::Line) return {};
    const V2 a = pt(g, l.p0), b = pt(g, l.p1);
    const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
    if (l2 < kEps * kEps) return {};
    auto foot = [&](const V2& q) {
        const double t = ((q.x - a.x) * dx + (q.y - a.y) * dy) / l2;
        return V2{a.x + t * dx, a.y + t * dy};
    };
    std::vector<int> src;
    for (int e : ents) if (e != mirrorLine) src.push_back(e);
    auto out = copyEntities(g, src, [&](const V2& q) { const V2 f = foot(q); return V2{2 * f.x - q.x, 2 * f.y - q.y}; }, true,
                            [&](const V2& q) { const V2 f = foot(q); return std::hypot(f.x - q.x, f.y - q.y) < 1e-6; });
    g.solve();
    return out;
}

std::vector<int> rectPatternEntities(SketchGeometry& g, const std::vector<int>& ents, int c1, double dx1, double dy1,
                                     int c2, double dx2, double dy2)
{
    std::vector<int> out;
    for (int j = 0; j < std::max(1, c2); ++j)
        for (int i = 0; i < std::max(1, c1); ++i) {
            if (i == 0 && j == 0) continue;
            const double ox = i * dx1 + j * dx2, oy = i * dy1 + j * dy2;
            auto made = copyEntities(g, ents, [&](const V2& q) { return V2{q.x + ox, q.y + oy}; }, false);
            out.insert(out.end(), made.begin(), made.end());
        }
    g.solve();
    return out;
}

std::vector<int> circPatternEntities(SketchGeometry& g, const std::vector<int>& ents, double cx, double cy, int count, double angleDeg)
{
    std::vector<int> out;
    if (count < 2) return out;
    const double step = (std::abs(angleDeg - 360) < 1e-9 ? 360.0 / count : angleDeg / (count - 1)) * M_PI / 180.0;
    for (int k = 1; k < count; ++k) {
        const double ca = std::cos(step * k), sa = std::sin(step * k);
        auto made = copyEntities(g, ents, [&](const V2& q) {
            return V2{cx + (q.x - cx) * ca - (q.y - cy) * sa, cy + (q.x - cx) * sa + (q.y - cy) * ca};
        }, false, [&](const V2& q) { return std::hypot(q.x - cx, q.y - cy) < 1e-9; }, step * k * 180.0 / M_PI);
        out.insert(out.end(), made.begin(), made.end());
    }
    g.solve();
    return out;
}

} // namespace fw
