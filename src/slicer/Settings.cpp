#include "slicer/Settings.h"

#include <cctype>
#include <cmath>
#include <iomanip>
#include <locale>
#include <stdexcept>
#include <sstream>

namespace fw {

const char* heightEventName(HeightEventType t)
{
    switch (t) {
    case HeightEventType::Pause: return "Pause";
    case HeightEventType::FilamentChange: return "Filamentwechsel (M600)";
    case HeightEventType::NozzleTemp: return "Düsentemperatur";
    case HeightEventType::BedTemp: return "Betttemperatur";
    case HeightEventType::FanPercent: return "Lüfter";
    case HeightEventType::SpeedPercent: return "Geschwindigkeit";
    case HeightEventType::FlowPercent: return "Fluss";
    case HeightEventType::CustomGcode: return "Eigener G-Code";
    case HeightEventType::RetractLength: return "Rückzugslänge";
    case HeightEventType::PressureAdvance: return "Linear/Pressure Advance";
    }
    return "?";
}

std::vector<PrinterProfile> builtinProfiles()
{
    std::vector<PrinterProfile> out;
    PrinterProfile standard;
    out.push_back(standard);

    PrinterProfile fine = standard;
    fine.name = "Ender 3 V2 - PLA Fein 0,12 mm";
    fine.layerHeight = 0.12;
    fine.topLayers = 6;
    fine.bottomLayers = 5;
    fine.printSpeed = 40;
    fine.innerWallSpeed = 35;
    fine.outerWallSpeed = 25;
    out.push_back(fine);

    PrinterProfile fast = standard;
    fast.name = "Ender 3 V2 - PLA Schnell 0,28 mm";
    fast.layerHeight = 0.28;
    fast.firstLayerHeight = 0.28;
    fast.topLayers = 3;
    fast.bottomLayers = 3;
    fast.infillDensity = 0.15;
    fast.printSpeed = 70;
    fast.innerWallSpeed = 60;
    fast.outerWallSpeed = 40;
    out.push_back(fast);

    PrinterProfile petg = standard;
    petg.name = "Ender 3 V2 - PETG Standard 0,2 mm";
    petg.nozzleTemp = 235;
    petg.nozzleTempFirstLayer = 240;
    petg.bedTemp = 75;
    petg.bedTempFirstLayer = 80;
    petg.fanPercent = 40;
    petg.fanFromLayer = 3;
    petg.printSpeed = 40;
    petg.innerWallSpeed = 35;
    petg.outerWallSpeed = 25;
    petg.retractLength = 6.0;
    petg.retractSpeed = 40;
    petg.filamentDensity = 1.27;
    out.push_back(petg);
    return out;
}

const std::vector<SettingDef>& settingDefs()
{
    using P = PrinterProfile;
    auto D = [](const char* key, const char* group, const char* label, double P::* m, double mn, double mx,
                const char* unit, bool expert = false, const char* tip = "", double scale = 1.0) {
        SettingDef s{key, group, label, SettingKind::Double, mn, mx, unit, expert, tip};
        s.d = m;
        s.displayScale = scale;
        return s;
    };
    auto I = [](const char* key, const char* group, const char* label, int P::* m, double mn, double mx,
                const char* unit, bool expert = false, const char* tip = "") {
        SettingDef s{key, group, label, SettingKind::Int, mn, mx, unit, expert, tip};
        s.i = m;
        return s;
    };
    auto B = [](const char* key, const char* group, const char* label, bool P::* m, bool expert = false,
                const char* tip = "") {
        SettingDef s{key, group, label, SettingKind::Bool, 0, 1, "", expert, tip};
        s.b = m;
        return s;
    };
    auto C = [](const char* key, const char* group, const char* label, int P::* m,
                std::vector<const char*> choices, bool expert = false, const char* tip = "") {
        SettingDef s{key, group, label, SettingKind::Choice, 0, static_cast<double>(choices.size() - 1), "", expert, tip, choices};
        s.i = m;
        return s;
    };
    auto T = [](const char* key, const char* group, const char* label, std::string P::* m, bool expert = true,
                const char* tip = "") {
        SettingDef s{key, group, label, SettingKind::Text, 0, 0, "", expert, tip};
        s.s = m;
        return s;
    };

    static const std::vector<SettingDef> defs = {
        D("layer_height", "Qualität", "Schichthöhe", &P::layerHeight, 0.04, 0.32, "mm", false,
          "Höhe jeder Schicht. Kleiner = feiner, aber langsamer. Für 0,4-mm-Düse sinnvoll: 0,08 bis 0,28 mm."),
        D("first_layer_height", "Qualität", "Höhe erste Schicht", &P::firstLayerHeight, 0.08, 0.4, "mm", false,
          "Eine etwas dickere erste Schicht haftet besser und gleicht Bettunebenheiten aus."),
        B("adaptive_layers", "Qualität", "Variable Schichthöhe", &P::adaptiveLayers, false,
          "Passt die Schichthöhe an die Form an: dünne Schichten an flachen Schrägen und Rundungen, "
          "dicke an senkrechten Wänden. Schöne Rundungen bei kürzerer Druckzeit. Die normale Schichthöhe gilt dann nicht."),
        D("adaptive_min", "Qualität", "Kleinste Schichthöhe", &P::adaptiveMinHeight, 0.04, 0.32, "mm", false),
        D("adaptive_max", "Qualität", "Größte Schichthöhe", &P::adaptiveMaxHeight, 0.04, 0.32, "mm", false,
          "Für 0,4-mm-Düse höchstens 0,28 bis 0,3 mm."),
        D("adaptive_deviation", "Qualität", "Erlaubte Stufung", &P::adaptiveDeviation, 0.01, 0.3, "mm", true,
          "Wie stark die Treppenstufen an Schrägen höchstens auftragen dürfen. Kleiner = feiner, aber mehr Schichten."),
        D("line_width", "Qualität", "Linienbreite", &P::lineWidth, 0.2, 0.8, "mm", true,
          "Breite einer extrudierten Linie. Meist gleich dem Düsendurchmesser."),

        I("perimeters", "Wände", "Anzahl Wandlinien", &P::perimeters, 1, 20, "", false,
          "Mehr Wände machen das Teil stabiler, besonders bei Schraubenlöchern."),
        B("outer_wall_first", "Wände", "Außenwand zuerst", &P::outerWallFirst, true,
          "Bessere Maßhaltigkeit außen, dafür schlechtere Überhänge."),
        C("seam_position", "Wände", "Z-Naht", &P::seamPosition, {"Kürzester Weg", "Hinten", "In Ecken", "Zufällig", "Zum Punkt"}, false,
          "Wo jede Wandlinie beginnt und endet; dort bleibt eine kleine Naht sichtbar. Kürzester Weg: am schnellsten. "
          "Hinten: auf der Rückseite gesammelt. In Ecken: versteckt in Innenecken bzw. scharfen Kanten, Schicht für Schicht übereinander. "
          "Zufällig: über den Umfang verteilt, keine sichtbare Linie (gut für runde Teile). Zum Punkt: möglichst nahe an X/Y unten."),
        B("thin_walls", "Wände", "Dünne Wände drucken", &P::thinWalls, false,
          "Stellen, die schmaler als zwei Linien sind (feine Rippen, kleine Schrift, spitze Ecken), werden als eine Linie "
          "mit genau passender Breite gedruckt, statt doppelt oder gar nicht."),
        D("thin_min_width", "Wände", "Dünnste Linie", &P::thinMinWidth, 0.1, 0.4, "mm", true,
          "Noch schmalere Stellen werden weggelassen."),
        B("vase_mode", "Wände", "Vasenmodus (Spirale)", &P::vaseMode, false,
          "Nach den Bodenschichten wird nur noch die Außenwand gedruckt, Z steigt dabei stetig an: keine Naht, keine Füllung, kein Deckel. Für Vasen, Becher und Hüllen."),
        B("fuzzy_skin", "Wände", "Fuzzy Skin (raue Oberfläche)", &P::fuzzySkin, false,
          "Die Außenwand zittert zufällig ein paar Zehntel hin und her: raue, griffige Oberfläche, die Schichtlinien und "
          "kleine Fehler versteckt. Gut für Griffe und Gehäuse. Die erste Schicht bleibt glatt."),
        D("fuzzy_thickness", "Wände", "Fuzzy-Ausschlag", &P::fuzzyThickness, 0.05, 1.5, "mm", false),
        D("fuzzy_point_dist", "Wände", "Fuzzy-Punktabstand", &P::fuzzyPointDist, 0.2, 5, "mm", true,
          "Kleiner = feiner und rauer, aber mehr G-Code."),
        B("fuzzy_holes", "Wände", "Fuzzy auch in Löchern", &P::fuzzyHoles, true,
          "Normalerweise bleiben Löcher glatt, damit Schrauben und Stifte passen."),
        D("seam_x", "Wände", "Naht-Punkt X", &P::seamX, -500, 1000, "mm", true, "Bettkoordinate für \"Zum Punkt\" (0 = links)."),
        D("seam_y", "Wände", "Naht-Punkt Y", &P::seamY, -500, 1000, "mm", true, "Bettkoordinate für \"Zum Punkt\" (220 = hinten)."),

        I("top_layers", "Deck-/Bodenschichten", "Deckschichten", &P::topLayers, 0, 50, "", false,
          "Anzahl geschlossener Schichten oben."),
        I("bottom_layers", "Deck-/Bodenschichten", "Bodenschichten", &P::bottomLayers, 0, 50, "", false,
          "Anzahl geschlossener Schichten unten."),
        D("top_bottom_speed", "Deck-/Bodenschichten", "Geschwindigkeit Deck/Boden", &P::topBottomSpeed, 5, 200, "mm/s", true),

        D("infill_density", "Füllung", "Fülldichte", &P::infillDensity, 0, 1, "%", false,
          "0 % = hohl, 100 % = massiv. Für Gebrauchsteile 20 bis 40 %.", 100.0),
        C("infill_pattern", "Füllung", "Muster", &P::infillPattern, {"Linien", "Gitter", "Gyroid", "Wabe", "Kubisch"}, false,
          "Linien: schnell, Richtung wechselt je Schicht. Gitter: beide Richtungen in jeder Schicht. "
          "Gyroid: geschwungene Wände, in alle Richtungen gleich stabil, gut für mechanisch belastete Teile. "
          "Wabe: Sechsecke, sehr steif bei wenig Material. Kubisch: schräg stehende Würfel, stabil in alle Richtungen und schnell."),
        D("infill_angle", "Füllung", "Winkel", &P::infillAngle, -90, 90, "°", true),
        D("infill_overlap", "Füllung", "Überlappung mit Wand", &P::infillOverlap, 0, 0.5, "%", true,
          "Wie weit die Füllung in die Wände ragt, damit sie gut verbunden ist.", 100.0),
        D("infill_speed", "Füllung", "Geschwindigkeit Füllung", &P::printSpeed, 5, 200, "mm/s"),

        D("outer_wall_speed", "Geschwindigkeit", "Außenwand", &P::outerWallSpeed, 5, 200, "mm/s"),
        D("inner_wall_speed", "Geschwindigkeit", "Innenwände", &P::innerWallSpeed, 5, 200, "mm/s"),
        D("first_layer_speed", "Geschwindigkeit", "Erste Schicht", &P::firstLayerSpeed, 5, 100, "mm/s"),
        D("travel_speed", "Geschwindigkeit", "Leerfahrt", &P::travelSpeed, 20, 300, "mm/s", true),

        I("nozzle_temp", "Temperatur", "Düse", &P::nozzleTemp, 150, 260, "°C", false,
          "Der Ender 3 V2 mit PTFE-Schlauch sollte dauerhaft nicht über 240 °C laufen."),
        I("nozzle_temp_first_layer", "Temperatur", "Düse erste Schicht", &P::nozzleTempFirstLayer, 150, 260, "°C"),
        I("bed_temp", "Temperatur", "Bett", &P::bedTemp, 0, 100, "°C"),
        I("bed_temp_first_layer", "Temperatur", "Bett erste Schicht", &P::bedTempFirstLayer, 0, 100, "°C"),

        I("fan_percent", "Kühlung", "Lüfterleistung", &P::fanPercent, 0, 100, "%"),
        I("fan_from_layer", "Kühlung", "Lüfter ab Schicht", &P::fanFromLayer, 1, 100, "", false,
          "Die ersten Schichten ohne Lüfter haften besser."),

        D("min_layer_time", "Kühlung", "Mindestschichtzeit", &P::minLayerTime, 0, 60, "s", false,
          "Wäre eine Schicht schneller fertig, wird sie langsamer gedruckt. So kühlt kleines oder spitzes Material ab, "
          "bevor die nächste Schicht kommt, und zerläuft nicht. 0 = aus."),
        D("min_print_speed", "Kühlung", "Langsamste Geschwindigkeit", &P::minPrintSpeed, 1, 50, "mm/s", true,
          "Untergrenze beim Verlangsamen."),

        D("retract_length", "Rückzug", "Rückzugslänge", &P::retractLength, 0, 10, "mm", false,
          "Gegen Fäden. Ender 3 V2 (Bowden): 4 bis 6 mm."),
        D("retract_speed", "Rückzug", "Rückzugsgeschwindigkeit", &P::retractSpeed, 5, 100, "mm/s"),
        D("retract_min_travel", "Rückzug", "Rückzug ab Leerweg", &P::retractMinTravel, 0, 20, "mm", true),
        C("pressure_advance_mode", "Rückzug", "Linear/Pressure Advance", &P::pressureAdvanceMode,
          {"Aus", "Marlin (M900 K)", "Klipper (SET_PRESSURE_ADVANCE)"}, false,
          "Gleicht den Druckaufbau in der Düse aus: sauberere Ecken, gleichmäßige Linien. Marlin braucht eine Firmware mit "
          "aktiviertem Linear Advance (Ender-3-V2-Originalfirmware: meist nicht). Wert mit Prüfen › Kalibrieren › Linear Advance ermitteln."),
        D("pressure_advance", "Rückzug", "K-Wert / Advance", &P::pressureAdvance, 0, 2, "", true,
          "Marlin K (Bowden meist 0,3–1,0) bzw. Klipper pressure_advance (Bowden meist 0,3–0,9)."),
        B("combing", "Rückzug", "Fahrwege im Teil (Combing)", &P::combing, false,
          "Leerfahrten bleiben innerhalb des Teils und umfahren Löcher und Aussparungen, statt über die Kante zu fahren. "
          "Innerhalb des Teils wird nicht zurückgezogen: weniger Fäden, weniger Verschleiß am Filament, schnellerer Druck."),
        D("comb_max_no_retract", "Rückzug", "Ohne Rückzug bis", &P::combMaxNoRetract, 0, 500, "mm", true,
          "Längere Fahrwege im Teil ziehen trotzdem zurück. 0 = innerhalb des Teils nie zurückziehen."),
        D("z_hop", "Rückzug", "Z-Sprung", &P::zHop, 0, 5, "mm", true,
          "Hebt die Düse bei Leerfahrten an, damit sie nicht über das Teil kratzt."),

        C("support_mode", "Stützen", "Stützstrukturen", &P::supportMode, {"Keine", "Überall", "Nur vom Druckbett"}, false,
          "\"Nur vom Druckbett\": keine Stützen, die auf dem Teil selbst stehen würden."),
        D("support_angle", "Stützen", "Überhangwinkel", &P::supportAngle, 0, 89, "°", false,
          "Flächen, die flacher als dieser Winkel (gemessen von der Senkrechten) überhängen, werden gestützt. Üblich: 45 bis 60°."),
        D("support_density", "Stützen", "Stützdichte", &P::supportDensity, 0.05, 1, "%", false,
          "Dichter = stabiler, aber schwerer zu entfernen.", 100.0),
        D("support_xy_distance", "Stützen", "Abstand zum Teil (seitlich)", &P::supportXYDistance, 0, 5, "mm", true),
        I("support_z_gap_layers", "Stützen", "Abstand zum Teil (Schichten oben)", &P::supportZGapLayers, 0, 5, "", true,
          "Luft zwischen Stütze und Teil, damit sich die Stütze leicht lösen lässt."),
        D("support_speed", "Stützen", "Geschwindigkeit Stützen", &P::supportSpeed, 5, 200, "mm/s", true),
        D("support_min_area", "Stützen", "Kleinste Stützfläche", &P::supportMinArea, 0, 50, "mm²", true,
          "Kleinere Überhangflächen werden nicht gestützt."),
        C("support_type", "Stützen", "Stützenart", &P::supportType, {"Linien", "Baum"}, false,
          "Baum: dünne Äste unter dem Überhang, die nach unten zu Stämmen zusammenwachsen und dem Teil ausweichen. "
          "Spart Material und lässt sich leichter entfernen."),
        D("tree_branch_angle", "Stützen", "Astwinkel (Baum)", &P::treeBranchAngle, 10, 70, "°", true,
          "So schräg dürfen Äste laufen, um zusammenzuwachsen oder dem Teil auszuweichen."),
        D("tree_tip_diameter", "Stützen", "Astspitze (Baum)", &P::treeTipDiameter, 0.4, 5, "mm", true),
        D("tree_max_diameter", "Stützen", "Stammdurchmesser max. (Baum)", &P::treeMaxDiameter, 2, 20, "mm", true),

        C("ironing", "Glätten", "Oberseiten glätten", &P::ironingMode, {"Aus", "Alle Oberseiten", "Nur oberste Fläche"}, false,
          "Fährt Oberseiten nach dem Drucken noch einmal mit der heißen Düse und sehr wenig Material in engen Bahnen ab. "
          "Das schließt Rillen und Lücken und gibt glatte, fast glänzende Flächen. Kostet etwas Zeit."),
        D("ironing_flow", "Glätten", "Fluss beim Glätten", &P::ironingFlowPercent, 0, 50, "%", false,
          "Anteil einer normalen Linie. Zu viel gibt Wülste, zu wenig lässt Rillen stehen. Üblich: 10 bis 15 %."),
        D("ironing_spacing", "Glätten", "Linienabstand", &P::ironingSpacing, 0.05, 1.0, "mm", true),
        D("ironing_speed", "Glätten", "Geschwindigkeit Glätten", &P::ironingSpeed, 5, 100, "mm/s", true),

        B("overhang_detect", "Überhänge", "Überhänge langsamer drucken", &P::overhangDetect, false,
          "Wandabschnitte, die über die Schicht darunter hinausragen, werden langsamer und mit voller Kühlung gedruckt. "
          "So hängen steile Überhänge weniger durch und rollen sich nicht auf."),
        D("overhang_angle", "Überhänge", "Überhang ab", &P::overhangAngle, 10, 80, "°", false,
          "Neigung von der Senkrechten, ab der eine Wand als Überhang gilt. 45° ist für PLA ein guter Wert."),
        D("overhang_speed", "Überhänge", "Geschwindigkeit Überhänge", &P::overhangSpeed, 5, 100, "mm/s", false),
        I("overhang_fan", "Überhänge", "Lüfter bei Überhängen", &P::overhangFan, 0, 100, "%", true),

        B("bridge_detect", "Brücken", "Brücken erkennen", &P::bridgeDetect, false,
          "Flächen, die über Luft gespannt sind, werden in einem Zug von Auflage zu Auflage gedruckt: "
          "eigene Richtung, langsamer, mit voller Kühlung. Das gibt saubere Unterseiten ohne Stützen."),
        D("bridge_speed", "Brücken", "Geschwindigkeit Brücken", &P::bridgeSpeed, 5, 100, "mm/s", false,
          "Langsam genug, dass der Faden abkühlt, bevor er durchhängt. Üblich: 20 bis 30 mm/s."),
        I("bridge_fan", "Brücken", "Lüfter bei Brücken", &P::bridgeFan, 0, 100, "%", true),
        D("bridge_flow", "Brücken", "Fluss bei Brücken", &P::bridgeFlowPercent, 50, 150, "%", true,
          "Etwas weniger Material spannt die Fäden straffer."),

        D("elephant_foot", "Maßgenauigkeit", "Elefantenfuß-Ausgleich", &P::elephantFoot, 0, 1, "mm", false,
          "Die erste Schicht wird aufs Bett gedrückt und dadurch breiter (Elefantenfuß). Sie wird um diesen Wert nach "
          "innen gerückt, Löcher entsprechend größer. Ender 3 V2 mit 0,2-mm-Schicht: 0,1 bis 0,2 mm."),
        D("hole_expansion", "Maßgenauigkeit", "Löcher größer (Radius)", &P::holeExpansion, -1, 1, "mm", false,
          "Waagerecht liegende Löcher (Achse senkrecht) werden beim FDM-Druck fast immer zu eng. Sie werden um diesen Wert "
          "im Radius größer gedruckt. Typisch 0,05 bis 0,15 mm."),
        D("hole_max_diameter", "Maßgenauigkeit", "Lochkorrektur bis Durchmesser", &P::holeMaxDiameter, 0, 500, "mm", true,
          "Größere Öffnungen (z. B. Aussparungen) bleiben unverändert."),
        D("xy_compensation", "Maßgenauigkeit", "Außenmaße anpassen", &P::xyCompensation, -1, 1, "mm", true,
          "Verschiebt alle Außenkonturen: positiv = Teil wird größer, negativ = kleiner. Nur nötig, wenn gemessene "
          "Teile durchgehend zu groß oder zu klein sind."),

        D("scale_x", "Maßgenauigkeit", "Maßstab X", &P::scaleX, 90, 110, "%", false,
          "Korrektur, wenn gedruckte Teile in X durchgehend zu groß oder zu klein sind. Am einfachsten über "
          "Prüfen › Kalibrieren › Maßstab: Testteil drucken, Maße eintragen, übernehmen."),
        D("scale_y", "Maßgenauigkeit", "Maßstab Y", &P::scaleY, 90, 110, "%", false),
        D("scale_z", "Maßgenauigkeit", "Maßstab Z", &P::scaleZ, 90, 110, "%", false),

        I("skirt_loops", "Haftung", "Skirt-Linien", &P::skirtLoops, 0, 20, "", false,
          "Linien um das Teil herum, um die Düse vorzufüllen."),
        D("skirt_distance", "Haftung", "Skirt-Abstand", &P::skirtDistance, 0, 50, "mm"),
        D("brim_width", "Haftung", "Brim-Breite", &P::brimWidth, 0, 30, "mm", false,
          "Ein breiter Rand direkt am Teil gegen Ablösen (Warping). 0 = aus."),

        D("filament_diameter", "Material", "Filamentdurchmesser", &P::filamentDiameter, 1.5, 3.0, "mm", true),
        D("flow_percent", "Material", "Fluss", &P::flowPercent, 50, 150, "%", false,
          "Multipliziert die Extrusionsmenge. Bei Über-/Unterextrusion anpassen."),
        D("filament_density", "Material", "Dichte", &P::filamentDensity, 0.5, 3.0, "g/cm³", true),
        D("filament_cost", "Material", "Preis", &P::filamentCostPerKg, 0, 200, "€/kg", true),

        D("printer_watts", "Kosten", "Leistung des Druckers", &P::printerWatts, 0, 3000, "W", false,
          "Mittlere Leistungsaufnahme beim Drucken. Ender 3 V2 mit Heizbett: etwa 100–150 W (mit Steckdosen-Messgerät genau messen)."),
        D("electricity_price", "Kosten", "Strompreis", &P::electricityPrice, 0, 5, "€/kWh"),
        D("machine_cost", "Kosten", "Verschleiß", &P::machineCostPerHour, 0, 10, "€/h", false,
          "Abnutzung und Abschreibung je Druckstunde: Düse, Riemen, Druckbett, Ersatzteile."),
        D("cost_surcharge", "Kosten", "Aufschlag", &P::costSurchargePercent, 0, 500, "%", false,
          "Zuschlag auf die Summe, z. B. für Fehldrucke oder als Gewinn beim Verkauf."),

        D("bed_x", "Maschine", "Bettbreite (X)", &P::bedX, 50, 1000, "mm", true),
        D("bed_y", "Maschine", "Betttiefe (Y)", &P::bedY, 50, 1000, "mm", true),
        D("max_z", "Maschine", "Maximale Höhe (Z)", &P::maxZ, 50, 1000, "mm", true),
        D("nozzle_diameter", "Maschine", "Düsendurchmesser", &P::nozzleDiameter, 0.1, 1.2, "mm", true),
        D("pause_park_x", "Maschine", "Parkposition X (Pause)", &P::pauseParkX, 0, 1000, "mm", true),
        D("pause_park_y", "Maschine", "Parkposition Y (Pause)", &P::pauseParkY, 0, 1000, "mm", true),
        D("pause_lift_z", "Maschine", "Anheben bei Pause", &P::pauseLiftZ, 0, 100, "mm", true),
        T("start_gcode", "Maschine", "Start-G-Code", &P::startGcode, true,
          "Wird nach dem Aufheizen ausgeführt. Platzhalter: {nozzle_temp} {bed_temp} {bed_x} {bed_y}"),
        T("end_gcode", "Maschine", "End-G-Code", &P::endGcode, true,
          "Platzhalter: {nozzle_temp} {bed_temp} {bed_x} {bed_y}"),
    };
    return defs;
}

std::vector<std::string> settingGroups()
{
    std::vector<std::string> groups;
    for (const auto& d : settingDefs()) {
        bool known = false;
        for (const auto& g : groups) known = known || g == d.group;
        if (!known) groups.push_back(d.group);
    }
    return groups;
}

namespace {

std::string escape(const std::string& s)
{
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') continue;
        else out += c;
    }
    return out;
}

std::string unescape(const std::string& s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            ++i;
            out += s[i] == 'n' ? '\n' : s[i];
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string trim(const std::string& s)
{
    const auto a = s.find_first_not_of(" \t\r");
    if (a == std::string::npos) return {};
    const auto b = s.find_last_not_of(" \t\r");
    return s.substr(a, b - a + 1);
}

// Locale-unabhaengig (Punkt als Dezimaltrennzeichen)
double toDouble(const std::string& v)
{
    std::istringstream is(v);
    is.imbue(std::locale::classic());
    double d;
    if (!(is >> d)) throw std::invalid_argument(v);
    return d;
}

int toInt(const std::string& v) { return static_cast<int>(std::lround(toDouble(v))); }

} // namespace

std::string serializeProfile(const PrinterProfile& p)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(10);
    o << "# FormWerk-Druckprofil\n";
    o << "name = " << escape(p.name) << '\n';
    for (const auto& d : settingDefs()) {
        o << d.key << " = ";
        switch (d.kind) {
        case SettingKind::Double: o << p.*(d.d); break;
        case SettingKind::Int:
        case SettingKind::Choice: o << p.*(d.i); break;
        case SettingKind::Bool: o << (p.*(d.b) ? 1 : 0); break;
        case SettingKind::Text: o << escape(p.*(d.s)); break;
        }
        o << '\n';
    }
    o << "start_color = " << p.startColor << '\n';
    for (const auto& e : p.events)
        o << "event2 = " << e.z << ';' << static_cast<int>(e.type) << ';' << e.value << ';' << e.color << ';' << escape(e.gcode) << '\n';
    return o.str();
}

