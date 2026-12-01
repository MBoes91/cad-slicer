#include "core/Assembly.h"
#include <GProp_GProps.hxx>
#include <BRepGProp.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>

#include "core/ImportFeature.h"
#include "core/ModifyFeatures.h"
#include "core/PartDocument.h"
#include "core/StandardParts.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRep_Builder.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Circ.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Lin.hxx>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <locale>
#include <map>
#include <random>
#include <sstream>
#include <stdexcept>

namespace fw {

namespace {

std::filesystem::path u8(const std::string& s) { return std::filesystem::u8path(s); }

std::string escA(const std::string& in)
{
    std::string out;
    for (char c : in) {
        if (c == '%') out += "%25";
        else if (c == ';') out += "%3B";
        else if (c == '=') out += "%3D";
        else if (c == '\n' || c == '\r') out += ' ';
        else out += c;
    }
    return out;
}

std::string unescA(const std::string& in)
{
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            const std::string h = in.substr(i + 1, 2);
            if (h == "25") { out += '%'; i += 2; continue; }
            if (h == "3B") { out += ';'; i += 2; continue; }
            if (h == "3D") { out += '='; i += 2; continue; }
        }
        out += in[i];
    }
    return out;
}

std::vector<std::string> splitA(const std::string& s, char sep)
{
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}

double numA(const std::string& s)
{
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    if (!(in >> v)) throw std::invalid_argument("Ungueltige Zahl: " + s);
    return v;
}

gp_Pnt pointA(const std::string& s)
{
    const auto v = splitA(s, ',');
    if (v.size() != 3) throw std::invalid_argument("Ungueltiger Punkt");
    return gp_Pnt(numA(v[0]), numA(v[1]), numA(v[2]));
}

// Naechstgelegene Kante zum Punkt
TopoDS_Edge nearestEdge(const TopoDS_Shape& s, const gp_Pnt& p)
{
    TopoDS_Edge best;
    double bestD = 1e100;
    const TopoDS_Shape v = BRepBuilderAPI_MakeVertex(p).Shape();
    bool bestCircle = false;
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepExtrema_DistShapeShape d(v, ex.Current());
        if (!d.IsDone()) continue;
        // Gleich nah (z. B. Naht eines Zylinders durch einen Kreispunkt): Kreis bevorzugen
        const bool circle = BRepAdaptor_Curve(TopoDS::Edge(ex.Current())).GetType() == GeomAbs_Circle;
        if (d.Value() < bestD - 1e-6 || (d.Value() < bestD + 1e-6 && circle && !bestCircle)) {
            bestD = std::min(bestD, d.Value());
            best = TopoDS::Edge(ex.Current());
            bestCircle = circle;
        }
    }
    return bestD < 0.5 ? best : TopoDS_Edge();
}

gp_Trsf rotationBetween(const gp_Dir& from, const gp_Dir& to, const gp_Pnt& center)
{
    gp_Trsf r;
    const gp_Vec u(from), v(to);
    const gp_Vec axis = u.Crossed(v);
    const double s = axis.Magnitude(), c = u.Dot(v);
    if (s < 1e-12) {
        if (c > 0) return r;
        // 180 Grad um eine beliebige Senkrechte
        gp_Dir perp = std::abs(from.X()) < 0.9 ? gp_Dir(gp_Vec(from).Crossed(gp_Vec(1, 0, 0))) : gp_Dir(gp_Vec(from).Crossed(gp_Vec(0, 1, 0)));
        r.SetRotation(gp_Ax1(center, perp), M_PI);
        return r;
    }
    r.SetRotation(gp_Ax1(center, gp_Dir(axis)), std::atan2(s, c));
    return r;
}

struct Target {
    gp_Trsf move;   // auf das bewegte Bauteil anzuwenden
    double error = 0;
    bool ok = false;
};

// Bewegung, die 'mov' so verschiebt, dass die Abhaengigkeit zu 'fix' erfuellt ist
Target computeTarget(const AssemblyConstraint& c, const MateGeom& ga, const MateGeom& gb)
{
    Target t;
    if (ga.kind == MateGeom::None || gb.kind == MateGeom::None) return t;
    const bool planes = ga.kind == MateGeom::Plane && gb.kind == MateGeom::Plane;
    const bool axes = ga.kind != MateGeom::Plane && gb.kind != MateGeom::Plane;
    if (!planes && !axes) return t;
    gp_Dir want;
    if (planes) {
        want = c.type == MateType::Flush ? ga.d : ga.d.Reversed();
    } else if (ga.kind == MateGeom::Circle && gb.kind == MateGeom::Circle) {
        want = ga.d.Reversed(); // Einfuegen: Auflageflaechen gegeneinander
        if (c.flip) want.Reverse();
    } else {
        want = gp_Vec(gb.d).Dot(gp_Vec(ga.d)) >= 0 ? ga.d : ga.d.Reversed();
        if (c.flip) want.Reverse();
    }
    const gp_Trsf rot = rotationBetween(gb.d, want, gb.p);
    const gp_Pnt pb = gb.p.Transformed(rot);
    gp_Vec shift;
    if (planes) {
        const double dist = gp_Vec(ga.p, pb).Dot(gp_Vec(ga.d));
        shift = gp_Vec(ga.d) * (c.offset - dist);
    } else if (ga.kind == MateGeom::Circle && gb.kind == MateGeom::Circle) {
        shift = gp_Vec(pb, ga.p.Translated(gp_Vec(ga.d) * c.offset));
    } else {
        gp_Vec v(pb, ga.p);
        v -= gp_Vec(ga.d) * v.Dot(gp_Vec(ga.d));
        shift = v;
    }
    gp_Trsf tr;
    tr.SetTranslation(shift);
    t.move = tr.Multiplied(rot);
    const double ang = gp_Vec(gb.d).Angle(gp_Vec(want));
    t.error = shift.Magnitude() + ang * 10.0;
    t.ok = true;
    return t;
}

} // namespace

