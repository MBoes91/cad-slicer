#pragma once

#include "core/ModifyFeatures.h"

#include <TopoDS_Shape.hxx>

#include <gp_Pnt.hxx>

#include <string>
#include <vector>

namespace fw {

class PartDocument;

// Blech: Lasche (Flansch) an geraden Kanten einer Blechplatte. Die Blechdicke ergibt
// sich aus der schmalen Stirnflaeche an der Kante. Biegung mit Innenradius und K-Faktor;
// in der Abwicklung wird statt der Biegung die Biegezugabe gerade angesetzt.
class FlangeFeature : public EdgeFeature {
public:
    explicit FlangeFeature(std::string name, double length = 10) : EdgeFeature(std::move(name), length) {}
    FeatureType type() const override { return FeatureType::Flange; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    std::vector<ParamSlot> params() override;

    double angle = 90;    // Biegewinkel in Grad
    double radius = 2;    // Innenradius
    double kFactor = 0.44;
    bool flip = false;    // Biegung zur anderen Seite
protected:
    const char* sizeLabel() const override { return "Laenge"; }
private:
    ParamRef m_angleRef, m_radiusRef;
};

// Biegezugabe (Laenge der neutralen Faser in der Biegung)
double bendAllowance(double angleDeg, double radius, double thickness, double kFactor);

// Abwicklung des Bauteils: alle Laschen werden flach berechnet (nur Laschen an der
// Grundplatte bzw. an Kanten, die in der Abwicklung erhalten bleiben).
struct BendLine { gp_Pnt a, b; };
TopoDS_Shape flatPattern(const PartDocument& doc, std::string* error = nullptr, std::vector<BendLine>* bends = nullptr);

// Umriss der Abwicklung (groesste ebene Flaeche) als DXF (LINE-Elemente, mm)
bool writeFlatDxf(const TopoDS_Shape& flat, const std::string& path, const std::vector<BendLine>& bends = {});

} // namespace fw
