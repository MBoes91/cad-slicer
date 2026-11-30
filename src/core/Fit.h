#pragma once

#include "core/Feature.h"

#include <gp_Pnt.hxx>

#include <string>
#include <vector>

namespace fw {

// Passungen fuer gedruckte Teile: wie viel groesser eine Bohrung bzw. wie viel
// kleiner ein Bolzen sein muss, damit das Gegenstueck fest sitzt, gleitet oder lose ist.
enum class FitKind { None = 0, Press = 1, Slide = 2, Loose = 3, Custom = 4 };

// Spiel als Durchmesser-Unterschied in mm (Bohrung minus Bolzen)
struct FitClearances {
    double press = 0.10;
    double slide = 0.30;
    double loose = 0.50;
    double of(FitKind k) const;
};

const char* fitName(FitKind k);
// Werte fuer neue Passungen (vom Kalibrier-Assistenten auf den Drucker abgestimmt)
FitClearances& fitDefaults();

// Passung: Zylinderflaechen (ueber einen Punkt gespeichert) um das Spiel aendern.
// Bohrungen werden um 'clearance' im Durchmesser groesser, Bolzen um 'clearance' kleiner.
class FitFeature : public Feature {
public:
    explicit FitFeature(std::string name) : Feature(std::move(name)) {}
    FeatureType type() const override { return FeatureType::Fit; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    std::vector<ParamSlot> params() override { return {{"c", "Spiel", &m_ref, &clearance, false}}; }

    std::vector<gp_Pnt> faces;
    FitKind kind = FitKind::Slide;
    double clearance = 0.30;

    // Ergebnis der letzten Berechnung (fuer die Palette)
    struct Item {
        bool hole = false;
        double nominal = 0, printed = 0; // Durchmesser
    };
    const std::vector<Item>& info() const { return m_info; }

private:
    ParamRef m_ref;
    mutable std::vector<Item> m_info;
};

} // namespace fw