const char* mateTypeName(MateType t)
{
    switch (t) {
    case MateType::Mate: return "Passend";
    case MateType::Flush: return "Fluchtend";
    case MateType::Insert: return "Einfügen";
    }
    return "";
}

TopoDS_Shape Component::placed() const
{
    if (shape.IsNull()) return shape;
    return shape.Moved(TopLoc_Location(trsf));
}

MateGeom mateGeometry(const Component& c, const gp_Pnt& lp, bool edge)
{
    MateGeom g;
    if (c.shape.IsNull()) return g;
    if (edge) {
        const TopoDS_Edge e = nearestEdge(c.shape, lp);
        if (e.IsNull()) return g;
        BRepAdaptor_Curve cu(e);
        if (cu.GetType() == GeomAbs_Circle) {
            const gp_Circ ci = cu.Circle();
            g.kind = MateGeom::Circle;
            g.p = ci.Location();
            g.d = ci.Axis().Direction();
            // Richtung: Aussennormale einer anliegenden ebenen Flaeche (Auflageflaeche)
            TopTools_IndexedDataMapOfShapeListOfShape map;
            TopExp::MapShapesAndAncestors(c.shape, TopAbs_EDGE, TopAbs_FACE, map);
            const int idx = map.FindIndex(e);
            if (idx > 0) {
                for (TopTools_ListOfShape::Iterator it(map.FindFromIndex(idx)); it.More(); it.Next()) {
                    const TopoDS_Face f = TopoDS::Face(it.Value());
                    BRepAdaptor_Surface s(f);
                    if (s.GetType() != GeomAbs_Plane) continue;
                    gp_Dir n = s.Plane().Axis().Direction();
                    if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
                    g.d = n;
                    break;
                }
            }
        } else if (cu.GetType() == GeomAbs_Line) {
            const gp_Lin l = cu.Line();
            g.kind = MateGeom::Axis;
            g.p = l.Location();
            g.d = l.Direction();
        } else {
            return g;
        }
    } else {
        const TopoDS_Shape fs = faceAt(c.shape, lp);
        if (fs.IsNull()) return g;
        const TopoDS_Face f = TopoDS::Face(fs);
        BRepAdaptor_Surface s(f);
        if (s.GetType() == GeomAbs_Plane) {
            g.kind = MateGeom::Plane;
            g.p = lp;
            g.d = s.Plane().Axis().Direction();
            if (f.Orientation() == TopAbs_REVERSED) g.d.Reverse();
        } else if (s.GetType() == GeomAbs_Cylinder) {
            const gp_Ax1 ax = s.Cylinder().Axis();
            g.kind = MateGeom::Axis;
            g.d = ax.Direction();
            // Achspunkt auf Hoehe des gewaehlten Punkts
            const gp_Vec v(ax.Location(), lp);
            g.p = ax.Location().Translated(gp_Vec(g.d) * v.Dot(gp_Vec(g.d)));
        } else {
            return g;
        }
    }
    g.p.Transform(c.trsf);
    g.d.Transform(c.trsf);
    return g;
}

bool Assembly::loadComponent(Component& c, const std::string& baseDir)
{
    c.shape.Nullify();
    c.error.clear();
    if (isStdPartRef(c.file)) {
        StdPartSpec spec;
        if (!StdPartSpec::fromText(c.file, spec)) { c.error = "Normteil unbekannt: " + c.file; return false; }
        try {
            c.shape = makeStdPart(spec);
        } catch (const std::exception& e) {
            c.error = e.what();
            return false;
        }
        return !c.shape.IsNull();
    }
    std::filesystem::path p = u8(c.file);
    if (p.is_relative() && !baseDir.empty()) p = u8(baseDir) / p;
    std::string ext = p.extension().u8string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    try {
        if (ext == ".fwpart") {
            std::ifstream in(p, std::ios::binary);
            if (!in) { c.error = "Datei nicht gefunden: " + p.u8string(); return false; }
            std::stringstream ss;
            ss << in.rdbuf();
            PartDocument doc;
            std::string err;
            if (!doc.fromText(ss.str(), &err)) { c.error = err; return false; }
            doc.recompute();
            c.shape = doc.body();
        } else {
            c.shape = importShape(p.u8string());
        }
    } catch (const std::exception& e) {
        c.error = e.what();
        return false;
    } catch (...) {
        c.error = "Geometriefehler";
        return false;
    }
    if (c.shape.IsNull()) { c.error = "Das Bauteil hat keinen Koerper"; return false; }
    return true;
}

