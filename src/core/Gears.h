#pragma once
// Zahnrad- und Federgenerator: Stirnraeder (gerade, schraeg, Pfeilverzahnung) mit
// Evolventenprofil, Zahnstangen, Druckfedern und Spiralfedern als fertige Koerper.
#include <TopoDS_Shape.hxx>

#include <string>
#include <utility>
#include <vector>

namespace fw {

struct GearParams {
    double module = 1.0;          // Modul m in mm
    int teeth = 20;               // Zaehnezahl z
    double pressureAngle = 20;    // Eingriffswinkel in Grad
    double width = 8;             // Zahnbreite
    double helixAngle = 0;        // Schraegungswinkel in Grad (0 = geradverzahnt)
    bool herringbone = false;     // Pfeilverzahnung (Schraegung kehrt in der Mitte um)
    double backlash = 0.1;        // Flankenspiel: Zahndicke am Teilkreis wird um diesen Wert duenner
    double bore = 5;              // Bohrung (0 = keine)
    double boreFlat = 0;          // D-Abflachung: Abstand Flaeche-Mitte (0 = runde Bohrung), z. B. 2 fuer 5-mm-Motorwelle
    double hubDiameter = 0;       // Nabe (0 = keine)
    double hubHeight = 0;         // Nabenhoehe ueber der Zahnbreite
};

struct GearInfo {
    double pitchDiameter = 0;     // Teilkreis d = m*z
    double tipDiameter = 0;       // Kopfkreis
    double rootDiameter = 0;      // Fusskreis
    double baseDiameter = 0;      // Grundkreis
};
GearInfo gearInfo(const GearParams& p);

// Achsabstand zweier Stirnraeder gleichen Moduls (bei Schraegverzahnung mit Stirnmodul)
double gearCenterDistance(const GearParams& a, int teeth2);

// Geschlossene Stirnschnitt-Kontur (x, y) des Zahnkranzes, Zahn 0 zeigt nach +X
std::vector<std::pair<double, double>> gearProfile(const GearParams& p);

// Stirnrad um die Z-Achse von z=0 bis width (+ Nabe), wirft bei ungueltigen Werten
TopoDS_Shape makeGear(const GearParams& p);
// Gegenrad-Drehung (rad), damit es bei Achsabstand auf +X in die Luecken greift
double matingGearRotation(int teeth2);

struct RackParams {
    double module = 1.0;
    int teeth = 20;
    double pressureAngle = 20;
    double width = 8;             // in Z
    double height = 6;            // Ruecken unter dem Fusskreis
    double backlash = 0.1;
};
// Zahnstange entlang +X, Teilgerade bei y = 0, Zaehne nach +Y
TopoDS_Shape makeRack(const RackParams& p);

struct SpringParams {
    double outerDiameter = 20;
    double wire = 2;              // Draht-Ø bzw. Breite (radial) beim Rechteckquerschnitt
    double wireHeight = 2;        // Hoehe des Rechteckquerschnitts (axial)
    bool rectangular = false;     // fuer den 3D-Druck oft besser
    double length = 30;           // ungespannte Laenge
    double coils = 6;             // Windungen
    bool groundEnds = true;       // Enden plan geschliffen
    bool endRings = false;        // geschlossene Ringe an beiden Enden (druckt standfest)
    bool leftHand = false;
};
// Druckfeder um die Z-Achse von z=0 bis length
TopoDS_Shape makeCompressionSpring(const SpringParams& p);

struct SpiralSpringParams {
    double innerDiameter = 5;     // Bohrung des Innenrings (zum Aufstecken)
    double outerDiameter = 40;
    double strip = 0.8;           // Banddicke
    double turns = 4;
    double height = 5;
    double hubWall = 2;           // Wandstaerke Innenring
    bool outerLoop = true;        // Oese am aeusseren Ende
};
// Spiral- bzw. Uhrfeder in der XY-Ebene, z = 0 .. height
TopoDS_Shape makeSpiralSpring(const SpiralSpringParams& p);

} // namespace fw
