#include "core/Emboss.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRep_Builder.hxx>
#include <Bnd_Box.hxx>
#include <ShapeUpgrade_UnifySameDomain.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace fw {

namespace {

// Liegt Material auf der Seite +n der Profilmitte?
bool materialOn(const TopoDS_Shape& body, const TopoDS_Shape& profile, const gp_Dir& n, double depth)
{
    if (body.IsNull()) return false;
    Bnd_Box bb;
    BRepBndLib::Add(profile, bb);
    if (bb.IsVoid()) return false;
    double x0, y0, z0, x1, y1, z1;
    bb.Get(x0, y0, z0, x1, y1, z1);
    const gp_Pnt c((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
    const double s = std::max(1e-3, std::min(depth / 2, 0.2));
    for (TopExp_Explorer ex(body, TopAbs_SOLID); ex.More(); ex.Next()) {
        BRepClass3d_SolidClassifier cls(ex.Current(), c.Translated(gp_Vec(n) * s), 1e-6);
        if (cls.State() == TopAbs_IN) return true;
    }
    return false;
}

TopoDS_Shape unified(const TopoDS_Shape& s)
{
    ShapeUpgrade_UnifySameDomain u(s, true, true, true);
    u.Build();
    return u.Shape();
}

} // namespace

TopoDS_Shape EmbossFeature::tool(const TopoDS_Shape& body) const
{
    if (!sketch) throw std::runtime_error("Praegen ohne Skizze");
    if (depth <= 1e-6) throw std::runtime_error("Tiefe muss groesser als 0 sein");
    const TopoDS_Shape profile = sketch->profile(picks);
    gp_Dir n = sketch->plane().Direction();
    // Automatische Richtung: erhaben vom Material weg, vertieft hinein, beides zum Material hin
    const bool plus = materialOn(body, profile, n, depth), minus = materialOn(body, profile, n.Reversed(), depth);
    if (mode == Mode::Raise) { if (plus && !minus) n.Reverse(); }
    else if (!plus && minus) n.Reverse();
    if (flip) n.Reverse();
    m_dir = n;
    return BRepPrimAPI_MakePrism(profile, gp_Vec(n) * depth).Shape();
}

TopoDS_Shape EmbossFeature::apply(const TopoDS_Shape& body) const
{
    const TopoDS_Shape t = tool(body);
    if (body.IsNull()) {
        if (mode == Mode::Engrave) throw std::runtime_error("Gravieren braucht einen vorhandenen Koerper");
        return t;
    }
    switch (mode) {
    case Mode::Raise: return unified(BRepAlgoAPI_Fuse(body, t).Shape());
    case Mode::Engrave: {
        const TopoDS_Shape r = BRepAlgoAPI_Cut(body, t).Shape();
        return unified(r);
    }
    case Mode::Both: {
        // Wo Material ist, wird graviert, wo keins ist, erhaben aufgesetzt
        const TopoDS_Shape outside = BRepAlgoAPI_Cut(t, body).Shape();
        const TopoDS_Shape cut = BRepAlgoAPI_Cut(body, t).Shape();
        return unified(BRepAlgoAPI_Fuse(cut, outside).Shape());
    }
    }
    return body;
}

} // namespace fw
