#include "core/ImportFeature.h"
#include "core/Features.h"
#include "core/ThreeMF.h"

#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <IFSelect_ReturnStatus.hxx>
#include <STEPControl_Reader.hxx>
#include <STEPControl_Writer.hxx>
#include <ShapeFix_Solid.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Tool.hxx>
#include <Poly_Triangulation.hxx>
#include <RWStl.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS_Wire.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pln.hxx>
#include <map>
#include <vector>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Solid.hxx>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace fw {

namespace {
std::map<std::string, TopoDS_Shape>& importCache()
{
    static std::map<std::string, TopoDS_Shape> cache;
    return cache;
}
} // namespace

ImportFeature::ImportFeature(std::string name, TopoDS_Shape shape, std::string source, std::string id)
    : Feature(std::move(name)), m_shape(std::move(shape)), m_source(std::move(source)), m_id(std::move(id))
{
    if (m_id.empty()) {
        static unsigned counter = 0;
        m_id = std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + "-" + std::to_string(++counter);
    }
    importCache()[m_id] = m_shape;
}

TopoDS_Shape ImportFeature::cached(const std::string& id)
{
    auto it = importCache().find(id);
    return it == importCache().end() ? TopoDS_Shape() : it->second;
}

TopoDS_Shape ImportFeature::apply(const TopoDS_Shape& body) const
{
    if (m_shape.IsNull()) throw std::runtime_error("Importierter Koerper ist leer");
    return combine(body, m_shape, BooleanOp::Join);
}

namespace {

std::string lower(std::string s)
{
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

TopoDS_Shape readStl(const std::string& path)
{
    Handle(Poly_Triangulation) tri = RWStl::ReadFile(path.c_str());
    if (tri.IsNull() || tri->NbTriangles() == 0) throw std::runtime_error("STL-Datei konnte nicht gelesen werden");
    std::vector<double> xyz;
    xyz.reserve(static_cast<size_t>(tri->NbNodes()) * 3);
    for (int i = 1; i <= tri->NbNodes(); ++i) {
        const gp_Pnt p = tri->Node(i);
        xyz.insert(xyz.end(), {p.X(), p.Y(), p.Z()});
    }
    std::vector<int> idx;
    idx.reserve(static_cast<size_t>(tri->NbTriangles()) * 3);
    for (int t = 1; t <= tri->NbTriangles(); ++t) {
        int n1, n2, n3;
        tri->Triangle(t).Get(n1, n2, n3);
        idx.insert(idx.end(), {n1 - 1, n2 - 1, n3 - 1});
    }
    try {
        return meshToSolid(xyz, idx);
    } catch (const std::runtime_error&) {
        throw std::runtime_error("STL-Datei enthaelt keine Dreiecke");
    }
}

TopoDS_Shape readStep(const std::string& path)
{
    STEPControl_Reader reader;
    if (reader.ReadFile(path.c_str()) != IFSelect_RetDone)
        throw std::runtime_error("STEP-Datei konnte nicht gelesen werden");
    reader.TransferRoots();
    TopoDS_Shape s = reader.OneShape();
    if (s.IsNull()) throw std::runtime_error("STEP-Datei enthaelt keine Geometrie");
    bool hasSolid = false;
    for (TopExp_Explorer ex(s, TopAbs_SOLID); ex.More(); ex.Next()) hasSolid = true;
    if (!hasSolid) throw std::runtime_error("STEP-Datei enthaelt keinen Volumenkoerper");
    return s;
}

const char* kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

std::string b64encode(const std::string& in)
{
    std::string out;
    out.reserve((in.size() + 2) / 3 * 4);
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const unsigned v = (static_cast<unsigned char>(in[i]) << 16) | (static_cast<unsigned char>(in[i + 1]) << 8)
                           | static_cast<unsigned char>(in[i + 2]);
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63]; out += kB64[(v >> 6) & 63]; out += kB64[v & 63];
    }
    if (i < in.size()) {
        unsigned v = static_cast<unsigned char>(in[i]) << 16;
        if (i + 1 < in.size()) v |= static_cast<unsigned char>(in[i + 1]) << 8;
        out += kB64[(v >> 18) & 63]; out += kB64[(v >> 12) & 63];
        out += i + 1 < in.size() ? kB64[(v >> 6) & 63] : '=';
        out += '=';
    }
    return out;
}

std::string b64decode(const std::string& in)
{
    int map[256];
    std::fill(std::begin(map), std::end(map), -1);
    for (int i = 0; i < 64; ++i) map[static_cast<unsigned char>(kB64[i])] = i;
    std::string out;
    unsigned v = 0;
    int bits = 0;
    for (unsigned char c : in) {
        if (map[c] < 0) continue;
        v = (v << 6) | static_cast<unsigned>(map[c]);
        bits += 6;
        if (bits >= 8) { bits -= 8; out += static_cast<char>((v >> bits) & 0xFF); }
    }
    return out;
}

} // namespace

TopoDS_Shape importShape(const std::string& path)
{
    const std::string p = lower(path);
    auto ends = [&](const char* ext) { const std::string e(ext); return p.size() >= e.size() && p.compare(p.size() - e.size(), e.size(), e) == 0; };
    if (ends(".stl")) return readStl(path);
    if (ends(".step") || ends(".stp")) return readStep(path);
    if (ends(".3mf")) {
        // Alle Objekte als ein Koerper (fuer Aufrufer, die nur eine Form brauchen)
        const ThreeMFFile f = read3mf(path);
        if (f.objects.size() == 1) return f.objects.front().shape;
        BRep_Builder bb;
        TopoDS_Compound comp;
        bb.MakeCompound(comp);
        for (const auto& o : f.objects) bb.Add(comp, o.shape);
        return comp;
    }
    throw std::runtime_error("Unbekanntes Dateiformat (STEP, STL oder 3MF erwartet)");
}

bool exportStep(const TopoDS_Shape& shape, const std::string& path)
{
    if (shape.IsNull()) return false;
    STEPControl_Writer writer;
    if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone) return false;
    return writer.Write(path.c_str()) == IFSelect_RetDone;
}

std::string shapeToString(const TopoDS_Shape& s)
{
    std::ostringstream o;
    BRepTools::Write(s, o);
    return b64encode(o.str());
}

TopoDS_Shape shapeFromString(const std::string& s)
{
    std::istringstream in(b64decode(s));
    TopoDS_Shape shape;
    BRep_Builder b;
    BRepTools::Read(shape, in, b);
    return shape;
}

} // namespace fw
