#pragma once

#include <string>
#include <vector>

namespace fw {

// Ereignis ab einer bestimmten Druckhoehe (wird vor der ersten Schicht
// ausgefuehrt, die vollstaendig ueber dieser Hoehe liegt).
enum class HeightEventType {
    Pause,          // Kopf parken, M0 (am Display fortsetzen)
    FilamentChange, // M600
    NozzleTemp,     // M104 S<value>
    BedTemp,        // M140 S<value>
    FanPercent,     // M106 S<value*2.55>
    SpeedPercent,   // M220 S<value>
    FlowPercent,    // M221 S<value>
    CustomGcode,    // freier G-Code
    RetractLength,  // Rueckzugslaenge in mm (z. B. fuer den Rueckzugstest)
    PressureAdvance // Linear Advance K (Marlin M900) bzw. Pressure Advance (Klipper)
};
const char* heightEventName(HeightEventType t);

struct HeightEvent {
    double z = 10.0;
    HeightEventType type = HeightEventType::Pause;
    double value = 0.0;
    std::string gcode;   // bei CustomGcode; bei Pause optional die Displaymeldung
    std::string color;   // bei FilamentChange: neue Filamentfarbe (#rrggbb, fuer die Vorschau)
};

enum class InfillPattern { Lines, Grid, Gyroid, Honeycomb, Cubic };
enum class SeamPosition { Nearest, Rear, Corner, Random, Point };
enum class SupportMode { None, Everywhere, BuildPlateOnly };
enum class IroningMode { Off, AllTops, TopmostOnly };

// Drucker- und Druckeinstellungen. Standardwerte: Creality Ender 3 V2
// (Marlin, Bowden-Extruder, 0,4-mm-Duese) mit PLA.
struct PrinterProfile {
    std::string name = "Ender 3 V2 - PLA Standard 0,2 mm";

    // Maschine
    double bedX = 220.0, bedY = 220.0, maxZ = 250.0;
    double nozzleDiameter = 0.4;
    std::string startGcode =
        "G28 ; Referenzfahrt\n"
        "G92 E0\n"
        "G1 Z2.0 F3000\n"
        "G1 X0.1 Y20 Z0.3 F5000.0 ; Reinigungslinie\n"
        "G1 X0.1 Y200.0 Z0.3 F1500.0 E15\n"
        "G1 X0.4 Y200.0 Z0.3 F5000.0\n"
        "G1 X0.4 Y20 Z0.3 F1500.0 E30\n"
        "G92 E0\n"
        "G1 Z2.0 F3000";
    std::string endGcode =
        "G91 ; relativ\n"
        "G1 E-2 F2700\n"
        "G1 E-2 Z0.2 F2400\n"
        "G1 X5 Y5 F3000\n"
        "G1 Z10\n"
        "G90 ; absolut\n"
        "G1 X0 Y{bed_y} ; Teil praesentieren\n"
        "M106 S0\n"
        "M104 S0\n"
        "M140 S0\n"
        "M84 X Y E";

    // Material
    double filamentDiameter = 1.75;
    double flowPercent = 100.0;
    double filamentDensity = 1.24;    // g/cm3
    double filamentCostPerKg = 20.0;  // EUR

    // Kosten (Kostenrechnung je Druck und je Teil)
    double printerWatts = 120.0;      // mittlere Leistungsaufnahme beim Drucken (Ender 3 V2 mit Heizbett ca. 100-150 W)
    double electricityPrice = 0.30;   // EUR/kWh
    double machineCostPerHour = 0.10; // Verschleiss und Abschreibung (Duese, Riemen, Druckbett), EUR je Stunde
    double costSurchargePercent = 0;  // Aufschlag, z. B. fuer Fehldrucke

    // Temperatur
    int nozzleTemp = 200;
    int nozzleTempFirstLayer = 205;
    int bedTemp = 60;
    int bedTempFirstLayer = 60;

    // Kuehlung
    int fanPercent = 100;
    int fanFromLayer = 2;          // 1-basiert
    // Mindestschichtzeit: kleine Schichten langsamer drucken, damit sie abkuehlen koennen
    double minLayerTime = 8.0;     // s (0 = aus)
    double minPrintSpeed = 10.0;   // mm/s, langsamer wird nie gedruckt

    // Qualitaet
    double layerHeight = 0.2;
    double firstLayerHeight = 0.2;
    double lineWidth = 0.4;
    // Variable Schichthoehe: fein an flachen Schraegen und Rundungen, grob an senkrechten Waenden
    bool adaptiveLayers = false;
    double adaptiveMinHeight = 0.08;
    double adaptiveMaxHeight = 0.28;
    double adaptiveDeviation = 0.08;   // erlaubte Stufenhoehe an schraegen Flaechen (mm)

    // Massgenauigkeit
    double elephantFoot = 0.2;         // erste Schicht um so viel nach innen ruecken (Elefantenfuss)
    double holeExpansion = 0.1;        // Loecher im Radius um so viel groesser drucken
    double holeMaxDiameter = 30.0;     // nur Loecher bis zu diesem Durchmesser
    double xyCompensation = 0.0;       // Aussenmasse groesser (+) oder kleiner (-)
    // Massstab je Achse in Prozent (aus gemessenen Teilen, z. B. Schrumpfung oder Riemenspannung)
    double scaleX = 100.0, scaleY = 100.0, scaleZ = 100.0;

