#include "core/StandardParts.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <gp_Ax2.hxx>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace fw {

const std::vector<MetricSize>& metricSizes()
{
    // name   d    clr   dk    k    sock  hexS hexK  cskD   nutS nutM  wD1  wD2  wH   insHole insLen insOD
    static const std::vector<MetricSize> t = {
        {"M2",   2,  2.4,  3.8,  2.0, 1.5,  4.0, 1.4,  4.4,  4.0, 1.6,  2.2,  5.0, 0.3, 3.2,  4.0,  3.6},
        {"M2.5", 2.5, 2.9, 4.5,  2.5, 2.0,  5.0, 1.7,  5.5,  5.0, 2.0,  2.7,  6.0, 0.5, 3.6,  5.7,  4.0},
        {"M3",   3,  3.4,  5.5,  3.0, 2.5,  5.5, 2.0,  6.72, 5.5, 2.4,  3.2,  7.0, 0.5, 4.0,  5.7,  4.6},
        {"M4",   4,  4.5,  7.0,  4.0, 3.0,  7.0, 2.8,  8.96, 7.0, 3.2,  4.3,  9.0, 0.8, 5.6,  8.1,  6.3},
        {"M5",   5,  5.5,  8.5,  5.0, 4.0,  8.0, 3.5, 11.2,  8.0, 4.7,  5.3, 10.0, 1.0, 6.4,  9.5,  7.0},
        {"M6",   6,  6.6, 10.0,  6.0, 5.0, 10.0, 4.0, 13.44, 10.0, 5.2, 6.4, 12.0, 1.6, 8.0, 12.7,  8.8},
        {"M8",   8,  9.0, 13.0,  8.0, 6.0, 13.0, 5.3, 17.92, 13.0, 6.8, 8.4, 16.0, 1.6, 9.7, 12.7, 10.1},
        {"M10", 10, 11.0, 16.0, 10.0, 8.0, 16.0, 6.4, 22.4, 16.0, 8.4, 10.5, 20.0, 2.0, 0,    0,    0},
    };
    return t;
}

const MetricSize* metricSize(const std::string& name)
{
    for (const auto& m : metricSizes())
        if (name == m.name) return &m;
    return nullptr;
}

std::vector<double> screwLengths(const MetricSize& m)
{
    static const double all[] = {4, 5, 6, 8, 10, 12, 14, 16, 20, 25, 30, 35, 40, 45, 50, 60, 70, 80};
    std::vector<double> out;
    for (double l : all)
        if (l >= m.d * 1.5 - 1e-9 && l <= m.d * 10 + 1e-9) out.push_back(l);
    return out;
}

const std::vector<BearingSize>& bearingSizes()
{
    static const std::vector<BearingSize> t = {
        {"623", 3, 10, 4}, {"624", 4, 13, 5}, {"625", 5, 16, 5}, {"626", 6, 19, 6},
        {"608", 8, 22, 7}, {"688", 8, 16, 5}, {"6000", 10, 26, 8}, {"6001", 12, 28, 8},
        {"6002", 15, 32, 9}, {"6200", 10, 30, 9}, {"6201", 12, 32, 10},
    };
    return t;
}

const char* stdKindName(StdKind k)
{
    switch (k) {
    case StdKind::SocketScrew: return "ISO 4762 Zylinderschraube";
    case StdKind::HexScrew: return "ISO 4017 Sechskantschraube";
    case StdKind::CountersunkScrew: return "ISO 10642 Senkschraube";
    case StdKind::HexNut: return "ISO 4032 Sechskantmutter";
    case StdKind::Washer: return "ISO 7089 Scheibe";
    case StdKind::HeatInsert: return "Einschmelzmutter";
    case StdKind::Magnet: return "Scheibenmagnet";
    case StdKind::Bearing: return "Rillenkugellager";
    }
    return "";
}

