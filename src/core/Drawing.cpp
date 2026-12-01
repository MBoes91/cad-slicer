#include "core/Drawing.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepPrimAPI_MakeHalfSpace.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <Bnd_Box.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Pln.hxx>
#include <BRepLib.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <HLRAlgo_Projector.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <map>
#include <set>
#include <tuple>

namespace fw {

const char* drawingDirName(DrawingDir d)
{
    switch (d) {
    case DrawingDir::Front: return "Vorderansicht";
    case DrawingDir::Top: return "Draufsicht";
    case DrawingDir::Left: return "Seitenansicht von links";
    case DrawingDir::Right: return "Seitenansicht von rechts";
    case DrawingDir::Bottom: return "Untersicht";
    case DrawingDir::Back: return "Rückansicht";
    case DrawingDir::Iso: return "Isometrie";
    }
    return "";
}

namespace {

// Blickrichtung: Z zeigt zum Betrachter, X nach rechts auf dem Blatt
gp_Ax2 viewAxes(DrawingDir d)
{
    const gp_Pnt o(0, 0, 0);
    switch (d) {
    case DrawingDir::Front: return gp_Ax2(o, gp_Dir(0, -1, 0), gp_Dir(1, 0, 0));
    case DrawingDir::Back: return gp_Ax2(o, gp_Dir(0, 1, 0), gp_Dir(-1, 0, 0));
    case DrawingDir::Top: return gp_Ax2(o, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0));
    case DrawingDir::Bottom: return gp_Ax2(o, gp_Dir(0, 0, -1), gp_Dir(1, 0, 0));
    case DrawingDir::Left: return gp_Ax2(o, gp_Dir(-1, 0, 0), gp_Dir(0, -1, 0));
    case DrawingDir::Right: return gp_Ax2(o, gp_Dir(1, 0, 0), gp_Dir(0, 1, 0));
    case DrawingDir::Iso: return gp_Ax2(o, gp_Dir(1, -1, 1), gp_Dir(1, 1, 0));
    }
    return gp_Ax2();
}

void collect(const TopoDS_Shape& s, std::vector<std::vector<gp_Pnt2d>>& out, ProjectedView& v,
             std::map<std::tuple<long long, long long, long long>, double>* arcs, bool& first)
{
    if (s.IsNull()) return;
    BRepLib::BuildCurves3d(s);
    for (TopExp_Explorer ex(s, TopAbs_EDGE); ex.More(); ex.Next()) {
        const TopoDS_Edge e = TopoDS::Edge(ex.Current());
        double f, l;
        if (BRep_Tool::Curve(e, f, l).IsNull()) continue;
        BRepAdaptor_Curve c(e);
        std::vector<gp_Pnt2d> pts;
        if (c.GetType() == GeomAbs_Line) {
            const gp_Pnt a = c.Value(c.FirstParameter()), b = c.Value(c.LastParameter());
            pts = {gp_Pnt2d(a.X(), a.Y()), gp_Pnt2d(b.X(), b.Y())};
        } else {
            GCPnts_QuasiUniformDeflection d(c, 0.005);
            if (!d.IsDone() || d.NbPoints() < 2) continue;
            for (int i = 1; i <= d.NbPoints(); ++i) pts.emplace_back(d.Value(i).X(), d.Value(i).Y());
        }
        if (arcs && c.GetType() == GeomAbs_Circle) {
            const gp_Circ ci = c.Circle();
            const auto key = std::make_tuple(std::llround(ci.Location().X() * 1000), std::llround(ci.Location().Y() * 1000),
                                             std::llround(ci.Radius() * 1000));
            (*arcs)[key] += std::abs(c.LastParameter() - c.FirstParameter());
        }
        for (const auto& p : pts) {
            if (first) {
                v.xmin = v.xmax = p.X();
                v.ymin = v.ymax = p.Y();
                first = false;
            }
            v.xmin = std::min(v.xmin, p.X());
            v.xmax = std::max(v.xmax, p.X());
            v.ymin = std::min(v.ymin, p.Y());
            v.ymax = std::max(v.ymax, p.Y());
        }
        out.push_back(std::move(pts));
    }
}

} // namespace