void Assembly::loadAll(const std::string& baseDir)
{
    for (auto& c : components) loadComponent(c, baseDir);
}

double Assembly::residual(const AssemblyConstraint& c) const
{
    if (c.a < 0 || c.b < 0 || c.a >= static_cast<int>(components.size()) || c.b >= static_cast<int>(components.size())) return 1e9;
    const MateGeom ga = mateGeometry(components[static_cast<size_t>(c.a)], c.pa, c.edgeA);
    const MateGeom gb = mateGeometry(components[static_cast<size_t>(c.b)], c.pb, c.edgeB);
    const Target t = computeTarget(c, ga, gb);
    return t.ok ? t.error : 1e9;
}

namespace {

MateGeom placeGeom(MateGeom g, const gp_Trsf& t)
{
    g.p.Transform(t);
    g.d.Transform(t);
    return g;
}

// Abweichungen einer Abhaengigkeit als Vektor (fuer die Ausgleichsrechnung)
void residualVector(const AssemblyConstraint& c, const MateGeom& ga, const MateGeom& gb, std::vector<double>& out)
{
    const bool planes = ga.kind == MateGeom::Plane && gb.kind == MateGeom::Plane;
    const bool circles = ga.kind == MateGeom::Circle && gb.kind == MateGeom::Circle;
    gp_Dir want;
    if (planes) want = c.type == MateType::Flush ? ga.d : ga.d.Reversed();
    else if (circles) { want = ga.d.Reversed(); if (c.flip) want.Reverse(); }
    else {
        want = gp_Vec(gb.d).Dot(gp_Vec(ga.d)) >= 0 ? ga.d : ga.d.Reversed();
        if (c.flip) want.Reverse();
    }
    const gp_Vec dd = (gp_Vec(gb.d) - gp_Vec(want)) * 10.0;
    out.push_back(dd.X()); out.push_back(dd.Y()); out.push_back(dd.Z());
    if (planes) {
        out.push_back(gp_Vec(ga.p, gb.p).Dot(gp_Vec(ga.d)) - c.offset);
    } else if (circles) {
        const gp_Vec v(ga.p.Translated(gp_Vec(ga.d) * c.offset), gb.p);
        out.push_back(v.X()); out.push_back(v.Y()); out.push_back(v.Z());
    } else {
        gp_Vec v(ga.p, gb.p);
        v -= gp_Vec(ga.d) * v.Dot(gp_Vec(ga.d));
        out.push_back(v.X()); out.push_back(v.Y()); out.push_back(v.Z());
    }
}

// Kleine Bewegung (Drehvektor um 'center', Verschiebung) als Transformation
gp_Trsf smallMotion(const double* x, const gp_Pnt& center)
{
    gp_Trsf r;
    const gp_Vec w(x[0], x[1], x[2]);
    const double a = w.Magnitude();
    if (a > 1e-14) r.SetRotation(gp_Ax1(center, gp_Dir(w)), a);
    gp_Trsf t;
    t.SetTranslation(gp_Vec(x[3], x[4], x[5]));
    return t.Multiplied(r);
}

// Lineares Gleichungssystem (dicht, Gauss mit Pivotsuche)
bool solveLinear(std::vector<double>& A, std::vector<double>& b, int n)
{
    for (int k = 0; k < n; ++k) {
        int piv = k;
        for (int i = k + 1; i < n; ++i)
            if (std::abs(A[static_cast<size_t>(i * n + k)]) > std::abs(A[static_cast<size_t>(piv * n + k)])) piv = i;
        if (std::abs(A[static_cast<size_t>(piv * n + k)]) < 1e-15) return false;
        if (piv != k) {
            for (int j = 0; j < n; ++j) std::swap(A[static_cast<size_t>(k * n + j)], A[static_cast<size_t>(piv * n + j)]);
            std::swap(b[static_cast<size_t>(k)], b[static_cast<size_t>(piv)]);
        }
        for (int i = k + 1; i < n; ++i) {
            const double f = A[static_cast<size_t>(i * n + k)] / A[static_cast<size_t>(k * n + k)];
            if (f == 0) continue;
            for (int j = k; j < n; ++j) A[static_cast<size_t>(i * n + j)] -= f * A[static_cast<size_t>(k * n + j)];
            b[static_cast<size_t>(i)] -= f * b[static_cast<size_t>(k)];
        }
    }
    for (int k = n - 1; k >= 0; --k) {
        double sum = b[static_cast<size_t>(k)];
        for (int j = k + 1; j < n; ++j) sum -= A[static_cast<size_t>(k * n + j)] * b[static_cast<size_t>(j)];
        b[static_cast<size_t>(k)] = sum / A[static_cast<size_t>(k * n + k)];
    }
    return true;
}

} // namespace

