#include "core/PrintCheck.h"

#include <BRepAdaptor_Surface.hxx>
#include <ElCLib.hxx>
#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace fw {

namespace {

struct Tri {
    gp_Pnt p[3];
    gp_Vec n; // nach aussen, Modellkoordinaten
    int face = 0;
};

// Grosse Dreiecke (ebene Flaechen) teilen, damit die Wandstaerke ueberall gemessen wird
void subdivide(const Tri& t, double maxEdge, std::vector<Tri>& out, int depth = 0)
{
    const double e = std::max({t.p[0].Distance(t.p[1]), t.p[1].Distance(t.p[2]), t.p[2].Distance(t.p[0])});
    if (e <= maxEdge || depth >= 8) {
        out.push_back(t);
        return;
    }
    auto mid = [](const gp_Pnt& a, const gp_Pnt& b) { return gp_Pnt((a.XYZ() + b.XYZ()) * 0.5); };
    const gp_Pnt m01 = mid(t.p[0], t.p[1]), m12 = mid(t.p[1], t.p[2]), m20 = mid(t.p[2], t.p[0]);
    const gp_Pnt parts[4][3] = {{t.p[0], m01, m20}, {m01, t.p[1], m12}, {m20, m12, t.p[2]}, {m01, m12, m20}};
    for (const auto& q : parts) {
        Tri s = t;
        s.p[0] = q[0], s.p[1] = q[1], s.p[2] = q[2];
        subdivide(s, maxEdge, out, depth + 1);
    }
}

// Abstand entlang eines Strahls bis zum Dreieck (Moeller-Trumbore), < 0 = kein Treffer
double rayHit(const gp_Pnt& o, const gp_Vec& d, const Tri& t)
{
    const gp_Vec e1(t.p[0], t.p[1]), e2(t.p[0], t.p[2]);
    const gp_Vec h = d.Crossed(e2);
    const double a = e1.Dot(h);
    if (std::abs(a) < 1e-14) return -1;
    const double f = 1.0 / a;
    const gp_Vec s(t.p[0], o);
    const double u = f * s.Dot(h);
    if (u < -1e-9 || u > 1 + 1e-9) return -1;
    const gp_Vec q = s.Crossed(e1);
    const double v = f * d.Dot(q);
    if (v < -1e-9 || u + v > 1 + 1e-9) return -1;
    return f * e2.Dot(q);
}

struct Grid {
    double cell = 1;
    std::unordered_map<long long, std::vector<int>> cells;
    static long long key(long long x, long long y, long long z)
    {
        return ((x & 0x1FFFFF) << 42) | ((y & 0x1FFFFF) << 21) | (z & 0x1FFFFF);
    }
    void cellRange(const gp_Pnt& lo, const gp_Pnt& hi, long long a[3], long long b[3]) const
    {
        a[0] = static_cast<long long>(std::floor(lo.X() / cell));
        a[1] = static_cast<long long>(std::floor(lo.Y() / cell));
        a[2] = static_cast<long long>(std::floor(lo.Z() / cell));
        b[0] = static_cast<long long>(std::floor(hi.X() / cell));
        b[1] = static_cast<long long>(std::floor(hi.Y() / cell));
        b[2] = static_cast<long long>(std::floor(hi.Z() / cell));
    }
    template <class F> void forCells(const gp_Pnt& lo, const gp_Pnt& hi, F f) const
    {
        long long a[3], b[3];
        cellRange(lo, hi, a, b);
        for (long long x = a[0]; x <= b[0]; ++x)
            for (long long y = a[1]; y <= b[1]; ++y)
                for (long long z = a[2]; z <= b[2]; ++z) f(key(x, y, z));
    }
};

void bounds(const gp_Pnt* p, int n, gp_Pnt& lo, gp_Pnt& hi)
{
    lo = hi = p[0];
    for (int i = 1; i < n; ++i) {
        lo.SetCoord(std::min(lo.X(), p[i].X()), std::min(lo.Y(), p[i].Y()), std::min(lo.Z(), p[i].Z()));
        hi.SetCoord(std::max(hi.X(), p[i].X()), std::max(hi.Y(), p[i].Y()), std::max(hi.Z(), p[i].Z()));
    }
}

} // namespace

