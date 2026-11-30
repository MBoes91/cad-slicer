#include "core/RibDraft.h"

#include "core/ModifyFeatures.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepOffsetAPI_DraftAngle.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <ElCLib.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <gp_Circ.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pln.hxx>

#include <cmath>
#include <stdexcept>

namespace fw {

namespace {

double distance(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepExtrema_DistShapeShape d(a, b);
    return d.IsDone() ? d.Value() : 1e9;
}

double sizeOf(const TopoDS_Shape& s)
{
    Bnd_Box bb;
    BRepBndLib::Add(s, bb);
    if (bb.IsVoid()) return 100;
    return std::sqrt(bb.SquareExtent());
}

TopoDS_Shape translated(const TopoDS_Shape& s, const gp_Vec& v)
{
    gp_Trsf t;
    t.SetTranslation(v);
    return BRepBuilderAPI_Transform(s, t, true).Shape();
}

// Offene Linienkette in der Ebene beidseitig um t/2 aufdicken (Linien und Boegen)
TopoDS_Shape thickenInPlane(const TopoDS_Wire& w, const gp_Ax3& ax, double t)
{
    const gp_Pln pln(ax);
    const gp_Dir n = ax.Direction();
    std::vector<TopoDS_Shape> parts;
    TopTools_IndexedDataMapOfShapeListOfShape vmap;
    TopExp::MapShapesAndAncestors(w, TopAbs_VERTEX, TopAbs_EDGE, vmap);
    for (TopExp_Explorer ex(w, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        const double u0 = c.FirstParameter(), u1 = c.LastParameter();
        if (c.GetType() == GeomAbs_Line) {
            const gp_Pnt a = c.Value(u0), b = c.Value(u1);
            gp_Vec m = gp_Vec(n).Crossed(gp_Vec(a, b));
            if (m.Magnitude() < 1e-9) continue;
            m.Normalize();
            m *= t / 2;
            BRepBuilderAPI_MakePolygon poly(a.Translated(m), b.Translated(m), b.Translated(-m), a.Translated(-m), true);
            parts.push_back(BRepBuilderAPI_MakeFace(pln, poly.Wire(), true).Face());
        } else if (c.GetType() == GeomAbs_Circle) {
            const gp_Circ ci = c.Circle();
            if (ci.Radius() <= t / 2 + 1e-6) throw std::runtime_error("Bogen der Rippe ist enger als die halbe Dicke");
            gp_Circ outer = ci, inner = ci;
            outer.SetRadius(ci.Radius() + t / 2);
            inner.SetRadius(ci.Radius() - t / 2);
            const TopoDS_Edge eo = BRepBuilderAPI_MakeEdge(outer, u0, u1);
            const TopoDS_Edge ei = BRepBuilderAPI_MakeEdge(inner, u0, u1);
            const gp_Pnt o0 = ElCLib::Value(u0, outer), o1 = ElCLib::Value(u1, outer);
            const gp_Pnt i0 = ElCLib::Value(u0, inner), i1 = ElCLib::Value(u1, inner);
            BRepBuilderAPI_MakeWire mw;
            mw.Add(eo);
            mw.Add(BRepBuilderAPI_MakeEdge(o1, i1));
            mw.Add(TopoDS::Edge(ei.Reversed()));
            mw.Add(BRepBuilderAPI_MakeEdge(i0, o0));
            parts.push_back(BRepBuilderAPI_MakeFace(pln, mw.Wire(), true).Face());
        } else {
            throw std::runtime_error("Senkrechte Rippe geht mit Linien und Boegen (kein Spline)");
        }
    }
    // Innere Knickpunkte runden, damit keine Kerben entstehen
    for (int i = 1; i <= vmap.Extent(); ++i) {
        if (vmap(i).Extent() < 2) continue;
        const gp_Pnt p = BRep_Tool::Pnt(TopoDS::Vertex(vmap.FindKey(i)));
        const TopoDS_Edge ce = BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(p, n), t / 2));
        parts.push_back(BRepBuilderAPI_MakeFace(pln, BRepBuilderAPI_MakeWire(ce).Wire(), true).Face());
    }
    if (parts.empty()) throw std::runtime_error("Rippenlinie ist leer");
    TopoDS_Shape r = parts.front();
    for (size_t i = 1; i < parts.size(); ++i) r = BRepAlgoAPI_Fuse(r, parts[i]).Shape();
    ShapeUpgrade_UnifySameDomain u(r, true, true, true);
    u.Build();
    return u.Shape();
}

} // namespace

