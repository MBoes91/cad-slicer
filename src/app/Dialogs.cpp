#include "app/Dialogs.h"
#include "core/Expression.h"
#include <set>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontDatabase>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QVBoxLayout>

namespace {

QDoubleSpinBox* mmBox(double min, double max, double value, const QString& suffix = " mm", int decimals = 2)
{
    auto* b = new QDoubleSpinBox;
    b->setRange(min, max);
    b->setDecimals(decimals);
    b->setValue(value);
    b->setSuffix(suffix);
    b->setKeyboardTracking(false);
    return b;
}

QDialogButtonBox* okCancel(QDialog* d)
{
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText("OK");
    bb->button(QDialogButtonBox::Cancel)->setText("Abbrechen");
    QObject::connect(bb, &QDialogButtonBox::accepted, d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, d, &QDialog::reject);
    return bb;
}

QComboBox* sketchCombo(const std::vector<fw::SketchPtr>& sketches)
{
    auto* c = new QComboBox;
    for (const auto& s : sketches) c->addItem(QString::fromStdString(s->name()));
    if (!sketches.empty()) c->setCurrentIndex(static_cast<int>(sketches.size()) - 1);
    return c;
}

QComboBox* opCombo()
{
    auto* c = new QComboBox;
    c->addItem("Verbinden");
    c->addItem("Differenz");
    c->addItem("Schnittmenge");
    return c;
}

} // namespace

// ---------------------------------------------------------------------------
NewSketchDialog::NewSketchDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Neue 2D-Skizze");
    m_plane = new QComboBox;
    m_plane->addItems({"XY-Ebene (oben)", "XZ-Ebene (vorne)", "YZ-Ebene (rechts)"});
    m_offset = mmBox(-1000, 1000, 0);
    auto* form = new QFormLayout;
    form->addRow("Ebene:", m_plane);
    form->addRow("Abstand:", m_offset);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(okCancel(this));
}

fw::SketchPlane NewSketchDialog::plane() const
{
    return static_cast<fw::SketchPlane>(m_plane->currentIndex());
}

double NewSketchDialog::offset() const { return m_offset->value(); }

// ---------------------------------------------------------------------------
namespace {
QTableWidgetItem* cell(const QString& text, bool editable)
{
    auto* it = new QTableWidgetItem(text);
    if (!editable) it->setFlags(it->flags() & ~Qt::ItemIsEditable);
    return it;
}

QString fmtValue(double v)
{
    QString t = QString::number(v, 'f', 4);
    while (t.contains('.') && (t.endsWith('0') || t.endsWith('.'))) t.chop(1);
    return t.replace('.', ',');
}
} // namespace

ParameterDialog::ParameterDialog(const std::vector<fw::ParameterInfo>& params, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Parameter");
    resize(820, 480);
    auto* v = new QVBoxLayout(this);
    m_table = new QTableWidget(0, 5);
    m_table->setHorizontalHeaderLabels({"Parametername", "Einheit", "Gleichung", "Nennwert", "Kommentar"});
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_table->verticalHeader()->hide();
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    v->addWidget(m_table);

    auto header = [this](const QString& title) {
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        auto* it = cell(title, false);
        QFont f = it->font();
        f.setBold(true);
        it->setFont(f);
        it->setBackground(QColor(232, 237, 244));
        m_table->setItem(r, 0, it);
        m_table->setSpan(r, 0, 1, 5);
        return r;
    };
    header("Modellparameter");
    for (const auto& p : params) {
        if (p.user) continue;
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, cell(QString::fromStdString(p.name), false));
        m_table->setItem(r, 1, cell(QString::fromStdString(p.unit), false));
        m_table->setItem(r, 2, cell(p.expr.empty() ? fmtValue(p.value) : QString::fromStdString(p.expr), true));
        m_table->setItem(r, 3, cell(fmtValue(p.value), false));
        m_table->setItem(r, 4, cell(QString::fromStdString(p.owner), false));
    }
    m_userHeader = header("Benutzerparameter");
    for (const auto& p : params)
        if (p.user) addUserRow({p.name, p.expr, p.comment, p.value});

    auto* row = new QHBoxLayout;
    auto* add = new QPushButton(QString::fromUtf8("Benutzerparameter hinzufügen"));
    auto* del = new QPushButton(QString::fromUtf8("Löschen"));
    row->addWidget(add);
    row->addWidget(del);
    row->addStretch();
    auto* hint = new QLabel(QString::fromUtf8("Gleichungen: + − * / ^ ( ), Einheiten mm cm in grd, "
                                              "Funktionen sin cos tan sqrt abs round min max (Trennzeichen ;)"));
    hint->setStyleSheet("color: #5a6270;");
    v->addLayout(row);
    v->addWidget(hint);
    connect(add, &QPushButton::clicked, this, [this] {
        int n = 1;
        auto exists = [this](const QString& name) {
            for (int r = 0; r < m_table->rowCount(); ++r)
                if (m_table->item(r, 0) && m_table->item(r, 0)->text() == name) return true;
            return false;
        };
        while (exists(QString("Parameter%1").arg(n))) ++n;
        addUserRow({QString("Parameter%1").arg(n).toStdString(), "1", "", 1.0});
        m_table->editItem(m_table->item(m_table->rowCount() - 1, 0));
    });
    connect(del, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r > m_userHeader) m_table->removeRow(r);
    });

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText("Fertig");
    connect(box, &QDialogButtonBox::accepted, this, [this] { if (validate()) accept(); });
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    v->addWidget(box);
}

void ParameterDialog::addUserRow(const fw::UserParameter& u)
{
    const int r = m_table->rowCount();
    m_table->insertRow(r);
    m_table->setItem(r, 0, cell(QString::fromStdString(u.name), true));
    m_table->setItem(r, 1, cell("", false));
    m_table->setItem(r, 2, cell(QString::fromStdString(u.expr), true));
    m_table->setItem(r, 3, cell(fmtValue(u.value), false));
    m_table->setItem(r, 4, cell(QString::fromStdString(u.comment), true));
}

