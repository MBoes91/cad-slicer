#include "core/Fit.h"

#include "core/ModifyFeatures.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <TopoDS.hxx>
#include <gp_Ax3.hxx>
#include <gp_Cylinder.hxx>

#include <cmath>
#include <stdexcept>

namespace fw {

double FitClearances::of(FitKind k) const
{
    switch (k) {
    case FitKind::Press: return press;
    case FitKind::Slide: return slide;
    case FitKind::Loose: return loose;
    case FitKind::None:
    case FitKind::Custom: break;
    }
    return 0;
}

const char* fitName(FitKind k)
{
    switch (k) {
    case FitKind::None: return "Keine";
    case FitKind::Press: return "Presspassung (fest)";
    case FitKind::Slide: return "Gleitpassung (dreht/schiebt)";
    case FitKind::Loose: return "Lose (viel Spiel)";
    case FitKind::Custom: return "Eigenes Spiel";
    }
    return "";
}

FitClearances& fitDefaults()
{
    static FitClearances d;
    return d;
}

namespace {

// Zylindersektor ueber den Parameterbereich der Flaeche (u: Winkel, v: entlang der Achse)
TopoDS_Shape sector(const gp_Ax3& ax, double r, double u0, double u1, double v0, double v1)
{
    gp_Dir z = ax.Direction();
    gp_Pnt o = ax.Location().Translated(gp_Vec(z) * v0);
    // Linkshaendiges System: Achse umdrehen, dann zaehlt der Winkel in dieselbe Richtung
    if (!ax.Direct()) {
        o = ax.Location().Translated(gp_Vec(z) * v1);
        z.Reverse();
    }
    gp_Ax2 a(o, z, ax.XDirection());
    a.Rotate(gp_Ax1(o, z), u0);
    const double span = std::min(u1 - u0, 2 * M_PI);
    if (span >= 2 * M_PI - 1e-6) return BRepPrimAPI_MakeCylinder(a, r, v1 - v0).Shape();
    return BRepPrimAPI_MakeCylinder(a, r, v1 - v0, span).Shape();
}

} // namespace

TopoDS_Shape FitFeature::apply(const TopoDS_Shape& body) const
{
    m_info.clear();
    if (body.IsNull()) throw std::runtime_error("Passung braucht einen vorhandenen Koerper");
    if (faces.empty()) return body;
    if (clearance < 0) throw std::runtime_error("Das Spiel darf nicht negativ sein");
    const double dr = clearance / 2;

    // Erst alle Flaechen bestimmen (auf dem unveraenderten Koerper), dann schneiden
    struct Cut { gp_Ax3 ax; double r, u0, u1, v0, v1; bool hole; };
    std::vector<Cut> cuts;
    for (const gp_Pnt& p : faces) {
        const TopoDS_Shape s = faceAt(body, p);
        if (s.IsNull()) throw std::runtime_error("Eine gewaehlte Flaeche wurde nicht mehr gefunden");
        const TopoDS_Face f = TopoDS::Face(s);
        BRepAdaptor_Surface sa(f);
        if (sa.GetType() != GeomAbs_Cylinder) throw std::runtime_error("Passung geht nur an zylindrischen Flaechen");
        const gp_Cylinder cyl = sa.Cylinder();
        double u0, u1, v0, v1;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        // Bohrung oder Bolzen: zeigt die Flaechennormale zur Achse hin?
        gp_Pnt pt;
        gp_Vec du, dv;
        sa.D1(0.5 * (u0 + u1), 0.5 * (v0 + v1), pt, du, dv);
        gp_Vec n = du.Crossed(dv);
        if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
        const gp_Ax3 ax = cyl.Position();
        const gp_Vec toPt(ax.Location(), pt);
        const gp_Vec axial = gp_Vec(ax.Direction()) * toPt.Dot(gp_Vec(ax.Direction()));
        const gp_Vec radial = toPt - axial;
        const bool hole = n.Dot(radial) < 0;
        const double r = cyl.Radius();
        if (!hole && dr >= r) throw std::runtime_error("Das Spiel ist groesser als der Bolzen");
        cuts.push_back({ax, r, u0, u1, v0, v1, hole});
        m_info.push_back({hole, 2 * r, hole ? 2 * r + clearance : 2 * r - clearance});
    }
    if (dr <= 1e-9) return body;

    TopoDS_Shape out = body;
    for (const Cut& c : cuts) {
        TopoDS_Shape tool;
        if (c.hole) {
            tool = sector(c.ax, c.r + dr, c.u0, c.u1, c.v0, c.v1);
        } else {
            BRepAlgoAPI_Cut ring(sector(c.ax, c.r + 0.01, c.u0, c.u1, c.v0, c.v1), sector(c.ax, c.r - dr, c.u0, c.u1, c.v0 - 1, c.v1 + 1));
            if (!ring.IsDone()) throw std::runtime_error("Passung konnte nicht berechnet werden");
            tool = ring.Shape();
        }
        BRepAlgoAPI_Cut cut(out, tool);
        cut.SimplifyResult();
        if (!cut.IsDone()) throw std::runtime_error("Passung konnte nicht berechnet werden");
        out = cut.Shape();
    }
    return out;
}

} // namespace fw
