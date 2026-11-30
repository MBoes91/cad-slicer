#include "core/SketchText.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <Font_BRepFont.hxx>
#include <Font_BRepTextBuilder.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Trsf.hxx>

#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace fw {

namespace {

constexpr double kBaseSize = 10.0;   // Schriftgroesse, in der die Glyphen erzeugt und dann skaliert werden

struct FontEntry {
    std::unique_ptr<Font_BRepFont> font;
    double capRatio = 0.7;   // Hoehe eines "H" je Schriftgroesse
};

struct TextEntry {
    TopoDS_Shape faces;                  // bei Groesse kBaseSize, Einfuegepunkt im Ursprung, ohne Drehung
    std::vector<Polyline2d> outlines;
    double box[4] = {0, 0, 0, 0};
};

std::mutex g_mutex;
std::map<std::string, FontEntry> g_fonts;
std::map<std::string, TextEntry> g_texts;

Font_FontAspect aspectOf(int style)
{
    const bool b = style & SkBold, i = style & SkItalic;
    return b && i ? Font_FA_BoldItalic : b ? Font_FA_Bold : i ? Font_FA_Italic : Font_FA_Regular;
}

FontEntry& fontFor(const std::string& name, int style)
{
    const std::string key = name + '|' + std::to_string(style & 3);
    auto it = g_fonts.find(key);
    if (it != g_fonts.end()) return it->second;
    FontEntry fe;
    fe.font = std::make_unique<Font_BRepFont>();
    const std::string n = name.empty() ? std::string("Arial") : name;
    if (!fe.font->FindAndInit(TCollection_AsciiString(n.c_str()), aspectOf(style), kBaseSize, Font_StrictLevel_Any))
        throw std::runtime_error("Schrift \"" + n + "\" nicht gefunden");
    Font_BRepTextBuilder builder;
    const TopoDS_Shape h = builder.Perform(*fe.font, NCollection_String("H"), gp_Ax3());
    double ymax = 0;
    for (TopExp_Explorer ex(h, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        for (int k = 0; k <= 4; ++k) ymax = std::max(ymax, c.Value(c.FirstParameter() + (c.LastParameter() - c.FirstParameter()) * k / 4).Y());
    }
    if (ymax > 1e-6) fe.capRatio = ymax / kBaseSize;
    return g_fonts.emplace(key, std::move(fe)).first->second;
}

const TextEntry& entryFor(const SkEntity& e, double& scale)
{
    if (e.text.empty()) throw std::runtime_error("Text ist leer");
    if (e.r <= 1e-6) throw std::runtime_error("Texthoehe muss groesser als 0 sein");
    FontEntry& fe = fontFor(e.font, e.style);
    scale = e.r / (fe.capRatio * kBaseSize);
    const std::string key = e.font + '|' + std::to_string(e.style & 3) + '|' + std::to_string(e.align) + '|' + e.text;
    auto it = g_texts.find(key);
    if (it != g_texts.end()) return it->second;

    TextEntry te;
    Font_BRepTextBuilder builder;
    const Graphic3d_HorizontalTextAlignment ha =
        e.align == 1 ? Graphic3d_HTA_CENTER : e.align == 2 ? Graphic3d_HTA_RIGHT : Graphic3d_HTA_LEFT;
    te.faces = builder.Perform(*fe.font, NCollection_String(e.text.c_str()), gp_Ax3(), ha, Graphic3d_VTA_BOTTOM);
    double x0 = 1e300, y0 = 1e300, x1 = -1e300, y1 = -1e300;
    for (TopExp_Explorer ex(te.faces, TopAbs_EDGE); ex.More(); ex.Next()) {
        BRepAdaptor_Curve c(TopoDS::Edge(ex.Current()));
        GCPnts_QuasiUniformDeflection d(c, 0.01);
        if (!d.IsDone()) continue;
        Polyline2d pl;
        for (int k = 1; k <= d.NbPoints(); ++k) {
            const gp_Pnt p = d.Value(k);
            pl.push_back({p.X(), p.Y()});
            x0 = std::min(x0, p.X()); y0 = std::min(y0, p.Y());
            x1 = std::max(x1, p.X()); y1 = std::max(y1, p.Y());
        }
        te.outlines.push_back(std::move(pl));
    }
    if (te.outlines.empty()) throw std::runtime_error("Text enthaelt keine darstellbaren Zeichen");
    te.box[0] = x0; te.box[1] = y0; te.box[2] = x1; te.box[3] = y1;
    return g_texts.emplace(key, std::move(te)).first->second;
}

// Skizzenkoordinaten des Textes: skalieren, drehen, an den Einfuegepunkt schieben
gp_Trsf placement(const SketchGeometry& g, const SkEntity& e, double scale)
{
    gp_Trsf s, r, t;
    s.SetScale(gp::Origin(), scale);
    r.SetRotation(gp::OZ(), e.angle * M_PI / 180.0);
    const auto& p = g.points.at(static_cast<size_t>(e.p0));
    t.SetTranslation(gp_Vec(p.x, p.y, 0));
    return t * r * s;
}

} // namespace

TopoDS_Shape textFaces(const SketchGeometry& g, const SkEntity& e, const gp_Ax3& plane)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    double scale = 1;
    const TextEntry& te = entryFor(e, scale);
    gp_Trsf toPlane;
    toPlane.SetTransformation(plane, gp_Ax3());   // Skizzen-XY -> Raum
    return BRepBuilderAPI_Transform(te.faces, toPlane * placement(g, e, scale), true).Shape();
}

std::vector<Polyline2d> textOutlines(const SketchGeometry& g, const SkEntity& e)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    double scale = 1;
    const TextEntry* te = nullptr;
    try { te = &entryFor(e, scale); } catch (...) { return {}; }
    const gp_Trsf tr = placement(g, e, scale);
    std::vector<Polyline2d> out = te->outlines;
    for (auto& pl : out)
        for (auto& q : pl) {
            gp_Pnt p(q.first, q.second, 0);
            p.Transform(tr);
            q = {p.X(), p.Y()};
        }
    return out;
}

bool textBounds(const SketchGeometry& g, const SkEntity& e, double box[4])
{
    const auto outl = textOutlines(g, e);
    if (outl.empty()) return false;
    box[0] = box[1] = 1e300;
    box[2] = box[3] = -1e300;
    for (const auto& pl : outl)
        for (const auto& q : pl) {
            box[0] = std::min(box[0], q.first); box[1] = std::min(box[1], q.second);
            box[2] = std::max(box[2], q.first); box[3] = std::max(box[3], q.second);
        }
    return true;
}

} // namespace fw