bool ParameterDialog::validate()
{
    std::set<std::string> names;
    for (int r = 1; r < m_table->rowCount(); ++r) {
        if (r == m_userHeader) continue;
        const std::string name = m_table->item(r, 0)->text().trimmed().toStdString();
        if (r > m_userHeader && !fw::isValidParamName(name)) {
            QMessageBox::warning(this, "Parameter", QString::fromUtf8("Ungültiger Name: \"%1\"\n"
                "Namen beginnen mit einem Buchstaben und enthalten nur Buchstaben, Ziffern und _.").arg(QString::fromStdString(name)));
            return false;
        }
        if (!names.insert(name).second) {
            QMessageBox::warning(this, "Parameter", QString::fromUtf8("Der Name \"%1\" kommt doppelt vor.").arg(QString::fromStdString(name)));
            return false;
        }
        if (m_table->item(r, 2)->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, "Parameter", QString::fromUtf8("Für \"%1\" fehlt die Gleichung.").arg(QString::fromStdString(name)));
            return false;
        }
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> ParameterDialog::modelExpressions() const
{
    std::vector<std::pair<std::string, std::string>> out;
    for (int r = 1; r < m_userHeader; ++r)
        out.emplace_back(m_table->item(r, 0)->text().toStdString(), m_table->item(r, 2)->text().trimmed().toStdString());
    return out;
}

std::vector<fw::UserParameter> ParameterDialog::userParameters() const
{
    std::vector<fw::UserParameter> out;
    for (int r = m_userHeader + 1; r < m_table->rowCount(); ++r)
        out.push_back({m_table->item(r, 0)->text().trimmed().toStdString(), m_table->item(r, 2)->text().trimmed().toStdString(),
                       m_table->item(r, 4)->text().toStdString(), 0.0});
    return out;
}

// ---------------------------------------------------------------------------
namespace profiles {

QString directory()
{
    QDir dir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/profiles");
    dir.mkpath(".");
    return dir.absolutePath();
}

static QString fileFor(const QString& name)
{
    QString safe = name;
    safe.replace(QRegularExpression("[^A-Za-z0-9 _,.()\\-äöüÄÖÜß]"), "_");
    return directory() + "/" + safe + ".fwprofile";
}

bool isBuiltin(const QString& name)
{
    for (const auto& p : fw::builtinProfiles())
        if (QString::fromStdString(p.name) == name) return true;
    return false;
}

QStringList userProfileNames()
{
    QStringList names;
    for (const QFileInfo& fi : QDir(directory()).entryInfoList({"*.fwprofile"}, QDir::Files, QDir::Name)) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) continue;
        fw::PrinterProfile p;
        if (fw::deserializeProfile(f.readAll().toStdString(), p)) names << QString::fromStdString(p.name);
    }
    return names;
}

bool load(const QString& name, fw::PrinterProfile& out)
{
    for (const auto& p : fw::builtinProfiles())
        if (QString::fromStdString(p.name) == name) { out = p; return true; }
    QFile f(fileFor(name));
    if (!f.open(QIODevice::ReadOnly)) return false;
    fw::PrinterProfile p;
    if (!fw::deserializeProfile(f.readAll().toStdString(), p)) return false;
    out = p;
    return true;
}

bool save(const fw::PrinterProfile& p)
{
    QFile f(fileFor(QString::fromStdString(p.name)));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
    f.write(QByteArray::fromStdString(fw::serializeProfile(p)));
    return true;
}

bool remove(const QString& name) { return QFile::remove(fileFor(name)); }

} // namespace profiles

// ---------------------------------------------------------------------------
namespace {

const char* kEventGroup = "Höhen-Ereignisse";

QComboBox* eventTypeCombo()
{
    auto* c = new QComboBox;
    for (int t = 0; t <= static_cast<int>(fw::HeightEventType::PressureAdvance); ++t)
        c->addItem(QString::fromUtf8(fw::heightEventName(static_cast<fw::HeightEventType>(t))));
    return c;
}

QString eventValueHint(fw::HeightEventType t)
{
    switch (t) {
    case fw::HeightEventType::NozzleTemp:
    case fw::HeightEventType::BedTemp: return QString::fromUtf8("Wert = Temperatur in °C");
    case fw::HeightEventType::FanPercent:
    case fw::HeightEventType::SpeedPercent:
    case fw::HeightEventType::FlowPercent: return "Wert = Prozent";
    case fw::HeightEventType::Pause: return "Text = Meldung am Display (optional)";
    case fw::HeightEventType::CustomGcode: return "Text = G-Code-Zeilen";
    case fw::HeightEventType::RetractLength: return QString::fromUtf8("Wert = Rückzug in mm");
    case fw::HeightEventType::PressureAdvance: return QString::fromUtf8("Wert = K bzw. Advance (Modus in den Druckeinstellungen)");
    case fw::HeightEventType::FilamentChange: return "Bedienung am Display des Druckers";
    }
    return {};
}

void addEventRow(QTableWidget* t, const fw::HeightEvent& e)
{
    const int row = t->rowCount();
    t->insertRow(row);
    auto* z = mmBox(0, 1000, e.z);
    auto* type = eventTypeCombo();
    type->setCurrentIndex(static_cast<int>(e.type));
    auto* value = mmBox(0, 300, e.value, "", 0);
    t->setCellWidget(row, 0, z);
    t->setCellWidget(row, 1, type);
    t->setCellWidget(row, 2, value);
    auto* text = new QTableWidgetItem(QString::fromStdString(e.gcode).replace("\n", " | "));
    text->setToolTip("Mehrere G-Code-Zeilen mit | trennen");
    t->setItem(row, 3, text);
}

} // namespace