bool Assembly::solve(std::string* error)
{
    const int n = static_cast<int>(components.size());
    auto valid = [&](const AssemblyConstraint& c) {
        return !c.suppressed && c.a >= 0 && c.b >= 0 && c.a < n && c.b < n && c.a != c.b &&
               !components[static_cast<size_t>(c.a)].shape.IsNull() && !components[static_cast<size_t>(c.b)].shape.IsNull();
    };
    // Abstand jedes Bauteils zu einem fixierten (ueber Abhaengigkeiten): bewegt wird jeweils
    // das weiter entfernte, damit eine Kette am fixierten Bauteil haengen bleibt.
    std::vector<int> depth(static_cast<size_t>(n), 1 << 20);
    std::vector<int> queue;
    for (int i = 0; i < n; ++i)
        if (components[static_cast<size_t>(i)].grounded) { depth[static_cast<size_t>(i)] = 0; queue.push_back(i); }
    for (size_t q = 0; q < queue.size(); ++q) {
        const int cur = queue[q];
        for (const auto& c : constraints) {
            if (!valid(c)) continue;
            const int other = c.a == cur ? c.b : (c.b == cur ? c.a : -1);
            if (other < 0 || depth[static_cast<size_t>(other)] <= depth[static_cast<size_t>(cur)] + 1) continue;
            depth[static_cast<size_t>(other)] = depth[static_cast<size_t>(cur)] + 1;
            queue.push_back(other);
        }
    }
    // Geometrie der Auswahl einmal in Bauteil-Koordinaten bestimmen
    std::vector<MateGeom> localA(constraints.size()), localB(constraints.size());
    for (size_t k = 0; k < constraints.size(); ++k) {
        const auto& c = constraints[k];
        if (!valid(c)) continue;
        Component ca = components[static_cast<size_t>(c.a)], cb = components[static_cast<size_t>(c.b)];
        ca.trsf = gp_Trsf();
        cb.trsf = gp_Trsf();
        localA[k] = mateGeometry(ca, c.pa, c.edgeA);
        localB[k] = mateGeometry(cb, c.pb, c.edgeB);
        if (localA[k].kind == MateGeom::None || localB[k].kind == MateGeom::None ||
            ((localA[k].kind == MateGeom::Plane) != (localB[k].kind == MateGeom::Plane))) {
            if (error) *error = c.name + ": diese Auswahl passt nicht zusammen (Flaeche zu Flaeche oder Achse zu Achse)";
            return false;
        }
    }
    auto trsfOf = [&](int i) -> const gp_Trsf& { return components[static_cast<size_t>(i)].trsf; };

    // 1. Schritt fuer Schritt: jede Abhaengigkeit fuer sich erfuellen
    for (int pass = 0; pass < 12; ++pass) {
        double worst = 0;
        for (size_t k = 0; k < constraints.size(); ++k) {
            const auto& c = constraints[k];
            if (!valid(c)) continue;
            Component& A = components[static_cast<size_t>(c.a)];
            Component& B = components[static_cast<size_t>(c.b)];
            if (A.grounded && B.grounded) continue;
            const bool swap = (B.grounded && !A.grounded) ||
                              (!A.grounded && !B.grounded && depth[static_cast<size_t>(c.a)] > depth[static_cast<size_t>(c.b)]);
            Component& mov = swap ? A : B;
            const MateGeom gf = swap ? placeGeom(localB[k], B.trsf) : placeGeom(localA[k], A.trsf);
            const MateGeom gm = swap ? placeGeom(localA[k], A.trsf) : placeGeom(localB[k], B.trsf);
            const Target t = computeTarget(c, gf, gm);
            if (!t.ok) {
                if (error) *error = c.name + ": diese Auswahl passt nicht zusammen (Flaeche zu Flaeche oder Achse zu Achse)";
                return false;
            }
            worst = std::max(worst, t.error);
            mov.trsf = t.move.Multiplied(mov.trsf);
        }
        if (worst < 1e-7) break;
    }

    // 2. Ausgleichsrechnung (Levenberg-Marquardt) ueber alle beweglichen Bauteile,
    //    fuer Faelle, die sich gegenseitig beeinflussen (z. B. zwei Bolzen in zwei Bohrungen)
    std::vector<int> varIndex(static_cast<size_t>(n), -1);
    std::vector<int> movers;
    for (size_t k = 0; k < constraints.size(); ++k) {
        const auto& c = constraints[k];
        if (!valid(c)) continue;
        for (int i : {c.a, c.b})
            if (!components[static_cast<size_t>(i)].grounded && varIndex[static_cast<size_t>(i)] < 0) {
                varIndex[static_cast<size_t>(i)] = static_cast<int>(movers.size());
                movers.push_back(i);
            }
    }
    auto residuals = [&](std::vector<double>& r) {
        r.clear();
        for (size_t k = 0; k < constraints.size(); ++k) {
            const auto& c = constraints[k];
            if (!valid(c)) continue;
            residualVector(c, placeGeom(localA[k], trsfOf(c.a)), placeGeom(localB[k], trsfOf(c.b)), r);
        }
    };
    auto cost = [](const std::vector<double>& r) { double s = 0; for (double v : r) s += v * v; return s; };
    std::vector<double> r0;
    auto refine = [&]() {
        residuals(r0);
        if (movers.empty() || cost(r0) <= 1e-14) return;
        const int nv = static_cast<int>(movers.size()) * 6;
        std::vector<gp_Pnt> centers;
        for (int i : movers) {
            const gp_XYZ t = trsfOf(i).TranslationPart();
            centers.emplace_back(t);
        }
        double lambda = 1e-3;
        std::vector<double> r1, J;
        for (int it = 0; it < 60 && cost(r0) > 1e-14; ++it) {
            const int m = static_cast<int>(r0.size());
            J.assign(static_cast<size_t>(m * nv), 0.0);
            const double h = 1e-6;
            for (size_t vi = 0; vi < movers.size(); ++vi) {
                Component& C = components[static_cast<size_t>(movers[vi])];
                const gp_Trsf keep = C.trsf;
                for (int d = 0; d < 6; ++d) {
                    double x[6] = {0, 0, 0, 0, 0, 0};
                    x[d] = h;
                    C.trsf = smallMotion(x, centers[vi]).Multiplied(keep);
                    residuals(r1);
                    C.trsf = keep;
                    const int col = static_cast<int>(vi) * 6 + d;
                    for (int row = 0; row < m; ++row)
                        J[static_cast<size_t>(row * nv + col)] = (r1[static_cast<size_t>(row)] - r0[static_cast<size_t>(row)]) / h;
                }
            }
            std::vector<double> JtJ(static_cast<size_t>(nv * nv), 0.0), Jtr(static_cast<size_t>(nv), 0.0);
            for (int row = 0; row < m; ++row)
                for (int a = 0; a < nv; ++a) {
                    const double ja = J[static_cast<size_t>(row * nv + a)];
                    if (ja == 0) continue;
                    Jtr[static_cast<size_t>(a)] -= ja * r0[static_cast<size_t>(row)];
                    for (int b = 0; b < nv; ++b) JtJ[static_cast<size_t>(a * nv + b)] += ja * J[static_cast<size_t>(row * nv + b)];
                }
            bool improved = false;
            for (int tries = 0; tries < 8 && !improved; ++tries) {
                std::vector<double> A = JtJ, dx = Jtr;
                for (int a = 0; a < nv; ++a) A[static_cast<size_t>(a * nv + a)] += lambda * (1.0 + JtJ[static_cast<size_t>(a * nv + a)]);
                if (!solveLinear(A, dx, nv)) { lambda *= 10; continue; }
                std::vector<gp_Trsf> keep;
                for (int i : movers) keep.push_back(trsfOf(i));
                for (size_t vi = 0; vi < movers.size(); ++vi) {
                    Component& C = components[static_cast<size_t>(movers[vi])];
                    C.trsf = smallMotion(&dx[vi * 6], centers[vi]).Multiplied(C.trsf);
                }
                residuals(r1);
                if (cost(r1) < cost(r0)) {
                    improved = true;
                    r0 = r1;
                    lambda = std::max(1e-9, lambda * 0.2);
                    for (size_t vi = 0; vi < movers.size(); ++vi) {
                        const gp_XYZ t = trsfOf(movers[vi]).TranslationPart();
                        centers[vi] = gp_Pnt(t);
                    }
                } else {
                    for (size_t vi = 0; vi < movers.size(); ++vi) components[static_cast<size_t>(movers[vi])].trsf = keep[vi];
                    lambda *= 10;
                }
            }
            if (!improved) break;
        }
    };
    refine();
    // Sattelpunkt (z. B. Bauteil genau um 180 Grad verdreht): von leicht gedrehten Lagen neu starten
    if (!movers.empty() && cost(r0) > 1e-10) {
        std::vector<gp_Trsf> best;
        for (int i : movers) best.push_back(trsfOf(i));
        double bestCost = cost(r0);
        std::mt19937 rng(12345);
        std::uniform_real_distribution<double> uni(-1.0, 1.0);
        for (int attempt = 0; attempt < 8 && bestCost > 1e-10; ++attempt) {
            for (size_t vi = 0; vi < movers.size(); ++vi) {
                Component& C = components[static_cast<size_t>(movers[vi])];
                const double x[6] = {uni(rng) * 0.8, uni(rng) * 0.8, uni(rng) * 0.8, 0, 0, 0};
                C.trsf = smallMotion(x, gp_Pnt(best[vi].TranslationPart())).Multiplied(best[vi]);
            }
            refine();
            if (cost(r0) < bestCost) {
                bestCost = cost(r0);
                best.clear();
                for (int i : movers) best.push_back(trsfOf(i));
            }
        }
        for (size_t vi = 0; vi < movers.size(); ++vi) components[static_cast<size_t>(movers[vi])].trsf = best[vi];
    }

    for (size_t k = 0; k < constraints.size(); ++k) {
        const auto& c = constraints[k];
        if (!valid(c)) continue;
        if (residual(c) > 1e-4) {
            if (error) *error = c.name + " laesst sich zusammen mit den anderen Abhaengigkeiten nicht erfuellen";
            return false;
        }
    }
    return true;
}

