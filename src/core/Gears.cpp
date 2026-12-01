#include "core/Gears.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepLib.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <GProp_GProps.hxx>
#include <Geom2d_Line.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopoDS.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax3.hxx>
#include <gp_Circ.hxx>
#include <gp_Lin2d.hxx>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fw {

namespace {

constexpr double kPi = 3.14159265358979323846;
double rad(double deg) { return deg * kPi / 180.0; }
double involute(double a) { return std::tan(a) - a; }

using Pts = std::vector<std::pair<double, double>>;

TopoDS_Wire polygonWire(const Pts& pts, double z)
{
    BRepBuilderAPI_MakePolygon poly;
    for (const auto& [x, y] : pts) poly.Add(gp_Pnt(x, y, z));
    poly.Close();
    if (!poly.IsDone()) throw std::runtime_error("Kontur ist ungueltig");
    return poly.Wire();
}

TopoDS_Shape prismZ(const Pts& pts, double z0, double h)
{
    const TopoDS_Face f = BRepBuilderAPI_MakeFace(polygonWire(pts, z0), true).Face();
    return BRepPrimAPI_MakePrism(f, gp_Vec(0, 0, h)).Shape();
}

Pts rotated(const Pts& pts, double a)
{
    Pts out;
    out.reserve(pts.size());
    const double c = std::cos(a), s = std::sin(a);
    for (const auto& [x, y] : pts) out.emplace_back(c * x - s * y, s * x + c * y);
    return out;
}

TopoDS_Shape cylinderZ(double r, double z0, double z1)
{
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, z0), gp::DZ()), r, z1 - z0).Shape();
}

TopoDS_Shape fuse(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Fuse op(a, b);
    if (!op.IsDone()) throw std::runtime_error("Vereinigung fehlgeschlagen");
    return op.Shape();
}
TopoDS_Shape cut(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Cut op;
    TopTools_ListOfShape la, lb;
    la.Append(a);
    lb.Append(b);
    op.SetArguments(la);
    op.SetTools(lb);
    op.SetFuzzyValue(1e-5);
    op.Build();
    if (!op.IsDone()) throw std::runtime_error("Abziehen fehlgeschlagen");
    return op.Shape();
}
TopoDS_Shape common(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Common op(a, b);
    if (!op.IsDone()) throw std::runtime_error("Schnittmenge fehlgeschlagen");
    return op.Shape();
}

TopoDS_Shape unify(const TopoDS_Shape& s)
{
    ShapeUpgrade_UnifySameDomain u(s, true, true, false);
    u.Build();
    return u.Shape();
}

void orientSolid(TopoDS_Shape& solid)
{
    GProp_GProps g;
    BRepGProp::VolumeProperties(solid, g);
    if (g.Mass() < 0) solid.Reverse();
    BRepClass3d_SolidClassifier inf(solid);
    inf.PerformInfinitePoint(1e-6);
    if (inf.State() == TopAbs_IN) solid.Reverse();
}

// Querschnitt durch Schraegverzahnung: Drehwinkel der Stirnkontur bei Hoehe z
double twistAt(const GearParams& p, double z)
{
    if (std::abs(p.helixAngle) < 1e-6) return 0;
    const double r = p.module * p.teeth / std::cos(rad(p.helixAngle)) / 2; // Teilkreis mit Stirnmodul
    const double perMm = std::tan(rad(p.helixAngle)) / r;
    if (!p.herringbone) return z * perMm;
    const double h = p.width / 2;
    return (z <= h ? z : 2 * h - z) * perMm;
}

void validate(const GearParams& p)
{
    if (p.module <= 0.05 || p.teeth < 6 || p.teeth > 400 || p.width <= 0)
        throw std::runtime_error("Modul, Zaehnezahl (mind. 6) oder Breite ungueltig");
    if (p.pressureAngle < 10 || p.pressureAngle > 35) throw std::runtime_error("Eingriffswinkel muss zwischen 10 und 35 Grad liegen");
    if (std::abs(p.helixAngle) > 45) throw std::runtime_error("Schraegungswinkel hoechstens 45 Grad");
}

} // namespace

