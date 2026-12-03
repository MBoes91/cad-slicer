#include "core/Fem.h"

#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>

namespace fw {

const std::vector<FemMaterial>& femMaterials()
{
    // Richtwerte fuer gedruckte Teile in Schichtrichtung (quer dazu etwa die Haelfte)
    static const std::vector<FemMaterial> m = {
        {"PLA", 3500, 0.36, 50, 1.24},
        {"PETG", 2100, 0.38, 45, 1.27},
        {"ABS", 2200, 0.35, 38, 1.04},
        {"ASA", 2000, 0.35, 40, 1.07},
        {"PA (Nylon)", 1600, 0.39, 45, 1.14},
        {"PC", 2300, 0.37, 60, 1.20},
        {"TPU 95A", 26, 0.45, 25, 1.21},
        {"Aluminium (AlMg3)", 70000, 0.33, 120, 2.66},
        {"Stahl (S235)", 210000, 0.30, 235, 7.85},
    };
    return m;
}

namespace {

// --- Element ------------------------------------------------------------------------

// Knoten a des Wuerfels: Bits (x, y, z), natuerliche Koordinaten -1/+1
inline double sgn(int a, int bit) { return ((a >> bit) & 1) ? 1.0 : -1.0; }

void elasticity(double nu, double D[6][6])
{
    const double lam = nu / ((1 + nu) * (1 - 2 * nu)), mu = 1.0 / (2 * (1 + nu));
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) D[i][j] = 0;
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) D[i][j] = lam;
        D[i][i] = lam + 2 * mu;
        D[i + 3][i + 3] = mu;
    }
}

// Ableitungen nach x, y, z (Einheitswuerfel, x = (xi + 1) / 2) der 8 Formfunktionen
void shapeDerivs(double xi, double eta, double zeta, double dN[8][3])
{
    for (int a = 0; a < 8; ++a) {
        const double sx = sgn(a, 0), sy = sgn(a, 1), sz = sgn(a, 2);
        // dN/dxi * dxi/dx (= 2)
        dN[a][0] = 2 * 0.125 * sx * (1 + sy * eta) * (1 + sz * zeta);
        dN[a][1] = 2 * 0.125 * sy * (1 + sx * xi) * (1 + sz * zeta);
        dN[a][2] = 2 * 0.125 * sz * (1 + sx * xi) * (1 + sy * eta);
    }
}

// B-Matrix (6 x n) aus Ableitungen einer Ansatzfunktion je "Knoten"
void addB(double B[6][33], int col, const double d[3])
{
    B[0][col] = d[0];
    B[1][col + 1] = d[1];
    B[2][col + 2] = d[2];
    B[3][col] = d[1];
    B[3][col + 1] = d[0];
    B[4][col + 1] = d[2];
    B[4][col + 2] = d[1];
    B[5][col] = d[2];
    B[5][col + 2] = d[0];
}

bool invert(std::vector<double>& a, int n)
{
    std::vector<double> inv(n * n, 0.0);
    for (int i = 0; i < n; ++i) inv[i * n + i] = 1;
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int r = c + 1; r < n; ++r)
            if (std::abs(a[r * n + c]) > std::abs(a[p * n + c])) p = r;
        if (std::abs(a[p * n + c]) < 1e-14) return false;
        for (int k = 0; k < n; ++k) {
            std::swap(a[c * n + k], a[p * n + k]);
            std::swap(inv[c * n + k], inv[p * n + k]);
        }
        const double d = a[c * n + c];
        for (int k = 0; k < n; ++k) {
            a[c * n + k] /= d;
            inv[c * n + k] /= d;
        }
        for (int r = 0; r < n; ++r) {
            if (r == c) continue;
            const double f = a[r * n + c];
            if (f == 0) continue;
            for (int k = 0; k < n; ++k) {
                a[r * n + k] -= f * a[c * n + k];
                inv[r * n + k] -= f * inv[c * n + k];
            }
        }
    }
    a = inv;
    return true;
}

} // namespace