TopoDS_Shape Assembly::compound() const
{
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    bool any = false;
    for (const auto& c : components)
        if (!c.shape.IsNull()) { b.Add(comp, c.placed()); any = true; }
    return any ? TopoDS_Shape(comp) : TopoDS_Shape();
}

namespace {
gp_Pnt boxCenter(const Bnd_Box& b)
{
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    return gp_Pnt((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
}

// Aussennormale der ebenen Flaeche, an der eine Kreiskante liegt (Bauteil-Koordinaten)
bool edgeFaceNormal(const TopoDS_Shape& shape, const gp_Pnt& lp, gp_Dir& out)
{
    const TopoDS_Edge e = nearestEdge(shape, lp);
    if (e.IsNull()) return false;
    TopTools_IndexedDataMapOfShapeListOfShape anc;
    TopExp::MapShapesAndAncestors(shape, TopAbs_EDGE, TopAbs_FACE, anc);
    const int idx = anc.FindIndex(e);
    if (idx == 0) return false;
    for (const TopoDS_Shape& f : anc(idx)) {
        BRepAdaptor_Surface su(TopoDS::Face(f));
        if (su.GetType() != GeomAbs_Plane) continue;
        out = su.Plane().Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) out.Reverse();
        return true;
    }
    return false;
}

// Ausdehnung einer Box entlang einer Richtung
double extentAlong(const Bnd_Box& b, const gp_Dir& d)
{
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    return std::abs(d.X()) * (x1 - x0) + std::abs(d.Y()) * (y1 - y0) + std::abs(d.Z()) * (z1 - z0);
}
} // namespace

std::vector<gp_Vec> Assembly::autoExplode() const
{
    const size_t n = components.size();
    std::vector<gp_Vec> off(n);
    std::vector<Bnd_Box> box(n);
    Bnd_Box all;
    for (size_t i = 0; i < n; ++i)
        if (!components[i].shape.IsNull()) {
            BRepBndLib::Add(components[i].placed(), box[i]);
            all.Add(box[i]);
        }
    if (all.IsVoid()) return off;
    const gp_Pnt mid = boxCenter(all);
    if (explodeMode != 0) {
        for (size_t i = 0; i < n; ++i) {
            if (box[i].IsVoid()) continue;
            gp_Vec v(mid, boxCenter(box[i]));
            if (explodeMode == 2) v = gp_Vec(0, 0, v.Z());
            else if (explodeMode == 3) v = gp_Vec(v.X(), 0, 0);
            else if (explodeMode == 4) v = gp_Vec(0, v.Y(), 0);
            off[i] = v * explodeSpread;
        }
        return off;
    }
    // Automatisch: entlang der Abhaengigkeiten vom fixierten Bauteil weg (Baum ueber Breitensuche)
    std::vector<int> parent(n, -2);
    std::vector<size_t> queue;
    for (size_t i = 0; i < n; ++i)
        if (components[i].grounded) { parent[i] = -1; queue.push_back(i); }
    if (queue.empty() && n > 0) { parent[0] = -1; queue.push_back(0); }
    for (size_t q = 0; q < queue.size(); ++q) {
        const size_t cur = queue[q];
        for (const auto& c : constraints) {
            if (c.suppressed || c.a < 0 || c.b < 0 || c.a >= static_cast<int>(n) || c.b >= static_cast<int>(n)) continue;
            const bool curIsA = c.a == static_cast<int>(cur), curIsB = c.b == static_cast<int>(cur);
            if (!curIsA && !curIsB) continue;
            const size_t child = static_cast<size_t>(curIsA ? c.b : c.a);
            if (parent[child] != -2 || box[child].IsVoid()) continue;
            parent[child] = static_cast<int>(cur);
            // Richtung aus der Geometrie am Elternteil
            const MateGeom g = mateGeometry(components[cur], curIsA ? c.pa : c.pb, curIsA ? c.edgeA : c.edgeB);
            gp_Vec dir;
            if (g.kind != MateGeom::None) {
                dir = gp_Vec(g.d);
                gp_Dir fn;
                const bool parentEdge = curIsA ? c.edgeA : c.edgeB;
                if (g.kind == MateGeom::Circle && parentEdge
                    && edgeFaceNormal(components[cur].shape, curIsA ? c.pa : c.pb, fn)) {
                    // Kreiskante: aus der Flaeche heraus, auf der sie liegt (z. B. Bohrung oben -> nach oben)
                    dir = gp_Vec(fn.Transformed(components[cur].trsf));
                } else if (g.kind != MateGeom::Plane) {
                    // Achse: zum Kind hin zeigen lassen
                    const double s = gp_Vec(boxCenter(box[cur]), boxCenter(box[child])).Dot(dir);
                    if (s < -1e-6) dir.Reverse();
                }
            } else {
                dir = gp_Vec(boxCenter(box[cur]), boxCenter(box[child]));
                if (dir.Magnitude() < 1e-9) dir = gp_Vec(0, 0, 1);
                dir.Normalize();
            }
            const double dist = (extentAlong(box[child], gp_Dir(dir)) + 5.0) * explodeSpread;
            off[child] = off[cur] + dir * dist;
            queue.push_back(child);
        }
    }
    // Lose Bauteile: radial
    for (size_t i = 0; i < n; ++i)
        if (parent[i] == -2 && !box[i].IsVoid()) off[i] = gp_Vec(mid, boxCenter(box[i])) * explodeSpread;
    return off;
}

gp_Trsf Assembly::explodedTrsf(size_t i, double t) const
{
    const Component& c = components.at(i);
    if (t <= 0 || c.shape.IsNull()) return c.trsf;
    const std::vector<gp_Vec> off = autoExplode();
    gp_Trsf m;
    m.SetTranslation((off[i] + c.explode) * t);
    return m.Multiplied(c.trsf);
}

TopoDS_Shape Assembly::explodedCompound(double t) const
{
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    bool any = false;
    const std::vector<gp_Vec> off = autoExplode();
    for (size_t i = 0; i < components.size(); ++i)
        if (!components[i].shape.IsNull()) {
            gp_Trsf m;
            m.SetTranslation((off[i] + components[i].explode) * t);
            b.Add(comp, components[i].shape.Moved(TopLoc_Location(m.Multiplied(components[i].trsf))));
            any = true;
        }
    return any ? TopoDS_Shape(comp) : TopoDS_Shape();
}

int Assembly::driveTo(size_t ci, double value, const std::vector<gp_Trsf>& base, std::string* error)
{
    if (ci >= constraints.size()) return -1;
    AssemblyConstraint& c = constraints[ci];
    if (c.a < 0 || c.b < 0 || c.a >= static_cast<int>(components.size()) || c.b >= static_cast<int>(components.size())) return -1;
    for (size_t i = 0; i < base.size() && i < components.size(); ++i) components[i].trsf = base[i];
    // bewegt wird das nicht fixierte Bauteil (bevorzugt b)
    const int mover = !components[static_cast<size_t>(c.b)].grounded ? c.b : (!components[static_cast<size_t>(c.a)].grounded ? c.a : -1);
    if (mover < 0) {
        if (error) *error = "Beide Bauteile sind fixiert";
        return -1;
    }
    if (c.motion == AssemblyConstraint::Motion::Slide) {
        c.offset = value;
    } else {
        // Drehachse aus der Geometrie des anderen Bauteils
        const bool moverIsB = mover == c.b;
        const Component& fixedComp = components[static_cast<size_t>(moverIsB ? c.a : c.b)];
        const MateGeom g = mateGeometry(fixedComp, moverIsB ? c.pa : c.pb, moverIsB ? c.edgeA : c.edgeB);
        if (g.kind != MateGeom::Axis && g.kind != MateGeom::Circle && g.kind != MateGeom::Plane) {
            if (error) *error = "Keine Drehachse gefunden";
            return -1;
        }
        gp_Trsf r;
        r.SetRotation(gp_Ax1(g.p, g.d), value * M_PI / 180.0);
        Component& m = components[static_cast<size_t>(mover)];
        m.trsf = r.Multiplied(m.trsf);
    }
    std::string err;
    if (!solve(&err)) {
        if (error) *error = err;
        return -1;
    }
    return mover;
}

double Assembly::clashVolume(size_t a, size_t b) const
{
    const TopoDS_Shape sa = components.at(a).placed(), sb = components.at(b).placed();
    if (sa.IsNull() || sb.IsNull()) return 0;
    Bnd_Box ba, bb;
    BRepBndLib::Add(sa, ba);
    BRepBndLib::Add(sb, bb);
    if (ba.IsOut(bb)) return 0;
    try {
        BRepAlgoAPI_Common common(sa, sb);
        if (!common.IsDone()) return 0;
        GProp_GProps g;
        BRepGProp::VolumeProperties(common.Shape(), g);
        return std::max(0.0, g.Mass());
    } catch (...) {
        return 0;
    }
}

std::string Assembly::nextComponentName(const std::string& base) const
{
    for (int i = 1;; ++i) {
        const std::string n = base + ":" + std::to_string(i);
        bool used = false;
        for (const auto& c : components) used = used || c.name == n;
        if (!used) return n;
    }
}

std::string Assembly::toText(const std::string& baseDir) const
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.precision(12);
    o << "# FormWerk-Baugruppe\nformat = 1\nassembly = " << escA(name) << '\n';
    for (const auto& c : components) {
        std::string file = c.file;
        if (!baseDir.empty() && u8(file).is_absolute()) {
            std::error_code ec;
            const auto rel = std::filesystem::relative(u8(file), u8(baseDir), ec);
            if (!ec && !rel.empty()) file = rel.generic_u8string();
        }
        o << "comp = " << escA(c.name) << ";file=" << escA(file) << ";t=";
        for (int r = 1; r <= 3; ++r)
            for (int k = 1; k <= 4; ++k) o << (r == 1 && k == 1 ? "" : ",") << c.trsf.Value(r, k);
        o << ";ground=" << (c.grounded ? 1 : 0);
        if (c.explode.Magnitude() > 1e-9) o << ";ex=" << c.explode.X() << ',' << c.explode.Y() << ',' << c.explode.Z();
        o << '\n';
    }
    auto pt = [&](const gp_Pnt& p) {
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s.precision(12);
        s << p.X() << ',' << p.Y() << ',' << p.Z();
        return s.str();
    };
    for (const auto& c : constraints) {
        o << "mate = " << escA(c.name) << ";type=" << static_cast<int>(c.type) << ";a=" << c.a << ";b=" << c.b
          << ";pa=" << pt(c.pa) << ";pb=" << pt(c.pb) << ";ea=" << (c.edgeA ? 1 : 0) << ";eb=" << (c.edgeB ? 1 : 0)
          << ";off=" << c.offset << ";flip=" << (c.flip ? 1 : 0) << ";sup=" << (c.suppressed ? 1 : 0);
        if (c.drive) o << ";drv=" << static_cast<int>(c.motion) << ";lo=" << c.lo << ";hi=" << c.hi;
        o << '\n';
    }
    if (std::abs(explodeSpread - 1.0) > 1e-9 || explodeMode != 0)
        o << "explode = " << explodeSpread << ";mode=" << explodeMode << '\n';
    return o.str();
}