    // Waende
    int perimeters = 2;
    // Vasenmodus: nach den Bodenschichten nur noch die Aussenwand als durchgehende Spirale (ohne Naht, ohne Deckel)
    bool vaseMode = false;
    bool outerWallFirst = false;
    // Duenne Waende: Bereiche schmaler als zwei Linien als eine Linie mit passender Breite drucken
    bool thinWalls = true;
    double thinMinWidth = 0.2;         // mm, schmaler wird nicht gedruckt
    // Fuzzy Skin: Aussenwand mit zufaelligem Zittern fuer eine raue, griffige Oberflaeche
    bool fuzzySkin = false;
    double fuzzyThickness = 0.3;       // mm, Ausschlag (gesamt)
    double fuzzyPointDist = 0.8;       // mm, mittlerer Abstand der Zitterpunkte
    bool fuzzyHoles = false;           // auch Loecher rau machen
    int seamPosition = static_cast<int>(SeamPosition::Nearest);
    double seamX = 110.0, seamY = 220.0; // Zielpunkt auf dem Bett fuer SeamPosition::Point

    // Deck-/Bodenschichten
    int topLayers = 4;
    int bottomLayers = 4;

    // Fuellung
    double infillDensity = 0.20;   // 0..1
    int infillPattern = static_cast<int>(InfillPattern::Lines);
    double infillAngle = 45.0;
    double infillOverlap = 0.15;   // Anteil der Linienbreite

    // Geschwindigkeiten in mm/s
    double printSpeed = 50.0;      // Fuellung
    double innerWallSpeed = 45.0;
    double outerWallSpeed = 30.0;
    double topBottomSpeed = 40.0;
    double firstLayerSpeed = 20.0;
    double travelSpeed = 150.0;

    // Rueckzug (Bowden)
    double retractLength = 5.0;
    double retractSpeed = 45.0;
    // Linear Advance (Marlin, M900 K) bzw. Pressure Advance (Klipper): gleicht den Druckaufbau in der Duese aus
    int pressureAdvanceMode = 0;       // 0 = aus, 1 = Marlin M900, 2 = Klipper
    double pressureAdvance = 0.0;      // K-Wert (Marlin Bowden typ. 0,3–1,0) bzw. Sekunden (Klipper Bowden 0,3–0,9)
    double retractMinTravel = 1.5;
    double zHop = 0.0;
    // Fahrwege innerhalb des Teils (Combing): kein Rueckzug, keine Faeden auf der Oberflaeche
    bool combing = true;
    double combMaxNoRetract = 30.0;    // mm; laengere Fahrwege im Teil ziehen trotzdem zurueck (0 = immer ohne)

    // Haftung
    int skirtLoops = 2;
    double skirtDistance = 5.0;
    double brimWidth = 0.0;

    // Stuetzen
    int supportMode = static_cast<int>(SupportMode::None);
    double supportAngle = 50.0;        // Grad von der Senkrechten
    double supportDensity = 0.15;      // 0..1
    double supportXYDistance = 0.8;    // mm
    int supportZGapLayers = 1;
    double supportSpeed = 50.0;
    double supportMinArea = 1.0;       // mm2
    int supportType = 0;               // 0 = Linien, 1 = Baum
    double treeBranchAngle = 40.0;     // Grad von der Senkrechten, so schraeg duerfen Aeste laufen
    double treeTipDiameter = 1.0;      // mm, Astspitze unter dem Ueberhang
    double treeMaxDiameter = 8.0;      // mm, dickster Stamm

    // Glaetten (Ironing): Oberseiten mit der heissen Duese und wenig Material nachfahren
    int ironingMode = static_cast<int>(IroningMode::Off);
    double ironingFlowPercent = 12.0;  // % einer normalen Linie
    double ironingSpacing = 0.1;       // mm
    double ironingSpeed = 15.0;        // mm/s

    // Ueberhaenge: Wandabschnitte, die steiler als overhangAngle ueber die Schicht darunter ragen
    bool overhangDetect = true;
    double overhangAngle = 45.0;       // Grad von der Senkrechten
    double overhangSpeed = 15.0;       // mm/s
    int overhangFan = 100;             // %

    // Bruecken (Flaechen ueber Luft, nur an den Enden aufliegend)
    bool bridgeDetect = true;
    double bridgeSpeed = 25.0;         // mm/s
    int bridgeFan = 100;               // %
    double bridgeFlowPercent = 95.0;   // % des normalen Flusses

    // Pause / Filamentwechsel
    double pauseParkX = 0.0, pauseParkY = 200.0, pauseLiftZ = 10.0;

    // Hoehen-Ereignisse
    std::vector<HeightEvent> events;
    std::string startColor = "#e8e8e8"; // Filamentfarbe zu Beginn (Vorschau bei Farbwechseln)
};

// Mitgelieferte Profile fuer den Ender 3 V2.
std::vector<PrinterProfile> builtinProfiles();

} // namespace fw