namespace {
// Kondensierte Steifigkeit (24x24) und Rueckrechnung der inneren Moden alpha = R u (9x24)
std::vector<double> unitStiffness(double nu, std::vector<double>* recover)
{
    // Hexaeder mit inkompatiblen Moden (Wilson/Taylor): 24 Knoten- und 9 innere Freiheitsgrade,
    // die inneren werden statisch kondensiert. Das verhindert das zu steife Verhalten
    // ("Schubversteifung") des einfachen 8-Knoten-Elements bei Biegung.
    double D[6][6];
    elasticity(nu, D);
    const int n = 33;
    std::vector<double> K(n * n, 0.0);
    const double g = 1.0 / std::sqrt(3.0);
    for (int q = 0; q < 8; ++q) {
        const double xi = sgn(q, 0) * g, eta = sgn(q, 1) * g, zeta = sgn(q, 2) * g;
        double dN[8][3];
        shapeDerivs(xi, eta, zeta, dN);
        double B[6][33] = {};
        for (int a = 0; a < 8; ++a) addB(B, 3 * a, dN[a]);
        // Inkompatible Moden P1 = 1 - xi^2, P2 = 1 - eta^2, P3 = 1 - zeta^2 (Ableitung nach x: * 2)
        const double dP[3][3] = {{-2 * xi * 2, 0, 0}, {0, -2 * eta * 2, 0}, {0, 0, -2 * zeta * 2}};
        for (int m = 0; m < 3; ++m) addB(B, 24 + 3 * m, dP[m]);
        const double w = 0.125; // Gewicht 1 * Jacobi-Determinante (1/2)^3
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                double s = 0;
                for (int r = 0; r < 6; ++r) {
                    if (B[r][i] == 0) continue;
                    double t = 0;
                    for (int c = 0; c < 6; ++c) t += D[r][c] * B[c][j];
                    s += B[r][i] * t;
                }
                K[i * n + j] += w * s;
            }
    }
    // Kondensation: Kcc - Kci Kii^-1 Kic
    std::vector<double> Kii(81);
    for (int i = 0; i < 9; ++i)
        for (int j = 0; j < 9; ++j) Kii[i * 9 + j] = K[(24 + i) * n + 24 + j];
    std::vector<double> out(24 * 24);
    if (!invert(Kii, 9)) {
        for (int i = 0; i < 24; ++i)
            for (int j = 0; j < 24; ++j) out[i * 24 + j] = K[i * n + j];
        if (recover) recover->assign(9 * 24, 0.0);
        return out;
    }
    if (recover) {
        recover->assign(9 * 24, 0.0);
        for (int a = 0; a < 9; ++a)
            for (int j = 0; j < 24; ++j) {
                double t = 0;
                for (int b = 0; b < 9; ++b) t += Kii[a * 9 + b] * K[(24 + b) * n + j];
                (*recover)[a * 24 + j] = -t;
            }
    }
    for (int i = 0; i < 24; ++i)
        for (int j = 0; j < 24; ++j) {
            double s = K[i * n + j];
            for (int a = 0; a < 9; ++a) {
                double t = 0;
                for (int b = 0; b < 9; ++b) t += Kii[a * 9 + b] * K[(24 + b) * n + j];
                s -= K[i * n + 24 + a] * t;
            }
            out[i * 24 + j] = s;
        }
    // symmetrisieren (Rundung)
    for (int i = 0; i < 24; ++i)
        for (int j = i + 1; j < 24; ++j) out[i * 24 + j] = out[j * 24 + i] = 0.5 * (out[i * 24 + j] + out[j * 24 + i]);
    return out;
}
} // namespace

std::vector<double> femUnitStiffness(double nu)
{
    return unitStiffness(nu, nullptr);
}

namespace {

struct Tri {
    gp_Pnt a, b, c;
};

std::vector<Tri> triangles(const TopoDS_Shape& s)
{
    std::vector<Tri> out;
    for (TopExp_Explorer ex(s, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, loc);
        if (t.IsNull()) continue;
        const gp_Trsf tr = loc.Transformation();
        for (int i = 1; i <= t->NbTriangles(); ++i) {
            int n1, n2, n3;
            t->Triangle(i).Get(n1, n2, n3);
            out.push_back({t->Node(n1).Transformed(tr), t->Node(n2).Transformed(tr), t->Node(n3).Transformed(tr)});
        }
    }
    return out;
}

template <class F>
void parallelFor(int n, F&& f)
{
    const int threads = std::max(1, std::min<int>(static_cast<int>(std::thread::hardware_concurrency()), 16));
    if (n < 2000 || threads == 1) {
        f(0, n);
        return;
    }
    std::vector<std::thread> pool;
    const int chunk = (n + threads - 1) / threads;
    for (int t = 0; t < threads; ++t) {
        const int a = t * chunk, b = std::min(n, a + chunk);
        if (a >= b) break;
        pool.emplace_back([&f, a, b] { f(a, b); });
    }
    for (auto& th : pool) th.join();
}

} // namespace