GearInfo gearInfo(const GearParams& p)
{
    const double mt = p.module / std::cos(rad(p.helixAngle)); // Stirnmodul
    GearInfo g;
    g.pitchDiameter = mt * p.teeth;
    g.tipDiameter = g.pitchDiameter + 2 * p.module;
    g.rootDiameter = g.pitchDiameter - 2.5 * p.module;
    const double at = std::atan(std::tan(rad(p.pressureAngle)) / std::cos(rad(p.helixAngle)));
    g.baseDiameter = g.pitchDiameter * std::cos(at);
    return g;
}

double gearCenterDistance(const GearParams& a, int teeth2)
{
    const double mt = a.module / std::cos(rad(a.helixAngle));
    return mt * (a.teeth + teeth2) / 2;
}

double matingGearRotation(int teeth2)
{
    // Gegenrad liegt auf +X: in Richtung -X (Winkel pi) muss eine Zahnluecke liegen
    return teeth2 % 2 == 0 ? kPi / teeth2 : 0.0;
}

std::vector<std::pair<double, double>> gearProfile(const GearParams& p)
{
    validate(p);
    const GearInfo gi = gearInfo(p);
    const double r = gi.pitchDiameter / 2, ra = gi.tipDiameter / 2, rf = gi.rootDiameter / 2, rb = gi.baseDiameter / 2;
    const double at = std::acos(rb / r); // Stirn-Eingriffswinkel
    const int z = p.teeth;
    const double pitchAngle = 2 * kPi / z;
    // halbe Zahndicke am Teilkreis als Winkel (Flankenspiel je Flanke halbiert)
    const double halfThick = (kPi * p.module / std::cos(rad(p.helixAngle)) / 2 - p.backlash) / (2 * r);
    auto flankAngle = [&](double rho) {
        const double rr = std::max(rho, rb);
        const double ar = std::acos(std::min(1.0, rb / rr));
        return halfThick + involute(at) - involute(ar);
    };
    // Spitzen duerfen nicht ueberlappen (sehr grosses Flankenspiel / kleine Zaehnezahl)
    double tipR = ra;
    while (flankAngle(tipR) < 0.02 * pitchAngle && tipR > r) tipR -= 0.01 * p.module;
    const double rStart = std::max(rf, 0.2 * r);
    const int nFlank = 7, nTip = 2, nRoot = 3; // genug fuer 0,01 mm Abweichung bei FDM-Modulen
    Pts out;
    for (int k = 0; k < z; ++k) {
        const double c = k * pitchAngle;
        // rechte Flanke von innen nach aussen
        for (int i = 0; i <= nFlank; ++i) {
            double rho;
            if (rStart < rb && i == 0) rho = rStart;
            else {
                const double lo = std::max(rStart, rb);
                const double t = rStart < rb ? (i - 1.0) / (nFlank - 1) : double(i) / nFlank;
                rho = lo + (tipR - lo) * t;
            }
            const double a = c - flankAngle(rho);
            out.emplace_back(rho * std::cos(a), rho * std::sin(a));
        }
        // Kopf
        const double ta = flankAngle(tipR);
        for (int i = 1; i < nTip; ++i) {
            const double a = c - ta + 2 * ta * i / nTip;
            out.emplace_back(tipR * std::cos(a), tipR * std::sin(a));
        }
        // linke Flanke von aussen nach innen
        for (int i = nFlank; i >= 0; --i) {
            double rho;
            if (rStart < rb && i == 0) rho = rStart;
            else {
                const double lo = std::max(rStart, rb);
                const double t = rStart < rb ? (i - 1.0) / (nFlank - 1) : double(i) / nFlank;
                rho = lo + (tipR - lo) * t;
            }
            const double a = c + flankAngle(rho);
            out.emplace_back(rho * std::cos(a), rho * std::sin(a));
        }
        // Fusskreis bis zum naechsten Zahn
        const double a0 = c + flankAngle(rStart), a1 = c + pitchAngle - flankAngle(rStart);
        for (int i = 1; i < nRoot; ++i) {
            const double a = a0 + (a1 - a0) * i / nRoot;
            out.emplace_back(rStart * std::cos(a), rStart * std::sin(a));
        }
    }
    return out;
}