bool deserializeProfile(const std::string& text, PrinterProfile& p, std::string* error)
{
    std::istringstream in(text);
    std::string line;
    int lineNo = 0;
    p.events.clear();
    while (std::getline(in, line)) {
        ++lineNo;
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(line.substr(0, eq));
        const std::string val = trim(line.substr(eq + 1));
        try {
            if (key == "name") { p.name = unescape(val); continue; }
            if (key == "start_color") { p.startColor = val; continue; }
            if (key == "event" || key == "event2") {
                HeightEvent e;
                std::istringstream es(val);
                std::string part;
                std::getline(es, part, ';'); e.z = toDouble(part);
                std::getline(es, part, ';'); e.type = static_cast<HeightEventType>(toInt(part));
                std::getline(es, part, ';'); e.value = toDouble(part);
                if (key == "event2") { std::getline(es, part, ';'); e.color = trim(part); }
                std::string rest;
                std::getline(es, rest);
                e.gcode = unescape(rest);
                p.events.push_back(e);
                continue;
            }
            for (const auto& d : settingDefs()) {
                if (key != d.key) continue;
                switch (d.kind) {
                case SettingKind::Double: p.*(d.d) = toDouble(val); break;
                case SettingKind::Int:
                case SettingKind::Choice: p.*(d.i) = toInt(val); break;
                case SettingKind::Bool: p.*(d.b) = val == "1" || val == "true"; break;
                case SettingKind::Text: p.*(d.s) = unescape(val); break;
                }
            }
        } catch (const std::exception&) {
            if (error) *error = "Ungültiger Wert in Zeile " + std::to_string(lineNo) + ": " + key;
            return false;
        }
    }
    return true;
}

