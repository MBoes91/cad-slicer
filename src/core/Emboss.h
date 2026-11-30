#pragma once

#include "core/Feature.h"
#include "core/Sketch.h"

#include <gp_Pnt.hxx>

#include <vector>

namespace fw {

// Praegen wie in Inventor: Skizzenprofil (meist Text) erhaben aufsetzen, vertieft
// gravieren oder beides (ab der Skizzenebene, je nachdem wo Material ist).
class EmbossFeature : public Feature, public ToolFeature {
public:
    enum class Mode {
        Raise,     // Von Flaeche praegen (erhaben)
        Engrave,   // Von Flaeche gravieren (vertieft)
        Both       // Von Ebene praegen/gravieren
    };
    EmbossFeature(std::string name, SketchPtr sketch) : Feature(std::move(name)), sketch(std::move(sketch)) {}

    FeatureType type() const override { return FeatureType::Emboss; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    TopoDS_Shape tool(const TopoDS_Shape& body) const override;
    BooleanOp toolOp() const override { return mode == Mode::Engrave ? BooleanOp::Cut : BooleanOp::Join; }
    std::vector<ParamSlot> params() override { return {{"depth", "Tiefe", &m_depthRef, &depth, false}}; }
    bool uses(const Feature* o) const override { return o == sketch.get(); }

    // Richtung, in die der Koerper erzeugt wird (nach der letzten Berechnung)
    gp_Dir lastDirection() const { return m_dir; }

    SketchPtr sketch;
    double depth = 1.0;
    Mode mode = Mode::Raise;
    bool flip = false;             // Richtung umkehren (sonst automatisch: erhaben vom Koerper weg, vertieft hinein)
    std::vector<gp_Pnt> picks;     // gewaehlte Profilbereiche, leer = alle

private:
    ParamRef m_depthRef;
    mutable gp_Dir m_dir;
};

} // namespace fw
