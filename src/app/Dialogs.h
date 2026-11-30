#pragma once

#include "core/PartDocument.h"
#include "slicer/PrinterProfile.h"
#include "slicer/Settings.h"
#include "core/PrintModifier.h"

#include <QDialog>

#include <functional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QTableWidget;

// Neue Skizze: Ursprungsebene und Abstand waehlen
class NewSketchDialog : public QDialog {
    Q_OBJECT
public:
    explicit NewSketchDialog(QWidget* parent = nullptr);
    fw::SketchPlane plane() const;
    double offset() const;
private:
    QComboBox* m_plane;
    QDoubleSpinBox* m_offset;
};

// Parameter (fx): Modellparameter mit Gleichungen und Benutzerparameter
class ParameterDialog : public QDialog {
    Q_OBJECT
public:
    ParameterDialog(const std::vector<fw::ParameterInfo>& params, QWidget* parent = nullptr);
    // Gleichungen der Modellparameter (Name -> Gleichung oder Zahl)
    std::vector<std::pair<std::string, std::string>> modelExpressions() const;
    std::vector<fw::UserParameter> userParameters() const;

private:
    void addUserRow(const fw::UserParameter& u);
    bool validate();
    QTableWidget* m_table;
    int m_userHeader = 0;
};

// Varianten (iParts): Tabelle mit Parametern bzw. Features als Spalten und einer Zeile je Variante
class VariantDialog : public QDialog {
    Q_OBJECT
public:
    VariantDialog(const fw::PartDocument& doc, QWidget* parent = nullptr);
    fw::VariantTable table() const;
    // Nach OK: diese Zeile aktivieren (-1 = aktive Zeile beibehalten)
    int activateRow() const { return m_activate; }
    // Nach OK: alle Varianten exportieren
    bool exportRequested() const { return m_export; }

private:
    void addColumn(const fw::VariantColumn& c);
    void addRow(const QString& name, const std::vector<std::string>& values);
    void markActive();
    QString columnTitle(const fw::VariantColumn& c) const;
    bool validate();

    const fw::PartDocument& m_doc;
    QTableWidget* m_table;
    std::vector<fw::VariantColumn> m_cols;
    int m_active = -1;
    int m_activate = -1;
    bool m_export = false;
};

// Druckeinstellungen: alle Einstellungen nach Gruppen, Profile verwalten,
// Hoehen-Ereignisse bearbeiten.
class PrintSettingsDialog : public QDialog {
    Q_OBJECT
public:
    PrintSettingsDialog(const fw::PrinterProfile& p, QWidget* parent = nullptr);
    fw::PrinterProfile profile() const;

private:
    void buildPages();
    void loadValues(const fw::PrinterProfile& p);
    void storeValues(fw::PrinterProfile& p) const;
    void updateExpertVisibility();
    void reloadProfileList(const QString& select);
    void saveProfile(bool askName);

    fw::PrinterProfile m_profile;
    QComboBox* m_profileCombo = nullptr;
    QCheckBox* m_expert = nullptr;
    class QListWidget* m_groups = nullptr;
    class QStackedWidget* m_pages = nullptr;
    QTableWidget* m_events = nullptr;
    struct Row {
        const fw::SettingDef* def;
        QWidget* editor;
        class QFormLayout* form;
    };
    std::vector<Row> m_rows;
};

// Druck-Modifikator anlegen/bearbeiten
class ModifierDialog : public QDialog {
    Q_OBJECT
public:
    ModifierDialog(const fw::PrintModifier& m, QWidget* parent = nullptr);
    fw::PrintModifier modifier() const;
private:
    fw::PrintModifier m_base;
    QComboBox* m_role;
    QComboBox* m_shape;
    QDoubleSpinBox *m_cx, *m_cy, *m_cz, *m_sx, *m_sy, *m_sz, *m_density;
    QComboBox* m_pattern;
};

// Zu grosses Bauteil fuer den Druck teilen: Schnitte und Verbindungsart
class SplitDialog : public QDialog {
    Q_OBJECT
public:
    // size: Abmessungen des Bauteils, lo: kleinste Koordinaten; bed: Bauraum
    SplitDialog(const fw::SplitPlan& plan, const double size[3], const double lo[3], const double bed[3],
                std::function<std::vector<fw::SplitCut>(const fw::SplitPlan&)> autoCuts, QWidget* parent = nullptr);
    fw::SplitPlan plan() const;
    bool removeRequested() const { return m_remove; }
signals:
    void applyRequested(const fw::SplitPlan& plan);
private:
    void addCutRow(const fw::SplitCut& c);
    void updateLabels();
    double m_lo[3], m_size[3];
    bool m_remove = false;
    QTableWidget* m_cuts;
    QComboBox* m_conn;
    QDoubleSpinBox *m_diameter, *m_length, *m_clearance, *m_margin;
    QSpinBox* m_count;
    QCheckBox* m_pins;
    class QFormLayout* m_form;
    class QLabel* m_hint = nullptr;
};

// Ein Hoehen-Ereignis anlegen (z. B. aus der Schichtvorschau)
class HeightEventDialog : public QDialog {
    Q_OBJECT
public:
    HeightEventDialog(double z, QWidget* parent = nullptr);
    fw::HeightEvent event() const;
private:
    QDoubleSpinBox* m_z;
    QComboBox* m_type;
    QDoubleSpinBox* m_value;
    class QPlainTextEdit* m_text;
};

// Verwaltung der Profildateien
namespace profiles {
QString directory();
QStringList userProfileNames();
bool load(const QString& name, fw::PrinterProfile& out);
bool save(const fw::PrinterProfile& p);
bool remove(const QString& name);
bool isBuiltin(const QString& name);
}
