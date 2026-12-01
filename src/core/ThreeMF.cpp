#include "core/ThreeMF.h"
#include "core/Zip.h"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Shell.hxx>
#include <TopoDS_Solid.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pln.hxx>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <locale>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace fw {

TopoDS_Shape meshToSolid(const std::vector<double>& xyz, const std::vector<int>& tri)
{
    // Huelle mit gemeinsamen Kanten direkt aus dem Netz bauen (schneller als Vernaehen)
    const size_t nn = xyz.size() / 3;
    std::vector<TopoDS_Vertex> verts(nn);
    std::vector<bool> made(nn, false);
    BRep_Builder bb;
    auto node = [&](int i) { return gp_Pnt(xyz[3 * static_cast<size_t>(i)], xyz[3 * static_cast<size_t>(i) + 1], xyz[3 * static_cast<size_t>(i) + 2]); };
    auto vertex = [&](int i) -> const TopoDS_Vertex& {
        if (!made[static_cast<size_t>(i)]) {
            bb.MakeVertex(verts[static_cast<size_t>(i)], node(i), 1e-6);
            made[static_cast<size_t>(i)] = true;
        }
        return verts[static_cast<size_t>(i)];
    };
    std::map<std::pair<int, int>, TopoDS_Edge> edges;
    auto edge = [&](int a, int b) -> TopoDS_Edge {
        const auto key = std::minmax(a, b);
        auto it = edges.find(key);
        if (it == edges.end()) {
            const TopoDS_Edge e = BRepBuilderAPI_MakeEdge(vertex(key.first), vertex(key.second));
            it = edges.emplace(key, e).first;
        }
        return a == key.first ? it->second : TopoDS::Edge(it->second.Reversed());
    };
    TopoDS_Shell shell;
    bb.MakeShell(shell);
    int faces = 0;
    for (size_t t = 0; t + 2 < tri.size(); t += 3) {
        const int n1 = tri[t], n2 = tri[t + 1], n3 = tri[t + 2];
        if (n1 < 0 || n2 < 0 || n3 < 0 || static_cast<size_t>(std::max({n1, n2, n3})) >= nn) continue;
        if (n1 == n2 || n2 == n3 || n1 == n3) continue;
        const gp_Pnt p1 = node(n1), p2 = node(n2), p3 = node(n3);
        const gp_Vec nrm = gp_Vec(p1, p2).Crossed(gp_Vec(p1, p3));
        if (nrm.Magnitude() < 1e-12) continue; // entartetes Dreieck
        TopoDS_Wire w;
        bb.MakeWire(w);
        bb.Add(w, edge(n1, n2));
        bb.Add(w, edge(n2, n3));
        bb.Add(w, edge(n3, n1));
        w.Closed(true);
        BRepBuilderAPI_MakeFace mf(gp_Pln(p1, gp_Dir(nrm)), w, true);
        if (!mf.IsDone()) continue;
        bb.Add(shell, mf.Face());
        ++faces;
    }
    if (faces == 0) throw std::runtime_error("Das Netz enthaelt keine Dreiecke");
    shell.Closed(BRep_Tool::IsClosed(shell));
    TopoDS_Solid solid;
    bb.MakeSolid(solid);
    bb.Add(solid, shell);
    // Innen/aussen richtig ausrichten: bei negativem Volumen zeigen die Normalen nach innen
    GProp_GProps props;
    BRepGProp::VolumeProperties(solid, props);
    if (props.Mass() < 0) solid.Reverse();
    return solid;
}

