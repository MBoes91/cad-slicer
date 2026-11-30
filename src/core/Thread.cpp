#include "core/Thread.h"
#include "core/ModifyFeatures.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepLib.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <cstdio>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <Bnd_Box.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <Geom2d_Line.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <ShapeFix_Shape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax3.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Lin2d.hxx>

#include <algorithm>
#include <cmath>
#include <sstream>
#include <stdexcept>

namespace fw {

const char* threadFamilyName(ThreadFamily f)
{
    switch (f) {
    case ThreadFamily::Metric: return "Metrisch (ISO)";
    case ThreadFamily::Pipe: return "Rohrgewinde (G)";
    case ThreadFamily::Trapezoid: return "Trapezgewinde (Tr)";
    case ThreadFamily::Round: return "Rundgewinde (Rd)";
    }
    return "?";
}

const std::vector<ThreadSize>& threadSizes(ThreadFamily f)
{
    static const std::vector<ThreadSize> metric = {
        {"M2", 2, 0.4}, {"M2.5", 2.5, 0.45}, {"M3", 3, 0.5}, {"M4", 4, 0.7}, {"M5", 5, 0.8}, {"M6", 6, 1.0},
        {"M8", 8, 1.25}, {"M10", 10, 1.5}, {"M12", 12, 1.75}, {"M14", 14, 2.0}, {"M16", 16, 2.0}, {"M18", 18, 2.5},
        {"M20", 20, 2.5}, {"M22", 22, 2.5}, {"M24", 24, 3.0}, {"M27", 27, 3.0}, {"M30", 30, 3.5}, {"M36", 36, 4.0},
        {"M42", 42, 4.5}, {"M48", 48, 5.0}};
    static const std::vector<ThreadSize> pipe = {
        {"G1/8", 9.728, 25.4 / 28}, {"G1/4", 13.157, 25.4 / 19}, {"G3/8", 16.662, 25.4 / 19}, {"G1/2", 20.955, 25.4 / 14},
        {"G5/8", 22.911, 25.4 / 14}, {"G3/4", 26.441, 25.4 / 14}, {"G1", 33.249, 25.4 / 11}, {"G1 1/4", 41.910, 25.4 / 11},
        {"G1 1/2", 47.803, 25.4 / 11}, {"G2", 59.614, 25.4 / 11}};
    static const std::vector<ThreadSize> trap = {
        {"Tr8x1.5", 8, 1.5}, {"Tr10x2", 10, 2}, {"Tr12x3", 12, 3}, {"Tr14x3", 14, 3}, {"Tr16x4", 16, 4},
        {"Tr18x4", 18, 4}, {"Tr20x4", 20, 4}, {"Tr22x5", 22, 5}, {"Tr24x5", 24, 5}, {"Tr26x5", 26, 5},
        {"Tr28x5", 28, 5}, {"Tr32x6", 32, 6}, {"Tr36x6", 36, 6}, {"Tr40x7", 40, 7}, {"Tr50x8", 50, 8}, {"Tr60x9", 60, 9}};
    static const std::vector<ThreadSize> round = {
        {"Rd10x1/8\"", 10, 3.175}, {"Rd12x1/10\"", 12, 2.54}, {"Rd14x1/8\"", 14, 3.175}, {"Rd16x1/8\"", 16, 3.175},
        {"Rd18x1/8\"", 18, 3.175}, {"Rd20x1/8\"", 20, 3.175}, {"Rd24x1/8\"", 24, 3.175}, {"Rd28x1/8\"", 28, 3.175},
        {"Rd32x1/8\"", 32, 3.175}, {"Rd36x1/8\"", 36, 3.175}, {"Rd40x1/6\"", 40, 4.233}, {"Rd50x1/6\"", 50, 4.233},
        {"Rd60x1/6\"", 60, 4.233}};
    switch (f) {
    case ThreadFamily::Metric: return metric;
    case ThreadFamily::Pipe: return pipe;
    case ThreadFamily::Trapezoid: return trap;
    case ThreadFamily::Round: return round;
    }
    return metric;
}

int bestThreadSize(ThreadFamily f, double diameter, bool internal)
{
    const auto& sizes = threadSizes(f);
    int best = 0;
    double bestErr = 1e9;
    for (size_t i = 0; i < sizes.size(); ++i) {
        double err = std::abs(sizes[i].d - diameter);
        if (internal) err = std::min(err, std::abs(sizes[i].d - sizes[i].pitch - diameter));
        if (err < bestErr) { bestErr = err; best = static_cast<int>(i); }
    }
    return best;
}

std::vector<ParamSlot> ThreadFeature::params()
{
    return {{"len", "Gewindelänge", &m_refs[0], &length, false},
            {"off", "Versatz", &m_refs[1], &offset, false},
            {"c", "Spiel", &m_refs[2], &clearance, false}};
}

namespace {

// Profilform eines Gewindegangs im Axialschnitt
struct Profile {
    double flank;      // Flankenwinkel zur Radialen (rad)
    double depth;      // Gewindetiefe (radial)
    double crest;      // Breite der Spitze (axial)
    bool roundCrest;
};

Profile profileFor(ThreadFamily f, double P, ThreadFeature::Mode mode)
{
    Profile pr{};
    switch (f) {
    case ThreadFamily::Metric: pr = {30.0 * M_PI / 180, 0.5413 * P, P / 8, false}; break;
    case ThreadFamily::Pipe: pr = {27.5 * M_PI / 180, 0.6403 * P, 0.12 * P, true}; break;
    case ThreadFamily::Trapezoid: pr = {15.0 * M_PI / 180, 0.5 * P, 0.366 * P, false}; break;
    case ThreadFamily::Round: pr = {15.0 * M_PI / 180, 0.5 * P, 0.25 * P, true}; break;
    }
    if (mode == ThreadFeature::Mode::Printable) {
        // 45-Grad-Flanken; Tiefe so, dass zwischen den Gaengen Platz bleibt
        pr.flank = M_PI / 4;
        pr.crest = std::max(pr.crest, 0.15 * P);
        pr.depth = std::min(pr.depth, (0.88 * P - pr.crest) / 2);
    }
    return pr;
}

// Ein Gewindegang als geschlossene Kontur in der XZ-Ebene (x = Radius), Mitte bei z = 0.
// root: Gewindegrund, base: innerer Radius (liegt im Kern), crestR: Radius der Spitze,
// offset: Spiel (+ waechst, - schrumpft), P: Steigung (Gaenge duerfen sich nicht beruehren)
TopoDS_Wire ridgeWire(const Profile& pr, double root, double base, double crestR, double offset, double P)
{
    const double t = std::tan(pr.flank), c = std::cos(pr.flank);
    const double rc = crestR + offset;
    const double hwCrest = std::max(0.02, pr.crest / 2 + offset / c - offset * t);
    const double hwRoot = std::min(hwCrest + (rc - root) * t, 0.48 * P);
    std::vector<gp_Pnt> left{gp_Pnt(base, 0, -hwRoot), gp_Pnt(root, 0, -hwRoot)};
    BRepBuilderAPI_MakeWire w;
    auto line = [&](const gp_Pnt& a, const gp_Pnt& b) { w.Add(BRepBuilderAPI_MakeEdge(a, b).Edge()); };
    const gp_Pnt b0(base, 0, -hwRoot), r0(root, 0, -hwRoot), r1(root, 0, hwRoot), b1(base, 0, hwRoot);
    line(b0, r0);
    if (!pr.roundCrest) {
        const gp_Pnt c0(rc, 0, -hwCrest), c1(rc, 0, hwCrest);
        line(r0, c0);
        line(c0, c1);
        line(c1, r1);
    } else {
        // runde Spitze: Bogen durch die Flankenpunkte etwas unterhalb der Spitze und die Spitze selbst
        const double drop = 0.35 * (rc - root);
        const double rt = rc - drop, zt = std::min(hwCrest + drop * t, hwRoot * 0.95);
        const gp_Pnt f0(rt, 0, -zt), f1(rt, 0, zt), apex(rc, 0, 0);
        line(r0, f0);
        w.Add(BRepBuilderAPI_MakeEdge(GC_MakeArcOfCircle(f0, apex, f1).Value()).Edge());
        line(f1, r1);
    }
    line(r1, b1);
    line(b1, b0);
    return w.Wire();
}

// Schraubenfoermig gezogener Gewindegang um die Z-Achse von z0 bis z1 (rechtsgaengig)
TopoDS_Shape helicalRidge(const TopoDS_Wire& profile, double base, double P, double z0, double z1)
{
    const double turns = (z1 - z0) / P;
    Handle(Geom_CylindricalSurface) cyl = new Geom_CylindricalSurface(gp_Ax3(gp_Pnt(0, 0, 0), gp::DZ(), gp::DX()), base);
    const gp_Lin2d line(gp_Pnt2d(0, z0), gp_Dir2d(2 * M_PI, P));
    Handle(Geom2d_Line) l2d = new Geom2d_Line(line);
    const double len = turns * std::sqrt(4 * M_PI * M_PI + P * P);
    // Eine Kante je Umdrehung: Flaechen, die sich mehrfach um die Achse winden,
    // bringen die Booleschen Operationen durcheinander.
    const int n = std::max(1, static_cast<int>(std::ceil(turns)));
    BRepBuilderAPI_MakeWire mw;
    for (int i = 0; i < n; ++i) {
        TopoDS_Edge e = BRepBuilderAPI_MakeEdge(l2d, cyl, len * i / n, len * (i + 1) / n).Edge();
        BRepLib::BuildCurves3d(e, 1e-6, GeomAbs_C2, 14, 400);
        mw.Add(e);
    }
    const TopoDS_Wire spine = mw.Wire();

    gp_Trsf up;
    up.SetTranslation(gp_Vec(0, 0, z0));
    const TopoDS_Wire prof = TopoDS::Wire(BRepBuilderAPI_Transform(profile, up, true).Shape());

    BRepOffsetAPI_MakePipeShell pipe(spine);
    pipe.SetMode(gp_Dir(0, 0, 1));
    pipe.Add(prof, Standard_False, Standard_False);
    pipe.Build();
    if (!pipe.IsDone()) throw std::runtime_error("Gewindegang konnte nicht erzeugt werden");
    if (!pipe.MakeSolid()) throw std::runtime_error("Gewindegang ist nicht geschlossen");
    TopoDS_Shape solid = pipe.Shape();
    // Volumen muss positiv sein (sonst ist der Koerper "von innen nach aussen")
    GProp_GProps g;
    BRepGProp::VolumeProperties(solid, g);
    if (g.Mass() < 0) solid.Reverse();
    BRepClass3d_SolidClassifier inf(solid);
    inf.PerformInfinitePoint(1e-6);
    if (inf.State() == TopAbs_IN) solid.Reverse();
    return solid;
}

// Rotationskoerper aus einer Kontur (r, z) in der XZ-Ebene
TopoDS_Shape revolveRZ(const std::vector<std::pair<double, double>>& rz)
{
    BRepBuilderAPI_MakePolygon poly;
    for (const auto& [r, z] : rz) poly.Add(gp_Pnt(r, 0, z));
    poly.Close();
    const TopoDS_Face f = BRepBuilderAPI_MakeFace(poly.Wire(), true).Face();
    return BRepPrimAPI_MakeRevol(f, gp_Ax1(gp::Origin(), gp::DZ())).Shape();
}

TopoDS_Shape cylinderZ(double r, double z0, double z1)
{
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, z0), gp::DZ()), r, z1 - z0).Shape();
}