PrintSettingsDialog::PrintSettingsDialog(const fw::PrinterProfile& p, QWidget* parent)
    : QDialog(parent), m_profile(p)
{
    setWindowTitle("Druckeinstellungen");
    resize(820, 620);

    // Profilzeile
    m_profileCombo = new QComboBox;
    m_profileCombo->setMinimumWidth(320);
    auto* bSave = new QPushButton("Speichern");
    auto* bSaveAs = new QPushButton("Speichern unter …");
    auto* bDelete = new QPushButton("Löschen");
    auto* bImport = new QPushButton("Importieren …");
    auto* bExport = new QPushButton("Exportieren …");
    auto* top = new QHBoxLayout;
    top->addWidget(new QLabel("Profil:"));
    top->addWidget(m_profileCombo, 1);
    top->addWidget(bSave);
    top->addWidget(bSaveAs);
    top->addWidget(bDelete);
    auto* top2 = new QHBoxLayout;
    m_expert = new QCheckBox("Experteneinstellungen anzeigen");
    top2->addWidget(m_expert);
    top2->addStretch();
    top2->addWidget(bImport);
    top2->addWidget(bExport);

    m_groups = new QListWidget;
    m_groups->setFixedWidth(190);
    m_pages = new QStackedWidget;
    buildPages();
    connect(m_groups, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    m_groups->setCurrentRow(0);

    auto* mid = new QHBoxLayout;
    mid->addWidget(m_groups);
    mid->addWidget(m_pages, 1);

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(top);
    lay->addLayout(top2);
    lay->addLayout(mid, 1);
    lay->addWidget(okCancel(this));

    loadValues(m_profile);
    reloadProfileList(QString::fromStdString(m_profile.name));
    updateExpertVisibility();

    connect(m_expert, &QCheckBox::toggled, this, [this] { updateExpertVisibility(); });
    connect(m_profileCombo, &QComboBox::activated, this, [this](int) {
        fw::PrinterProfile p;
        if (profiles::load(m_profileCombo->currentText(), p)) {
            m_profile = p;
            loadValues(p);
        }
    });
    connect(bSave, &QPushButton::clicked, this, [this] { saveProfile(false); });
    connect(bSaveAs, &QPushButton::clicked, this, [this] { saveProfile(true); });
    connect(bDelete, &QPushButton::clicked, this, [this] {
        const QString name = m_profileCombo->currentText();
        if (profiles::isBuiltin(name)) {
            QMessageBox::information(this, "Profil löschen", "Mitgelieferte Profile können nicht gelöscht werden.");
            return;
        }
        if (QMessageBox::question(this, "Profil löschen", QString("Profil \"%1\" löschen?").arg(name)) != QMessageBox::Yes)
            return;
        profiles::remove(name);
        reloadProfileList(QString::fromStdString(fw::builtinProfiles().front().name));
    });
    connect(bImport, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, "Profil importieren", {}, "FormWerk-Profil (*.fwprofile)");
        if (path.isEmpty()) return;
        QFile f(path);
        fw::PrinterProfile p;
        std::string err;
        if (!f.open(QIODevice::ReadOnly) || !fw::deserializeProfile(f.readAll().toStdString(), p, &err)) {
            QMessageBox::warning(this, "Profil importieren", QString::fromStdString(err.empty() ? "Datei nicht lesbar" : err));
            return;
        }
        m_profile = p;
        loadValues(p);
        profiles::save(p);
        reloadProfileList(QString::fromStdString(p.name));
    });
    connect(bExport, &QPushButton::clicked, this, [this] {
        fw::PrinterProfile p = m_profile;
        storeValues(p);
        const QString path = QFileDialog::getSaveFileName(this, "Profil exportieren",
            QString::fromStdString(p.name) + ".fwprofile", "FormWerk-Profil (*.fwprofile)");
        if (path.isEmpty()) return;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            f.write(QByteArray::fromStdString(fw::serializeProfile(p)));
    });
}

void PrintSettingsDialog::buildPages()
{
    for (const auto& group : fw::settingGroups()) {
        const QString title = QString::fromUtf8(group.c_str());
        m_groups->addItem(title);
        auto* page = new QWidget;
        auto* form = new QFormLayout(page);
        form->setLabelAlignment(Qt::AlignRight);
        auto* heading = new QLabel(QString("<b>%1</b>").arg(title));
        form->addRow(heading);
        for (const auto& def : fw::settingDefs()) {
            if (group != def.group) continue;
            QWidget* editor = nullptr;
            const QString unit = QString::fromUtf8(def.unit);
            switch (def.kind) {
            case fw::SettingKind::Double: {
                const int decimals = def.displayScale > 1 ? 0 : (def.max <= 10 ? 2 : 1);
                editor = mmBox(def.min * def.displayScale, def.max * def.displayScale, 0,
                               unit.isEmpty() ? QString() : " " + unit, decimals);
                break;
            }
            case fw::SettingKind::Int: {
                auto* s = new QSpinBox;
                s->setRange(static_cast<int>(def.min), static_cast<int>(def.max));
                if (!unit.isEmpty()) s->setSuffix(" " + unit);
                editor = s;
                break;
            }
            case fw::SettingKind::Bool: editor = new QCheckBox; break;
            case fw::SettingKind::Choice: {
                auto* c = new QComboBox;
                for (const char* ch : def.choices) c->addItem(QString::fromUtf8(ch));
                editor = c;
                break;
            }
            case fw::SettingKind::Text: {
                auto* t = new QPlainTextEdit;
                t->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
                t->setMinimumHeight(150);
                editor = t;
                break;
            }
            }
            editor->setToolTip(QString::fromUtf8(def.tooltip));
            auto* label = new QLabel(QString::fromUtf8(def.label) + ":");
            label->setToolTip(QString::fromUtf8(def.tooltip));
            form->addRow(label, editor);
            m_rows.push_back({&def, editor, form});
        }
        m_pages->addWidget(page);
    }

    // Hoehen-Ereignisse
    m_groups->addItem(QString::fromUtf8(kEventGroup));
    auto* page = new QWidget;
    auto* v = new QVBoxLayout(page);
    auto* info = new QLabel(QString::fromUtf8(
        "<b>Höhen-Ereignisse</b><br>Werden vor der ersten Schicht ausgeführt, die ganz über der angegebenen Höhe liegt. "
        "Beispiele: Pause zum Einlegen von Muttern, Filamentwechsel für Farbwechsel, Temperaturturm."));
    info->setWordWrap(true);
    v->addWidget(info);
    m_events = new QTableWidget(0, 4);
    m_events->setHorizontalHeaderLabels({"Höhe Z", "Ereignis", "Wert", "Text / G-Code"});
    m_events->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_events->setColumnWidth(0, 100);
    m_events->setColumnWidth(1, 190);
    v->addWidget(m_events, 1);
    auto* hint = new QLabel;
    hint->setStyleSheet("color: #5a6270;");
    v->addWidget(hint);
    auto* add = new QPushButton("Ereignis hinzufügen");
    auto* del = new QPushButton("Entfernen");
    auto* hb = new QHBoxLayout;
    hb->addWidget(add);
    hb->addWidget(del);
    hb->addStretch();
    v->addLayout(hb);
    connect(add, &QPushButton::clicked, this, [this] { addEventRow(m_events, fw::HeightEvent{}); });
    connect(del, &QPushButton::clicked, this, [this] {
        if (m_events->currentRow() >= 0) m_events->removeRow(m_events->currentRow());
    });
    connect(m_events, &QTableWidget::currentCellChanged, this, [this, hint](int row) {
        if (row < 0) { hint->clear(); return; }
        auto* type = static_cast<QComboBox*>(m_events->cellWidget(row, 1));
        hint->setText(eventValueHint(static_cast<fw::HeightEventType>(type->currentIndex())));
    });
    m_pages->addWidget(page);
}

