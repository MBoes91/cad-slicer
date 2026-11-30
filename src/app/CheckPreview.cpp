#include "app/CheckPreview.h"

#include <BRep_Builder.hxx>
#include <Poly_Triangulation.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>

#include <gp_Vec.hxx>

#include <TopExp_Explorer.hxx>

#include <map>

namespace CheckPreview {

Quantity_Color colorOf(fw::CheckClass c)
{
    auto rgb = [](double r, double g, double b) { return Quantity_Color(r, g, b, Quantity_TOC_sRGB); };
    switch (c) {
    case fw::CheckClass::Ok: return rgb(0.74, 0.78, 0.84);
    case fw::CheckClass::Bed: return rgb(0.25, 0.55, 0.95);
    case fw::CheckClass::Overhang: return rgb(0.97, 0.55, 0.10);
    case fw::CheckClass::Warn: return rgb(0.98, 0.86, 0.22);
    case fw::CheckClass::Thin: return rgb(0.90, 0.16, 0.14);
    case fw::CheckClass::SmallHole: return rgb(0.66, 0.32, 0.88);
    }
    return rgb(1, 1, 1);
}

Handle(AIS_ColoredShape) build(const fw::PrintCheckResult& r, const TopoDS_Shape& body)
{
    // Je Klasse eine Netzflaeche (Dreiecke ohne gemeinsame Knoten: flach schattiert)
    std::map<fw::CheckClass, std::vector<size_t>> byClass;
    for (size_t i = 0; i < r.cls.size(); ++i) byClass[r.cls[i]].push_back(i);
    TopoDS_Compound comp;
    BRep_Builder b;
    b.MakeCompound(comp);
    std::vector<std::pair<TopoDS_Face, fw::CheckClass>> faces;
    for (const auto& [c, idx] : byClass) {
        Handle(Poly_Triangulation) tri = new Poly_Triangulation(static_cast<int>(3 * idx.size()), static_cast<int>(idx.size()), false);
        tri->AddNormals();
        int node = 1, t = 1;
        for (size_t i : idx) {
            const gp_Pnt& a = r.points[3 * i];
            gp_Vec nv = gp_Vec(a, r.points[3 * i + 1]).Crossed(gp_Vec(a, r.points[3 * i + 2]));
            const gp_Dir n = nv.Magnitude() > 1e-14 ? gp_Dir(nv) : gp_Dir(0, 0, 1);
            for (int k = 0; k < 3; ++k) {
                tri->SetNode(node + k, r.points[3 * i + static_cast<size_t>(k)]);
                tri->SetNormal(node + k, n);
            }
            tri->SetTriangle(t++, Poly_Triangle(node, node + 1, node + 2));
            node += 3;
        }
        TopoDS_Face f;
        b.MakeFace(f, tri);
        b.Add(comp, f);
        faces.emplace_back(f, c);
    }
    // Kanten des Koerpers darueber, damit die Form lesbar bleibt
    TopoDS_Compound edges;
    b.MakeCompound(edges);
    for (TopExp_Explorer ex(body, TopAbs_EDGE); ex.More(); ex.Next()) b.Add(edges, ex.Current());
    b.Add(comp, edges);
    Handle(AIS_ColoredShape) ais = new AIS_ColoredShape(comp);
    ais->SetCustomColor(edges, Quantity_Color(0.15, 0.17, 0.20, Quantity_TOC_sRGB));
    ais->SetCustomWidth(edges, 1.2);
    ais->SetMaterial(Graphic3d_NameOfMaterial_Steel);
    for (const auto& [f, c] : faces) ais->SetCustomColor(f, colorOf(c));
    return ais;
}

} // namespace CheckPreview
