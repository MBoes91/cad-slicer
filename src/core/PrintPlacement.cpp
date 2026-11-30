#include "core/PrintPlacement.h"

#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <Bnd_Box.hxx>
#include <gp_Quaternion.hxx>

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace fw {

namespace {
constexpr double kDeg = M_PI / 180.0;

gp_Quaternion toQuat(const PrintPlacement& p)
{
    gp_Quaternion q;
    q.SetEulerAngles(gp_Extrinsic_XYZ, p.rx * kDeg, p.ry * kDeg, p.rz * kDeg);
    return q;
}

double clean(double deg)
{
    // Rundungsfehler entfernen und auf (-180, 180] bringen
    double d = std::round(deg * 1e6) / 1e6;
    while (d > 180) d -= 360;
    while (d <= -180) d += 360;
    if (std::abs(d) < 1e-9) d = 0;
    return d;
}

PrintPlacement fromQuat(const PrintPlacement& base, const gp_Quaternion& q)
{
    PrintPlacement p = base;
    double a, b, c;
    q.GetEulerAngles(gp_Extrinsic_XYZ, a, b, c);
    p.rx = clean(a / kDeg);
    p.ry = clean(b / kDeg);
    p.rz = clean(c / kDeg);
    return p;
}

gp_Pnt centre(const TopoDS_Shape& s)
{
    Bnd_Box b;
    BRepBndLib::Add(s, b);
    if (b.IsVoid()) return {};
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    return {(x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2};
}
} // namespace

bool PrintPlacement::isDefault() const
{
    return rx == 0 && ry == 0 && rz == 0 && x == 0 && y == 0;
}

gp_Trsf placementRotation(const PrintPlacement& p, const TopoDS_Shape& shape)
{
    gp_Trsf t;
    if (p.rx == 0 && p.ry == 0 && p.rz == 0) return t;
    const gp_Pnt c = centre(shape);
    gp_Trsf toOrigin, rot, back;
    toOrigin.SetTranslation(gp_Vec(c, gp::Origin()));
    rot.SetRotation(toQuat(p));
    back.SetTranslation(gp_Vec(gp::Origin(), c));
    return back * rot * toOrigin;
}

TopoDS_Shape placeForPrint(const TopoDS_Shape& shape, const PrintPlacement& p)
{
    if (shape.IsNull() || (p.rx == 0 && p.ry == 0 && p.rz == 0)) return shape;
    return BRepBuilderAPI_Transform(shape, placementRotation(p, shape), true).Shape();
}

std::vector<PrintModifier> placeModifiers(const std::vector<PrintModifier>& mods, const PrintPlacement& p,
                                          const TopoDS_Shape& shape)
{
    if (p.rx == 0 && p.ry == 0 && p.rz == 0) return mods;
    const gp_Trsf t = placementRotation(p, shape);
    std::vector<PrintModifier> out;
    for (PrintModifier m : mods) {
        gp_Pnt c(m.cx, m.cy, m.cz);
        c.Transform(t);
        // Halbe Kanten des Quaders (Zylinder: umschliessender Quader) drehen und neu umschliessen
        const double hx = m.sx / 2, hy = (m.shape == PrintModifier::Shape::Cylinder ? m.sx : m.sy) / 2, hz = m.sz / 2;
        gp_Vec ax(hx, 0, 0), ay(0, hy, 0), az(0, 0, hz);
        ax.Transform(t); ay.Transform(t); az.Transform(t);
        const double ex = std::abs(ax.X()) + std::abs(ay.X()) + std::abs(az.X());
        const double ey = std::abs(ax.Y()) + std::abs(ay.Y()) + std::abs(az.Y());
        const double ez = std::abs(ax.Z()) + std::abs(ay.Z()) + std::abs(az.Z());
        const bool upright = m.shape == PrintModifier::Shape::Cylinder && std::abs(std::abs(az.Z()) - hz) < 1e-6;
        m.cx = c.X(); m.cy = c.Y(); m.cz = c.Z();
        if (!upright) m.shape = PrintModifier::Shape::Box;
        if (m.shape == PrintModifier::Shape::Box) { m.sx = 2 * ex; m.sy = 2 * ey; }
        m.sz = 2 * ez;
        out.push_back(m);
    }
    return out;
}

PrintPlacement layFlat(const PrintPlacement& p, const gp_Dir& n)
{
    const gp_Quaternion lay(gp_Vec(n), gp_Vec(0, 0, -1));
    return fromQuat(p, lay * toQuat(p));
}

PrintPlacement rotateBy(const PrintPlacement& p, int axis, double degrees)
{
    gp_Quaternion r;
    r.SetVectorAndAngle(gp_Vec(axis == 0 ? 1 : 0, axis == 1 ? 1 : 0, axis == 2 ? 1 : 0), degrees * kDeg);
    return fromQuat(p, r * toQuat(p));
}

std::string placementToText(int key, const PrintPlacement& p)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(12) << key << ";r=" << p.rx << ',' << p.ry << ',' << p.rz << ";p=" << p.x << ',' << p.y;
    return o.str();
}

bool placementFromText(const std::string& text, int& key, PrintPlacement& p)
{
    std::string t = text;
    for (char& ch : t) if (ch == ';' || ch == ',' || ch == '=') ch = ' ';
    std::istringstream in(t);
    in.imbue(std::locale::classic());
    std::string r, pp;
    PrintPlacement out;
    if (!(in >> key >> r >> out.rx >> out.ry >> out.rz >> pp >> out.x >> out.y) || r != "r" || pp != "p") return false;
    p = out;
    return true;
}

} // namespace fw