const char* projectSettingsFile() { return "Metadata/formwerk_profile.txt"; }

namespace {

// Wert aus einer PrusaSlicer-Konfiguration ("; key = value") bzw. einem Orca/Bambu-JSON ("key": "value" oder ["value"])
std::map<std::string, std::string> parseForeignConfig(const std::string& text)
{
    std::map<std::string, std::string> out;
    const bool json = text.find('{') != std::string::npos && text.find("\":") != std::string::npos;
    if (!json) {
        std::istringstream in(text);
        std::string line;
        while (std::getline(in, line)) {
            size_t p = 0;
            while (p < line.size() && (line[p] == ';' || line[p] == ' ' || line[p] == '\t')) ++p;
            const size_t eq = line.find(" = ", p);
            if (eq == std::string::npos) continue;
            std::string v = line.substr(eq + 3);
            while (!v.empty() && (v.back() == '\r' || v.back() == ' ')) v.pop_back();
            out[line.substr(p, eq - p)] = v;
        }
        return out;
    }
    size_t i = 0;
    while ((i = text.find('"', i)) != std::string::npos) {
        const size_t ke = text.find('"', i + 1);
        if (ke == std::string::npos) break;
        const std::string key = text.substr(i + 1, ke - i - 1);
        size_t p = ke + 1;
        while (p < text.size() && std::isspace(static_cast<unsigned char>(text[p]))) ++p;
        if (p >= text.size() || text[p] != ':') { i = ke + 1; continue; }
        ++p;
        while (p < text.size() && std::isspace(static_cast<unsigned char>(text[p]))) ++p;
        if (p < text.size() && text[p] == '[') {
            ++p;
            while (p < text.size() && std::isspace(static_cast<unsigned char>(text[p]))) ++p;
        }
        if (p < text.size() && text[p] == '"') {
            const size_t ve = text.find('"', p + 1);
            if (ve == std::string::npos) break;
            out.emplace(key, text.substr(p + 1, ve - p - 1));
            i = ve + 1;
        } else {
            size_t ve = p;
            while (ve < text.size() && text[ve] != ',' && text[ve] != '}' && text[ve] != ']' && text[ve] != '\n') ++ve;
            std::string v = text.substr(p, ve - p);
            while (!v.empty() && std::isspace(static_cast<unsigned char>(v.back()))) v.pop_back();
            out.emplace(key, v);
            i = ve;
        }
    }
    return out;
}

bool foreignNumber(std::string v, double& out, bool* percent = nullptr)
{
    const size_t comma = v.find(',');
    if (comma != std::string::npos) v = v.substr(0, comma); // mehrere Extruder: den ersten nehmen
    while (!v.empty() && std::isspace(static_cast<unsigned char>(v.front()))) v.erase(0, 1);
    if (percent) *percent = !v.empty() && v.back() == '%';
    if (!v.empty() && v.back() == '%') v.pop_back();
    std::istringstream in(v);
    in.imbue(std::locale::classic());
    double d = 0;
    if (!(in >> d)) return false;
    out = d;
    return true;
}

std::string shortNumber(double v)
{
    std::ostringstream o;
    o.imbue(std::locale::classic());
    o << std::setprecision(4) << v;
    std::string s = o.str();
    for (char& c : s) if (c == '.') c = ',';
    return s;
}

} // namespace