ProjectedView projectView(const TopoDS_Shape& body, DrawingDir dir, bool withHidden)
{
    ProjectedView v;
    v.dir = dir;
    if (body.IsNull()) return v;
    Handle(HLRBRep_Algo) algo = new HLRBRep_Algo();
    algo->Add(body);
    algo->Projector(HLRAlgo_Projector(viewAxes(dir)));
    algo->Update();
    algo->Hide();
    HLRBRep_HLRToShape h(algo);
    bool first = true;
    std::map<std::tuple<long long, long long, long long>, double> arcs;
    auto* arcAcc = dir == DrawingDir::Iso ? nullptr : &arcs;
    collect(h.VCompound(), v.visible, v, arcAcc, first);
    collect(h.OutLineVCompound(), v.visible, v, arcAcc, first);
    collect(h.Rg1LineVCompound(), v.visible, v, nullptr, first);
    if (withHidden) {
        collect(h.HCompound(), v.hidden, v, arcAcc, first);
        collect(h.OutLineHCompound(), v.hidden, v, arcAcc, first);
    }
    // Doppelte gerade Kanten entfernen (verdeckt und sichtbar liefert HLR teils mehrfach;
    // zwei versetzt gestrichelte Linien sehen sonst wie eine durchgezogene aus)
    {
        auto key = [](const std::vector<gp_Pnt2d>& l) {
            auto r = [](double v) { return std::llround(v * 1000); };
            auto a = std::make_pair(r(l.front().X()), r(l.front().Y()));
            auto b = std::make_pair(r(l.back().X()), r(l.back().Y()));
            if (b < a) std::swap(a, b);
            return std::make_tuple(a.first, a.second, b.first, b.second, l.size());
        };
        std::set<std::tuple<long long, long long, long long, long long, size_t>> seen;
        auto dedupe = [&](std::vector<std::vector<gp_Pnt2d>>& lines) {
            std::vector<std::vector<gp_Pnt2d>> out;
            for (auto& l : lines)
                if (l.size() != 2 || seen.insert(key(l)).second) out.push_back(std::move(l));
            lines = std::move(out);
        };
        dedupe(v.visible);
        dedupe(v.hidden);
    }
    // Kreise, die zum groessten Teil zu sehen sind (Bohrung oder Bolzen in Achsrichtung)
    for (const auto& [key, span] : arcs) {
        if (span < 1.5 * M_PI) continue;
        DrawingCircle c;
        c.cx = static_cast<double>(std::get<0>(key)) / 1000.0;
        c.cy = static_cast<double>(std::get<1>(key)) / 1000.0;
        c.r = static_cast<double>(std::get<2>(key)) / 1000.0;
        bool dup = false;
        for (const auto& o : v.circles) dup = dup || (std::hypot(o.cx - c.cx, o.cy - c.cy) < 1e-3 && std::abs(o.r - c.r) < 1e-3);
        if (!dup) v.circles.push_back(c);
    }
    return v;
}

gp_Pnt2d projectPoint(DrawingDir dir, const gp_Pnt& p)
{
    const gp_Ax2 ax = viewAxes(dir);
    const gp_Vec v(ax.Location(), p);
    return gp_Pnt2d(v.Dot(gp_Vec(ax.XDirection())), v.Dot(gp_Vec(ax.YDirection())));
}