FemResult solveFem(const FemSetup& s, const std::function<bool(double, const std::string&)>& progress)
{
    FemResult r;
    auto report = [&](double f, const std::string& t) { return !progress || progress(f, t); };
    if (s.body.IsNull()) { r.error = "Kein Koerper vorhanden."; return r; }
    if (s.fixed.empty()) { r.error = "Mindestens eine Flaeche muss festgehalten werden."; return r; }
    bool anyLoad = false;
    for (const auto& l : s.loads) anyLoad = anyLoad || (!l.faces.empty() && l.force.Magnitude() > 0);
    if (!anyLoad) { r.error = "Es ist keine Kraft angegeben."; return r; }
    if (s.material.E <= 0 || s.material.nu <= -1 || s.material.nu >= 0.5) { r.error = "Ungueltige Materialwerte."; return r; }

    // --- Gitter ---------------------------------------------------------------------
    Bnd_Box bb;
    BRepBndLib::Add(s.body, bb);
    if (bb.IsVoid()) { r.error = "Der Koerper ist leer."; return r; }
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    const double ext = std::max({x1 - x0, y1 - y0, z1 - z0});
    const double h = ext / std::max(4, s.resolution);
    r.h = h;
    // Gitter buendig an der Umgebungsbox: bei achsparallelen Teilen fallen Voxelwaende auf die Flaechen
    r.origin = gp_Pnt(x0, y0, z0);
    r.nx = std::max(1, static_cast<int>(std::ceil((x1 - x0) / h - 1e-6)));
    r.ny = std::max(1, static_cast<int>(std::ceil((y1 - y0) / h - 1e-6)));
    r.nz = std::max(1, static_cast<int>(std::ceil((z1 - z0) / h - 1e-6)));
    const int nx = r.nx, ny = r.ny, nz = r.nz;
    if (static_cast<long long>(nx) * ny * nz > 6000000) { r.error = "Das Gitter waere zu gross."; return r; }

    BRepMesh_IncrementalMesh(s.body, std::min(0.05, h / 8), false, 0.3, false);
    const std::vector<Tri> tris = triangles(s.body);
    if (tris.empty()) { r.error = "Der Koerper liess sich nicht vernetzen."; return r; }
    if (!report(0.02, "Zerlege in Voxel")) { r.error = "Abgebrochen."; return r; }

    // Strahl je Saeule in +Z: Schnittpunkte zaehlen (leicht versetzt, damit keine Kante getroffen wird)
    std::vector<std::vector<double>> hits(static_cast<size_t>(nx) * ny);
    const double jx = 1.3e-4 * h, jy = 0.7e-4 * h;
    for (const Tri& t : tris) {
        const double tx0 = std::min({t.a.X(), t.b.X(), t.c.X()}), tx1 = std::max({t.a.X(), t.b.X(), t.c.X()});
        const double ty0 = std::min({t.a.Y(), t.b.Y(), t.c.Y()}), ty1 = std::max({t.a.Y(), t.b.Y(), t.c.Y()});
        const int i0 = std::max(0, static_cast<int>(std::ceil((tx0 - r.origin.X() - jx) / h - 0.5)));
        const int i1 = std::min(nx - 1, static_cast<int>(std::floor((tx1 - r.origin.X() - jx) / h - 0.5)));
        const int k0 = std::max(0, static_cast<int>(std::ceil((ty0 - r.origin.Y() - jy) / h - 0.5)));
        const int k1 = std::min(ny - 1, static_cast<int>(std::floor((ty1 - r.origin.Y() - jy) / h - 0.5)));
        const double det = (t.b.X() - t.a.X()) * (t.c.Y() - t.a.Y()) - (t.c.X() - t.a.X()) * (t.b.Y() - t.a.Y());
        if (std::abs(det) < 1e-18) continue;
        for (int j = k0; j <= k1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const double px = r.origin.X() + (i + 0.5) * h + jx, py = r.origin.Y() + (j + 0.5) * h + jy;
                const double u = ((t.b.X() - px) * (t.c.Y() - py) - (t.c.X() - px) * (t.b.Y() - py)) / det;
                const double v = ((t.c.X() - px) * (t.a.Y() - py) - (t.a.X() - px) * (t.c.Y() - py)) / det;
                const double w = 1 - u - v;
                if (u < 0 || v < 0 || w < 0) continue;
                hits[static_cast<size_t>(i) + static_cast<size_t>(nx) * j].push_back(u * t.a.Z() + v * t.b.Z() + w * t.c.Z());
            }
    }
    const size_t nVox = static_cast<size_t>(nx) * ny * nz;
    r.elementOf.assign(nVox, -1);
    auto vox = [nx, ny](int i, int j, int k) { return static_cast<size_t>(i) + static_cast<size_t>(nx) * (j + static_cast<size_t>(ny) * k); };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            auto& z = hits[static_cast<size_t>(i) + static_cast<size_t>(nx) * j];
            if (z.size() < 2) continue;
            std::sort(z.begin(), z.end());
            for (size_t p = 0; p + 1 < z.size(); p += 2)
                for (int k = 0; k < nz; ++k) {
                    const double zc = r.origin.Z() + (k + 0.5) * h;
                    if (zc > z[p] && zc < z[p + 1]) r.elementOf[vox(i, j, k)] = 0;
                }
        }
    // Elemente und Knoten nummerieren
    const int gx = nx + 1, gy = ny + 1, gz = nz + 1;
    auto gnode = [gx, gy](int i, int j, int k) { return static_cast<size_t>(i) + static_cast<size_t>(gx) * (j + static_cast<size_t>(gy) * k); };
    r.nodeOf.assign(static_cast<size_t>(gx) * gy * gz, -1);
    std::vector<std::array<int, 8>> elemNodes;
    std::vector<std::array<int, 3>> elemPos;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const size_t v = vox(i, j, k);
                if (r.elementOf[v] < 0) continue;
                r.elementOf[v] = static_cast<int>(elemNodes.size());
                std::array<int, 8> en;
                for (int a = 0; a < 8; ++a) {
                    const size_t g = gnode(i + (a & 1), j + ((a >> 1) & 1), k + ((a >> 2) & 1));
                    if (r.nodeOf[g] < 0) r.nodeOf[g] = r.nodes++;
                    en[a] = r.nodeOf[g];
                }
                elemNodes.push_back(en);
                elemPos.push_back({i, j, k});
            }
    r.elements = static_cast<int>(elemNodes.size());
    if (r.elements == 0) { r.error = "Der Koerper ist zu duenn fuer diese Aufloesung."; return r; }
    r.volume = r.elements * h * h * h;
    r.mass = r.volume / 1000.0 * s.material.density;
    std::vector<std::array<int, 3>> nodePos(r.nodes);
    for (int k = 0; k < gz; ++k)
        for (int j = 0; j < gy; ++j)
            for (int i = 0; i < gx; ++i) {
                const int n = r.nodeOf[gnode(i, j, k)];
                if (n >= 0) nodePos[n] = {i, j, k};
            }
    // Knoten -> (Element, lokaler Index)
    std::vector<std::array<int, 16>> nodeElems(r.nodes);
    for (auto& ne : nodeElems) ne.fill(-1);
    for (int e = 0; e < r.elements; ++e)
        for (int a = 0; a < 8; ++a) {
            auto& ne = nodeElems[elemNodes[e][a]];
            for (int q = 0; q < 8; ++q)
                if (ne[2 * q] < 0) {
                    ne[2 * q] = e;
                    ne[2 * q + 1] = a;
                    break;
                }
        }

    // --- Randbedingungen: Flaechen abtasten und dem naechsten Knoten zuordnen ------------
    auto nearestNode = [&](const gp_Pnt& p) {
        const int ci = static_cast<int>(std::lround((p.X() - r.origin.X()) / h));
        const int cj = static_cast<int>(std::lround((p.Y() - r.origin.Y()) / h));
        const int ck = static_cast<int>(std::lround((p.Z() - r.origin.Z()) / h));
        int best = -1;
        double bd = 1e300;
        for (int dk = -2; dk <= 2; ++dk)
            for (int dj = -2; dj <= 2; ++dj)
                for (int di = -2; di <= 2; ++di) {
                    const int i = ci + di, j = cj + dj, k = ck + dk;
                    if (i < 0 || j < 0 || k < 0 || i >= gx || j >= gy || k >= gz) continue;
                    const int n = r.nodeOf[gnode(i, j, k)];
                    if (n < 0) continue;
                    const double d = gp_Pnt(r.origin.X() + i * h, r.origin.Y() + j * h, r.origin.Z() + k * h).SquareDistance(p);
                    if (d < bd) { bd = d; best = n; }
                }
        return bd <= (2.0 * h) * (2.0 * h) ? best : -1;
    };
    // liefert Stuetzpunkte mit Flaechenanteil und Normale
    struct Sample { gp_Pnt p; double area; gp_Vec n; };
    auto samples = [&](const TopoDS_Face& f) {
        std::vector<Sample> out;
        TopLoc_Location loc;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, loc);
        if (t.IsNull()) {
            BRepMesh_IncrementalMesh(f, std::min(0.05, h / 8), false, 0.3, false);
            t = BRep_Tool::Triangulation(f, loc);
        }
        if (t.IsNull()) return out;
        const gp_Trsf tr = loc.Transformation();
        const bool rev = f.Orientation() == TopAbs_REVERSED;
        for (int i = 1; i <= t->NbTriangles(); ++i) {
            int n1, n2, n3;
            t->Triangle(i).Get(n1, n2, n3);
            if (rev) std::swap(n2, n3);
            const gp_Pnt a = t->Node(n1).Transformed(tr), b = t->Node(n2).Transformed(tr), c = t->Node(n3).Transformed(tr);
            gp_Vec nrm = gp_Vec(a, b).Crossed(gp_Vec(a, c));
            const double area = 0.5 * nrm.Magnitude();
            if (area <= 0) continue;
            nrm.Normalize();
            const double edge = std::max({a.Distance(b), b.Distance(c), c.Distance(a)});
            const int m = std::max(1, static_cast<int>(std::ceil(edge / (0.4 * h))));
            const double sub = area / (m * m);
            for (int u = 0; u < m; ++u)
                for (int v = 0; v < m - u; ++v) {
                    // zwei Teildreiecke je Raute, Schwerpunkte
                    for (int up = 0; up < 2; ++up) {
                        if (up == 1 && u + v + 1 >= m) continue;
                        const double fu = (up == 0 ? (u + 1.0 / 3) : (u + 2.0 / 3)) / m;
                        const double fv = (up == 0 ? (v + 1.0 / 3) : (v + 2.0 / 3)) / m;
                        const double fw = 1 - fu - fv;
                        out.push_back({gp_Pnt(fw * a.X() + fu * b.X() + fv * c.X(), fw * a.Y() + fu * b.Y() + fv * c.Y(),
                                              fw * a.Z() + fu * b.Z() + fv * c.Z()),
                                       sub, nrm});
                    }
                }
        }
        return out;
    };

    r.constrained.assign(r.nodes, 0);
    std::vector<char> fixedDof(3 * static_cast<size_t>(r.nodes), 0);
    for (const auto& f : s.fixed)
        for (const auto& sp : samples(f)) {
            const int n = nearestNode(sp.p);
            if (n < 0) continue;
            r.constrained[n] = 1;
            fixedDof[3 * n] = fixedDof[3 * n + 1] = fixedDof[3 * n + 2] = 1;
        }
    std::vector<double> b(3 * static_cast<size_t>(r.nodes), 0.0);
    for (const auto& l : s.loads) {
        std::vector<Sample> all;
        for (const auto& f : l.faces) {
            auto sm = samples(f);
            all.insert(all.end(), sm.begin(), sm.end());
        }
        double total = 0;
        for (const auto& sp : all) total += sp.area;
        if (total <= 0) continue;
        const double mag = l.force.Magnitude();
        for (const auto& sp : all) {
            const int n = nearestNode(sp.p);
            if (n < 0) continue;
            const gp_Vec F = l.normal ? sp.n * (-mag * sp.area / total) : l.force * (sp.area / total);
            b[3 * n] += F.X();
            b[3 * n + 1] += F.Y();
            b[3 * n + 2] += F.Z();
            if (!r.constrained[n]) r.constrained[n] = 2;
        }
    }
    int nFixed = 0;
    for (size_t i = 0; i < fixedDof.size(); ++i)
        if (fixedDof[i]) { b[i] = 0; ++nFixed; }
    if (nFixed == 0) { r.error = "Die festgehaltenen Flaechen liegen ausserhalb des Gitters."; return r; }

    // --- Loesen: K u = b mit Jacobi-vorkonditioniertem CG ------------------------------
    const std::vector<double> KE = femUnitStiffness(s.material.nu);
    const double scale = s.material.E * h; // Steifigkeit waechst linear mit der Kantenlaenge
    const int ndof = 3 * r.nodes;
    std::vector<double> diag(ndof, 0.0);
    for (int n = 0; n < r.nodes; ++n)
        for (int q = 0; q < 8; ++q) {
            const int a = nodeElems[n][2 * q + 1];
            if (nodeElems[n][2 * q] < 0) break;
            for (int c = 0; c < 3; ++c) diag[3 * n + c] += scale * KE[(3 * a + c) * 24 + 3 * a + c];
        }
    auto matvec = [&](const std::vector<double>& x, std::vector<double>& y) {
        parallelFor(r.nodes, [&](int n0, int n1) {
            for (int n = n0; n < n1; ++n) {
                double acc[3] = {0, 0, 0};
                for (int q = 0; q < 8; ++q) {
                    const int e = nodeElems[n][2 * q];
                    if (e < 0) break;
                    const int a = nodeElems[n][2 * q + 1];
                    const auto& en = elemNodes[e];
                    for (int bn = 0; bn < 8; ++bn) {
                        const double* xb = &x[3 * static_cast<size_t>(en[bn])];
                        for (int c = 0; c < 3; ++c) {
                            const double* row = &KE[(3 * a + c) * 24 + 3 * bn];
                            acc[c] += row[0] * xb[0] + row[1] * xb[1] + row[2] * xb[2];
                        }
                    }
                }
                for (int c = 0; c < 3; ++c) {
                    const size_t i = 3 * static_cast<size_t>(n) + c;
                    y[i] = fixedDof[i] ? x[i] * diag[i] : scale * acc[c];
                }
            }
        });
    };
    std::vector<double> u(ndof, 0.0), res = b, z(ndof), p(ndof), Ap(ndof);
    auto dot = [](const std::vector<double>& a, const std::vector<double>& c) {
        double s = 0;
        for (size_t i = 0; i < a.size(); ++i) s += a[i] * c[i];
        return s;
    };
    for (int i = 0; i < ndof; ++i) z[i] = diag[i] > 0 ? res[i] / diag[i] : 0;
    p = z;
    double rz = dot(res, z);
    const double bnorm = std::sqrt(dot(b, b));
    if (bnorm <= 0) { r.error = "Die Kraft wirkt nur auf festgehaltene Stellen."; return r; }
    int it = 0;
    double rel = 1;
    for (; it < s.maxIterations; ++it) {
        matvec(p, Ap);
        const double pAp = dot(p, Ap);
        if (pAp <= 0) break;
        const double alpha = rz / pAp;
        for (int i = 0; i < ndof; ++i) {
            u[i] += alpha * p[i];
            res[i] -= alpha * Ap[i];
        }
        rel = std::sqrt(dot(res, res)) / bnorm;
        if (rel < s.tolerance) break;
        for (int i = 0; i < ndof; ++i) z[i] = diag[i] > 0 ? res[i] / diag[i] : 0;
        const double rzNew = dot(res, z);
        const double beta = rzNew / rz;
        rz = rzNew;
        for (int i = 0; i < ndof; ++i) p[i] = z[i] + beta * p[i];
        if (it % 25 == 0) {
            const double f = 0.05 + 0.9 * std::min(1.0, std::log(std::max(rel, 1e-30)) / std::log(s.tolerance));
            if (!report(f, "Rechne")) { r.error = "Abgebrochen."; return r; }
        }
    }
    r.iterations = it;
    r.residual = rel;
    if (rel > 1e-3) { r.error = "Die Rechnung konvergiert nicht. Ist das Teil ausreichend festgehalten?"; return r; }
    r.displacement = u;

    // --- Spannungen: je Element an den 8 Ecken (mit inneren Moden), an den Knoten gemittelt ---
    double D[6][6];
    elasticity(s.material.nu, D);
    std::vector<double> R;
    unitStiffness(s.material.nu, &R);
    // B-Matrizen der Ecken (Einheitswuerfel; reale Ableitung = / h)
    std::vector<std::array<double, 6 * 33>> cornerB(9);
    for (int c = 0; c < 9; ++c) {
        const double xi = c < 8 ? sgn(c, 0) : 0, eta = c < 8 ? sgn(c, 1) : 0, zeta = c < 8 ? sgn(c, 2) : 0;
        double dN[8][3];
        shapeDerivs(xi, eta, zeta, dN);
        double B[6][33] = {};
        for (int a = 0; a < 8; ++a) addB(B, 3 * a, dN[a]);
        const double dP[3][3] = {{-4 * xi, 0, 0}, {0, -4 * eta, 0}, {0, 0, -4 * zeta}};
        for (int m = 0; m < 3; ++m) addB(B, 24 + 3 * m, dP[m]);
        for (int r6 = 0; r6 < 6; ++r6)
            for (int k = 0; k < 33; ++k) cornerB[c][r6 * 33 + k] = B[r6][k] / h;
    }
    auto vonMises = [&](const double eps[6]) {
        double sig[6];
        for (int i2 = 0; i2 < 6; ++i2) {
            sig[i2] = 0;
            for (int j2 = 0; j2 < 6; ++j2) sig[i2] += s.material.E * D[i2][j2] * eps[j2];
        }
        return std::sqrt(0.5 * ((sig[0] - sig[1]) * (sig[0] - sig[1]) + (sig[1] - sig[2]) * (sig[1] - sig[2])
                                + (sig[2] - sig[0]) * (sig[2] - sig[0]))
                         + 3 * (sig[3] * sig[3] + sig[4] * sig[4] + sig[5] * sig[5]));
    };
    r.elementStress.assign(r.elements, 0.0);
    std::vector<double> nodeSum(r.nodes, 0.0);
    std::vector<int> nodeCnt(r.nodes, 0);
    for (int e = 0; e < r.elements; ++e) {
        double q[33];
        for (int a = 0; a < 8; ++a)
            for (int c = 0; c < 3; ++c) q[3 * a + c] = u[3 * static_cast<size_t>(elemNodes[e][a]) + c];
        for (int m = 0; m < 9; ++m) {
            double t = 0;
            for (int k = 0; k < 24; ++k) t += R[m * 24 + k] * q[k];
            q[24 + m] = t;
        }
        for (int c = 0; c < 9; ++c) {
            double eps[6];
            for (int r6 = 0; r6 < 6; ++r6) {
                double t = 0;
                for (int k = 0; k < 33; ++k) t += cornerB[c][r6 * 33 + k] * q[k];
                eps[r6] = t;
            }
            const double vm = vonMises(eps);
            if (c == 8) r.elementStress[e] = vm;
            else {
                nodeSum[elemNodes[e][c]] += vm;
                ++nodeCnt[elemNodes[e][c]];
            }
        }
    }
    r.nodeStress.assign(r.nodes, 0.0);
    for (int n = 0; n < r.nodes; ++n) r.nodeStress[n] = nodeCnt[n] ? nodeSum[n] / nodeCnt[n] : 0;
    auto nodePoint = [&](int n) {
        return gp_Pnt(r.origin.X() + nodePos[n][0] * h, r.origin.Y() + nodePos[n][1] * h, r.origin.Z() + nodePos[n][2] * h);
    };
    for (int n = 0; n < r.nodes; ++n) {
        const double d = std::sqrt(u[3 * n] * u[3 * n] + u[3 * n + 1] * u[3 * n + 1] + u[3 * n + 2] * u[3 * n + 2]);
        if (d > r.maxDisplacement) {
            r.maxDisplacement = d;
            r.maxDisplacementAt = nodePoint(n);
        }
        if (r.nodeStress[n] > r.peakStress) r.peakStress = r.nodeStress[n];
        // Spitzen direkt an Einspannung und Lastangriff sind Rechenartefakte (Singularitaeten)
        if (r.constrained[n] == 0 && r.nodeStress[n] > r.maxStress) {
            r.maxStress = r.nodeStress[n];
            r.maxStressAt = nodePoint(n);
        }
    }
    if (r.maxStress <= 0) r.maxStress = r.peakStress;
    r.safety = r.maxStress > 0 ? s.material.strength / r.maxStress : 1e9;
    r.ok = true;
    report(1.0, "Fertig");
    return r;
}