void PrintSettingsDialog::loadValues(const fw::PrinterProfile& p)
{
    for (const auto& r : m_rows) {
        const auto& d = *r.def;
        switch (d.kind) {
        case fw::SettingKind::Double: static_cast<QDoubleSpinBox*>(r.editor)->setValue(p.*(d.d) * d.displayScale); break;
        case fw::SettingKind::Int: static_cast<QSpinBox*>(r.editor)->setValue(p.*(d.i)); break;
        case fw::SettingKind::Bool: static_cast<QCheckBox*>(r.editor)->setChecked(p.*(d.b)); break;
        case fw::SettingKind::Choice: static_cast<QComboBox*>(r.editor)->setCurrentIndex(p.*(d.i)); break;
        case fw::SettingKind::Text: static_cast<QPlainTextEdit*>(r.editor)->setPlainText(QString::fromStdString(p.*(d.s))); break;
        }
    }
    m_events->setRowCount(0);
    for (const auto& e : p.events) addEventRow(m_events, e);
}

void PrintSettingsDialog::storeValues(fw::PrinterProfile& p) const
{
    for (const auto& r : m_rows) {
        const auto& d = *r.def;
        switch (d.kind) {
        case fw::SettingKind::Double: p.*(d.d) = static_cast<QDoubleSpinBox*>(r.editor)->value() / d.displayScale; break;
        case fw::SettingKind::Int: p.*(d.i) = static_cast<QSpinBox*>(r.editor)->value(); break;
        case fw::SettingKind::Bool: p.*(d.b) = static_cast<QCheckBox*>(r.editor)->isChecked(); break;
        case fw::SettingKind::Choice: p.*(d.i) = static_cast<QComboBox*>(r.editor)->currentIndex(); break;
        case fw::SettingKind::Text: p.*(d.s) = static_cast<QPlainTextEdit*>(r.editor)->toPlainText().toStdString(); break;
        }
    }
    p.events.clear();
    for (int row = 0; row < m_events->rowCount(); ++row) {
        fw::HeightEvent e;
        e.z = static_cast<QDoubleSpinBox*>(m_events->cellWidget(row, 0))->value();
        e.type = static_cast<fw::HeightEventType>(static_cast<QComboBox*>(m_events->cellWidget(row, 1))->currentIndex());
        e.value = static_cast<QDoubleSpinBox*>(m_events->cellWidget(row, 2))->value();
        QString text = m_events->item(row, 3) ? m_events->item(row, 3)->text() : QString();
        e.gcode = text.replace(" | ", "\n").replace("|", "\n").toStdString();
        p.events.push_back(e);
    }
}

void PrintSettingsDialog::updateExpertVisibility()
{
    const bool expert = m_expert->isChecked();
    for (const auto& r : m_rows)
        r.form->setRowVisible(r.editor, expert || !r.def->expert);
    // Gruppen ohne sichtbare Einstellungen ausblenden
    const auto groups = fw::settingGroups();
    for (int i = 0; i < static_cast<int>(groups.size()); ++i) {
        bool any = false;
        for (const auto& r : m_rows)
            any = any || (groups[static_cast<size_t>(i)] == r.def->group && (expert || !r.def->expert));
        m_groups->item(i)->setHidden(!any);
    }
}

void PrintSettingsDialog::reloadProfileList(const QString& select)
{
    m_profileCombo->clear();
    for (const auto& p : fw::builtinProfiles()) m_profileCombo->addItem(QString::fromStdString(p.name));
    m_profileCombo->insertSeparator(m_profileCombo->count());
    for (const auto& n : profiles::userProfileNames()) m_profileCombo->addItem(n);
    int idx = m_profileCombo->findText(select);
    if (idx < 0) {
        m_profileCombo->addItem(select + " (nicht gespeichert)");
        idx = m_profileCombo->count() - 1;
    }
    m_profileCombo->setCurrentIndex(idx);
}

