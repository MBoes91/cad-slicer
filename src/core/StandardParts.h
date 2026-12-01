#pragma once

#include <TopoDS_Shape.hxx>

#include <string>
#include <vector>

namespace fw {

// Normteile (Inhaltscenter): Masstabellen nach ISO/DIN und Richtwerte fuer den 3D-Druck.
// Alle Teile stehen mit der Achse in Z; die Auflageflaeche (Kopfunterseite, Mutter-
// bzw. Scheibenunterseite) liegt in z = 0, der Schaft zeigt nach -Z.
struct MetricSize {
    const char* name;      // "M3"
    double d;              // Nenndurchmesser
    double clearance;      // Durchgangsbohrung mittel (ISO 273)
    double headD, headK;   // Zylinderschraube ISO 4762: Kopf-Ø, Kopfhoehe
    double socket;         // Innensechskant-Schluesselweite
    double hexS, hexK;     // Sechskantschraube ISO 4017: Schluesselweite, Kopfhoehe
    double cskD;           // Senkschraube ISO 10642: Kopf-Ø (90 Grad)
    double nutS, nutM;     // Sechskantmutter ISO 4032
    double washerD1, washerD2, washerH; // Scheibe ISO 7089
    double insertHole, insertLen, insertOD; // Einschmelzmutter (Richtwerte, 0 = keine)
};
const std::vector<MetricSize>& metricSizes();
const MetricSize* metricSize(const std::string& name);
// Uebliche Schraubenlaengen fuer eine Groesse
std::vector<double> screwLengths(const MetricSize& m);

struct BearingSize {
    const char* name;  // "608"
    double d, D, B;    // Innen-Ø, Aussen-Ø, Breite
};
const std::vector<BearingSize>& bearingSizes();

// Normteil-Arten
enum class StdKind {
    SocketScrew,     // ISO 4762 Zylinderschraube mit Innensechskant
    HexScrew,        // ISO 4017 Sechskantschraube
    CountersunkScrew,// ISO 10642 Senkschraube mit Innensechskant
    HexNut,          // ISO 4032 Sechskantmutter
    Washer,          // ISO 7089 Scheibe
    HeatInsert,      // Einschmelzmutter
    Magnet,          // Scheibenmagnet D x H
    Bearing          // Rillenkugellager
};
const char* stdKindName(StdKind k);   // "ISO 4762 Zylinderschraube"
const char* stdKindCategory(StdKind k); // "Schrauben"

// Beschreibung eines Normteils; als Text "norm:<kind>;<size>;<a>;<b>" in Baugruppen gespeichert
struct StdPartSpec {
    StdKind kind = StdKind::SocketScrew;
    std::string size = "M3";  // Gewinde bzw. Lagerbezeichnung
    double length = 10;       // Schraubenlaenge bzw. Magnet-Ø
    double height = 3;        // Magnethoehe
    std::string toText() const;
    static bool fromText(const std::string& text, StdPartSpec& out);
    std::string displayName() const; // z. B. "ISO 4762 M3x10"
};
bool isStdPartRef(const std::string& file);
TopoDS_Shape makeStdPart(const StdPartSpec& spec);

// Sechseck-Prisma (Schluesselweite s) um die Z-Achse von z0 bis z0+h
TopoDS_Shape hexPrism(double s, double z0, double h);

} // namespace fw