TopoDS_Shape makeGear(const GearParams& p)
{
    const Pts prof = gearProfile(p);
    TopoDS_Shape body;
    if (std::abs(p.helixAngle) < 1e-6) {
        body = prismZ(prof, 0, p.width);
    } else {
        // Querschnitte in mehreren Hoehen, je Abschnitt geradlinig verbunden
        std::vector<double> zs;
        const int n = std::max(2, static_cast<int>(std::ceil(std::abs(twistAt(p, p.width / (p.herringbone ? 2 : 1))) / rad(3))));
        if (p.herringbone) {
            for (int i = 0; i <= n; ++i) zs.push_back(p.width / 2 * i / n);
            for (int i = 1; i <= n; ++i) zs.push_back(p.width / 2 + p.width / 2 * i / n);
        } else {
            for (int i = 0; i <= n; ++i) zs.push_back(p.width * i / n);
        }
        BRepOffsetAPI_ThruSections loft(true, true, 1e-6);
        for (double zz : zs) loft.AddWire(polygonWire(rotated(prof, twistAt(p, zz)), zz));
        loft.CheckCompatibility(false);
        loft.Build();
        if (!loft.IsDone()) throw std::runtime_error("Schraegverzahnung konnte nicht erzeugt werden");
        body = loft.Shape();
        orientSolid(body);
    }
    const GearInfo gi = gearInfo(p);
    if (p.hubDiameter > 0 && p.hubHeight > 0) {
        if (p.hubDiameter >= gi.rootDiameter) throw std::runtime_error("Nabe ist groesser als der Fusskreis");
        body = fuse(body, cylinderZ(p.hubDiameter / 2, p.width - 0.01, p.width + p.hubHeight));
    }
    if (p.bore > 0) {
        if (p.bore >= gi.rootDiameter - 2 * p.module) throw std::runtime_error("Bohrung ist zu gross fuer das Zahnrad");
        const double top = p.width + std::max(0.0, p.hubHeight) + 1;
        TopoDS_Shape hole = cylinderZ(p.bore / 2, -1, top);
        if (p.boreFlat > 0 && p.boreFlat < p.bore / 2) {
            // D-Abflachung: Kreis minus Streifen ab x = boreFlat
            const TopoDS_Shape strip = BRepPrimAPI_MakeBox(gp_Pnt(p.boreFlat, -p.bore, -2), gp_Pnt(p.bore, p.bore, top + 1)).Shape();
            hole = cut(hole, strip);
        }
        body = cut(body, hole);
    }
    // Zusammenfassen lohnt nur beim Geradstirnrad (Schraegverzahnung: lauter verschiedene Regelflaechen)
    return std::abs(p.helixAngle) < 1e-6 ? unify(body) : body;
}