void PrintSettingsDialog::saveProfile(bool askName)
{
    fw::PrinterProfile p = m_profile;
    storeValues(p);
    QString name = QString::fromStdString(p.name);
    if (askName || profiles::isBuiltin(name)) {
        bool ok = false;
        const QString suggestion = profiles::isBuiltin(name) ? name + " (eigenes)" : name;
        name = QInputDialog::getText(this, "Profil speichern", "Name des Profils:", QLineEdit::Normal, suggestion, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        if (profiles::isBuiltin(name)) {
            QMessageBox::information(this, "Profil speichern", "Bitte einen anderen Namen wählen als die mitgelieferten Profile.");
            return;
        }
    }
    p.name = name.toStdString();
    if (!profiles::save(p)) {
        QMessageBox::warning(this, "Profil speichern", "Das Profil konnte nicht gespeichert werden.");
        return;
    }
    m_profile = p;
    reloadProfileList(name);
}

fw::PrinterProfile PrintSettingsDialog::profile() const
{
    fw::PrinterProfile p = m_profile;
    storeValues(p);
    return p;
}

// ---------------------------------------------------------------------------
HeightEventDialog::HeightEventDialog(double z, QWidget* parent) : QDialog(parent)
{
    setWindowTitle("Höhen-Ereignis einfügen");
    m_z = mmBox(0, 1000, z);
    m_type = eventTypeCombo();
    m_value = mmBox(0, 300, 0, "", 0);
    m_text = new QPlainTextEdit;
    m_text->setMaximumHeight(90);
    auto* hint = new QLabel;
    hint->setStyleSheet("color: #5a6270;");
    auto updateHint = [this, hint] {
        const auto t = static_cast<fw::HeightEventType>(m_type->currentIndex());
        hint->setText(eventValueHint(t));
        m_value->setEnabled(t != fw::HeightEventType::Pause && t != fw::HeightEventType::FilamentChange
                            && t != fw::HeightEventType::CustomGcode);
        m_text->setEnabled(t == fw::HeightEventType::Pause || t == fw::HeightEventType::CustomGcode);
    };
    connect(m_type, &QComboBox::currentIndexChanged, this, updateHint);
    updateHint();

    auto* form = new QFormLayout;
    form->addRow("Ab Höhe Z:", m_z);
    form->addRow("Ereignis:", m_type);
    form->addRow("Wert:", m_value);
    form->addRow("Text / G-Code:", m_text);
    form->addRow("", hint);
    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(okCancel(this));
}

fw::HeightEvent HeightEventDialog::event() const
{
    fw::HeightEvent e;
    e.z = m_z->value();
    e.type = static_cast<fw::HeightEventType>(m_type->currentIndex());
    e.value = m_value->value();
    e.gcode = m_text->toPlainText().toStdString();
    return e;
}

// ---------------------------------------------------------------------------
ModifierDialog::ModifierDialog(const fw::PrintModifier& m, QWidget* parent) : QDialog(parent), m_base(m)
{
    setWindowTitle(QString::fromUtf8("Druck-Modifikator: %1").arg(QString::fromStdString(m.name)));
    m_role = new QComboBox;
    for (auto r : {fw::PrintModifier::Role::InfillZone, fw::PrintModifier::Role::SupportEnforcer, fw::PrintModifier::Role::SupportBlocker})
        m_role->addItem(QString::fromUtf8(fw::modifierRoleName(r)));
    m_role->setCurrentIndex(static_cast<int>(m.role));
    m_shape = new QComboBox;
    m_shape->addItems({"Quader", "Zylinder"});
    m_shape->setCurrentIndex(static_cast<int>(m.shape));
    m_cx = mmBox(-1000, 1000, m.cx);
    m_cy = mmBox(-1000, 1000, m.cy);
    m_cz = mmBox(-1000, 1000, m.cz);
    m_sx = mmBox(0.1, 1000, m.sx);
    m_sy = mmBox(0.1, 1000, m.sy);
    m_sz = mmBox(0.1, 1000, m.sz);
    m_density = mmBox(0, 100, m.infillDensity * 100, " %", 0);
    m_pattern = new QComboBox;
    m_pattern->addItems({"Linien", "Gitter", "Gyroid", "Wabe", "Kubisch"});
    m_pattern->setCurrentIndex(m.infillPattern);

    auto* form = new QFormLayout;
    form->addRow("Art:", m_role);
    form->addRow("Form:", m_shape);
    auto* pos = new QHBoxLayout;
    pos->addWidget(m_cx); pos->addWidget(m_cy); pos->addWidget(m_cz);
    form->addRow("Mitte X / Y / Z:", pos);
    auto* size = new QHBoxLayout;
    size->addWidget(m_sx); size->addWidget(m_sy); size->addWidget(m_sz);
    auto* sizeLabel = new QLabel;
    form->addRow(sizeLabel, size);
    form->addRow("Fülldichte:", m_density);
    form->addRow("Füllmuster:", m_pattern);
    auto* hint = new QLabel;
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #5a6270;");
    form->addRow(hint);

    auto update = [=] {
        const bool zone = m_role->currentIndex() == static_cast<int>(fw::PrintModifier::Role::InfillZone);
        const bool cyl = m_shape->currentIndex() == 1;
        form->setRowVisible(m_density, zone);
        form->setRowVisible(m_pattern, zone);
        m_sy->setVisible(!cyl);
        sizeLabel->setText(cyl ? QString::fromUtf8("Durchmesser / Höhe:") : QString::fromUtf8("Größe X / Y / Z:"));
        switch (static_cast<fw::PrintModifier::Role>(m_role->currentIndex())) {
        case fw::PrintModifier::Role::InfillZone:
            hint->setText(QString::fromUtf8("Innerhalb des Bereichs wird mit eigener Dichte gefüllt, z. B. 80 % rund um Schraubenlöcher."));
            break;
        case fw::PrintModifier::Role::SupportEnforcer:
            hint->setText(QString::fromUtf8("Unter allen nach unten zeigenden Flächen im Bereich entstehen Stützen, auch wenn Stützen sonst aus sind."));
            break;
        case fw::PrintModifier::Role::SupportBlocker:
            hint->setText(QString::fromUtf8("Im Bereich werden keine Stützen erzeugt."));
            break;
        }
    };
    connect(m_role, &QComboBox::currentIndexChanged, this, update);
    connect(m_shape, &QComboBox::currentIndexChanged, this, update);
    update();

    auto* lay = new QVBoxLayout(this);
    lay->addLayout(form);
    lay->addWidget(okCancel(this));
}

fw::PrintModifier ModifierDialog::modifier() const
{
    fw::PrintModifier m = m_base;
    m.role = static_cast<fw::PrintModifier::Role>(m_role->currentIndex());
    m.shape = static_cast<fw::PrintModifier::Shape>(m_shape->currentIndex());
    m.cx = m_cx->value(); m.cy = m_cy->value(); m.cz = m_cz->value();
    m.sx = m_sx->value(); m.sy = m.shape == fw::PrintModifier::Shape::Cylinder ? m_sx->value() : m_sy->value(); m.sz = m_sz->value();
    m.infillDensity = m_density->value() / 100.0;
    m.infillPattern = m_pattern->currentIndex();
    return m;
}

// --- Teilen -------------------------------------------------------------------------

SplitDialog::SplitDialog(const fw::SplitPlan& plan, const double size[3], const double lo[3], const double bed[3],
                         std::function<std::vector<fw::SplitCut>(const fw::SplitPlan&)> autoCuts, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(QString::fromUtf8("Für den Druck teilen"));
    for (int i = 0; i < 3; ++i) { m_lo[i] = lo[i]; m_size[i] = size[i]; }

    auto* info = new QLabel(QString::fromUtf8("Bauteil: %1 × %2 × %3 mm · Bauraum: %4 × %5 × %6 mm\n"
                                              "Das Bauteil selbst bleibt unverändert, geteilt wird nur für den Druck.")
                                .arg(size[0], 0, 'f', 1).arg(size[1], 0, 'f', 1).arg(size[2], 0, 'f', 1)
                                .arg(bed[0], 0, 'f', 0).arg(bed[1], 0, 'f', 0).arg(bed[2], 0, 'f', 0));
    info->setStyleSheet("color: #5a6270;");

    m_cuts = new QTableWidget(0, 2);
    m_cuts->setHorizontalHeaderLabels({"Achse", "Position"});
    m_cuts->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_cuts->verticalHeader()->setVisible(false);
    m_cuts->setMinimumHeight(130);
    for (const auto& c : plan.cuts) addCutRow(c);

    auto* bAuto = new QPushButton("Automatisch");
    bAuto->setToolTip(QString::fromUtf8("Schnitte so setzen, dass jedes Teil in den Bauraum passt"));
    auto* bAdd = new QPushButton(QString::fromUtf8("Schnitt hinzufügen"));
    auto* bDel = new QPushButton("Entfernen");
    auto* cutButtons = new QHBoxLayout;
    cutButtons->addWidget(bAuto);
    cutButtons->addWidget(bAdd);
    cutButtons->addWidget(bDel);
    cutButtons->addStretch();

    m_conn = new QComboBox;
    for (auto c : {fw::SplitConnector::None, fw::SplitConnector::Pins, fw::SplitConnector::Peg, fw::SplitConnector::Dovetail, fw::SplitConnector::Screw})
        m_conn->addItem(QString::fromUtf8(fw::connectorName(c)));
    m_conn->setCurrentIndex(static_cast<int>(plan.connector));
    m_diameter = mmBox(1, 100, plan.diameter);
    m_length = mmBox(1, 200, plan.length);
    m_clearance = mmBox(0, 2, plan.clearance);
    m_clearance->setSingleStep(0.05);
    m_margin = mmBox(0, 50, plan.margin);
    m_count = new QSpinBox;
    m_count->setRange(0, 20);
    m_count->setSpecialValueText("Automatisch");
    m_count->setValue(plan.count);
    m_pins = new QCheckBox(QString::fromUtf8("Passstifte als eigenes Teil mitdrucken"));
    m_pins->setChecked(plan.printPins);

    m_form = new QFormLayout;
    m_form->addRow("Verbindung:", m_conn);
    m_form->addRow("Durchmesser:", m_diameter);
    m_form->addRow(QString::fromUtf8("Länge:"), m_length);
    m_form->addRow("Spiel je Seite:", m_clearance);
    m_form->addRow("Randabstand:", m_margin);
    m_form->addRow("Anzahl je Fläche:", m_count);
    m_form->addRow(m_pins);
    auto* hint = new QLabel;
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #5a6270;");
    m_form->addRow(hint);

    connect(m_conn, &QComboBox::currentIndexChanged, this, [this, hint](int i) {
        fw::SplitPlan p;
        p.setDefaults(static_cast<fw::SplitConnector>(i));
        m_diameter->setValue(p.diameter);
        m_length->setValue(p.length);
        updateLabels();
        (void)hint;
    });
    connect(bAuto, &QPushButton::clicked, this, [this, autoCuts] {
        m_cuts->setRowCount(0);
        const auto cuts = autoCuts(this->plan());
        for (const auto& c : cuts) addCutRow(c);
        if (cuts.empty()) QMessageBox::information(this, "Teilen", QString::fromUtf8("Das Bauteil passt bereits in den Bauraum."));
    });
    connect(bAdd, &QPushButton::clicked, this, [this] {
        // Neuer Schnitt in der Mitte der laengsten Achse
        int a = 0;
        for (int i = 1; i < 3; ++i) if (m_size[i] > m_size[a]) a = i;
        addCutRow({a, m_lo[a] + m_size[a] / 2});
    });
    connect(bDel, &QPushButton::clicked, this, [this] {
        const int r = m_cuts->currentRow();
        if (r >= 0) m_cuts->removeRow(r);
        else if (m_cuts->rowCount() > 0) m_cuts->removeRow(m_cuts->rowCount() - 1);
    });
    m_hint = hint;
    updateLabels();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Apply)->setText("Vorschau");
    auto* remove = buttons->addButton(QString::fromUtf8("Teilen aufheben"), QDialogButtonBox::ResetRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, this, [this] { emit applyRequested(this->plan()); });
    connect(remove, &QPushButton::clicked, this, [this] { m_remove = true; accept(); });

    auto* lay = new QVBoxLayout(this);
    lay->addWidget(info);
    auto* cutTitle = new QLabel("<b>Schnitte</b>");
    lay->addWidget(cutTitle);
    lay->addWidget(m_cuts);
    lay->addLayout(cutButtons);
    auto* connTitle = new QLabel("<b>Verbindung der Teile</b>");
    lay->addWidget(connTitle);
    lay->addLayout(m_form);
    lay->addWidget(buttons);
    resize(460, 560);
}