namespace {

// --- Minimaler XML-Leser (nur Elemente und Attribute, wie 3MF sie braucht) ----------------------

struct Tag {
    std::string name;   // ohne Namensraum-Praefix
    std::vector<std::pair<std::string, std::string>> attrs; // Attributname ohne Praefix
    bool closing = false;
    bool selfClosing = false;
    const char* get(const char* key) const
    {
        for (const auto& a : attrs)
            if (a.first == key) return a.second.c_str();
        return nullptr;
    }
};

std::string localName(const std::string& s)
{
    const size_t c = s.find(':');
    return c == std::string::npos ? s : s.substr(c + 1);
}

std::string unescapeXml(const std::string& s)
{
    if (s.find('&') == std::string::npos) return s;
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        const size_t e = s.find(';', i);
        if (e == std::string::npos) { o += s[i]; continue; }
        const std::string ent = s.substr(i + 1, e - i - 1);
        if (ent == "amp") o += '&';
        else if (ent == "lt") o += '<';
        else if (ent == "gt") o += '>';
        else if (ent == "quot") o += '"';
        else if (ent == "apos") o += '\'';
        else if (!ent.empty() && ent[0] == '#') {
            const unsigned long cp = ent.size() > 1 && (ent[1] == 'x' || ent[1] == 'X') ? std::strtoul(ent.c_str() + 2, nullptr, 16)
                                                                                         : std::strtoul(ent.c_str() + 1, nullptr, 10);
            if (cp < 0x80) o += static_cast<char>(cp);
            else if (cp < 0x800) { o += static_cast<char>(0xC0 | (cp >> 6)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
            else { o += static_cast<char>(0xE0 | (cp >> 12)); o += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); o += static_cast<char>(0x80 | (cp & 0x3F)); }
        }
        i = e;
    }
    return o;
}

// Ruft fn(tag, textDanach) fuer jedes Element auf
void scanXml(const std::string& x, const std::function<void(const Tag&, const std::string& text)>& fn)
{
    size_t i = 0;
    const size_t n = x.size();
    Tag t;
    while (i < n) {
        const size_t lt = x.find('<', i);
        if (lt == std::string::npos) break;
        if (x.compare(lt, 4, "<!--") == 0) { const size_t e = x.find("-->", lt); i = e == std::string::npos ? n : e + 3; continue; }
        if (x.compare(lt, 2, "<?") == 0 || x.compare(lt, 2, "<!") == 0) { const size_t e = x.find('>', lt); i = e == std::string::npos ? n : e + 1; continue; }
        size_t p = lt + 1;
        t.closing = p < n && x[p] == '/';
        if (t.closing) ++p;
        size_t q = p;
        while (q < n && !std::isspace(static_cast<unsigned char>(x[q])) && x[q] != '>' && x[q] != '/') ++q;
        t.name = localName(x.substr(p, q - p));
        t.attrs.clear();
        t.selfClosing = false;
        p = q;
        for (;;) {
            while (p < n && std::isspace(static_cast<unsigned char>(x[p]))) ++p;
            if (p >= n) break;
            if (x[p] == '>') { ++p; break; }
            if (x[p] == '/') { t.selfClosing = true; ++p; continue; }
            size_t eq = p;
            while (eq < n && x[eq] != '=' && x[eq] != '>' && !std::isspace(static_cast<unsigned char>(x[eq]))) ++eq;
            std::string key = localName(x.substr(p, eq - p));
            while (eq < n && x[eq] != '=' && x[eq] != '>') ++eq;
            if (eq >= n || x[eq] == '>') { p = eq; continue; }
            size_t v = eq + 1;
            while (v < n && std::isspace(static_cast<unsigned char>(x[v]))) ++v;
            if (v >= n) break;
            const char quote = x[v];
            if (quote != '"' && quote != '\'') { p = v; continue; }
            const size_t ve = x.find(quote, v + 1);
            if (ve == std::string::npos) { p = n; break; }
            t.attrs.emplace_back(std::move(key), unescapeXml(x.substr(v + 1, ve - v - 1)));
            p = ve + 1;
        }
        const size_t next = x.find('<', p);
        const std::string text = next == std::string::npos ? std::string() : x.substr(p, next - p);
        fn(t, text);
        i = p;
    }
}

double num(const char* s)
{
    if (!s) return 0;
    // Gebietsschema-unabhaengig (Punkt als Dezimaltrennzeichen)
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    double v = 0;
    in >> v;
    return v;
}

// 3MF-Matrix "m00 m01 m02 m10 m11 m12 m20 m21 m22 m30 m31 m32": p' = p * M
using Mat = std::array<double, 12>;
const Mat kIdentity = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0};