TopoDS_Shape makeRack(const RackParams& p)
{
    if (p.module <= 0.05 || p.teeth < 1 || p.width <= 0 || p.height <= 0) throw std::runtime_error("Werte der Zahnstange ungueltig");
    const double m = p.module, pitch = kPi * m, ta = std::tan(rad(p.pressureAngle));
    const double ha = m, hf = 1.25 * m;
    const double sPitch = pitch / 2 - p.backlash; // Zahndicke auf der Teilgeraden
    const double tipHalf = std::max(0.05 * m, sPitch / 2 - ha * ta);
    const double rootHalf = sPitch / 2 + hf * ta;
    Pts pts;
    const double x0 = 0, xEnd = p.teeth * pitch;
    pts.emplace_back(x0, -hf - p.height);
    pts.emplace_back(xEnd, -hf - p.height);
    // von rechts nach links ueber die Zaehne (Zahnmitten bei (k+0.5)*pitch)
    pts.emplace_back(xEnd, -hf);
    for (int k = p.teeth - 1; k >= 0; --k) {
        const double c = (k + 0.5) * pitch;
        const double rRoot = std::min(c + rootHalf, (k + 1) * pitch);
        const double lRoot = std::max(c - rootHalf, k * pitch);
        if (rRoot < (k + 1) * pitch - 1e-6) pts.emplace_back(rRoot, -hf);
        pts.emplace_back(c + tipHalf, ha);
        pts.emplace_back(c - tipHalf, ha);
        if (lRoot > k * pitch + 1e-6) pts.emplace_back(lRoot, -hf);
    }
    pts.emplace_back(x0, -hf);
    // Doppelte Punkte entfernen
    Pts clean;
    for (const auto& q : pts)
        if (clean.empty() || std::hypot(q.first - clean.back().first, q.second - clean.back().second) > 1e-6) clean.push_back(q);
    return unify(prismZ(clean, 0, p.width));
}

TopoDS_Shape makeCompressionSpring(const SpringParams& p)
{
    const double axial = p.rectangular ? p.wireHeight : p.wire;
    if (p.wire <= 0 || axial <= 0 || p.coils <= 0.25 || p.length <= axial)
        throw std::runtime_error("Werte der Feder ungueltig");
    const double R = p.outerDiameter / 2 - p.wire / 2; // Mittenradius
    if (R <= p.wire * 0.6) throw std::runtime_error("Aussendurchmesser zu klein fuer diese Drahtstaerke");
    const double pitch = (p.length - axial) / p.coils;
    if (pitch <= axial * 1.02) throw std::runtime_error("Windungen liegen aufeinander: weniger Windungen oder mehr Laenge");

    // Drahtmitte von z0 bis z1; mit geschliffenen Enden laeuft der Draht etwas weiter und wird plan abgeschnitten
    double z0 = axial / 2, z1 = p.length - axial / 2;
    if (p.groundEnds) { z0 -= axial * 0.75; z1 += axial * 0.75; }
    const double turns = (z1 - z0) / pitch;
    const double dir = p.leftHand ? -1.0 : 1.0;
    Handle(Geom_CylindricalSurface) cyl = new Geom_CylindricalSurface(gp_Ax3(gp_Pnt(0, 0, 0), gp::DZ(), gp::DX()), R);
    Handle(Geom2d_Line) l2d = new Geom2d_Line(gp_Lin2d(gp_Pnt2d(0, z0), gp_Dir2d(dir * 2 * kPi, pitch)));
    const double len = turns * std::sqrt(4 * kPi * kPi + pitch * pitch);
    const int n = std::max(1, static_cast<int>(std::ceil(turns)));
    BRepBuilderAPI_MakeWire mw;
    for (int i = 0; i < n; ++i) {
        TopoDS_Edge e = BRepBuilderAPI_MakeEdge(l2d, cyl, len * i / n, len * (i + 1) / n).Edge();
        BRepLib::BuildCurves3d(e, 1e-6, GeomAbs_C2, 14, 400);
        mw.Add(e);
    }
    const TopoDS_Wire spine = mw.Wire();

    // Querschnitt in der XZ-Ebene am Startpunkt (R, 0, z0)
    TopoDS_Wire prof;
    if (p.rectangular) {
        const double hw = p.wire / 2, hh = p.wireHeight / 2;
        BRepBuilderAPI_MakePolygon poly(gp_Pnt(R - hw, 0, z0 - hh), gp_Pnt(R + hw, 0, z0 - hh),
                                        gp_Pnt(R + hw, 0, z0 + hh), gp_Pnt(R - hw, 0, z0 + hh), true);
        prof = poly.Wire();
    } else {
        const gp_Circ c(gp_Ax2(gp_Pnt(R, 0, z0), gp::DY()), p.wire / 2);
        prof = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(c).Edge()).Wire();
    }
    BRepOffsetAPI_MakePipeShell pipe(spine);
    pipe.SetMode(gp_Dir(0, 0, 1));
    pipe.Add(prof, Standard_False, Standard_False);
    pipe.Build();
    if (!pipe.IsDone() || !pipe.MakeSolid()) throw std::runtime_error("Feder konnte nicht erzeugt werden");
    TopoDS_Shape spring = pipe.Shape();
    orientSolid(spring);

    if (p.groundEnds) {
        // plan schleifen: Ueberstand unten und oben abschneiden
        const double big = p.outerDiameter;
        spring = cut(spring, BRepPrimAPI_MakeBox(gp_Pnt(-big, -big, -big), gp_Pnt(big, big, 0)).Shape());
        spring = cut(spring, BRepPrimAPI_MakeBox(gp_Pnt(-big, -big, p.length), gp_Pnt(big, big, p.length + big)).Shape());
    }
    if (p.endRings) {
        const double ri = R - p.wire / 2 + 0.02, ro = R + p.wire / 2 - 0.02; // nicht deckungsgleich mit dem Draht
        auto ring = [&](double za, double zb) { return cut(cylinderZ(ro, za, zb), cylinderZ(ri, za - 1, zb + 1)); };
        const double t = std::min(axial, p.length / 4);
        spring = fuse(spring, ring(0, t));
        spring = fuse(spring, ring(p.length - t, p.length));
    }
    return spring;
}