ProjectedView projectSection(const TopoDS_Shape& body, DrawingDir dir, const gp_Pnt& cut)
{
    ProjectedView v;
    v.dir = dir;
    if (body.IsNull()) return v;
    const gp_Ax2 ax = viewAxes(dir);
    const gp_Dir toViewer = ax.Direction();
    Bnd_Box bb;
    BRepBndLib::Add(body, bb);
    const double size = std::sqrt(bb.SquareExtent()) + 10;
    // Halbraum auf der Betrachterseite wegschneiden
    const gp_Pln pln(cut, toViewer);
    const TopoDS_Face big = BRepBuilderAPI_MakeFace(pln, -size, size, -size, size).Face();
    const TopoDS_Shape half = BRepPrimAPI_MakeHalfSpace(big, cut.Translated(gp_Vec(toViewer) * size)).Solid();
    BRepAlgoAPI_Cut op(body, half);
    if (!op.IsDone()) return projectView(body, dir, false);
    const TopoDS_Shape rest = op.Shape();
    v = projectView(rest, dir, false);
    v.dir = dir;
    // Schnittflaechen: ebene Flaechen des Rests in der Schnittebene
    for (TopExp_Explorer fx(rest, TopAbs_FACE); fx.More(); fx.Next()) {
        const TopoDS_Face f = TopoDS::Face(fx.Current());
        BRepAdaptor_Surface su(f);
        if (su.GetType() != GeomAbs_Plane) continue;
        const gp_Pln fp = su.Plane();
        if (!fp.Axis().Direction().IsParallel(toViewer, 1e-6) || fp.Distance(cut) > 1e-4) continue;
        for (TopExp_Explorer wx(f, TopAbs_WIRE); wx.More(); wx.Next()) {
            std::vector<gp_Pnt2d> loop;
            for (BRepTools_WireExplorer we(TopoDS::Wire(wx.Current()), f); we.More(); we.Next()) {
                BRepAdaptor_Curve c(we.Current());
                std::vector<gp_Pnt> pts;
                if (c.GetType() == GeomAbs_Line) {
                    pts = {c.Value(c.FirstParameter()), c.Value(c.LastParameter())};
                } else {
                    GCPnts_QuasiUniformDeflection d(c, 0.005);
                    if (!d.IsDone()) continue;
                    for (int i = 1; i <= d.NbPoints(); ++i) pts.push_back(d.Value(i));
                }
                if (we.Orientation() == TopAbs_REVERSED) std::reverse(pts.begin(), pts.end());
                for (const auto& q : pts) {
                    const gp_Pnt2d q2 = projectPoint(dir, q);
                    if (loop.empty() || loop.back().Distance(q2) > 1e-6) loop.push_back(q2);
                }
            }
            if (loop.size() >= 3) v.section.push_back(std::move(loop));
        }
    }
    return v;
}

std::vector<double> edgePositions(const ProjectedView& v, bool xAxis, double minLen)
{
    std::vector<double> out;
    auto add = [&](double d) {
        for (double o : out)
            if (std::abs(o - d) < 0.05) return;
        out.push_back(d);
    };
    for (const auto& l : v.visible) {
        if (l.size() != 2) continue;
        const double dx = l[1].X() - l[0].X(), dy = l[1].Y() - l[0].Y();
        if (xAxis && std::abs(dx) < 1e-4 && std::abs(dy) >= minLen) add(l[0].X() - v.xmin);
        if (!xAxis && std::abs(dy) < 1e-4 && std::abs(dx) >= minLen) add(l[0].Y() - v.ymin);
    }
    std::sort(out.begin(), out.end());
    return out;
}

double standardScale(double need, double avail)
{
    static const double scales[] = {10, 5, 2, 1, 0.5, 0.2, 0.1, 0.05, 0.02};
    for (double s : scales)
        if (need * s <= avail) return s;
    return scales[std::size(scales) - 1];
}

std::string scaleText(double scale)
{
    char buf[32];
    if (scale >= 1) std::snprintf(buf, sizeof buf, "%g:1", scale);
    else std::snprintf(buf, sizeof buf, "1:%g", 1.0 / scale);
    return buf;
}

} // namespace fw
