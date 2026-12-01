#include "core/SheetMetal.h"
#include "core/PartDocument.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <IntCurvesFace_ShapeIntersector.hxx>
#include <gp_Lin.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <GProp_GProps.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Ax1.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace fw {

namespace {
thread_local bool g_flat = false;
thread_local std::vector<BendLine> g_bends;

struct FlatGuard {
    FlatGuard() { g_flat = true; g_bends.clear(); }
    ~FlatGuard() { g_flat = false; }
};

gp_Dir outwardNormal(const TopoDS_Face& f)
{
    BRepAdaptor_Surface s(f);
    if (s.GetType() != GeomAbs_Plane) throw std::runtime_error("Lasche: die Flaechen an der Kante muessen eben sein");
    gp_Dir n = s.Plane().Axis().Direction();
    if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
    return n;
}

} // namespace

double bendAllowance(double angleDeg, double radius, double thickness, double kFactor)
{
    return angleDeg * M_PI / 180.0 * (radius + kFactor * thickness);
}

std::vector<ParamSlot> FlangeFeature::params()
{
    return {{"size", "Laenge", &m_ref, &size, false},
            {"a", "Winkel", &m_angleRef, &angle, true},
            {"r", "Biegeradius", &m_radiusRef, &radius, false}};
}

TopoDS_Shape FlangeFeature::apply(const TopoDS_Shape& body) const
{
    if (angle <= 0 || angle > 180) throw std::runtime_error("Lasche: Winkel muss zwischen 0 und 180 Grad liegen");
    if (radius < 0) throw std::runtime_error("Lasche: Biegeradius darf nicht negativ sein");
    if (kFactor < 0 || kFactor > 1) throw std::runtime_error("Lasche: K-Faktor muss zwischen 0 und 1 liegen");
    const std::vector<TopoDS_Edge> picked = findEdges(body);
    TopTools_IndexedDataMapOfShapeListOfShape anc;
    TopExp::MapShapesAndAncestors(body, TopAbs_EDGE, TopAbs_FACE, anc);

    TopoDS_Shape result = body;
    for (const TopoDS_Edge& e : picked) {
        BRepAdaptor_Curve c(e);
        if (c.GetType() != GeomAbs_Line) throw std::runtime_error("Lasche: bitte eine gerade Kante waehlen");
        const gp_Dir d = c.Line().Direction();
        const int idx = anc.FindIndex(e);
        if (idx == 0) throw std::runtime_error("Lasche: Kante gehoert zu keiner Flaeche");
        std::vector<TopoDS_Face> faces;
        for (const TopoDS_Shape& f : anc(idx)) {
            const TopoDS_Face face = TopoDS::Face(f);
            if (std::none_of(faces.begin(), faces.end(), [&](const TopoDS_Face& o) { return o.IsSame(face); }))
                faces.push_back(face);
        }
        if (faces.size() != 2) throw std::runtime_error("Lasche: Kante muss genau zwei Flaechen verbinden");
        const gp_Dir n0 = outwardNormal(faces[0]), n1 = outwardNormal(faces[1]);
        if (std::abs(n0.Dot(n1)) > 1e-6) throw std::runtime_error("Lasche: die Flaechen an der Kante muessen rechtwinklig sein");
        // Dicke je Richtung: Strahl von knapp innerhalb der Kante ins Material
        const gp_Pnt p1 = c.Value(c.FirstParameter()), p2 = c.Value(c.LastParameter());
        const gp_Pnt mid = c.Value(0.5 * (c.FirstParameter() + c.LastParameter()));
        const double eps = 1e-3;
        const gp_Pnt inside = mid.Translated(gp_Vec(n0) * -eps + gp_Vec(n1) * -eps);
        IntCurvesFace_ShapeIntersector ray;
        ray.Load(body, 1e-7);
        auto depth = [&](const gp_Dir& n) {
            ray.Perform(gp_Lin(inside, n.Reversed()), 1e-9, 1e9);
            double best = 1e100;
            if (ray.IsDone())
                for (int i = 1; i <= ray.NbPnt(); ++i) best = std::min(best, ray.WParameter(i));
            return best + eps;
        };
        const double t0 = depth(n0), t1 = depth(n1);
        // F = Blechoberflaeche (geringe Dicke darunter), S = Stirnseite
        const bool fIs0 = t0 < t1;
        const gp_Dir n = fIs0 ? n0 : n1;
        const gp_Dir o = fIs0 ? n1 : n0;
        const double T = fIs0 ? t0 : t1;
        if (T > 1e50 || T < 1e-6) throw std::runtime_error("Lasche: Blechdicke nicht erkennbar");
        // Stirnflaeche nur entlang der gewaehlten Kante (Dicke x Kantenlaenge)
        const gp_Vec down = gp_Vec(n) * -T;
        BRepBuilderAPI_MakePolygon poly(p1, p2, p2.Translated(down), p1.Translated(down), true);
        const TopoDS_Face S = BRepBuilderAPI_MakeFace(poly.Wire(), true).Face();

        TopoDS_Shape add;
        if (g_flat) {
            const double ba = bendAllowance(angle, radius, T, kFactor);
            add = BRepPrimAPI_MakePrism(S, gp_Vec(o) * (ba + size)).Shape();
            g_bends.push_back({p1, p2});
            g_bends.push_back({p1.Translated(gp_Vec(o) * ba), p2.Translated(gp_Vec(o) * ba)});
        } else {
            const gp_Dir target = flip ? n.Reversed() : n;
            const gp_Pnt a = flip ? p1.Translated(gp_Vec(n) * -(T + radius)) : p1.Translated(gp_Vec(n) * radius);
            const gp_Ax1 axis(a, d);
            const double sign = d.Crossed(o).Dot(target) > 0 ? 1.0 : -1.0;
            const double ang = sign * angle * M_PI / 180.0;
            const TopoDS_Shape bend = BRepPrimAPI_MakeRevol(S, axis, ang).Shape();
            gp_Trsf rot;
            rot.SetRotation(axis, ang);
            const TopoDS_Shape s2 = BRepBuilderAPI_Transform(S, rot, true).Shape();
            const gp_Dir o2 = o.Transformed(rot);
            add = bend;
            if (size > 1e-9) {
                const TopoDS_Shape straight = BRepPrimAPI_MakePrism(s2, gp_Vec(o2) * size).Shape();
                BRepAlgoAPI_Fuse fu(bend, straight);
                if (!fu.IsDone()) throw std::runtime_error("Lasche: Biegung konnte nicht erzeugt werden");
                add = fu.Shape();
            }
        }
        BRepAlgoAPI_Fuse fuse(result, add);
        if (!fuse.IsDone()) throw std::runtime_error("Lasche konnte nicht angefuegt werden");
        result = fuse.Shape();
    }
    // In der Abwicklung erst am Ende vereinigen, sonst wuerden Kanten folgender Laschen
    // ueber die schon abgewickelten Laschen hinaus verlaengert
    if (g_flat) return result;
    ShapeUpgrade_UnifySameDomain unify(result, true, true, false);
    unify.Build();
    return unify.Shape();
}

