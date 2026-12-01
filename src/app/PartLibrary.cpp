#include "app/PartLibrary.h"

#include "app/Icons.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QComboBox>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

constexpr int RoleKind = Qt::UserRole;      // StdKind oder -1 (eigene Datei)
constexpr int RoleFile = Qt::UserRole + 1;  // Pfad bei eigenen Teilen

QString de(double v) { return QLocale(QLocale::German).toString(v, 'g', 6); }

QString folderSetting() { return QSettings().value("bibliothek/ordner").toString(); }

} // namespace

PartLibraryDialog::PartLibraryDialog(QWidget* parent) : QDialog(parent)
{
    setWindowTitle(QString::fromUtf8("Normteil platzieren"));
    resize(720, 480);
    auto* v = new QVBoxLayout(this);
    auto* h = new QHBoxLayout;
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setIconSize(QSize(20, 20));
    m_tree->setMinimumWidth(300);
    h->addWidget(m_tree, 1);

    auto* right = new QVBoxLayout;
    auto* form = m_form = new QFormLayout;
    m_size = new QComboBox;
    m_length = new QComboBox;
    m_length->setEditable(true);
    m_magD = new QDoubleSpinBox;
    m_magD->setRange(1, 100);
    m_magD->setDecimals(1);
    m_magD->setSuffix(" mm");
    m_magD->setValue(8);
    m_magH = new QDoubleSpinBox;
    m_magH->setRange(0.5, 50);
    m_magH->setDecimals(1);
    m_magH->setSuffix(" mm");
    m_magH->setValue(3);
    m_count = new QSpinBox;
    m_count->setRange(1, 100);
    form->addRow(QString::fromUtf8("Größe"), m_size);
    form->addRow(QString::fromUtf8("Länge"), m_length);
    form->addRow(QString::fromUtf8("Durchmesser"), m_magD);
    form->addRow(QString::fromUtf8("Höhe"), m_magH);
    form->addRow(QString::fromUtf8("Anzahl"), m_count);
    right->addLayout(form);
    m_info = new QLabel;
    m_info->setWordWrap(true);
    m_info->setTextFormat(Qt::RichText);
    m_info->setStyleSheet("color: #3a4250; background: #f4f6f9; border: 1px solid #d0d5dc; padding: 6px;");
    m_info->setMinimumHeight(120);
    m_info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    right->addWidget(m_info);
    right->addStretch();
    m_folder = new QLabel;
    m_folder->setWordWrap(true);
    m_folder->setStyleSheet("color: #6b7380;");
    right->addWidget(m_folder);
    auto* pick = new QPushButton(QString::fromUtf8("Ordner für eigene Teile …"));
    pick->setToolTip(QString::fromUtf8("Ordner mit eigenen Teilen (FormWerk, STEP, STL), z. B. aus Inventor als STEP exportiert"));
    right->addWidget(pick);
    h->addLayout(right, 1);
    v->addLayout(h);

    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText("Platzieren");
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_tree, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* it) {
        // Klick auf eine Gruppe waehlt deren erstes Teil
        if (it && !it->data(0, RoleKind).isValid() && it->childCount() > 0 && it->child(0)->data(0, RoleKind).isValid()) {
            m_tree->setCurrentItem(it->child(0));
            return;
        }
        updateForm();
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it) {
        if (it && it->data(0, RoleKind).isValid()) accept();
    });
    connect(m_size, &QComboBox::currentIndexChanged, this, [this] {
        // Laengen passend zur Groesse
        fw::StdPartSpec s;
        if (currentSpec(s) && (s.kind == fw::StdKind::SocketScrew || s.kind == fw::StdKind::HexScrew || s.kind == fw::StdKind::CountersunkScrew)) {
            const QString keep = m_length->currentText();
            QSignalBlocker b(m_length);
            m_length->clear();
            if (const auto* m = fw::metricSize(s.size))
                for (double l : fw::screwLengths(*m)) m_length->addItem(de(l));
            const int i = m_length->findText(keep);
            m_length->setCurrentIndex(i >= 0 ? i : std::min(2, m_length->count() - 1));
        }
        updateForm();
    });
    connect(m_length, &QComboBox::currentTextChanged, this, [this] { updateForm(); });
    connect(m_magD, &QDoubleSpinBox::valueChanged, this, [this] { updateForm(); });
    connect(m_magH, &QDoubleSpinBox::valueChanged, this, [this] { updateForm(); });
    connect(pick, &QPushButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, QString::fromUtf8("Ordner für eigene Teile"), folderSetting());
        if (dir.isEmpty()) return;
        QSettings().setValue("bibliothek/ordner", dir);
        fillTree();
    });
    fillTree();
}

