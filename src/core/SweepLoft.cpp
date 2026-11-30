#include "core/SweepLoft.h"

#include <BRepGProp.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>

#include <algorithm>
#include <stdexcept>

namespace fw {

TopoDS_Shape SweepFeature::tool(const TopoDS_Shape&) const
{
    if (!profile || !path) throw std::runtime_error("Sweeping braucht eine Profil- und eine Pfadskizze");
    if (profile == path) throw std::runtime_error("Profil und Pfad muessen in verschiedenen Skizzen liegen");
    const TopoDS_Wire spine = path->pathWire();
    const TopoDS_Shape prof = profile->profile(picks);
    const GeomFill_Trihedron mode = orientation == Orientation::Path ? GeomFill_IsCorrectedFrenet : GeomFill_IsFixed;
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    int n = 0;
    for (TopExp_Explorer ex(prof, TopAbs_FACE); ex.More(); ex.Next()) {
        BRepOffsetAPI_MakePipe pipe(spine, ex.Current(), mode, false);
        pipe.Build();
        if (!pipe.IsDone()) throw std::runtime_error("Sweeping fehlgeschlagen (Pfad zu eng gekruemmt fuer das Profil?)");
        b.Add(comp, pipe.Shape());
        ++n;
    }
    if (n == 0) throw std::runtime_error("Profilskizze enthaelt kein geschlossenes Profil");
    if (n == 1) {
        TopExp_Explorer ex(comp, TopAbs_SOLID);
        if (ex.More()) return ex.Current();
    }
    return comp;
}

bool LoftFeature::uses(const Feature* o) const
{
    return std::any_of(sections.begin(), sections.end(), [o](const SketchPtr& s) { return s.get() == o; });
}

TopoDS_Shape LoftFeature::tool(const TopoDS_Shape&) const
{
    if (sections.size() < 2) throw std::runtime_error("Erhebung braucht mindestens zwei Querschnitte");
    BRepOffsetAPI_ThruSections loft(true, ruled, 1e-6);
    loft.CheckCompatibility(true);
    for (const auto& s : sections) {
        if (!s) throw std::runtime_error("Querschnitt fehlt");
        // Groesste Flaeche der Skizze, ihre Aussenkontur ist der Querschnitt
        const TopoDS_Shape prof = s->profile();
        TopoDS_Face best;
        double area = -1;
        for (TopExp_Explorer ex(prof, TopAbs_FACE); ex.More(); ex.Next()) {
            GProp_GProps g;
            BRepGProp::SurfaceProperties(ex.Current(), g);
            if (g.Mass() > area) { area = g.Mass(); best = TopoDS::Face(ex.Current()); }
        }
        if (best.IsNull()) throw std::runtime_error("Skizze " + s->name() + " enthaelt kein geschlossenes Profil");
        loft.AddWire(BRepTools::OuterWire(best));
    }
    if (closed) {
        if (sections.size() < 3) throw std::runtime_error("Geschlossene Erhebung braucht mindestens drei Querschnitte");
        const TopoDS_Shape prof = sections.front()->profile();
        TopExp_Explorer ex(prof, TopAbs_FACE);
        loft.AddWire(BRepTools::OuterWire(TopoDS::Face(ex.Current())));
    }
    loft.Build();
    if (!loft.IsDone()) throw std::runtime_error("Erhebung fehlgeschlagen (Querschnitte passen nicht zusammen)");
    return loft.Shape();
}

} // namespace fw