bool Assembly::fromText(const std::string& text, std::string* error)
{
    Assembly a;
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    try {
        while (std::getline(in, line)) {
            ++lineNo;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty() || line[0] == '#') continue;
            const auto eq = line.find(" = ");
            if (eq == std::string::npos) continue;
            const std::string key = line.substr(0, eq), val = line.substr(eq + 3);
            const auto parts = splitA(val, ';');
            std::map<std::string, std::string> at;
            for (size_t i = 1; i < parts.size(); ++i) {
                const auto e = parts[i].find('=');
                if (e != std::string::npos) at[parts[i].substr(0, e)] = parts[i].substr(e + 1);
            }
            auto get = [&](const char* k) -> std::string {
                const auto it = at.find(k);
                if (it == at.end()) throw std::invalid_argument(std::string("Angabe fehlt: ") + k);
                return it->second;
            };
            if (key == "format") {
                if (numA(val) > 1) throw std::invalid_argument("Datei stammt aus einer neueren Version");
            } else if (key == "assembly") {
                a.name = unescA(val);
            } else if (key == "comp") {
                Component c;
                c.name = unescA(parts.at(0));
                c.file = unescA(get("file"));
                const auto v = splitA(get("t"), ',');
                if (v.size() != 12) throw std::invalid_argument("Ungueltige Lage");
                double m[12];
                for (int i = 0; i < 12; ++i) m[i] = numA(v[static_cast<size_t>(i)]);
                c.trsf.SetValues(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8], m[9], m[10], m[11]);
                c.grounded = at.count("ground") && numA(at["ground"]) != 0;
                if (at.count("ex")) {
                    const gp_Pnt e = pointA(at["ex"]);
                    c.explode = gp_Vec(e.XYZ());
                }
                a.components.push_back(c);
            } else if (key == "mate") {
                AssemblyConstraint c;
                c.name = unescA(parts.at(0));
                c.type = static_cast<MateType>(std::clamp(static_cast<int>(numA(get("type"))), 0, 2));
                c.a = static_cast<int>(numA(get("a")));
                c.b = static_cast<int>(numA(get("b")));
                c.pa = pointA(get("pa"));
                c.pb = pointA(get("pb"));
                c.edgeA = at.count("ea") && numA(at["ea"]) != 0;
                c.edgeB = at.count("eb") && numA(at["eb"]) != 0;
                c.offset = at.count("off") ? numA(at["off"]) : 0.0;
                c.flip = at.count("flip") && numA(at["flip"]) != 0;
                c.suppressed = at.count("sup") && numA(at["sup"]) != 0;
                if (at.count("drv")) {
                    c.drive = true;
                    c.motion = numA(at["drv"]) != 0 ? AssemblyConstraint::Motion::Rotate : AssemblyConstraint::Motion::Slide;
                    c.lo = at.count("lo") ? numA(at["lo"]) : 0.0;
                    c.hi = at.count("hi") ? numA(at["hi"]) : 10.0;
                }
                a.constraints.push_back(c);
            } else if (key == "explode") {
                a.explodeSpread = numA(parts.at(0));
                a.explodeMode = at.count("mode") ? std::clamp(static_cast<int>(numA(at["mode"])), 0, 4) : 0;
            }
        }
    } catch (const std::exception& e) {
        if (error) *error = "Zeile " + std::to_string(lineNo) + ": " + e.what();
        return false;
    }
    *this = std::move(a);
    return true;
}

} // namespace fw