const char* stdKindCategory(StdKind k)
{
    switch (k) {
    case StdKind::SocketScrew:
    case StdKind::HexScrew:
    case StdKind::CountersunkScrew: return "Schrauben";
    case StdKind::HexNut: return "Muttern";
    case StdKind::Washer: return "Scheiben";
    case StdKind::HeatInsert: return "Einschmelzmuttern";
    case StdKind::Magnet: return "Magnete";
    case StdKind::Bearing: return "Kugellager";
    }
    return "";
}

namespace {

std::string num(double v)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << v;
    return o.str();
}

double parseNum(const std::string& s)
{
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    return v;
}

TopoDS_Shape cyl(double r, double z0, double h)
{
    return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(0, 0, z0), gp::DZ()), r, h).Shape();
}

TopoDS_Shape fuse(const TopoDS_Shape& a, const TopoDS_Shape& b) { return BRepAlgoAPI_Fuse(a, b).Shape(); }
TopoDS_Shape cut(const TopoDS_Shape& a, const TopoDS_Shape& b) { return BRepAlgoAPI_Cut(a, b).Shape(); }

const MetricSize& needMetric(const std::string& size)
{
    const MetricSize* m = metricSize(size);
    if (!m) throw std::runtime_error("Unbekannte Gewindegroesse: " + size);
    return *m;
}

} // namespace

TopoDS_Shape hexPrism(double s, double z0, double h)
{
    const double r = s / std::sqrt(3.0); // Eckmass / 2
    BRepBuilderAPI_MakePolygon poly;
    for (int i = 0; i < 6; ++i) {
        const double a = i * M_PI / 3.0;
        poly.Add(gp_Pnt(r * std::cos(a), r * std::sin(a), z0));
    }
    poly.Close();
    const TopoDS_Face f = BRepBuilderAPI_MakeFace(poly.Wire()).Face();
    return BRepPrimAPI_MakePrism(f, gp_Vec(0, 0, h)).Shape();
}

std::string StdPartSpec::toText() const
{
    return "norm:" + std::to_string(static_cast<int>(kind)) + ";" + size + ";" + num(length) + ";" + num(height);
}

bool isStdPartRef(const std::string& file) { return file.rfind("norm:", 0) == 0; }

bool StdPartSpec::fromText(const std::string& text, StdPartSpec& out)
{
    if (!isStdPartRef(text)) return false;
    std::vector<std::string> f;
    std::string cur;
    for (char c : text.substr(5)) {
        if (c == ';') { f.push_back(cur); cur.clear(); }
        else cur += c;
    }
    f.push_back(cur);
    if (f.size() < 4) return false;
    const int k = std::atoi(f[0].c_str());
    if (k < 0 || k > static_cast<int>(StdKind::Bearing)) return false;
    out.kind = static_cast<StdKind>(k);
    out.size = f[1];
    out.length = parseNum(f[2]);
    out.height = parseNum(f[3]);
    return true;
}

std::string StdPartSpec::displayName() const
{
    switch (kind) {
    case StdKind::SocketScrew: return "ISO 4762 " + size + "x" + num(length);
    case StdKind::HexScrew: return "ISO 4017 " + size + "x" + num(length);
    case StdKind::CountersunkScrew: return "ISO 10642 " + size + "x" + num(length);
    case StdKind::HexNut: return "ISO 4032 " + size;
    case StdKind::Washer: return "ISO 7089 " + size;
    case StdKind::HeatInsert: return "Einschmelzmutter " + size;
    case StdKind::Magnet: return "Magnet " + num(length) + "x" + num(height);
    case StdKind::Bearing: return "Kugellager " + size;
    }
    return "Normteil";
}