TopoDS_Shape tubeZ(double ri, double ro, double z0, double z1)
{
    if (ri <= 1e-3) return cylinderZ(ro, z0, z1);
    return revolveRZ({{ri, z0}, {ro, z0}, {ro, z1}, {ri, z1}});
}

TopoDS_Shape fuse(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Fuse op(a, b);
    if (!op.IsDone()) throw std::runtime_error("Gewinde: Vereinigung fehlgeschlagen");
    return op.Shape();
}
TopoDS_Shape cut(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Cut op(a, b);
    if (!op.IsDone()) throw std::runtime_error("Gewinde: Abziehen fehlgeschlagen");
    return op.Shape();
}
TopoDS_Shape common(const TopoDS_Shape& a, const TopoDS_Shape& b)
{
    BRepAlgoAPI_Common op(a, b);
    if (!op.IsDone()) throw std::runtime_error("Gewinde: Schnittmenge fehlgeschlagen");
    return op.Shape();
}

bool outside(const TopoDS_Shape& body, const gp_Pnt& p)
{
    BRepClass3d_SolidClassifier cls(body, p, 1e-6);
    return cls.State() == TopAbs_OUT;
}

} // namespace

TopoDS_Shape ThreadFeature::apply(const TopoDS_Shape& body) const
{
    m_info = Info{};
    if (body.IsNull()) throw std::runtime_error("Kein Koerper vorhanden");
    if (faces.empty()) throw std::runtime_error("Bitte eine zylindrische Flaeche (Bolzen oder Bohrung) waehlen");
    const TopoDS_Shape fs = faceAt(body, faces.front(), 0.5);
    if (fs.IsNull()) throw std::runtime_error("Flaeche nicht mehr gefunden - bitte neu waehlen");
    const TopoDS_Face f = TopoDS::Face(fs);
    BRepAdaptor_Surface surf(f);
    if (surf.GetType() != GeomAbs_Cylinder) throw std::runtime_error("Die gewaehlte Flaeche ist nicht zylindrisch");
    const gp_Cylinder gc = surf.Cylinder();
    const bool internal = f.Orientation() == TopAbs_REVERSED ? gc.Direct() : !gc.Direct();
    const double rFace = gc.Radius();

    // Lokales System: Achse = Z, z vom Anfang der Flaeche
    gp_Ax3 ax(gc.Axis().Location(), gc.Axis().Direction());
    gp_Trsf toLocal;
    toLocal.SetTransformation(ax);
    Bnd_Box bb;
    BRepBndLib::AddOptimal(BRepBuilderAPI_Transform(f, toLocal, true).Shape(), bb, false, false);
    double x0, y0, zMin, x1, y1, zMax;
    bb.Get(x0, y0, zMin, x1, y1, zMax);
    const double faceLen = zMax - zMin;
    gp_Ax3 start(gc.Axis().Location().Translated(gp_Vec(gc.Axis().Direction()) * (flipStart ? zMax : zMin)),
                 flipStart ? gc.Axis().Direction().Reversed() : gc.Axis().Direction(), gc.Position().XDirection());
    gp_Trsf toWorld;
    toWorld.SetTransformation(start);
    toWorld.Invert();

    m_info.internal = internal;
    m_info.faceDiameter = 2 * rFace;
    m_info.faceLength = faceLen;

    const auto& sizes = threadSizes(family);
    int idx = -1;
    for (size_t i = 0; i < sizes.size(); ++i) if (sizes[i].name == size) idx = static_cast<int>(i);
    if (idx < 0) idx = bestThreadSize(family, 2 * rFace, internal);
    const ThreadSize ts = sizes[static_cast<size_t>(idx)];
    const double P = pitch > 0 ? pitch : ts.pitch;
    const double L = length > 0 ? std::min(length, faceLen - offset) : faceLen - offset;
    if (L <= P * 0.5) throw std::runtime_error("Gewindelaenge zu kurz (Flaeche, Laenge und Versatz pruefen)");
    if (clearance < 0 || clearance > P / 2) throw std::runtime_error("Spiel ist zu gross fuer diese Steigung");
    m_info.size = ts;
    m_info.pitch = P;
    m_info.length = L;

    const Profile pr = profileFor(family, P, mode);
    const double rMaj = ts.d / 2, rMin = rMaj - pr.depth;
    const double z0 = offset, z1 = offset + L;

    // Hinweise fuer den Druck (0,4-mm-Duese)
    std::ostringstream warn;
    if (mode != Mode::CoreOnly && P < 0.8)
        warn << "Steigung " << P << " mm ist fuer eine 0,4-mm-Duese sehr fein - besser \"Nur Kernloch\" (nachschneiden) oder Gewindeeinsatz. ";
    if (std::abs(2 * rFace - ts.d) > 0.6 && std::abs(2 * rFace - (ts.d - P)) > 0.6)
        warn << "Flaechendurchmesser " << 2 * rFace << " mm passt nicht zu " << ts.name << " (" << ts.d << " mm) - die Flaeche wird angepasst. ";
    m_info.warning = warn.str();

    // Freie Enden (fuer Fasen am Gewindeanfang)
    auto worldAt = [&](double r, double z) { return gp_Pnt(r, 0, z).Transformed(toWorld); };
    const double probeR = internal ? 0.0 : std::max(0.0, rFace - 0.2);
    const bool freeStart = outside(body, worldAt(probeR, z0 - 0.3));
    const bool freeEnd = outside(body, worldAt(probeR, z1 + 0.3));

    TopoDS_Shape result;
    gp_Trsf toW = toWorld;
    auto W = [&](const TopoDS_Shape& s) { return BRepBuilderAPI_Transform(s, toW, true).Shape(); };
    auto hand = [&](const TopoDS_Shape& s) {
        if (!leftHand) return s;
        gp_Trsf m;
        m.SetMirror(gp_Ax2(gp::Origin(), gp::DY()));
        return BRepBuilderAPI_Transform(s, m, true).Shape();
    };
    const double big = std::max(rFace, rMaj) + 2 * P + 2;

    if (mode == Mode::CoreOnly) {
        if (internal) {
            const double rDrill = (ts.d - P) / 2 + clearance / 2;
            m_info.minor = 2 * rDrill;
            m_info.major = 2 * rDrill;
            result = fuse(body, W(cylinderZ(rFace + 0.01, z0, z1)));
            result = cut(result, W(cylinderZ(rDrill, z0 - (freeStart ? 0.5 : 0), z1 + (freeEnd ? 0.5 : 0))));
        } else {
            const double r = rMaj - 0.05;
            m_info.minor = m_info.major = 2 * r;
            result = cut(body, W(tubeZ(std::max(0.0, std::min(r, rFace) - 0.5), big, z0, z1)));
            result = fuse(result, W(tubeZ(std::max(0.0, std::min(r, rFace) - 0.6), r, z0, z1)));
        }
        return result;
    }

    const double c = clearance;
    if (!internal) {
        // Bolzen: Flaeche bis auf den Kern abtragen, Kern + Gewindegang einsetzen
        const double rCore = rMin;
        const double crest = rMaj - c;
        m_info.minor = 2 * rCore;
        m_info.major = 2 * crest;
        const TopoDS_Wire prof = ridgeWire(pr, rCore - 0.05, rCore - 0.3, rMaj, -c, P);
        TopoDS_Shape ridge = hand(helicalRidge(prof, rCore - 0.3, P, z0 - 2 * P, z1 + 2 * P));
        // Laenge begrenzen, an freien Enden 45-Grad-Fase bis auf den Kern
        std::vector<std::pair<double, double>> trim{{0, z0}};
        if (freeStart) { trim.push_back({rCore - 0.1, z0}); trim.push_back({big, z0 + (big - rCore + 0.1)}); }
        else trim.push_back({big, z0});
        if (freeEnd) { trim.push_back({big, z1 - (big - rCore + 0.1)}); trim.push_back({rCore - 0.1, z1}); }
        else trim.push_back({big, z1});
        trim.push_back({0, z1});
        TopoDS_Shape rod = fuse(tubeZ(std::max(0.0, rCore - 0.6), rCore, z0, z1), ridge);
        rod = common(rod, revolveRZ(trim));
        result = cut(body, W(tubeZ(std::max(0.0, rCore - 0.5), std::max(rFace, rCore), z0, z1)));
        result = fuse(result, W(rod));
    } else {
        // Bohrung: auf Kerndurchmesser fuellen, Gewindegang (als Werkzeug) herausschneiden
        const double rCore = rMin + c;
        m_info.minor = 2 * rCore;
        m_info.major = 2 * (rMaj + c);
        const TopoDS_Wire prof = ridgeWire(pr, rCore - 0.05, rCore - 0.3, rMaj, c, P);
        TopoDS_Shape ridge = hand(helicalRidge(prof, rCore - 0.3, P, z0 - 2 * P, z1 + 2 * P));
        const double e0 = freeStart ? 0.6 : 0.0, e1 = freeEnd ? 0.6 : 0.0;
        TopoDS_Shape tool = fuse(cylinderZ(rCore, z0 - e0, z1 + e1), ridge);
        tool = common(tool, cylinderZ(big, z0 - e0, z1 + e1));
        // Einfuehrfase an offenen Enden
        const double cr = rMaj + c + 0.3;
        if (freeStart) tool = fuse(tool, revolveRZ({{0, z0 - 1}, {cr, z0 - 1}, {cr, z0}, {rCore, z0 + (cr - rCore)}, {0, z0 + (cr - rCore)}}));
        if (freeEnd) tool = fuse(tool, revolveRZ({{0, z1 - (cr - rCore)}, {rCore, z1 - (cr - rCore)}, {cr, z1}, {cr, z1 + 1}, {0, z1 + 1}}));
        result = fuse(body, W(cylinderZ(std::max(rFace, rCore + 0.01), z0, z1)));
        result = cut(result, W(tool));
    }
    ShapeFix_Shape fix(result);
    fix.Perform();
    m_info.valid = true;
    return fix.Shape();
}

} // namespace fw