TopoDS_Shape RibFeature::tool(const TopoDS_Shape& body) const
{
    if (!sketch) throw std::runtime_error("Rippe ohne Skizze");
    if (body.IsNull()) throw std::runtime_error("Rippe braucht einen vorhandenen Koerper");
    if (thickness <= 1e-6) throw std::runtime_error("Dicke muss groesser als 0 sein");
    const TopoDS_Wire w = sketch->pathWire();
    const gp_Ax3 ax = sketch->plane();
    const gp_Vec n(ax.Direction());
    const double L = 2 * (sizeOf(body) + sizeOf(w));

    // Querschnitt F der Rippe und die Richtungen, in die er bis zum Koerper gezogen wird
    TopoDS_Shape F;
    std::vector<gp_Vec> dirs;
    if (direction == Direction::Parallel) {
        // Linie quer zur Skizze auf Dicke ziehen, dann in der Ebene senkrecht zur Sehne verlaengern
        F = BRepPrimAPI_MakePrism(translated(w, n * (-thickness / 2)), n * thickness).Shape();
        TopoDS_Vertex v0, v1;
        TopExp::Vertices(w, v0, v1);
        gp_Vec chord(BRep_Tool::Pnt(v0), BRep_Tool::Pnt(v1));
        if (chord.Magnitude() < 1e-6) throw std::runtime_error("Rippenlinie ist geschlossen - eine offene Linie zeichnen");
        gp_Vec d = n.Crossed(chord);
        d.Normalize();
        dirs = {d, -d};
    } else {
        F = thickenInPlane(w, ax, thickness);
        dirs = {n, -n};
    }

    // Bis zum Koerper: Teile des langen Prismas ausserhalb des Koerpers, die am Querschnitt
    // beginnen und den Koerper beruehren (also nicht ins Leere laufen)
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    int n2 = 0;
    for (const gp_Vec& d : dirs) {
        const TopoDS_Shape prism = BRepPrimAPI_MakePrism(F, d * L).Shape();
        const TopoDS_Shape rest = BRepAlgoAPI_Cut(prism, body).Shape();
        for (TopExp_Explorer ex(rest, TopAbs_SOLID); ex.More(); ex.Next()) {
            if (distance(ex.Current(), F) > 1e-4) continue;
            // Laeuft das Stueck bis ans Ende des Prismas, trifft es nichts
            const TopoDS_Shape farEnd = translated(F, d * L);
            if (distance(ex.Current(), farEnd) < 1e-4) continue;
            if (distance(ex.Current(), body) > 1e-4) continue;
            b.Add(comp, ex.Current());
            ++n2;
        }
    }
    if (n2 == 0) throw std::runtime_error("Rippe trifft den Koerper nicht - Linie naeher an die Waende legen oder Richtung wechseln");
    return comp;
}

TopoDS_Shape RibFeature::apply(const TopoDS_Shape& body) const
{
    ShapeUpgrade_UnifySameDomain u(BRepAlgoAPI_Fuse(body, tool(body)).Shape(), true, true, true);
    u.Build();
    return u.Shape();
}

TopoDS_Shape DraftFeature::apply(const TopoDS_Shape& body) const
{
    if (body.IsNull()) throw std::runtime_error("Flaechenverjuengung braucht einen vorhandenen Koerper");
    if (faces.empty()) throw std::runtime_error("Keine Flaechen gewaehlt");
    if (std::abs(angle) < 1e-9 || std::abs(angle) >= 89) throw std::runtime_error("Winkel muss zwischen 0 und 89 Grad liegen");
    const gp_Ax3 pl = resolvePlane(fixedPlane, body);
    gp_Dir pull = pl.Direction();
    if (flip) pull.Reverse();
    BRepOffsetAPI_DraftAngle draft(body);
    for (const gp_Pnt& p : faces) {
        const TopoDS_Shape f = faceAt(body, p, 0.05);
        if (f.IsNull()) throw std::runtime_error("Gewaehlte Flaeche nicht mehr vorhanden - bitte neu waehlen");
        draft.Add(TopoDS::Face(f), pull, angle * M_PI / 180.0, gp_Pln(pl.Location(), pl.Direction()));
        if (!draft.AddDone())
            throw std::runtime_error("Flaeche laesst sich nicht neigen (sie muss etwa parallel zur Zugrichtung stehen)");
    }
    draft.Build();
    if (!draft.IsDone()) throw std::runtime_error("Flaechenverjuengung fehlgeschlagen");
    return draft.Shape();
}

} // namespace fw