namespace {
// gemeinsame Interpolation fuer Verschiebung und Spannung
template <class Get, class T>
T interpolate(const FemResult& r, const gp_Pnt& p, Get get, T zero)
{
    if (r.h <= 0 || r.nodeOf.empty()) return zero;
    const int gx = r.nx + 1, gy = r.ny + 1, gz = r.nz + 1;
    const double fx = (p.X() - r.origin.X()) / r.h, fy = (p.Y() - r.origin.Y()) / r.h, fz = (p.Z() - r.origin.Z()) / r.h;
    const int i = std::clamp(static_cast<int>(std::floor(fx)), 0, gx - 2);
    const int j = std::clamp(static_cast<int>(std::floor(fy)), 0, gy - 2);
    const int k = std::clamp(static_cast<int>(std::floor(fz)), 0, gz - 2);
    const double tx = std::clamp(fx - i, 0.0, 1.0), ty = std::clamp(fy - j, 0.0, 1.0), tz = std::clamp(fz - k, 0.0, 1.0);
    T acc = zero;
    double wsum = 0;
    for (int a = 0; a < 8; ++a) {
        const int ai = a & 1, aj = (a >> 1) & 1, ak = (a >> 2) & 1;
        const int n = r.nodeOf[static_cast<size_t>(i + ai) + static_cast<size_t>(gx) * ((j + aj) + static_cast<size_t>(gy) * (k + ak))];
        if (n < 0) continue;
        const double w = (ai ? tx : 1 - tx) * (aj ? ty : 1 - ty) * (ak ? tz : 1 - tz) + 1e-9;
        acc = acc + get(n) * w;
        wsum += w;
    }
    if (wsum > 0) return acc * (1.0 / wsum);
    // Punkt liegt neben dem Voxelkoerper: naechsten Knoten suchen
    const int ci = static_cast<int>(std::lround(fx)), cj = static_cast<int>(std::lround(fy)), ck = static_cast<int>(std::lround(fz));
    double bd = 1e300;
    int best = -1;
    for (int dk = -2; dk <= 2; ++dk)
        for (int dj = -2; dj <= 2; ++dj)
            for (int di = -2; di <= 2; ++di) {
                const int ii = ci + di, jj = cj + dj, kk = ck + dk;
                if (ii < 0 || jj < 0 || kk < 0 || ii >= gx || jj >= gy || kk >= gz) continue;
                const int n = r.nodeOf[static_cast<size_t>(ii) + static_cast<size_t>(gx) * (jj + static_cast<size_t>(gy) * kk)];
                if (n < 0) continue;
                const double d = (ii - fx) * (ii - fx) + (jj - fy) * (jj - fy) + (kk - fz) * (kk - fz);
                if (d < bd) { bd = d; best = n; }
            }
    return best >= 0 ? get(best) : zero;
}
} // namespace

gp_Vec FemResult::displacementAt(const gp_Pnt& p) const
{
    if (displacement.empty()) return gp_Vec();
    return interpolate(*this, p, [this](int n) {
        return gp_Vec(displacement[3 * n], displacement[3 * n + 1], displacement[3 * n + 2]);
    }, gp_Vec());
}

double FemResult::stressAt(const gp_Pnt& p) const
{
    if (nodeStress.empty()) return 0;
    struct D { double v; D operator+(const D& o) const { return {v + o.v}; } D operator*(double f) const { return {v * f}; } };
    return interpolate(*this, p, [this](int n) { return D{nodeStress[n]}; }, D{0}).v;
}

} // namespace fw
