#pragma once

#include "slicer/PrinterProfile.h"

#include <TopoDS_Shape.hxx>

#include <string>
#include <vector>

namespace fw {

// Kalibrier-Assistent: Testdrucke mit passendem Profil erzeugen und aus dem
// Ergebnis die richtigen Einstellungen berechnen.
struct CalibrationSection {
    double z0 = 0, z1 = 0;  // Hoehenbereich des Abschnitts
    double value = 0;       // Temperatur bzw. Rueckzugslaenge in diesem Abschnitt
    std::string label;      // z. B. "215 °C"
};

struct CalibrationPrint {
    std::string name;
    TopoDS_Shape shape;
    PrinterProfile profile;              // Profil fuer genau diesen Testdruck (mit Hoehen-Ereignissen)
    std::vector<CalibrationSection> sections; // von unten nach oben
};

// Temperaturturm: je Temperatur ein Block mit Bruecke und Ueberhang, die Temperatur ist vorne eingepraegt.
// Unten die hoechste Temperatur, nach oben in Schritten kuehler.
CalibrationPrint temperatureTower(const PrinterProfile& base, int hottest, int coldest, int step);

// Rueckzugstest: zwei Saeulen, zwischen denen die Duese hin und her faehrt; je Abschnitt eine laengere Rueckzugslaenge.
CalibrationPrint retractionTest(const PrinterProfile& base, double from, double to, double step);

// Linear/Pressure-Advance-Turm: hohles Viereck mit scharfen Ecken, schnell gedruckt; je 5-mm-Abschnitt
// ein hoeherer Wert (Kerben zaehlen). mode: 1 = Marlin M900, 2 = Klipper.
CalibrationPrint pressureAdvanceTower(const PrinterProfile& base, int mode, double from, double to, double step);

// Flusstest: Hohlwuerfel mit genau zwei Wandlinien, ohne Deckel und ohne Fuellung.
CalibrationPrint flowCube(const PrinterProfile& base);
// Erwartete Wandstaerke des Flusstests (zwei Linienbreiten)
double flowCubeWall(const PrinterProfile& p);
// Neuer Fluss in Prozent aus der gemessenen Wandstaerke
double flowFromMeasurement(double currentFlowPercent, double expectedWall, double measuredWall);

// Massstab: Kreuz mit langen Armen in X und Y und einem Turm in der Mitte fuer Z.
// Soll-Masse: size x size x height (Arme 'size' lang, Turm 'height' hoch).
CalibrationPrint scaleCross(const PrinterProfile& base, double size = 80, double height = 20);
// Neuer Massstab in Prozent: mit 'currentPercent' gedruckt, Soll 'nominal', gemessen 'measured'
double scaleFromMeasurement(double currentPercent, double nominal, double measured);

// Passungstest: Platte mit sechs Bohrungen Ø10 (+0,0 … +0,5 mm, Ziffer = Zehntel) und ein Bolzen Ø10
CalibrationPrint fitTest(const PrinterProfile& base);
// Spiel (Durchmesser) der Bohrung Nummer i (0..5) im Passungstest
double fitTestClearance(int i);

// E-Schritte: Wenn 'requested' mm angefordert und 'measured' mm eingezogen wurden
double eStepsFromMeasurement(double currentSteps, double requested, double measured);
// G-Code, der 'length' mm Filament langsam durch die heisse Duese foerdert
std::string eStepsTestGcode(int nozzleTemp, double length);
// G-Code, der neue E-Schritte setzt und im EEPROM speichert
std::string eStepsSaveGcode(double steps);

} // namespace fw
