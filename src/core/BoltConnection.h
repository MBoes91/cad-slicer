#pragma once
// Schraubverbindungs-Assistent: aus Gewinde, Kopfform, Gegenstueck und Materialstaerke
// die passende Bohrung (inkl. Kopfsenkung und Muttertasche), die Normschraubenlaenge
// und die Stueckliste bestimmen.
#include <string>
#include <vector>

namespace fw {

struct BoltJoint {
    enum class Head { Socket, Countersunk, Hex };          // ISO 4762, ISO 10642, ISO 4017
    enum class Mate { NutPocket, NutOutside, HeatInsert, Plastic };
    std::string size = "M3";
    Head head = Head::Socket;
    Mate mate = Mate::NutPocket;
    bool sinkHead = true;                                    // Kopf versenken (Zylinder-/Sechskantkopf)
};

struct BoltPlan {
    // Bohrung (Werte fuer HoleFeature)
    int holeKind = 0;            // HoleFeature::Kind: 0 einfach, 1 Senkung, 2 Kegelsenkung
    double diameter = 0, depth = 0;
    bool through = true;
    double cbDiameter = 0, cbDepth = 0, csDiameter = 0;
    bool flatBottom = false;
    bool exitPocket = false;
    double exitWidth = 0, exitDepth = 0;
    // Schraube
    double headSink = 0;         // Tiefe der Kopfauflage unter der Oberflaeche
    double neededLength = 0;     // rechnerisch noetige Schraubenlaenge (0 = haengt vom Gegenteil ab)
    double screwLength = 0;      // gewaehlte Normlaenge (0 = keine passend)
    double protrusion = 0;       // Ueberstand ueber die Austrittsflaeche (negativ = endet im Teil)
    std::vector<std::string> bom; // Stueckliste, z. B. "4 x ISO 4762 M3x16"
    std::string note;            // Hinweise und Warnungen (deutsch)
    bool ok = true;              // false: so nicht ausfuehrbar (Hinweis in note)
};

// thickness: Materialstaerke entlang der Bohrachse (mm), count: Anzahl Schraubstellen
BoltPlan planBolt(const BoltJoint& j, double thickness, int count);

} // namespace fw