TopoDS_Shape makeStdPart(const StdPartSpec& s)
{
    switch (s.kind) {
    case StdKind::SocketScrew: {
        const auto& m = needMetric(s.size);
        if (s.length <= 0) throw std::runtime_error("Schraubenlaenge muss groesser als 0 sein");
        TopoDS_Shape head = cyl(m.headD / 2, 0, m.headK);
        head = cut(head, hexPrism(m.socket, m.headK * 0.4, m.headK * 0.6 + 0.01));
        return fuse(head, cyl(m.d / 2, -s.length, s.length));
    }
    case StdKind::HexScrew: {
        const auto& m = needMetric(s.size);
        if (s.length <= 0) throw std::runtime_error("Schraubenlaenge muss groesser als 0 sein");
        return fuse(hexPrism(m.hexS, 0, m.hexK), cyl(m.d / 2, -s.length, s.length));
    }
    case StdKind::CountersunkScrew: {
        // Kopf buendig: Oberseite in z = 0, Gesamtlaenge inklusive Kopf
        const auto& m = needMetric(s.size);
        const double hk = (m.cskD - m.d) / 2; // 90 Grad
        if (s.length <= hk) throw std::runtime_error("Senkschraube zu kurz fuer den Kopf");
        TopoDS_Shape head = BRepPrimAPI_MakeCone(gp_Ax2(gp_Pnt(0, 0, -hk), gp::DZ()), m.d / 2, m.cskD / 2, hk).Shape();
        head = cut(head, hexPrism(m.socket, -hk * 0.6, hk * 0.6 + 0.01));
        return fuse(head, cyl(m.d / 2, -s.length, s.length - hk + 0.001));
    }
    case StdKind::HexNut: {
        const auto& m = needMetric(s.size);
        return cut(hexPrism(m.nutS, 0, m.nutM), cyl(m.d / 2, -0.1, m.nutM + 0.2));
    }
    case StdKind::Washer: {
        const auto& m = needMetric(s.size);
        return cut(cyl(m.washerD2 / 2, 0, m.washerH), cyl(m.washerD1 / 2, -0.1, m.washerH + 0.2));
    }
    case StdKind::HeatInsert: {
        const auto& m = needMetric(s.size);
        if (m.insertLen <= 0) throw std::runtime_error("Fuer " + s.size + " gibt es keine Einschmelzmutter-Werte");
        // Bund oben in z = 0, Koerper nach -Z; Raendelung als zwei Rillen angedeutet
        const double L = m.insertLen;
        TopoDS_Shape body = cyl(m.insertOD / 2, -L, L);
        const double groove = (m.insertOD - m.insertHole) / 4;
        for (double z : {-L * 0.35, -L * 0.7}) {
            const TopoDS_Shape ring = cut(cyl(m.insertOD / 2 + 0.1, z - L * 0.08, L * 0.16),
                                          cyl(m.insertOD / 2 - groove, z - L * 0.1, L * 0.2));
            body = cut(body, ring);
        }
        return cut(body, cyl(m.d / 2, -L - 0.1, L + 0.2));
    }
    case StdKind::Magnet: {
        if (s.length <= 0 || s.height <= 0) throw std::runtime_error("Magnet: Durchmesser und Hoehe muessen groesser als 0 sein");
        return cyl(s.length / 2, 0, s.height);
    }
    case StdKind::Bearing: {
        const BearingSize* b = nullptr;
        for (const auto& x : bearingSizes()) if (s.size == x.name) b = &x;
        if (!b) throw std::runtime_error("Unbekanntes Lager: " + s.size);
        TopoDS_Shape ring = cut(cyl(b->D / 2, 0, b->B), cyl(b->d / 2, -0.1, b->B + 0.2));
        // Dichtscheiben leicht vertieft zwischen Innen- und Aussenring
        const double ri = b->d / 2 + (b->D - b->d) * 0.18, ro = b->D / 2 - (b->D - b->d) * 0.14;
        const double rec = std::min(0.4, b->B * 0.08);
        for (double z : {b->B - rec, -0.01}) {
            const TopoDS_Shape groove = cut(cyl(ro, z, rec + 0.01), cyl(ri, z - 0.1, rec + 0.2));
            ring = cut(ring, groove);
        }
        return ring;
    }
    }
    throw std::runtime_error("Unbekanntes Normteil");
}

} // namespace fw
