#pragma once

#include "core/Feature.h"

#include <gp_Ax1.hxx>
#include <gp_Ax3.hxx>
#include <gp_Pnt.hxx>

#include <string>

namespace fw {

// Bezug fuer Arbeitselemente: Ursprungsebene/-achse, anderes Arbeitselement
// oder Flaeche/Kante des Koerpers (ueber einen Punkt darauf gespeichert).
struct GeomRef {
    enum class Kind { Origin, Work, Face, Edge };
    Kind kind = Kind::Origin;
    int origin = 0;      // Ebenen: 0 XY, 1 XZ, 2 YZ; Achsen: 0 X, 1 Y, 2 Z
    FeaturePtr work;     // WorkPlaneFeature bzw. WorkAxisFeature
    gp_Pnt point;        // Punkt auf Flaeche bzw. Kante

    static GeomRef originRef(int i) { GeomRef r; r.origin = i; return r; }
    static GeomRef workRef(FeaturePtr f) { GeomRef r; r.kind = Kind::Work; r.work = std::move(f); return r; }
    static GeomRef faceRef(const gp_Pnt& p) { GeomRef r; r.kind = Kind::Face; r.point = p; return r; }
    static GeomRef edgeRef(const gp_Pnt& p) { GeomRef r; r.kind = Kind::Edge; r.point = p; return r; }
};

// Ebene bzw. Achse eines Bezugs im aktuellen Koerper; wirft bei ungeeignetem Bezug
gp_Ax3 resolvePlane(const GeomRef& r, const TopoDS_Shape& body);
gp_Ax1 resolveAxis(const GeomRef& r, const TopoDS_Shape& body);
gp_Ax3 originPlane(int i);
gp_Ax1 originAxis(int i);
const char* originPlaneName(int i);
const char* originAxisName(int i);

// Arbeitsebene: aendert den Koerper nicht, liefert aber eine Ebene fuer Skizzen,
// Spiegeln und weitere Arbeitselemente.
class WorkPlaneFeature : public Feature {
public:
    enum class Kind {
        Offset,    // parallel zu einer Ebene/Flaeche im Abstand
        Angle,     // um eine Achse/Kante gegen eine Ebene gedreht
        Midplane   // Mittelebene zwischen zwei Ebenen/Flaechen
    };
    explicit WorkPlaneFeature(std::string name, Kind kind = Kind::Offset) : Feature(std::move(name)), kind(kind) {}

    FeatureType type() const override { return FeatureType::WorkPlane; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    std::vector<ParamSlot> params() override;
    bool uses(const Feature* o) const override;

    // Lage nach der letzten Berechnung (Ursprung, Normale, X-Richtung)
    const gp_Ax3& frame() const { return m_frame; }
    // Berechnet die Lage zum gegebenen Koerper (wie apply, ohne Rueckgabe)
    void update(const TopoDS_Shape& body) const;
    bool isValid() const { return m_valid; }

    Kind kind;
    GeomRef plane = GeomRef::originRef(0);   // Offset/Angle: Bezugsebene; Midplane: erste Ebene
    GeomRef plane2 = GeomRef::originRef(1);  // Midplane: zweite Ebene
    GeomRef axis = GeomRef::originRef(0);    // Angle: Drehachse
    double distance = 10;
    double angle = 45;
    bool flip = false;                       // Normale umkehren
    bool visible = true;                     // im Grafikfenster anzeigen

private:
    mutable gp_Ax3 m_frame;
    mutable bool m_valid = false;
    ParamRef m_refs[2];
};

// Arbeitsachse: fuer runde Muster, Drehungen und Ebenen unter Winkel.
class WorkAxisFeature : public Feature {
public:
    enum class Kind {
        Reference,   // durch Zylinderflaeche, gerade Kante oder Ursprungsachse
        TwoPlanes    // Schnittlinie zweier Ebenen
    };
    explicit WorkAxisFeature(std::string name, Kind kind = Kind::Reference) : Feature(std::move(name)), kind(kind) {}

    FeatureType type() const override { return FeatureType::WorkAxis; }
    TopoDS_Shape apply(const TopoDS_Shape& body) const override;
    bool uses(const Feature* o) const override;

    const gp_Ax1& axis() const { return m_axis; }
    void update(const TopoDS_Shape& body) const;
    bool isValid() const { return m_valid; }
    // Laenge fuer die Anzeige (z. B. Hoehe des Zylinders), 0 = automatisch
    double displayLength() const { return m_length; }

    Kind kind;
    GeomRef ref = GeomRef::originRef(2);
    GeomRef plane2 = GeomRef::originRef(1);   // TwoPlanes: ref = erste, plane2 = zweite Ebene
    bool flip = false;
    bool visible = true;

private:
    mutable gp_Ax1 m_axis;
    mutable bool m_valid = false;
    mutable double m_length = 0;
};

using WorkPlanePtr = std::shared_ptr<WorkPlaneFeature>;
using WorkAxisPtr = std::shared_ptr<WorkAxisFeature>;

} // namespace fw