Mat parseMat(const char* s)
{
    if (!s) return kIdentity;
    std::istringstream in(s);
    in.imbue(std::locale::classic());
    Mat m = kIdentity;
    for (double& v : m)
        if (!(in >> v)) return kIdentity;
    return m;
}

Mat mul(const Mat& a, const Mat& b) // erst a, dann b
{
    Mat r{};
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 3; ++col) {
            double v = row == 3 ? b[9 + col] : 0;
            for (int k = 0; k < 3; ++k) v += a[row * 3 + k] * b[k * 3 + col];
            r[row * 3 + col] = v;
        }
    return r;
}

struct Mesh {
    std::vector<double> xyz;
    std::vector<int> tri;
};

struct Component {
    std::string path; // leer = gleiche Modelldatei
    int id = 0;
    Mat m = kIdentity;
};

struct Object {
    int id = 0;
    std::string name;
    std::string type = "model";
    Mesh mesh;
    std::vector<Component> components;
    int pid = -1, pindex = -1;
    int firstTriPid = -1, firstTriP1 = -1;
};

struct ModelFile {
    double unit = 1.0;
    std::map<int, Object> objects;
    std::map<int, std::vector<std::string>> colors; // Materialgruppe -> Farben
    std::vector<Component> build;                   // Druckplatte
    std::map<std::string, std::string> meta;
};

std::string normColor(std::string c)
{
    // "#RRGGBB" oder "#RRGGBBAA" -> "#rrggbb"
    if (c.size() < 7 || c[0] != '#') return {};
    c = c.substr(0, 7);
    std::transform(c.begin(), c.end(), c.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return c;
}

ModelFile parseModel(const std::string& xml)
{
    ModelFile mf;
    Object* cur = nullptr;
    int group = -1;
    bool inBuild = false;
    std::string metaName;
    scanXml(xml, [&](const Tag& t, const std::string& text) {
        const std::string& n = t.name;
        if (n == "model" && !t.closing) {
            const char* u = t.get("unit");
            const std::string unit = u ? u : "millimeter";
            mf.unit = unit == "micron" ? 0.001 : unit == "centimeter" ? 10.0 : unit == "inch" ? 25.4 : unit == "foot" ? 304.8 : unit == "meter" ? 1000.0 : 1.0;
        } else if (n == "metadata" && !t.closing) {
            if (const char* nm = t.get("name")) {
                metaName = nm;
                if (!t.selfClosing) mf.meta[metaName] = unescapeXml(text);
            }
        } else if (n == "object") {
            if (t.closing) { cur = nullptr; return; }
            Object o;
            o.id = std::atoi(t.get("id") ? t.get("id") : "0");
            if (const char* nm = t.get("name")) o.name = nm;
            if (const char* ty = t.get("type")) o.type = ty;
            if (const char* p = t.get("pid")) o.pid = std::atoi(p);
            if (const char* p = t.get("pindex")) o.pindex = std::atoi(p);
            cur = &(mf.objects[o.id] = o);
            if (t.selfClosing) cur = nullptr;
        } else if (n == "vertex" && cur) {
            cur->mesh.xyz.push_back(num(t.get("x")));
            cur->mesh.xyz.push_back(num(t.get("y")));
            cur->mesh.xyz.push_back(num(t.get("z")));
        } else if (n == "triangle" && cur) {
            cur->mesh.tri.push_back(std::atoi(t.get("v1") ? t.get("v1") : "-1"));
            cur->mesh.tri.push_back(std::atoi(t.get("v2") ? t.get("v2") : "-1"));
            cur->mesh.tri.push_back(std::atoi(t.get("v3") ? t.get("v3") : "-1"));
            if (cur->firstTriPid < 0 && t.get("pid")) {
                cur->firstTriPid = std::atoi(t.get("pid"));
                cur->firstTriP1 = t.get("p1") ? std::atoi(t.get("p1")) : 0;
            }
        } else if (n == "component" && cur && !t.closing) {
            Component c;
            c.id = std::atoi(t.get("objectid") ? t.get("objectid") : "0");
            if (const char* p = t.get("path")) c.path = p;
            c.m = parseMat(t.get("transform"));
            cur->components.push_back(c);
        } else if ((n == "basematerials" || n == "colorgroup") && !t.closing) {
            group = std::atoi(t.get("id") ? t.get("id") : "-1");
            mf.colors[group];
        } else if ((n == "basematerials" || n == "colorgroup") && t.closing) {
            group = -1;
        } else if (n == "base" && group >= 0) {
            mf.colors[group].push_back(normColor(t.get("displaycolor") ? t.get("displaycolor") : ""));
        } else if (n == "color" && group >= 0) {
            mf.colors[group].push_back(normColor(t.get("color") ? t.get("color") : ""));
        } else if (n == "build") {
            inBuild = !t.closing && !t.selfClosing;
        } else if (n == "item" && inBuild) {
            Component c;
            c.id = std::atoi(t.get("objectid") ? t.get("objectid") : "0");
            if (const char* p = t.get("path")) c.path = p;
            c.m = parseMat(t.get("transform"));
            mf.build.push_back(c);
        }
    });
    return mf;
}

std::string fileKey(std::string p)
{
    while (!p.empty() && p[0] == '/') p.erase(0, 1);
    return p;
}

std::string fmt(double v)
{
    // Kurz und gebietsschema-unabhaengig
    if (std::abs(v) < 5e-7) return "0";
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o.setf(std::ios::fixed);
    o.precision(6);
    o << v;
    std::string s = o.str();
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

std::string escapeXml(const std::string& s)
{
    std::string o;
    for (const char c : s) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else if (c == '"') o += "&quot;";
        else o += c;
    }
    return o;
}

} // namespace

