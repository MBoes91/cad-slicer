#pragma once

#include "core/Features.h"
#include "core/Sketch.h"
#include "core/WorkFeatures.h"

#include <gp_Pnt.hxx>

#include <vector>

namespace fw {

// Rippe wie in Inventor: offene Skizzenlinie wird mit Dicke bis zum Koerper verlaengert.
class RibFeature : public Feature, public ToolFeature {
public:
    enum class Direction {
        Parallel,       // in der Skizzenebene bis zum Koerper (Dicke quer zur Skizze), z. B. Stuetzrippe im Winkel
        Perpendicular   // senkrecht zur Skizzenebene bis zum Koerper (Dicke in der Ebene), z. B. Rippen auf einem Boden
    };
    RibFeature(std::string name, SketchPtr sketch) : Feature(std::move(name)), sketch(std::move(sketch)) {}

    FeatureType type() const override { return FeatureType::Rib; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    TopoDS_Shape tool(const TopoDS_Shape& body) const override;
    BooleanOp toolOp() const override { return BooleanOp::Join; }
    std::vector<ParamSlot> params() override { return {{"t", "Dicke", &m_ref, &thickness, false}}; }
    bool uses(const Feature* o) const override { return o == sketch.get(); }

    SketchPtr sketch;
    double thickness = 2.0;
    Direction direction = Direction::Parallel;

private:
    ParamRef m_ref;
};

// Flaechenverjuengung (Formschraege): Seitenflaechen gegen die Zugrichtung neigen.
// Feste Ebene: Ursprungs- oder Arbeitsebene bzw. ebene Flaeche, ihre Normale ist die Zugrichtung.
class DraftFeature : public Feature {
public:
    explicit DraftFeature(std::string name) : Feature(std::move(name)) {}

    FeatureType type() const override { return FeatureType::Draft; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    std::vector<ParamSlot> params() override { return {{"a", "Winkel", &m_ref, &angle, true}}; }
    bool uses(const Feature* o) const override { return fixedPlane.kind == GeomRef::Kind::Work && fixedPlane.work.get() == o; }

    std::vector<gp_Pnt> faces;             // Punkte auf den zu neigenden Flaechen
    GeomRef fixedPlane = GeomRef::originRef(0);
    double angle = 3.0;                    // Grad
    bool flip = false;                     // Zugrichtung umkehren

private:
    ParamRef m_ref;
};

} // namespace fw