void PartLibraryDialog::fillTree()
{
    m_tree->clear();
    using fw::StdKind;
    const StdKind kinds[] = {StdKind::SocketScrew, StdKind::HexScrew, StdKind::CountersunkScrew, StdKind::HexNut, StdKind::Washer,
                             StdKind::HeatInsert, StdKind::Magnet, StdKind::Bearing};
    QTreeWidgetItem* first = nullptr;
    QTreeWidgetItem* cat = nullptr;
    QString catName;
    for (StdKind k : kinds) {
        const QString c = QString::fromUtf8(fw::stdKindCategory(k));
        if (c != catName) {
            cat = new QTreeWidgetItem(m_tree, {c});
            cat->setIcon(0, makeIcon(Icon::Library));
            cat->setFlags(Qt::ItemIsEnabled);
            catName = c;
        }
        auto* it = new QTreeWidgetItem(cat, {QString::fromUtf8(fw::stdKindName(k))});
        it->setData(0, RoleKind, static_cast<int>(k));
        if (!first) first = it;
    }
    auto* own = new QTreeWidgetItem(m_tree, {QString::fromUtf8("Eigene Teile")});
    own->setIcon(0, makeIcon(Icon::OpenDoc));
    own->setFlags(Qt::ItemIsEnabled);
    const QString dir = folderSetting();
    int n = 0;
    if (!dir.isEmpty() && QDir(dir).exists()) {
        QDirIterator di(dir, {"*.fwpart", "*.step", "*.stp", "*.stl", "*.STEP", "*.STP", "*.STL"}, QDir::Files, QDirIterator::Subdirectories);
        QStringList files;
        while (di.hasNext()) files << di.next();
        files.sort(Qt::CaseInsensitive);
        for (const QString& f : files) {
            auto* it = new QTreeWidgetItem(own, {QDir(dir).relativeFilePath(f)});
            it->setIcon(0, makeIcon(Icon::Extrude));
            it->setData(0, RoleKind, -1);
            it->setData(0, RoleFile, f);
            ++n;
        }
        m_folder->setText(QString::fromUtf8("Eigene Teile: %1 (%2 Dateien)").arg(QDir::toNativeSeparators(dir)).arg(n));
    } else {
        m_folder->setText(QString::fromUtf8("Eigene Teile: noch kein Ordner gewählt"));
    }
    if (n == 0) {
        auto* hint = new QTreeWidgetItem(own, {QString::fromUtf8("(Ordner wählen, z. B. mit STEP-Dateien)")});
        hint->setFlags(Qt::NoItemFlags);
    }
    m_tree->expandAll();
    m_tree->setCurrentItem(first);
}

bool PartLibraryDialog::currentSpec(fw::StdPartSpec& spec) const
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    if (!it || !it->data(0, RoleKind).isValid() || it->data(0, RoleKind).toInt() < 0) return false;
    spec.kind = static_cast<fw::StdKind>(it->data(0, RoleKind).toInt());
    spec.size = m_size->currentText().toStdString();
    bool ok = false;
    const double l = QLocale(QLocale::German).toDouble(m_length->currentText(), &ok);
    spec.length = ok ? l : m_length->currentText().toDouble();
    spec.height = 0;
    if (spec.kind == fw::StdKind::Magnet) {
        spec.size.clear();
        spec.length = m_magD->value();
        spec.height = m_magH->value();
    }
    return true;
}

QString PartLibraryDialog::currentFile() const
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    if (!it || it->data(0, RoleKind).toInt() != -1) return {};
    return it->data(0, RoleFile).toString();
}