ThreeMFFile read3mfMemory(const std::string& bytes)
{
    std::map<std::string, std::string> zip;
    for (auto& e : zipReadMemory(bytes)) zip[e.name] = std::move(e.data);
    // Hauptmodell laut _rels/.rels, sonst 3D/3dmodel.model
    std::string root = "3D/3dmodel.model";
    if (auto it = zip.find("_rels/.rels"); it != zip.end()) {
        scanXml(it->second, [&](const Tag& t, const std::string&) {
            if (t.name != "Relationship") return;
            const char* type = t.get("Type");
            const char* target = t.get("Target");
            if (type && target && std::string(type).find("3dmodel") != std::string::npos) root = fileKey(target);
        });
    }
    if (!zip.count(root)) throw std::runtime_error("Die 3MF-Datei enthaelt kein 3D-Modell");

    std::map<std::string, ModelFile> models;
    auto model = [&](const std::string& path) -> const ModelFile& {
        const std::string key = path.empty() ? root : fileKey(path);
        auto it = models.find(key);
        if (it != models.end()) return it->second;
        auto z = zip.find(key);
        if (z == zip.end()) throw std::runtime_error("3MF: Teilmodell fehlt: " + key);
        return models.emplace(key, parseModel(z->second)).first->second;
    };

    ThreeMFFile out;
    const ModelFile& main = model("");
    if (auto it = main.meta.find("Title"); it != main.meta.end()) out.title = it->second;
    if (auto it = main.meta.find("Application"); it != main.meta.end()) out.application = it->second;

    auto colorOf = [](const ModelFile& mf, int pid, int idx) -> std::string {
        auto it = mf.colors.find(pid);
        if (it == mf.colors.end() || idx < 0 || static_cast<size_t>(idx) >= it->second.size()) return {};
        return it->second[static_cast<size_t>(idx)];
    };

    for (const Component& item : main.build) {
        ThreeMFObject obj;
        std::vector<TopoDS_Shape> solids;
        int depth = 0;
        std::function<void(const std::string&, int, const Mat&)> collect = [&](const std::string& path, int id, const Mat& m) {
            if (++depth > 32) throw std::runtime_error("3MF: Bauteile verweisen zyklisch aufeinander");
            const ModelFile& mf = model(path);
            auto it = mf.objects.find(id);
            if (it == mf.objects.end()) throw std::runtime_error("3MF: Objekt " + std::to_string(id) + " fehlt");
            const Object& o = it->second;
            if (obj.name.empty() && !o.name.empty()) obj.name = o.name;
            if (obj.color.empty()) {
                obj.color = colorOf(mf, o.pid, o.pindex < 0 ? 0 : o.pindex);
                if (obj.color.empty() && o.firstTriPid >= 0) obj.color = colorOf(mf, o.firstTriPid, o.firstTriP1);
            }
            if (o.type == "model" && !o.mesh.tri.empty()) {
                Mesh w = o.mesh;
                const double s = mf.unit;
                for (size_t k = 0; k + 2 < w.xyz.size(); k += 3) {
                    const double x = w.xyz[k], y = w.xyz[k + 1], z = w.xyz[k + 2];
                    w.xyz[k] = (x * m[0] + y * m[3] + z * m[6] + m[9]) * s;
                    w.xyz[k + 1] = (x * m[1] + y * m[4] + z * m[7] + m[10]) * s;
                    w.xyz[k + 2] = (x * m[2] + y * m[5] + z * m[8] + m[11]) * s;
                }
                // Gespiegelte Lage dreht den Umlaufsinn; meshToSolid richtet die Normalen ohnehin aus
                solids.push_back(meshToSolid(w.xyz, w.tri));
                obj.triangles += static_cast<int>(w.tri.size() / 3);
            }
            for (const Component& c : o.components)
                collect(c.path.empty() ? path : c.path, c.id, mul(c.m, m));
            --depth;
        };
        collect(item.path, item.id, item.m);
        if (solids.empty()) continue;
        if (solids.size() == 1) {
            obj.shape = solids.front();
        } else {
            BRep_Builder bb;
            TopoDS_Compound comp;
            bb.MakeCompound(comp);
            for (const auto& s : solids) bb.Add(comp, s);
            obj.shape = comp;
        }
        if (obj.name.empty()) obj.name = "Objekt" + std::to_string(out.objects.size() + 1);
        out.objects.push_back(std::move(obj));
    }
    if (out.objects.empty()) throw std::runtime_error("Die 3MF-Datei enthaelt keine druckbaren Objekte");
    for (auto& [name, data] : zip)
        if (name.rfind("Metadata/", 0) == 0 && (name.size() < 4 || (name.compare(name.size() - 4, 4, ".png") != 0)))
            out.files[name] = data;
    return out;
}

