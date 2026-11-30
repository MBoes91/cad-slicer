#pragma once

#include "core/Feature.h"

#include <gp_Pnt.hxx>

#include <string>
#include <vector>

namespace fw {

// Gewindearten
enum class ThreadFamily { Metric, Pipe, Trapezoid, Round };
const char* threadFamilyName(ThreadFamily f);

struct ThreadSize {
    std::string name;  // z. B. "M8", "G1/4", "Tr12x3", "Rd20x1/8\""
    double d;          // Nenndurchmesser (Aussendurchmesser Bolzen)
    double pitch;      // Steigung
};
const std::vector<ThreadSize>& threadSizes(ThreadFamily f);
// Passende Groesse zum Durchmesser einer Zylinderflaeche. Bei Bohrungen passt
// sowohl der Nenndurchmesser als auch das Kernloch (d - P).
int bestThreadSize(ThreadFamily f, double diameter, bool internal);

// Echtes (modelliertes) Gewinde auf einer Zylinderflaeche: Bolzen aussen, Bohrung innen.
// Die Flaeche wird ueber einen Punkt gespeichert (wie bei der Wandung).
class ThreadFeature : public Feature {
public:
    enum class Mode {
        Standard,   // Normprofil (passt zu Metallschrauben/-muttern)
        Printable,  // 45-Grad-Flanken: druckt ohne Stuetzen (Gegenstueck ebenfalls so drucken)
        CoreOnly    // kein Gewinde: Kernloch bzw. Bolzen auf Nennmass zum Schneiden
    };
    explicit ThreadFeature(std::string name) : Feature(std::move(name)) {}

    FeatureType type() const override { return FeatureType::Thread; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    std::vector<ParamSlot> params() override;

    std::vector<gp_Pnt> faces;   // ein Punkt auf der Zylinderflaeche (hoechstens einer)
    ThreadFamily family = ThreadFamily::Metric;
    std::string size;            // leer = automatisch nach Durchmesser
    double pitch = 0;            // 0 = Normsteigung
    double length = 0;           // 0 = ganze Flaeche
    double offset = 0;           // Abstand vom Anfang der Flaeche
    bool flipStart = false;      // am anderen Ende der Flaeche beginnen
    bool leftHand = false;
    Mode mode = Mode::Standard;
    double clearance = 0.15;     // Spiel je Seite (radial)

    // Ergebnis der letzten Berechnung (fuer die Palette)
    struct Info {
        bool valid = false;
        bool internal = false;
        double faceDiameter = 0, faceLength = 0;
        ThreadSize size{"", 0, 0};
        double pitch = 0, length = 0;
        double minor = 0, major = 0;   // gedruckte Durchmesser
        std::string warning;
    };
    const Info& info() const { return m_info; }

private:
    mutable Info m_info;
    ParamRef m_refs[3];
};

} // namespace fw