void PartLibraryDialog::updateForm()
{
    const QTreeWidgetItem* it = m_tree->currentItem();
    const int k = it && it->data(0, RoleKind).isValid() ? it->data(0, RoleKind).toInt() : -2;
    using fw::StdKind;
    const bool screw = k == static_cast<int>(StdKind::SocketScrew) || k == static_cast<int>(StdKind::HexScrew) ||
                       k == static_cast<int>(StdKind::CountersunkScrew);
    const bool magnet = k == static_cast<int>(StdKind::Magnet);
    const bool bearing = k == static_cast<int>(StdKind::Bearing);
    const bool isStd = k >= 0;

    // Groessen fuer die Art
    const QString keep = m_size->currentText();
    QStringList sizes;
    if (bearing) {
        for (const auto& b : fw::bearingSizes()) sizes << QString::fromUtf8(b.name);
    } else if (isStd && !magnet) {
        for (const auto& m : fw::metricSizes())
            if (k != static_cast<int>(StdKind::HeatInsert) || m.insertLen > 0) sizes << QString::fromUtf8(m.name);
    }
    QStringList current;
    for (int i = 0; i < m_size->count(); ++i) current << m_size->itemText(i);
    if (current != sizes) {
        QSignalBlocker b(m_size);
        m_size->clear();
        m_size->addItems(sizes);
        const int i = m_size->findText(keep);
        m_size->setCurrentIndex(i >= 0 ? i : sizes.indexOf(bearing ? "608" : "M3"));
        if (screw) {
            QSignalBlocker bl(m_length);
            m_length->clear();
            if (const auto* m = fw::metricSize(m_size->currentText().toStdString()))
                for (double l : fw::screwLengths(*m)) m_length->addItem(de(l));
            const int ten = m_length->findText("10");
            m_length->setCurrentIndex(ten >= 0 ? ten : std::min(2, m_length->count() - 1));
        }
    }
    if (screw && m_length->count() == 0) {
        QSignalBlocker bl(m_length);
        if (const auto* m = fw::metricSize(m_size->currentText().toStdString()))
            for (double l : fw::screwLengths(*m)) m_length->addItem(de(l));
        m_length->setCurrentIndex(std::min(2, m_length->count() - 1));
    }
    m_form->setRowVisible(m_size, isStd && !magnet);
    m_form->setRowVisible(m_length, screw);
    m_form->setRowVisible(m_magD, magnet);
    m_form->setRowVisible(m_magH, magnet);
    m_form->setRowVisible(m_count, isStd || !currentFile().isEmpty());

    // Masse anzeigen
    QString info;
    fw::StdPartSpec s;
    if (currentSpec(s)) {
        info = "<b>" + QString::fromStdString(s.displayName()) + "</b><br>";
        if (const auto* m = fw::metricSize(s.size)) {
            switch (s.kind) {
            case StdKind::SocketScrew:
                info += QString::fromUtf8("Kopf Ø %1 × %2 mm, Innensechskant SW %3<br>Durchgangsbohrung Ø %4 mm")
                            .arg(de(m->headD), de(m->headK), de(m->socket), de(m->clearance));
                break;
            case StdKind::HexScrew:
                info += QString::fromUtf8("Kopf SW %1, Höhe %2 mm<br>Durchgangsbohrung Ø %3 mm").arg(de(m->hexS), de(m->hexK), de(m->clearance));
                break;
            case StdKind::CountersunkScrew:
                info += QString::fromUtf8("Kopf Ø %1 mm (90°), Länge inkl. Kopf<br>Durchgangsbohrung Ø %2 mm").arg(de(m->cskD), de(m->clearance));
                break;
            case StdKind::HexNut:
                info += QString::fromUtf8("SW %1, Höhe %2 mm<br>Muttertasche im Druck: SW %3, %4 mm tief")
                            .arg(de(m->nutS), de(m->nutM), de(m->nutS + 0.3), de(m->nutM + 0.3));
                break;
            case StdKind::Washer:
                info += QString::fromUtf8("Ø %1 / %2 mm, %3 mm dick").arg(de(m->washerD1), de(m->washerD2), de(m->washerH));
                break;
            case StdKind::HeatInsert:
                info += QString::fromUtf8("Außen Ø %1 mm, Länge %2 mm<br>Aufnahme im Druck: Ø %3 mm, %4 mm tief<br>"
                                          "<i>Richtwerte, je nach Hersteller anpassen</i>")
                            .arg(de(m->insertOD), de(m->insertLen), de(m->insertHole), de(m->insertLen + 1));
                break;
            default:
                break;
            }
        } else if (s.kind == StdKind::Bearing) {
            for (const auto& b : fw::bearingSizes())
                if (s.size == b.name)
                    info += QString::fromUtf8("d %1 × D %2 × B %3 mm<br>Lagersitz im Druck: Passung „fest“ (Prüfen › Kalibrieren)")
                                .arg(de(b.d), de(b.D), de(b.B));
        } else if (s.kind == StdKind::Magnet) {
            info += QString::fromUtf8("Tasche im Druck: Ø %1 mm, %2 mm tief").arg(de(s.length + 0.2), de(s.height + 0.2));
        }
        info += QString::fromUtf8("<br><br>Auflagefläche liegt in der XY-Ebene, Achse in Z – mit „Einfügen“ direkt in eine Bohrung setzen.");
    } else if (!currentFile().isEmpty()) {
        info = "<b>" + QFileInfo(currentFile()).fileName() + "</b><br>" + QDir::toNativeSeparators(currentFile());
    }
    m_info->setText(info);
}

std::vector<fw::Component> PartLibraryDialog::result() const
{
    std::vector<fw::Component> out;
    fw::Component c;
    fw::StdPartSpec s;
    if (currentSpec(s)) {
        c.file = s.toText();
        c.name = s.displayName();
    } else if (!currentFile().isEmpty()) {
        c.file = QFileInfo(currentFile()).absoluteFilePath().toUtf8().toStdString();
        c.name = QFileInfo(currentFile()).completeBaseName().toUtf8().toStdString();
    } else {
        return out;
    }
    for (int i = 0; i < m_count->value(); ++i) out.push_back(c);
    return out;
}