PrintCheckResult checkPrintability(const TopoDS_Shape& shape, const PrintCheckOptions& opt, const gp_Trsf& lage)
{
    PrintCheckResult res;
    if (shape.IsNull()) return res;
    Bnd_Box box;
    BRepBndLib::AddOptimal(shape, box, Standard_False, Standard_False);
    if (box.IsVoid()) return res;
    const double diag = std::sqrt(box.SquareExtent());
    BRepMesh_IncrementalMesh mesher(shape, std::clamp(diag * 0.001, 0.01, 0.2), false, 0.25, true);

    // 1. Dreiecke sammeln, Loecher je Flaeche erkennen
    std::vector<Tri> raw;
    std::vector<bool> holeFace;
    int faceIdx = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More(); ex.Next(), ++faceIdx) {
        const TopoDS_Face face = TopoDS::Face(ex.Current());
        const bool reversed = face.Orientation() == TopAbs_REVERSED;
        bool smallHole = false;
        BRepAdaptor_Surface surf(face);
        if (surf.GetType() == GeomAbs_Cylinder) {
            const gp_Cylinder cyl = surf.Cylinder();
            const double d = 2 * cyl.Radius();
            const double u0 = surf.FirstUParameter(), u1 = surf.LastUParameter();
            if (d < opt.minHole && u1 - u0 > 1.5 * M_PI) {
                // Loch (nicht Bolzen): die Aussennormale zeigt zur Achse
                const double um = 0.5 * (u0 + u1), vm = 0.5 * (surf.FirstVParameter() + surf.LastVParameter());
                gp_Pnt p;
                gp_Vec du, dv;
                surf.D1(um, vm, p, du, dv);
                gp_Vec n = du.Crossed(dv);
                if (reversed) n.Reverse();
                const gp_Pnt onAxis = ElCLib::Value(ElCLib::Parameter(cyl.Axis(), p), cyl.Axis());
                if (n.Magnitude() > 1e-12 && n.Dot(gp_Vec(onAxis, p)) < 0) {
                    smallHole = true;
                    CheckHole h;
                    h.diameter = d;
                    h.center = ElCLib::Value(ElCLib::Parameter(cyl.Axis(), p), cyl.Axis());
                    h.horizontal = std::abs(cyl.Axis().Direction().Transformed(lage).Z()) < 0.3;
                    bool dup = false;
                    for (const auto& o : res.smallHoles)
                        if (std::abs(o.diameter - d) < 1e-6 && o.center.Distance(h.center) < d) dup = true;
                    if (!dup) res.smallHoles.push_back(h);
                }
            }
        }
        holeFace.push_back(smallHole);

        TopLoc_Location loc;
        Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(face, loc);
        if (tri.IsNull()) continue;
        const gp_Trsf trsf = loc.Transformation();
        for (int i = 1; i <= tri->NbTriangles(); ++i) {
            int n[3];
            tri->Triangle(i).Get(n[0], n[1], n[2]);
            if (reversed) std::swap(n[1], n[2]);
            Tri t;
            for (int k = 0; k < 3; ++k) t.p[k] = tri->Node(n[k]).Transformed(trsf);
            t.n = gp_Vec(t.p[0], t.p[1]).Crossed(gp_Vec(t.p[0], t.p[2]));
            if (t.n.Magnitude() < 1e-14) continue;
            t.n.Normalize();
            t.face = faceIdx;
            raw.push_back(t);
        }
    }

    // 2. Fein genug fuer die Wandmessung
    std::vector<Tri> tris;
    const double maxEdge = std::max(1.5, diag / 120);
    for (const auto& t : raw) subdivide(t, maxEdge, tris);

    // 3. Raster fuer die Strahltests
    Grid grid;
    grid.cell = std::max(opt.warnWall * 2, maxEdge);
    for (size_t i = 0; i < tris.size(); ++i) {
        gp_Pnt lo, hi;
        bounds(tris[i].p, 3, lo, hi);
        grid.forCells(lo, hi, [&](long long k) { grid.cells[k].push_back(static_cast<int>(i)); });
    }

    // Drucklage: tiefster Punkt = Bett
    double zmin = 1e300, zmax = -1e300;
    for (const auto& t : tris)
        for (const auto& p : t.p) {
            const double z = p.Transformed(lage).Z();
            zmin = std::min(zmin, z);
            zmax = std::max(zmax, z);
        }
    res.height = zmax - zmin;

    const double sinOver = std::sin(opt.overhangAngle * M_PI / 180.0);
    res.points.reserve(tris.size() * 3);
    res.cls.reserve(tris.size());
    res.thickness.reserve(tris.size());
    std::vector<int> stamp(tris.size(), -1);
    for (size_t i = 0; i < tris.size(); ++i) {
        const Tri& t = tris[i];
        const double area = 0.5 * gp_Vec(t.p[0], t.p[1]).Crossed(gp_Vec(t.p[0], t.p[2])).Magnitude();
        res.totalArea += area;
        const gp_Vec np = t.n.Transformed(lage);
        double zlo = 1e300;
        for (const auto& p : t.p) zlo = std::min(zlo, p.Transformed(lage).Z());
        double zhi = -1e300;
        for (const auto& p : t.p) zhi = std::max(zhi, p.Transformed(lage).Z());

        CheckClass c = CheckClass::Ok;
        const bool onBed = zhi <= zmin + opt.bedTolerance && np.Z() < -0.99;
        if (onBed) {
            c = CheckClass::Bed;
            res.bedArea += area;
        } else if (-np.Z() > sinOver) {
            c = CheckClass::Overhang;
            res.overhangArea += area;
        }

        // Wandstaerke: Strahl von der Dreiecksmitte nach innen
        const gp_Pnt ctr((t.p[0].XYZ() + t.p[1].XYZ() + t.p[2].XYZ()) / 3.0);
        const gp_Vec d = -t.n;
        const bool flat = std::abs(np.Z()) > 0.7; // Decke/Boden: Staerke in Schichten, nicht in Linien
        const double warn = flat ? opt.warnWall * 0.5 : opt.warnWall;
        const double thin = flat ? opt.minWall * 0.5 : opt.minWall;
        const gp_Pnt end = ctr.Translated(d * warn * 1.01);
        gp_Pnt lo, hi;
        const gp_Pnt seg[2] = {ctr, end};
        bounds(seg, 2, lo, hi);
        double best = -1;
        grid.forCells(lo, hi, [&](long long k) {
            auto it = grid.cells.find(k);
            if (it == grid.cells.end()) return;
            for (int j : it->second) {
                if (j == static_cast<int>(i) || stamp[static_cast<size_t>(j)] == static_cast<int>(i)) continue;
                stamp[static_cast<size_t>(j)] = static_cast<int>(i);
                const double h = rayHit(ctr, d, tris[static_cast<size_t>(j)]);
                // nur Austritt aus dem Material (Gegenflaeche zeigt in Strahlrichtung)
                if (h > 1e-4 && tris[static_cast<size_t>(j)].n.Dot(d) > 0 && (best < 0 || h < best)) best = h;
            }
        });
        float thick = -1;
        if (best > 0 && best < warn) {
            thick = static_cast<float>(best);
            if (res.minThickness < 0 || best < res.minThickness) res.minThickness = best;
            if (best < thin) {
                res.thinArea += area;
                c = CheckClass::Thin;
            } else {
                res.warnArea += area;
                if (c == CheckClass::Ok) c = CheckClass::Warn;
            }
        }
        if (static_cast<size_t>(t.face) < holeFace.size() && holeFace[static_cast<size_t>(t.face)]) c = CheckClass::SmallHole;

        for (const auto& p : t.p) res.points.push_back(p);
        res.cls.push_back(c);
        res.thickness.push_back(thick);
    }
    return res;
}

} // namespace fw
