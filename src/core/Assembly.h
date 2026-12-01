#pragma once

#include <TopoDS_Shape.hxx>
#include <gp_Ax1.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <string>
#include <vector>

namespace fw {

// Baugruppe (wie .iam): Bauteile aus .fwpart-Dateien, je mit Lage (Transformation),
// verbunden ueber Abhaengigkeiten. Das erste Bauteil ist ueblicherweise fixiert.
struct Component {
    std::string name;       // z. B. "Halter:1"
    std::string file;       // Pfad der .fwpart-Datei (relativ zur Baugruppe oder absolut)
    gp_Trsf trsf;           // Lage in der Baugruppe
    bool grounded = false;  // fixiert: wird von Abhaengigkeiten nicht bewegt
    TopoDS_Shape shape;     // Koerper in Bauteil-Koordinaten (nach dem Laden)
    std::string error;      // Ladefehler
    gp_Vec explode;         // von Hand gesetzter Versatz in der Explosionsansicht
    TopoDS_Shape placed() const;
};

// Passend: Flaechen gegeneinander (Normalen entgegengesetzt) bzw. Achsen fluchtend;
// Fluchtend: Flaechen in einer Ebene, Normalen gleich; Einfuegen: Kreiskanten mit gemeinsamer Achse und Mitte.
enum class MateType { Mate = 0, Flush = 1, Insert = 2 };
const char* mateTypeName(MateType t);

struct AssemblyConstraint {
    std::string name;
    MateType type = MateType::Mate;
    int a = -1, b = -1;   // Bauteile
    gp_Pnt pa, pb;        // Punkt auf Flaeche bzw. Kante, in Bauteil-Koordinaten
    bool edgeA = false, edgeB = false;
    double offset = 0;    // Abstand
    bool flip = false;    // Richtung umkehren (bei Einfuegen/Achsen)
    bool suppressed = false;
    // Gelenk/Antrieb: Bewegungsbereich (Schieben = Abstand in mm, Drehen = Winkel in Grad um die Achse)
    enum class Motion { Slide = 0, Rotate = 1 };
    bool drive = false;
    Motion motion = Motion::Slide;
    double lo = 0, hi = 10;
};

// Geometrie einer Auswahl in Welt-Koordinaten
struct MateGeom {
    enum Kind { None, Plane, Axis, Circle } kind = None;
    gp_Pnt p;     // Punkt (Ebene), Achspunkt bzw. Kreismitte
    gp_Dir d;     // Normale (aussen) bzw. Achsrichtung
};
MateGeom mateGeometry(const Component& c, const gp_Pnt& localPoint, bool edge);

class Assembly {
public:
    std::string name = "Baugruppe1";
    std::vector<Component> components;
    std::vector<AssemblyConstraint> constraints;

    // Bauteile aus ihren Dateien laden (Pfade relativ zu baseDir)
    void loadAll(const std::string& baseDir);
    static bool loadComponent(Component& c, const std::string& baseDir);

    // Abhaengigkeiten erfuellen, indem nicht fixierte Bauteile bewegt werden.
    // Gibt false zurueck, wenn eine Abhaengigkeit nicht erfuellt werden kann (error nennt sie).
    bool solve(std::string* error = nullptr);
    // Wie gut ist eine Abhaengigkeit erfuellt (0 = genau)?
    double residual(const AssemblyConstraint& c) const;

    TopoDS_Shape compound() const;

    // Explosionsansicht: t = 0 (zusammengebaut) bis 1 (ganz auseinander). Automatischer Versatz
    // (mode 0 = entlang der Abhaengigkeiten vom fixierten Teil weg, 1 = radial vom Mittelpunkt,
    // 2 = nur Z, 3 = nur X, 4 = nur Y), mal spread, plus der von Hand gesetzte Versatz je Bauteil.
    double explodeSpread = 1.0;
    int explodeMode = 0;
    std::vector<gp_Vec> autoExplode() const;
    gp_Trsf explodedTrsf(size_t i, double t) const;
    TopoDS_Shape explodedCompound(double t) const;

    // Bewegung: Abhaengigkeit ci auf Wert value fahren (Schieben: Abstand; Drehen: Winkel ab
    // Ausgangslage base, die Lagen aller Bauteile vor Beginn). Gibt das bewegte Bauteil zurueck (-1 = Fehler).
    int driveTo(size_t ci, double value, const std::vector<gp_Trsf>& base, std::string* error = nullptr);
    // Ueberschneidungsvolumen zweier Bauteile (0 = keine Beruehrung im Inneren)
    double clashVolume(size_t a, size_t b) const;
    std::string nextComponentName(const std::string& base) const;

    // Dateiformat .fwasm; Pfade werden relativ zu baseDir gespeichert, wenn moeglich
    std::string toText(const std::string& baseDir) const;
    bool fromText(const std::string& text, std::string* error = nullptr);
};

} // namespace fw