void SplitDialog::addCutRow(const fw::SplitCut& c)
{
    const int r = m_cuts->rowCount();
    m_cuts->insertRow(r);
    auto* axis = new QComboBox;
    axis->addItems({"X", "Y", "Z"});
    axis->setCurrentIndex(c.axis);
    auto* pos = mmBox(-10000, 10000, c.pos, " mm", 1);
    m_cuts->setCellWidget(r, 0, axis);
    m_cuts->setCellWidget(r, 1, pos);
}

void SplitDialog::updateLabels()
{
    const auto c = static_cast<fw::SplitConnector>(m_conn->currentIndex());
    const bool any = c != fw::SplitConnector::None;
    for (QWidget* w : {static_cast<QWidget*>(m_diameter), static_cast<QWidget*>(m_length), static_cast<QWidget*>(m_clearance),
                       static_cast<QWidget*>(m_margin), static_cast<QWidget*>(m_count)})
        m_form->setRowVisible(w, any);
    m_form->setRowVisible(m_pins, c == fw::SplitConnector::Pins);
    m_form->setRowVisible(m_count, any && c != fw::SplitConnector::Dovetail);
    auto label = [this](QWidget* w, const QString& t) {
        if (auto* l = qobject_cast<QLabel*>(m_form->labelForField(w))) l->setText(t);
    };
    m_diameter->setPrefix(QString());
    m_diameter->setSuffix(" mm");
    m_diameter->setDecimals(2);
    switch (c) {
    case fw::SplitConnector::Pins:
        label(m_diameter, "Stiftdurchmesser:"); label(m_length, QString::fromUtf8("Stiftlänge:"));
        m_hint->setText(QString::fromUtf8("Auf beiden Seiten entstehen Löcher (Durchmesser + Spiel). Die Stifte werden mitgedruckt oder z. B. als Holzdübel oder Stahlstift zugekauft."));
        break;
    case fw::SplitConnector::Peg:
        label(m_diameter, "Zapfendurchmesser:"); label(m_length, QString::fromUtf8("Zapfenlänge:"));
        m_hint->setText(QString::fromUtf8("Ein Teil bekommt einen angedruckten Zapfen, das andere das passende Loch mit Spiel."));
        break;
    case fw::SplitConnector::Dovetail:
        label(m_diameter, "Breite am Grund:"); label(m_length, "Tiefe:");
        m_hint->setText(QString::fromUtf8("Eine Schwalbenschwanz-Feder (15°) läuft quer über die ganze Schnittfläche, die Teile werden ineinander geschoben."));
        break;
    case fw::SplitConnector::Screw:
        label(m_diameter, "Schraube M:"); label(m_length, QString::fromUtf8("Schraubenlänge:"));
        m_diameter->setSuffix(QString());
        m_diameter->setDecimals(1);
        m_hint->setText(QString::fromUtf8("Durchgangsloch mit Kopfsenkung auf der einen und Sechskant-Mutterfalle auf der anderen Seite (Mutter von außen einlegen)."));
        break;
    case fw::SplitConnector::None:
        m_hint->setText(QString::fromUtf8("Die Teile werden nur geschnitten, z. B. zum Kleben."));
        break;
    }
}

