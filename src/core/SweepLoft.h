#pragma once

#include "core/Feature.h"
#include "core/Features.h"
#include "core/Sketch.h"

#include <gp_Pnt.hxx>

#include <vector>

namespace fw {

// Sweeping wie in Inventor: Profil einer Skizze entlang eines Pfades (Kurvenkette einer anderen Skizze).
class SweepFeature : public Feature, public ToolFeature {
public:
    enum class Orientation {
        Path,      // Profil dreht sich mit dem Pfad (bleibt senkrecht dazu)
        Parallel   // Profil behaelt seine Lage (nur verschoben)
    };
    SweepFeature(std::string name, SketchPtr profile, SketchPtr path)
        : Feature(std::move(name)), profile(std::move(profile)), path(std::move(path)) {}

    FeatureType type() const override { return FeatureType::Sweep; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override { return combine(body, tool(body), op); }
    TopoDS_Shape tool(const TopoDS_Shape& body) const override;
    BooleanOp toolOp() const override { return op; }
    bool uses(const Feature* o) const override { return o == profile.get() || o == path.get(); }

    SketchPtr profile, path;
    Orientation orientation = Orientation::Path;
    BooleanOp op = BooleanOp::Join;
    std::vector<gp_Pnt> picks;   // gewaehlte Profilbereiche, leer = Standardauswahl
};

// Erhebung (Loft): glatter oder gerader Uebergang durch die Profile mehrerer Skizzen.
class LoftFeature : public Feature, public ToolFeature {
public:
    explicit LoftFeature(std::string name) : Feature(std::move(name)) {}

    FeatureType type() const override { return FeatureType::Loft; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override { return combine(body, tool(body), op); }
    TopoDS_Shape tool(const TopoDS_Shape& body) const override;
    BooleanOp toolOp() const override { return op; }
    bool uses(const Feature* o) const override;

    std::vector<SketchPtr> sections;   // in Reihenfolge des Uebergangs
    bool ruled = false;                // gerade Flaechen zwischen den Querschnitten
    bool closed = false;               // letzter Querschnitt wieder zum ersten (Ring)
    BooleanOp op = BooleanOp::Join;
};

} // namespace fw