ThreeMFFile read3mf(const std::string& path)
{
    std::string bytes;
    {
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) throw std::runtime_error("Datei konnte nicht geoeffnet werden");
        char buf[65536];
        size_t r;
        while ((r = std::fread(buf, 1, sizeof(buf), f)) > 0) bytes.append(buf, r);
        std::fclose(f);
    }
    return read3mfMemory(bytes);
}

std::string write3mfMemory(const ThreeMFFile& file, double deflection)
{
    // Farben als Basismaterialien sammeln
    std::vector<std::string> colors;
    for (const auto& o : file.objects)
        if (!o.color.empty() && std::find(colors.begin(), colors.end(), o.color) == colors.end()) colors.push_back(o.color);

    std::string x;
    x.reserve(1 << 20);
    x += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    x += "<model unit=\"millimeter\" xml:lang=\"de-DE\" xmlns=\"http://schemas.microsoft.com/3dmanufacturing/core/2015/02\">\n";
    x += " <metadata name=\"Application\">" + escapeXml(file.application.empty() ? "FormWerk" : file.application) + "</metadata>\n";
    if (!file.title.empty()) x += " <metadata name=\"Title\">" + escapeXml(file.title) + "</metadata>\n";
    x += " <resources>\n";
    const int matId = 1;
    if (!colors.empty()) {
        x += "  <basematerials id=\"1\">\n";
        for (const auto& c : colors) x += "   <base name=\"" + c + "\" displaycolor=\"" + c + "FF\"/>\n";
        x += "  </basematerials>\n";
    }
    int id = 2;
    std::vector<int> ids;
    for (const auto& o : file.objects) {
        if (o.shape.IsNull()) continue;
        BRepMesh_IncrementalMesh mesher(o.shape, deflection, false, 0.2, true);
        // Knoten verschweissen, damit die Dreiecke gemeinsame Kanten haben (geschlossenes Netz)
        std::map<std::array<long long, 3>, int> index;
        std::vector<gp_Pnt> nodes;
        std::vector<int> tris;
        auto nodeId = [&](const gp_Pnt& p) {
            const std::array<long long, 3> k = {std::llround(p.X() * 1e5), std::llround(p.Y() * 1e5), std::llround(p.Z() * 1e5)};
            auto it = index.find(k);
            if (it != index.end()) return it->second;
            const int n = static_cast<int>(nodes.size());
            nodes.push_back(p);
            index.emplace(k, n);
            return n;
        };
        for (TopExp_Explorer ex(o.shape, TopAbs_FACE); ex.More(); ex.Next()) {
            const TopoDS_Face& f = TopoDS::Face(ex.Current());
            TopLoc_Location loc;
            Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, loc);
            if (t.IsNull()) continue;
            const gp_Trsf tr = loc.Transformation();
            std::vector<int> map(static_cast<size_t>(t->NbNodes()) + 1);
            for (int i = 1; i <= t->NbNodes(); ++i) map[static_cast<size_t>(i)] = nodeId(t->Node(i).Transformed(tr));
            const bool rev = f.Orientation() == TopAbs_REVERSED;
            for (int i = 1; i <= t->NbTriangles(); ++i) {
                int a, b, c;
                t->Triangle(i).Get(a, b, c);
                if (rev) std::swap(b, c);
                const int na = map[static_cast<size_t>(a)], nb = map[static_cast<size_t>(b)], nc = map[static_cast<size_t>(c)];
                if (na == nb || nb == nc || na == nc) continue;
                tris.push_back(na);
                tris.push_back(nb);
                tris.push_back(nc);
            }
        }
        if (tris.empty()) continue;
        x += "  <object id=\"" + std::to_string(id) + "\" type=\"model\" name=\"" + escapeXml(o.name) + "\"";
        if (!o.color.empty())
            x += " pid=\"1\" pindex=\"" + std::to_string(std::find(colors.begin(), colors.end(), o.color) - colors.begin()) + "\"";
        x += ">\n   <mesh>\n    <vertices>\n";
        for (const auto& p : nodes) x += "     <vertex x=\"" + fmt(p.X()) + "\" y=\"" + fmt(p.Y()) + "\" z=\"" + fmt(p.Z()) + "\"/>\n";
        x += "    </vertices>\n    <triangles>\n";
        for (size_t k = 0; k < tris.size(); k += 3)
            x += "     <triangle v1=\"" + std::to_string(tris[k]) + "\" v2=\"" + std::to_string(tris[k + 1]) + "\" v3=\"" + std::to_string(tris[k + 2]) + "\"/>\n";
        x += "    </triangles>\n   </mesh>\n  </object>\n";
        ids.push_back(id++);
    }
    (void)matId;
    x += " </resources>\n <build>\n";
    for (const int i : ids) x += "  <item objectid=\"" + std::to_string(i) + "\"/>\n";
    x += " </build>\n</model>\n";

    std::vector<ZipEntry> entries;
    entries.push_back({"[Content_Types].xml",
                       "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">\n"
                       " <Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>\n"
                       " <Default Extension=\"model\" ContentType=\"application/vnd.ms-package.3dmanufacturing-3dmodel+xml\"/>\n"
                       " <Default Extension=\"png\" ContentType=\"image/png\"/>\n"
                       " <Default Extension=\"txt\" ContentType=\"text/plain\"/>\n"
                       " <Default Extension=\"config\" ContentType=\"text/plain\"/>\n"
                       "</Types>\n"});
    entries.push_back({"_rels/.rels",
                       "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">\n"
                       " <Relationship Target=\"/3D/3dmodel.model\" Id=\"rel0\" Type=\"http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel\"/>\n"
                       "</Relationships>\n"});
    entries.push_back({"3D/3dmodel.model", std::move(x)});
    for (const auto& [name, data] : file.files) entries.push_back({name, data});
    return zipWriteMemory(entries);
}

bool write3mf(const std::string& path, const ThreeMFFile& file, double deflection)
{
    const std::string data = write3mfMemory(file, deflection);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool ok = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    return std::fclose(f) == 0 && ok;
}

} // namespace fw
