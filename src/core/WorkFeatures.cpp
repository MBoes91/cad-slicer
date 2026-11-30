#include "core/WorkFeatures.h"

#include "core/ModifyFeatures.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepTools.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Pln.hxx>

#include <cmath>
#include <stdexcept>

namespace fw {

namespace {

TopoDS_Edge edgeAt(const TopoDS_Shape& body, const gp_Pnt& p, double tol)
{
    const TopoDS_Shape v = BRepBuilderAPI_MakeVertex(p).Shape();
    TopoDS_Edge best;
    double bestDist = tol;
    for (TopExp_Explorer ex(body, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepExtrema_DistShapeShape d(v, ex.Current());
        if (d.IsDone() && d.Value() < bestDist) { bestDist = d.Value(); best = TopoDS::Edge(ex.Current()); }
    }
    return best;
}

TopoDS_Face faceOf(const TopoDS_Shape& body, const gp_Pnt& p)
{
    if (body.IsNull()) throw std::runtime_error("Kein Koerper fuer den Bezug vorhanden");
    const TopoDS_Shape f = faceAt(body, p, 0.5);
    if (f.IsNull()) throw std::runtime_error("Bezugsflaeche nicht mehr gefunden - bitte neu waehlen");
    return TopoDS::Face(f);
}

// Schnittlinie zweier Ebenen (Punkt nahe 'near')
bool intersect(const gp_Ax3& a, const gp_Ax3& b, const gp_Pnt& near, gp_Ax1& out)
{
    const gp_Vec n1(a.Direction()), n2(b.Direction());
    const gp_Vec dir = n1.Crossed(n2);
    if (dir.Magnitude() < 1e-7) return false;
    const double d1 = n1.Dot(gp_Vec(a.Location().XYZ())), d2 = n2.Dot(gp_Vec(b.Location().XYZ()));
    const double c = n1.Dot(n2);
    const gp_Vec pv = (n1 * (d1 - d2 * c) + n2 * (d2 - d1 * c)) / (1 - c * c);
    const gp_Dir u(dir);
    gp_Pnt p(pv.XYZ());
    p.Translate(gp_Vec(u) * gp_Vec(p, near).Dot(gp_Vec(u)));
    out = gp_Ax1(p, u);
    return true;
}

// Ebene mit umgekehrter Normale, weiterhin rechtshaendig (Y kehrt sich mit um)
gp_Ax3 flipped(const gp_Ax3& a)
{
    return gp_Ax3(a.Location(), a.Direction().Reversed(), a.XDirection());
}

} // namespace

gp_Ax3 originPlane(int i)
{
    switch (i) {
    case 1: return gp_Ax3(gp::Origin(), -gp::DY(), gp::DX());   // wie Skizze auf XZ
    case 2: return gp_Ax3(gp::Origin(), gp::DX(), gp::DY());
    default: return gp_Ax3(gp::Origin(), gp::DZ(), gp::DX());
    }
}

gp_Ax1 originAxis(int i)
{
    return gp_Ax1(gp::Origin(), i == 0 ? gp::DX() : i == 1 ? gp::DY() : gp::DZ());
}

const char* originPlaneName(int i) { return i == 1 ? "XZ-Ebene" : i == 2 ? "YZ-Ebene" : "XY-Ebene"; }
const char* originAxisName(int i) { return i == 0 ? "X-Achse" : i == 1 ? "Y-Achse" : "Z-Achse"; }

gp_Ax3 resolvePlane(const GeomRef& r, const TopoDS_Shape& body)
{
    switch (r.kind) {
    case GeomRef::Kind::Origin:
        return originPlane(r.origin);
    case GeomRef::Kind::Work: {
        auto wp = std::dynamic_pointer_cast<WorkPlaneFeature>(r.work);
        if (!wp) throw std::runtime_error("Bezug ist keine Arbeitsebene");
        if (!wp->isValid()) wp->update(body);
        return wp->frame();
    }
    case GeomRef::Kind::Face: {
        const TopoDS_Face f = faceOf(body, r.point);
        BRepAdaptor_Surface s(f, false);
        if (s.GetType() != GeomAbs_Plane) throw std::runtime_error("Bezugsflaeche ist nicht eben");
        const gp_Pln pl = s.Plane();
        gp_Dir n = pl.Axis().Direction();
        if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
        const gp_Pnt loc = r.point.Translated(gp_Vec(n) * -gp_Vec(pl.Location(), r.point).Dot(gp_Vec(n)));
        // Skizzen-X waagerecht wie bei Skizzen auf Flaechen, damit "oben" oben bleibt
        const gp_Dir x = std::abs(n.Z()) < 0.99 ? gp_Dir(gp::DZ().Crossed(n)) : gp::DX();
        return gp_Ax3(loc, n, x);
    }
    case GeomRef::Kind::Edge:
        break;
    }
    throw std::runtime_error("Eine Kante ist kein Ebenenbezug");
}

namespace {

gp_Ax1 resolveAxisLen(const GeomRef& r, const TopoDS_Shape& body, double& len)
{
    len = 0;
    switch (r.kind) {
    case GeomRef::Kind::Origin:
        return originAxis(r.origin);
    case GeomRef::Kind::Work: {
        if (auto wa = std::dynamic_pointer_cast<WorkAxisFeature>(r.work)) {
            if (!wa->isValid()) wa->update(body);
            len = wa->displayLength();
            return wa->axis();
        }
        throw std::runtime_error("Bezug ist keine Arbeitsachse");
    }
    case GeomRef::Kind::Face: {
        const TopoDS_Face f = faceOf(body, r.point);
        BRepAdaptor_Surface s(f, false);
        double u0, u1, v0, v1;
        BRepTools::UVBounds(f, u0, u1, v0, v1);
        if (s.GetType() == GeomAbs_Cylinder || s.GetType() == GeomAbs_Cone) {
            const gp_Ax1 a = s.GetType() == GeomAbs_Cylinder ? s.Cylinder().Axis() : s.Cone().Axis();
            if (s.GetType() == GeomAbs_Cylinder) {
                len = v1 - v0;
                return gp_Ax1(a.Location().Translated(gp_Vec(a.Direction()) * (v0 + v1) / 2), a.Direction());
            }
            return a;
        }
        if (s.GetType() == GeomAbs_Plane) {   // senkrecht zur Flaeche durch den Punkt
            gp_Dir n = s.Plane().Axis().Direction();
            if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
            return gp_Ax1(r.point, n);
        }
        throw std::runtime_error("Flaeche hat keine Achse (Zylinder, Kegel oder Ebene waehlen)");
    }
    case GeomRef::Kind::Edge: {
        if (body.IsNull()) throw std::runtime_error("Kein Koerper fuer den Bezug vorhanden");
        const TopoDS_Edge e = edgeAt(body, r.point, 0.5);
        if (e.IsNull()) throw std::runtime_error("Bezugskante nicht mehr gefunden - bitte neu waehlen");
        BRepAdaptor_Curve c(e);
        if (c.GetType() == GeomAbs_Line) {
            const double t0 = c.FirstParameter(), t1 = c.LastParameter();
            len = std::abs(t1 - t0);
            return gp_Ax1(c.Value((t0 + t1) / 2), c.Line().Direction());
        }
        if (c.GetType() == GeomAbs_Circle) return c.Circle().Axis();
        throw std::runtime_error("Kante ist weder gerade noch kreisfoermig");
    }
    }
    return originAxis(2);
}

} // namespace

gp_Ax1 resolveAxis(const GeomRef& r, const TopoDS_Shape& body)
{
    double len;
    return resolveAxisLen(r, body, len);
}

// --- Arbeitsebene ------------------------------------------------------------

std::vector<ParamSlot> WorkPlaneFeature::params()
{
    if (kind == Kind::Offset) return {{"d", "Abstand", &m_refs[0], &distance, false}};
    if (kind == Kind::Angle) return {{"a", "Winkel", &m_refs[1], &angle, true}};
    return {};
}

bool WorkPlaneFeature::uses(const Feature* o) const
{
    auto is = [&](const GeomRef& r) { return r.kind == GeomRef::Kind::Work && r.work.get() == o; };
    if (is(plane)) return true;
    if (kind == Kind::Midplane && is(plane2)) return true;
    return kind == Kind::Angle && is(axis);
}

void WorkPlaneFeature::update(const TopoDS_Shape& body) const
{
    m_valid = false;
    gp_Ax3 f = resolvePlane(plane, body);
    if (kind == Kind::Offset) {
        f.Translate(gp_Vec(f.Direction()) * distance);
    } else if (kind == Kind::Angle) {
        const gp_Ax1 a = resolveAxis(axis, body);
        if (std::abs(gp_Vec(a.Direction()).Dot(gp_Vec(f.Direction()))) > 1e-6)
            throw std::runtime_error("Drehachse muss in der Bezugsebene liegen oder parallel dazu sein");
        // Ebene so verschieben, dass sie die Achse enthaelt, dann drehen
        f.Translate(gp_Vec(f.Direction()) * gp_Vec(f.Location(), a.Location()).Dot(gp_Vec(f.Direction())));
        f.Rotate(a, angle * M_PI / 180.0);
    } else {
        const gp_Ax3 b = resolvePlane(plane2, body);
        gp_Ax1 line;
        if (!intersect(f, b, f.Location(), line)) {
            const double d = gp_Vec(f.Location(), b.Location()).Dot(gp_Vec(f.Direction()));
            f.Translate(gp_Vec(f.Direction()) * (d / 2));
        } else {
            gp_Vec n = gp_Vec(f.Direction()) - gp_Vec(b.Direction());
            if (n.Magnitude() < 1e-7) n = gp_Vec(f.Direction()) + gp_Vec(b.Direction());
            f = gp_Ax3(line.Location(), gp_Dir(n), line.Direction());
        }
    }
    if (flip) f = flipped(f);
    m_frame = f;
    m_valid = true;
}

TopoDS_Shape WorkPlaneFeature::apply(const TopoDS_Shape& body) const
{
    update(body);
    return body;
}

// --- Arbeitsachse ------------------------------------------------------------

bool WorkAxisFeature::uses(const Feature* o) const
{
    auto is = [&](const GeomRef& r) { return r.kind == GeomRef::Kind::Work && r.work.get() == o; };
    return is(ref) || (kind == Kind::TwoPlanes && is(plane2));
}

void WorkAxisFeature::update(const TopoDS_Shape& body) const
{
    m_valid = false;
    m_length = 0;
    gp_Ax1 a;
    if (kind == Kind::Reference) {
        a = resolveAxisLen(ref, body, m_length);
    } else {
        const gp_Ax3 p1 = resolvePlane(ref, body), p2 = resolvePlane(plane2, body);
        if (!intersect(p1, p2, p1.Location(), a)) throw std::runtime_error("Die Ebenen sind parallel und schneiden sich nicht");
    }
    if (flip) a.Reverse();
    m_axis = a;
    m_valid = true;
}

TopoDS_Shape WorkAxisFeature::apply(const TopoDS_Shape& body) const
{
    update(body);
    return body;
}

} // namespace fw