std::vector<std::string> applyProjectSettings(const std::map<std::string, std::string>& files, PrinterProfile& p)
{
    std::vector<std::string> done;
    if (auto it = files.find(projectSettingsFile()); it != files.end()) {
        PrinterProfile q = p;
        if (deserializeProfile(it->second, q)) {
            p = q;
            done.push_back("FormWerk-Druckprofil \"" + p.name + "\" (alle Einstellungen)");
            return done;
        }
    }
    std::map<std::string, std::string> cfg;
    std::string from;
    for (const char* name : {"Metadata/Slic3r_PE.config", "Metadata/project_settings.config"}) {
        auto it = files.find(name);
        if (it == files.end()) continue;
        cfg = parseForeignConfig(it->second);
        from = std::string(name).find("Slic3r") != std::string::npos ? "PrusaSlicer" : "OrcaSlicer/Bambu Studio";
        break;
    }
    if (cfg.empty()) return done;
    auto get = [&](std::initializer_list<const char*> keys, double& v, bool* pct = nullptr) {
        for (const char* k : keys) {
            auto it = cfg.find(k);
            if (it != cfg.end() && foreignNumber(it->second, v, pct)) return true;
        }
        return false;
    };
    double v = 0;
    auto setD = [&](std::initializer_list<const char*> keys, double& field, const char* label, const char* unit, double lo, double hi) {
        if (get(keys, v) && v >= lo && v <= hi) {
            field = v;
            done.push_back(std::string(label) + ": " + shortNumber(v) + unit);
        }
    };
    auto setI = [&](std::initializer_list<const char*> keys, int& field, const char* label, const char* unit, double lo, double hi) {
        if (get(keys, v) && v >= lo && v <= hi) {
            field = static_cast<int>(std::lround(v));
            done.push_back(std::string(label) + ": " + std::to_string(field) + unit);
        }
    };
    setD({"layer_height"}, p.layerHeight, "Schichthöhe", " mm", 0.04, 1.0);
    {
        bool pct = false;
        if (get({"first_layer_height", "initial_layer_print_height"}, v, &pct)) {
            const double h = pct ? p.layerHeight * v / 100.0 : v;
            if (h >= 0.04 && h <= 1.0) {
                p.firstLayerHeight = h;
                done.push_back("Erste Schicht: " + shortNumber(h) + " mm");
            }
        }
    }
    setI({"temperature", "nozzle_temperature"}, p.nozzleTemp, "Düse", " °C", 150, 320);
    setI({"first_layer_temperature", "nozzle_temperature_initial_layer"}, p.nozzleTempFirstLayer, "Düse erste Schicht", " °C", 150, 320);
    setI({"bed_temperature", "hot_plate_temp"}, p.bedTemp, "Bett", " °C", 0, 130);
    setI({"first_layer_bed_temperature", "hot_plate_temp_initial_layer"}, p.bedTempFirstLayer, "Bett erste Schicht", " °C", 0, 130);
    setI({"perimeters", "wall_loops"}, p.perimeters, "Wände", "", 1, 20);
    setI({"top_solid_layers", "top_shell_layers"}, p.topLayers, "Deckschichten oben", "", 0, 50);
    setI({"bottom_solid_layers", "bottom_shell_layers"}, p.bottomLayers, "Deckschichten unten", "", 0, 50);
    {
        bool pct = false;
        if (get({"fill_density", "sparse_infill_density"}, v, &pct)) {
            const double d = pct || v > 1.0 ? v / 100.0 : v;
            if (d >= 0 && d <= 1) {
                p.infillDensity = d;
                done.push_back("Füllung: " + shortNumber(d * 100) + " %");
            }
        }
    }
    for (const char* k : {"fill_pattern", "sparse_infill_pattern"}) {
        auto it = cfg.find(k);
        if (it == cfg.end()) continue;
        const std::string& s = it->second;
        int pat = -1;
        if (s == "gyroid") pat = static_cast<int>(InfillPattern::Gyroid);
        else if (s == "grid") pat = static_cast<int>(InfillPattern::Grid);
        else if (s == "honeycomb" || s == "3dhoneycomb") pat = static_cast<int>(InfillPattern::Honeycomb);
        else if (s == "cubic" || s == "adaptivecubic" || s == "supportcubic") pat = static_cast<int>(InfillPattern::Cubic);
        else if (s == "rectilinear" || s == "line" || s == "zig-zag" || s == "alignedrectilinear") pat = static_cast<int>(InfillPattern::Lines);
        if (pat >= 0) {
            p.infillPattern = pat;
            done.push_back("Füllmuster: " + s);
        }
        break;
    }
    if (get({"support_material", "enable_support"}, v)) {
        double plate = 0;
        const bool only = get({"support_material_buildplate_only", "support_on_build_plate_only"}, plate) && plate > 0.5;
        p.supportMode = static_cast<int>(v > 0.5 ? (only ? SupportMode::BuildPlateOnly : SupportMode::Everywhere) : SupportMode::None);
        done.push_back(v > 0.5 ? (only ? "Stützen: nur vom Bett" : "Stützen: überall") : "Stützen: aus");
    }
    setD({"brim_width"}, p.brimWidth, "Brim", " mm", 0, 30);
    setD({"retract_length", "retraction_length"}, p.retractLength, "Rückzug", " mm", 0, 10);
    setD({"retract_speed", "retraction_speed"}, p.retractSpeed, "Rückzugsgeschwindigkeit", " mm/s", 5, 100);
    setI({"max_fan_speed", "fan_max_speed"}, p.fanPercent, "Lüfter", " %", 0, 100);
    setD({"filament_diameter"}, p.filamentDiameter, "Filamentdurchmesser", " mm", 1.5, 3.0);
    setD({"filament_density"}, p.filamentDensity, "Dichte", " g/cm³", 0.5, 3.0);
    setD({"filament_cost"}, p.filamentCostPerKg, "Filamentpreis", " €/kg", 0, 1000);
    if (!done.empty()) done.insert(done.begin(), "Aus " + from + ":");
    return done;
}

} // namespace fw