TopoDS_Shape makeSpiralSpring(const SpiralSpringParams& p)
{
    const double hubR = p.innerDiameter / 2 + p.hubWall; // Aussenradius Innenring
    const double rOut = p.outerDiameter / 2;
    if (p.strip <= 0 || p.turns <= 0.25 || p.height <= 0 || hubR >= rOut - p.strip)
        throw std::runtime_error("Werte der Spiralfeder ungueltig");
    const double totalAngle = p.turns * 2 * kPi;
    const double gap = (rOut - p.strip - hubR) / p.turns; // Steigung je Umdrehung
    if (gap <= p.strip * 1.05) throw std::runtime_error("Windungen beruehren sich: weniger Windungen oder duenneres Band");
    // Archimedische Spirale: Innenkante r(a) = hubR - strip/2 + gap*a/2pi (startet im Ring)
    const int steps = std::max(60, static_cast<int>(p.turns * 72));
    auto rInner = [&](double a) { return hubR - p.strip * 0.5 + gap * a / (2 * kPi); };
    Pts pts;
    for (int i = 0; i <= steps; ++i) {
        const double a = totalAngle * i / steps;
        const double r = rInner(a);
        pts.emplace_back(r * std::cos(a), r * std::sin(a));
    }
    for (int i = steps; i >= 0; --i) {
        const double a = totalAngle * i / steps;
        const double r = rInner(a) + p.strip;
        pts.emplace_back(r * std::cos(a), r * std::sin(a));
    }
    TopoDS_Shape body = prismZ(pts, 0, p.height);
    // Innenring
    body = fuse(body, cut(cylinderZ(hubR, 0, p.height), cylinderZ(p.innerDiameter / 2, -1, p.height + 1)));
    if (p.outerLoop) {
        // Oese am Ende: Ring um den Endpunkt der Spirale
        const double a = totalAngle;
        const double r = rInner(a) + p.strip / 2;
        const double eyeR = std::max(1.5, p.strip * 2);
        const gp_Pnt c(r * std::cos(a), r * std::sin(a), 0);
        const TopoDS_Shape eyeO = BRepPrimAPI_MakeCylinder(gp_Ax2(c, gp::DZ()), eyeR + p.strip, p.height).Shape();
        const TopoDS_Shape eyeI = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(c.X(), c.Y(), -1), gp::DZ()), eyeR, p.height + 2).Shape();
        body = cut(fuse(body, eyeO), eyeI);
    }
    return unify(body);
}

} // namespace fw
