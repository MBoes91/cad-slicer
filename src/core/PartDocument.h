#pragma once

#include "core/Features.h"
#include "core/ModifyFeatures.h"
#include "core/ImportFeature.h"
#include "core/PrintModifier.h"
#include "core/Split.h"
#include "core/PrintPlacement.h"

#include <map>

#include <string>
#include <vector>

namespace fw {

struct UserParameter {
    std::string name, expr, comment;
    double value = 0;
};

// Eintrag der Parametertabelle (fx)
struct ParameterInfo {
    std::string name, expr, unit, owner, comment;
    double value = 0;
    bool user = false;
};

// Varianten (wie iParts): Tabelle mit einer Zeile je Variante. Spalten sind Parameter
// (Wert oder Gleichung) oder Features (Wert "1" = berechnet, "0" = unterdrueckt).
struct VariantColumn {
    std::string name;
    bool feature = false;
};
struct VariantRow {
    std::string name;
    std::vector<std::string> values; // je Spalte
};
struct VariantTable {
    std::vector<VariantColumn> columns;
    std::vector<VariantRow> rows;
    int active = -1; // aktive Zeile, -1 = keine
    bool empty() const { return rows.empty(); }
};

// Ein Bauteil: geordnete Liste von Features, aus der der Koerper
// parametrisch neu berechnet wird.
class PartDocument {
public:
    explicit PartDocument(std::string name = "Bauteil1");

    const std::string& name() const { return m_name; }
    const std::vector<FeaturePtr>& features() const { return m_features; }

    std::vector<PrintModifier>& modifiers() { return m_modifiers; }
    const std::vector<PrintModifier>& modifiers() const { return m_modifiers; }

    // Aufteilung fuer den Druck (nur 3D-Druck-Umgebung, aendert den Koerper nicht)
    SplitPlan& splitPlan() { return m_split; }
    const SplitPlan& splitPlan() const { return m_split; }
    // Lage auf dem Druckbett: Schluessel -1 = ungeteiltes Bauteil, sonst Index des Druckteils
    PrintPlacement placement(int key) const;
    void setPlacement(int key, const PrintPlacement& p);
    void clearPlacements() { m_placements.clear(); }
    const std::map<int, PrintPlacement>& placements() const { return m_placements; }
    void setPlacements(const std::map<int, PrintPlacement>& p) { m_placements = p; }
    // Lagen der Druckteile verwerfen (nach geaenderter Aufteilung), ganzes Bauteil bleibt
    void clearPartPlacements() { for (auto it = m_placements.begin(); it != m_placements.end();) it = it->first >= 0 ? m_placements.erase(it) : std::next(it); }

    void addFeature(FeaturePtr f);
    // Entfernt ein Feature. Features, die noch von anderen benutzt werden
    // (Skizzen, Muster-Quellen), werden nicht entfernt (Rueckgabe false).
    bool removeFeature(const FeaturePtr& f);
    bool isUsed(const SketchPtr& s) const;
    // true, wenn ein anderes Feature dieses benutzt (Skizze, Muster-Quelle ...)
    bool isUsed(const Feature* f) const;

    // Bauteilende: Anzahl der wirksamen Features (alles danach wird nicht berechnet).
    // Neue Features werden am Bauteilende eingefuegt.
    int endOfPart() const;
    void setEndOfPart(int count);
    bool isAfterEndOfPart(const FeaturePtr& f) const;

    // Umbenennen mit Pruefung auf eindeutige Namen
    bool rename(const FeaturePtr& f, const std::string& name);

    // Parameter (fx): jede Bemassung und jeder Feature-Wert ist ein Modellparameter
    // (d0, d1, ...), dazu kommen Benutzerparameter. Gleichungen duerfen alle
    // Parameter verwenden; recompute() wertet sie aus.
    std::vector<UserParameter>& userParameters() { return m_userParams; }
    const std::vector<UserParameter>& userParameters() const { return m_userParams; }
    std::vector<ParameterInfo> parameters() const;
    // Setzt Gleichung (oder Zahl) eines Modellparameters; false bei unbekanntem Namen
    bool setModelExpression(const std::string& name, const std::string& expr);
    // Wertet einen Ausdruck mit den aktuellen Parameterwerten aus
    bool evaluateExpression(const std::string& expr, double& out, std::string* error = nullptr) const;
    void assignParameterNames();
    // Naechste freie Nummer fuer "d<N>" und Wert eines Parameters
    int nextParameterIndex() const;
    bool parameterValue(const std::string& name, double& value) const;

    // Varianten
    VariantTable& variants() { return m_variants; }
    const VariantTable& variants() const { return m_variants; }
    // Aktueller Wert einer Spalte (Gleichung bzw. Zahl, bei Features "1"/"0"); leer, wenn unbekannt
    std::string variantValue(const VariantColumn& c) const;
    // Werte der Zeile setzen (ohne Neuberechnung); false und Fehler, wenn etwas nicht passt
    bool applyVariant(int row, std::string* error = nullptr);

    // Berechnet den Koerper neu. Gibt false zurueck, wenn ein Feature
    // fehlschlaegt; errorFeature/errorMessage nennen dann die Ursache.
    bool recompute();
    // Koerper unmittelbar vor einem Feature (z. B. fuer die Kantenauswahl einer Rundung)
    TopoDS_Shape bodyBefore(const FeaturePtr& f) const;

    const TopoDS_Shape& body() const { return m_body; }
    const FeaturePtr& errorFeature() const { return m_errorFeature; }
    const std::string& errorMessage() const { return m_errorMessage; }

    // Eindeutiger Name wie "Skizze3" oder "Extrusion2".
    std::string nextName(const std::string& prefix) const;

    bool exportStl(const std::string& path) const;
    bool exportStep(const std::string& path) const { return fw::exportStep(m_body, path); }

    // Dateiformat .fwpart (Text, zeilenweise). fromText ersetzt den Inhalt.
    // embedImports: importierte Koerper vollstaendig einbetten (zum Speichern);
    // sonst nur ihre Kennung (fuer Rueckgaengig, im selben Programmlauf)
    std::string toText(bool embedImports = false) const;
    bool fromText(const std::string& text, std::string* error = nullptr);
    void clear(std::string name = "Bauteil1");
    void setName(std::string name) { m_name = std::move(name); }
    // Werkstoff fuer Masse und Eigenschaften (Name aus materials(), Standard PLA)
    const std::string& material() const { return m_material; }
    void setMaterial(std::string m) { m_material = std::move(m); }

private:
    struct Slot {
        ParamRef* ref;
        double* value;
        bool angle;
        Sketch* sketch;
        std::string owner;
    };
    std::vector<Slot> paramSlots() const;
    bool updateParameters(std::string& error);

    std::string m_name;
    std::string m_material = "PLA";
    std::vector<UserParameter> m_userParams;
    VariantTable m_variants;
    std::vector<FeaturePtr> m_features;
    std::vector<PrintModifier> m_modifiers;
    SplitPlan m_split;
    std::map<int, PrintPlacement> m_placements;
    int m_endOfPart = -1; // -1: ganz am Ende
    TopoDS_Shape m_body;
    FeaturePtr m_errorFeature;
    std::string m_errorMessage;
};

} // namespace fw