TopoDS_Shape flatPattern(const PartDocument& doc, std::string* error, std::vector<BendLine>* bends)
{
    FlatGuard guard;
    PartDocument copy;
    std::string err;
    if (!copy.fromText(doc.toText(true), &err) || !copy.recompute()) {
        if (error) *error = err.empty() ? copy.errorMessage() : err;
        return {};
    }
    if (bends) *bends = g_bends;
    ShapeUpgrade_UnifySameDomain unify(copy.body(), true, true, false);
    unify.Build();
    return unify.Shape();
}

bool writeFlatDxf(const TopoDS_Shape& flat, const std::string& path, const std::vector<BendLine>& bends)
{
    // groesste ebene Flaeche = Blechoberseite
    TopoDS_Face best;
    double bestArea = 0;
    for (TopExp_Explorer ex(flat, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        if (BRepAdaptor_Surface(f).GetType() != GeomAbs_Plane) continue;
        GProp_GProps g;
        BRepGProp::SurfaceProperties(f, g);
        if (g.Mass() > bestArea) { bestArea = g.Mass(); best = f; }
    }
    if (best.IsNull()) return false;
    const gp_Pln pl = BRepAdaptor_Surface(best).Plane();
    const gp_Ax3 ax = pl.Position();
    auto to2d = [&](const gp_Pnt& p) {
        const gp_Vec v(ax.Location(), p);
        return std::make_pair(v.Dot(gp_Vec(ax.XDirection())), v.Dot(gp_Vec(ax.YDirection())));
    };
    std::ofstream out(path);
    if (!out) return false;
    out << "0\nSECTION\n2\nENTITIES\n";
    for (TopExp_Explorer ex(best, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        std::vector<gp_Pnt> pts;
        if (c.GetType() == GeomAbs_Line) {
            pts = {c.Value(c.FirstParameter()), c.Value(c.LastParameter())};
        } else {
            GCPnts_TangentialDeflection disc(c, 0.05, 0.02);
            for (int i = 1; i <= disc.NbPoints(); ++i) pts.push_back(disc.Value(i));
        }
        for (size_t i = 1; i < pts.size(); ++i) {
            const auto a = to2d(pts[i - 1]), b = to2d(pts[i]);
            out << "0\nLINE\n8\nABWICKLUNG\n10\n" << a.first << "\n20\n" << a.second << "\n30\n0\n11\n"
                << b.first << "\n21\n" << b.second << "\n31\n0\n";
        }
    }
    for (const BendLine& l : bends) {
        const auto a = to2d(l.a), b = to2d(l.b);
        out << "0\nLINE\n8\nBIEGELINIEN\n6\nDASHED\n10\n" << a.first << "\n20\n" << a.second << "\n30\n0\n11\n"
            << b.first << "\n21\n" << b.second << "\n31\n0\n";
    }
    out << "0\nENDSEC\n0\nEOF\n";
    return static_cast<bool>(out);
}

} // namespace fw