fw::SplitPlan SplitDialog::plan() const
{
    fw::SplitPlan p;
    for (int r = 0; r < m_cuts->rowCount(); ++r) {
        auto* axis = qobject_cast<QComboBox*>(m_cuts->cellWidget(r, 0));
        auto* pos = qobject_cast<QDoubleSpinBox*>(m_cuts->cellWidget(r, 1));
        if (axis && pos) p.cuts.push_back({axis->currentIndex(), pos->value()});
    }
    p.connector = static_cast<fw::SplitConnector>(m_conn->currentIndex());
    p.diameter = m_diameter->value();
    p.length = m_length->value();
    p.clearance = m_clearance->value();
    p.margin = m_margin->value();
    p.count = m_count->value();
    p.printPins = m_pins->isChecked();
    return p;
}

// --- Varianten --------------------------------------------------------------------

VariantDialog::VariantDialog(const fw::PartDocument& doc, QWidget* parent)
    : QDialog(parent), m_doc(doc), m_table(new QTableWidget)
{
    setWindowTitle(QString::fromUtf8("Varianten – %1").arg(QString::fromStdString(doc.name())));
    auto* top = new QVBoxLayout(this);
    auto* intro = new QLabel(QString::fromUtf8(
        "Eine Zeile je Variante (z. B. S, M, L). Spalten sind Parameter – Zahl oder Gleichung – oder Features, "
        "die in der Variante berechnet (Haken) oder unterdrückt werden. Leere Zellen ändern nichts. "
        "Doppelklick auf eine Variante im Modellbrowser schaltet um."));
    intro->setWordWrap(true);
    top->addWidget(intro);

    auto* bar = new QHBoxLayout;
    auto* addParam = new QPushButton(QString::fromUtf8("Parameter-Spalte"));
    auto* paramMenu = new QMenu(addParam);
    for (const auto& u : doc.userParameters())
        paramMenu->addAction(QString::fromUtf8("%1  (Benutzer)").arg(QString::fromStdString(u.name)), this, [this, u] {
            addColumn({u.name, false});
        });
    if (!doc.userParameters().empty()) paramMenu->addSeparator();
    for (const auto& p : doc.parameters()) {
        if (p.user || p.name.empty()) continue;
        paramMenu->addAction(QString::fromUtf8("%1  –  %2").arg(QString::fromStdString(p.name), QString::fromStdString(p.owner)), this, [this, p] {
            addColumn({p.name, false});
        });
    }
    addParam->setMenu(paramMenu);
    auto* addFeat = new QPushButton(QString::fromUtf8("Feature-Spalte"));
    auto* featMenu = new QMenu(addFeat);
    for (const auto& f : doc.features()) {
        if (f->type() == fw::FeatureType::Sketch) continue;
        const std::string n = f->name();
        featMenu->addAction(QString::fromStdString(n), this, [this, n] { addColumn({n, true}); });
    }
    addFeat->setMenu(featMenu);
    auto* delCol = new QPushButton(QString::fromUtf8("Spalte entfernen"));
    auto* addVar = new QPushButton(QString::fromUtf8("Variante hinzufügen"));
    addVar->setToolTip(QString::fromUtf8("Neue Zeile mit den aktuellen Werten des Bauteils"));
    auto* delVar = new QPushButton(QString::fromUtf8("Variante entfernen"));
    for (auto* b : {addParam, addFeat, delCol}) bar->addWidget(b);
    bar->addStretch();
    for (auto* b : {addVar, delVar}) bar->addWidget(b);
    top->addLayout(bar);

    m_table->setColumnCount(1);
    m_table->setHorizontalHeaderLabels({"Variante"});
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->setColumnWidth(0, 120);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectItems);
    top->addWidget(m_table, 1);

    const fw::VariantTable& t = doc.variants();
    for (const auto& c : t.columns) addColumn(c);
    for (const auto& r : t.rows) addRow(QString::fromStdString(r.name), r.values);
    m_active = t.active;
    markActive();

    auto* bottom = new QHBoxLayout;
    auto* activate = new QPushButton(QString::fromUtf8("Gewählte aktivieren"));
    auto* exportAll = new QPushButton(QString::fromUtf8("Alle exportieren …"));
    exportAll->setToolTip(QString::fromUtf8("Jede Variante als eigene STL- oder STEP-Datei speichern"));
    bottom->addWidget(activate);
    bottom->addWidget(exportAll);
    bottom->addStretch();
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bottom->addWidget(buttons);
    top->addLayout(bottom);

    connect(delCol, &QPushButton::clicked, this, [this] {
        const int c = m_table->currentColumn();
        if (c < 1) return;
        m_table->removeColumn(c);
        m_cols.erase(m_cols.begin() + (c - 1));
    });
    connect(addVar, &QPushButton::clicked, this, [this] {
        std::vector<std::string> values;
        for (const auto& c : m_cols) values.push_back(m_doc.variantValue(c));
        addRow(QString::fromUtf8("Variante%1").arg(m_table->rowCount() + 1), values);
        m_table->setCurrentCell(m_table->rowCount() - 1, 0);
        m_table->editItem(m_table->item(m_table->rowCount() - 1, 0));
    });
    connect(delVar, &QPushButton::clicked, this, [this] {
        const int r = m_table->currentRow();
        if (r < 0) return;
        m_table->removeRow(r);
        if (m_active == r) m_active = -1;
        else if (m_active > r) --m_active;
        markActive();
    });
    connect(activate, &QPushButton::clicked, this, [this] {
        if (m_table->currentRow() < 0) return;
        if (!validate()) return;
        m_activate = m_table->currentRow();
        accept();
    });
    connect(exportAll, &QPushButton::clicked, this, [this] {
        if (m_table->rowCount() == 0 || !validate()) return;
        m_export = true;
        accept();
    });
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { if (validate()) accept(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    resize(720, 420);
}

QString VariantDialog::columnTitle(const fw::VariantColumn& c) const
{
    if (c.feature) return QString::fromStdString(c.name);
    for (const auto& p : m_doc.parameters())
        if (p.name == c.name && !p.user)
            return QString::fromUtf8("%1\n%2").arg(QString::fromStdString(c.name), QString::fromStdString(p.owner));
    return QString::fromStdString(c.name);
}

void VariantDialog::addColumn(const fw::VariantColumn& c)
{
    for (const auto& e : m_cols)
        if (e.name == c.name && e.feature == c.feature) return;
    m_cols.push_back(c);
    const int col = m_table->columnCount();
    m_table->insertColumn(col);
    auto* h = new QTableWidgetItem(columnTitle(c));
    for (const auto& p : m_doc.parameters())
        if (p.name == c.name) h->setToolTip(QString::fromStdString(p.owner));
    if (c.feature) h->setToolTip(QString::fromUtf8("Haken: Feature wird berechnet, ohne Haken: unterdrückt"));
    m_table->setHorizontalHeaderItem(col, h);
    m_table->setColumnWidth(col, c.feature ? 110 : 150);
    const std::string current = m_doc.variantValue(c);
    for (int r = 0; r < m_table->rowCount(); ++r) {
        auto* it = new QTableWidgetItem;
        if (c.feature) {
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            it->setCheckState(current == "0" ? Qt::Unchecked : Qt::Checked);
        } else {
            it->setText(QString::fromStdString(current));
        }
        m_table->setItem(r, col, it);
    }
}

void VariantDialog::addRow(const QString& name, const std::vector<std::string>& values)
{
    const int r = m_table->rowCount();
    m_table->insertRow(r);
    m_table->setItem(r, 0, new QTableWidgetItem(name));
    for (size_t i = 0; i < m_cols.size(); ++i) {
        const std::string v = i < values.size() ? values[i] : std::string();
        auto* it = new QTableWidgetItem;
        if (m_cols[i].feature) {
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
            it->setCheckState(v == "0" ? Qt::Unchecked : Qt::Checked);
        } else {
            it->setText(QString::fromStdString(v));
        }
        m_table->setItem(r, static_cast<int>(i) + 1, it);
    }
}

void VariantDialog::markActive()
{
    for (int r = 0; r < m_table->rowCount(); ++r) {
        QTableWidgetItem* it = m_table->item(r, 0);
        if (!it) continue;
        QFont f = it->font();
        f.setBold(r == m_active);
        it->setFont(f);
        it->setToolTip(r == m_active ? QString::fromUtf8("Aktive Variante") : QString());
    }
}

bool VariantDialog::validate()
{
    std::set<QString> names;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QString n = m_table->item(r, 0) ? m_table->item(r, 0)->text().trimmed() : QString();
        if (n.isEmpty() || !names.insert(n).second) {
            QMessageBox::warning(this, "Varianten", QString::fromUtf8("Jede Variante braucht einen eigenen Namen (Zeile %1).").arg(r + 1));
            return false;
        }
    }
    return true;
}

fw::VariantTable VariantDialog::table() const
{
    fw::VariantTable t;
    t.columns = m_cols;
    for (int r = 0; r < m_table->rowCount(); ++r) {
        fw::VariantRow row;
        row.name = m_table->item(r, 0)->text().trimmed().toStdString();
        for (size_t i = 0; i < m_cols.size(); ++i) {
            const QTableWidgetItem* it = m_table->item(r, static_cast<int>(i) + 1);
            if (m_cols[i].feature) row.values.push_back(it && it->checkState() == Qt::Unchecked ? "0" : "1");
            else {
                QString v = it ? it->text().trimmed() : QString();
                // Dezimalkomma bei reinen Zahlen erlauben (in Gleichungen trennt das Komma Argumente)
                static const QRegularExpression plain(QStringLiteral("^-?\\d+,\\d+$"));
                if (plain.match(v).hasMatch()) v.replace(',', '.');
                row.values.push_back(v.toStdString());
            }
        }
        t.rows.push_back(row);
    }
    t.active = m_active < static_cast<int>(t.rows.size()) ? m_active : -1;
    return t;
}
