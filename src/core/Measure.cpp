#include "core/Measure.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>
#include <gp_Lin.hxx>

#include <cmath>
#include <cstdio>

namespace fw {

std::string formatNumber(double v, int decimals)
{
    if (std::abs(v) < 0.5 * std::pow(10.0, -decimals)) v = 0;
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    std::string s = buf;
    for (char& c : s) if (c == '.') c = ',';
    return s;
}

namespace {

std::string mm(double v) { return formatNumber(v, 3) + " mm"; }
std::string deg(double v) { return formatNumber(v, 2) + " °"; }

std::string pointText(const gp_Pnt& p)
{
    return "X " + formatNumber(p.X(), 3) + " · Y " + formatNumber(p.Y(), 3) + " · Z " + formatNumber(p.Z(), 3);
}

// Richtung einer Ebene bzw. Geraden (fuer Winkel); false = keine feste Richtung
bool directionOf(const TopoDS_Shape& s, gp_Dir& d, bool& isPlane)
{
    if (s.ShapeType() == TopAbs_FACE) {
        BRepAdaptor_Surface a(TopoDS::Face(s));
        if (a.GetType() != GeomAbs_Plane) return false;
        d = a.Plane().Axis().Direction();
        if (s.Orientation() == TopAbs_REVERSED) d.Reverse();
        isPlane = true;
        return true;
    }
    if (s.ShapeType() == TopAbs_EDGE) {
        BRepAdaptor_Curve c(TopoDS::Edge(s));
        if (c.GetType() != GeomAbs_Line) return false;
        d = c.Line().Direction();
        isPlane = false;
        return true;
    }
    return false;
}

bool circleOf(const TopoDS_Shape& s, gp_Ax1& axis, double& r)
{
    if (s.ShapeType() == TopAbs_EDGE) {
        BRepAdaptor_Curve c(TopoDS::Edge(s));
        if (c.GetType() != GeomAbs_Circle) return false;
        axis = c.Circle().Axis();
        r = c.Circle().Radius();
        return true;
    }
    if (s.ShapeType() == TopAbs_FACE) {
        BRepAdaptor_Surface a(TopoDS::Face(s));
        if (a.GetType() != GeomAbs_Cylinder) return false;
        axis = a.Cylinder().Axis();
        r = a.Cylinder().Radius();
        return true;
    }
    return false;
}

} // namespace

std::string shapeLabel(const TopoDS_Shape& s)
{
    if (s.IsNull()) return "-";
    switch (s.ShapeType()) {
    case TopAbs_VERTEX: return "Punkt";
    case TopAbs_EDGE: {
        BRepAdaptor_Curve c(TopoDS::Edge(s));
        if (c.GetType() == GeomAbs_Line) return "Kante (gerade)";
        if (c.GetType() == GeomAbs_Circle) return "Kante (Kreis)";
        return "Kante";
    }
    case TopAbs_FACE: {
        BRepAdaptor_Surface a(TopoDS::Face(s));
        if (a.GetType() == GeomAbs_Plane) return "Fläche (eben)";
        if (a.GetType() == GeomAbs_Cylinder) return "Fläche (Zylinder)";
        if (a.GetType() == GeomAbs_Cone) return "Fläche (Kegel)";
        if (a.GetType() == GeomAbs_Sphere) return "Fläche (Kugel)";
        return "Fläche";
    }
    default: return "Körper";
    }
}

MeasureLines measureOne(const TopoDS_Shape& s)
{
    MeasureLines out;
    if (s.IsNull()) return out;
    if (s.ShapeType() == TopAbs_VERTEX) {
        out.push_back({"Lage", pointText(BRep_Tool::Pnt(TopoDS::Vertex(s)))});
    } else if (s.ShapeType() == TopAbs_EDGE) {
        BRepAdaptor_Curve c(TopoDS::Edge(s));
        out.push_back({"Länge", mm(GCPnts_AbscissaPoint::Length(c))});
        if (c.GetType() == GeomAbs_Circle) {
            out.push_back({"Durchmesser", mm(2 * c.Circle().Radius())});
            out.push_back({"Radius", mm(c.Circle().Radius())});
            out.push_back({"Mitte", pointText(c.Circle().Location())});
        }
    } else if (s.ShapeType() == TopAbs_FACE) {
        GProp_GProps g;
        BRepGProp::SurfaceProperties(s, g);
        out.push_back({"Flächeninhalt", formatNumber(g.Mass(), 3) + " mm²"});
        BRepAdaptor_Surface a(TopoDS::Face(s));
        double perimeter = 0;
        GProp_GProps lg;
        BRepGProp::LinearProperties(s, lg);
        perimeter = lg.Mass();
        out.push_back({"Umfang", mm(perimeter)});
        if (a.GetType() == GeomAbs_Cylinder) {
            out.push_back({"Durchmesser", mm(2 * a.Cylinder().Radius())});
        } else if (a.GetType() == GeomAbs_Sphere) {
            out.push_back({"Durchmesser", mm(2 * a.Sphere().Radius())});
        }
    } else {
        GProp_GProps g;
        BRepGProp::VolumeProperties(s, g);
        out.push_back({"Volumen", formatNumber(g.Mass(), 1) + " mm³"});
    }
    return out;
}

MeasureLines measureTwo(const TopoDS_Shape& a, const TopoDS_Shape& b, gp_Pnt* p1, gp_Pnt* p2)
{
    MeasureLines out;
    if (a.IsNull() || b.IsNull()) return out;
    BRepExtrema_DistShapeShape d(a, b);
    if (d.IsDone() && d.NbSolution() > 0) {
        const gp_Pnt q1 = d.PointOnShape1(1), q2 = d.PointOnShape2(1);
        if (p1) *p1 = q1;
        if (p2) *p2 = q2;
        out.push_back({"Abstand", mm(d.Value())});
        out.push_back({"dX · dY · dZ", formatNumber(std::abs(q2.X() - q1.X()), 3) + " · " + formatNumber(std::abs(q2.Y() - q1.Y()), 3)
                                           + " · " + formatNumber(std::abs(q2.Z() - q1.Z()), 3) + " mm"});
    }
    gp_Dir da, db;
    bool pa = false, pb = false;
    if (directionOf(a, da, pa) && directionOf(b, db, pb)) {
        double ang = da.Angle(db) * 180.0 / M_PI;
        if (pa == pb) {
            // Zwei Ebenen bzw. zwei Geraden: Winkel zwischen 0 und 90 Grad wie bei Inventor
            if (ang > 90) ang = 180 - ang;
        } else {
            // Gerade gegen Ebene: Winkel zur Ebene
            ang = std::abs(90 - ang);
        }
        out.push_back({"Winkel", deg(ang)});
    }
    gp_Ax1 ca, cb;
    double ra, rb;
    if (circleOf(a, ca, ra) && circleOf(b, cb, rb)) {
        const double centre = ca.Direction().IsParallel(cb.Direction(), 1e-6)
                                  ? gp_Lin(ca).Distance(cb.Location())
                                  : ca.Location().Distance(cb.Location());
        out.push_back({"Mittenabstand", mm(centre)});
    }
    return out;
}

const std::vector<Material>& materials()
{
    static const std::vector<Material> list = {
        {"PLA", 1.24}, {"PETG", 1.27}, {"ABS", 1.04}, {"ASA", 1.07}, {"TPU", 1.21},
        {"PA (Nylon)", 1.14}, {"PC", 1.20}, {"PLA-CF", 1.29}, {"Holz-PLA", 1.15},
    };
    return list;
}

double materialDensity(const std::string& name, double fallback)
{
    for (const auto& m : materials()) if (m.name == name) return m.density;
    return fallback;
}

MassProperties massProperties(const TopoDS_Shape& body, double density)
{
    MassProperties mp;
    if (body.IsNull()) return mp;
    GProp_GProps vol, surf;
    BRepGProp::VolumeProperties(body, vol);
    BRepGProp::SurfaceProperties(body, surf);
    mp.volume = vol.Mass();
    mp.area = surf.Mass();
    mp.center = vol.CentreOfMass();
    mp.mass = mp.volume / 1000.0 * density;
    Bnd_Box bb;
    BRepBndLib::Add(body, bb, false);
    if (!bb.IsVoid()) {
        double x0, y0, z0, x1, y1, z1;
        bb.Get(x0, y0, z0, x1, y1, z1);
        mp.size[0] = x1 - x0; mp.size[1] = y1 - y0; mp.size[2] = z1 - z0;
    }
    const double section = M_PI * 0.875 * 0.875;   // mm² bei 1,75 mm
    mp.filamentLength = mp.volume / section / 1000.0;
    return mp;
}

} // namespace fw
