#include "app/AssemblyWindow.h"

#include "app/Icons.h"
#include "app/DrawingView.h"
#include "app/OcctView.h"
#include "app/PartLibrary.h"
#include "core/StandardParts.h"
#include "core/ImportFeature.h"
#include "core/ModifyFeatures.h"
#include "core/Thumbnail.h"

#include <AIS_InteractiveContext.hxx>
#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Graphic3d_Camera.hxx>
#include <Prs3d_Drawer.hxx>
#include <StlAPI_Writer.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>

#include <QSlider>
#include <QComboBox>
#include <QThread>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QLocale>
#include <QTreeWidgetItemIterator>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTableWidget>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <set>

namespace {

std::string toStd(const QString& s) { return s.toUtf8().toStdString(); }
QString fromStd(const std::string& s) { return QString::fromUtf8(s.c_str()); }

Quantity_Color paletteColor(int i)
{
    static const double c[][3] = {
        {0.78, 0.80, 0.83}, {0.93, 0.66, 0.25}, {0.38, 0.62, 0.86}, {0.45, 0.74, 0.47},
        {0.70, 0.52, 0.82}, {0.88, 0.80, 0.42}, {0.42, 0.78, 0.78}, {0.86, 0.56, 0.62},
    };
    const auto& v = c[static_cast<size_t>(i) % 8];
    return Quantity_Color(v[0], v[1], v[2], Quantity_TOC_RGB);
}

// Gewaehlte Teilform in den Bauteil-Koordinaten suchen. Die Auswahl kann mit oder ohne
// Bauteil-Lage geliefert werden; gleiche TShape allein reicht nicht (Deckflaeche einer
// Extrusion ist eine verschobene Kopie der Grundflaeche).
TopoDS_Shape localSubShape(const TopoDS_Shape& body, const gp_Trsf& trsf, const TopoDS_Shape& picked)
{
    if (picked.IsNull()) return {};
    const TopLoc_Location loc(trsf);
    for (TopExp_Explorer ex(body, picked.ShapeType()); ex.More(); ex.Next())
        if (ex.Current().IsSame(picked)) return ex.Current();
    for (TopExp_Explorer ex(body, picked.ShapeType()); ex.More(); ex.Next())
        if (ex.Current().Moved(loc).IsSame(picked)) return ex.Current();
    return {};
}

int mateIndex(const QTreeWidgetItem* it, int kind)
{
    if (!it || it->data(0, Qt::UserRole).toInt() != kind) return -1;
    return it->data(0, Qt::UserRole + 1).toInt();
}

} // namespace

AssemblyWindow::AssemblyWindow(QWidget* parent) : QMainWindow(parent)
{
    setAttribute(Qt::WA_DeleteOnClose);
    resize(1280, 820);
    buildUi();
    updateTitle();
}

void AssemblyWindow::buildUi()
{
    m_view = new OcctView(this);
    setCentralWidget(m_view);

    auto* tb = new QToolBar("Baugruppe", this);
    tb->setIconSize(QSize(32, 32));
    tb->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    tb->setMovable(false);
    addToolBar(Qt::TopToolBarArea, tb);
    auto act = [this, tb](Icon icon, const QString& text, const QString& tip, const QKeySequence& key, auto slot) {
        QAction* a = tb->addAction(makeIcon(icon), text);
        a->setToolTip(tip);
        if (!key.isEmpty()) a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    act(Icon::PlaceComp, "Platzieren", QString::fromUtf8("Bauteile aus Dateien in die Baugruppe setzen"), QKeySequence("P"),
        [this] { cmdPlace(); });
    act(Icon::Library, QString::fromUtf8("Normteil"),
        QString::fromUtf8("Normteile (Schrauben, Muttern, Scheiben, Einschmelzmuttern, Magnete, Lager) und eigene Teile platzieren"),
        QKeySequence("N"), [this] { cmdLibrary(); });
    act(Icon::Mate, QString::fromUtf8("Abhängigkeit"),
        QString::fromUtf8("Zwei Bauteile verbinden: Passend, Fluchtend oder Einfügen (C)"), QKeySequence("C"),
        [this] { cmdConstraint(); });
    act(Icon::Pan, "Verschieben", QString::fromUtf8("Gewähltes Bauteil um Werte verschieben oder drehen"), {},
        [this] { if (m_selected >= 0) cmdMove(m_selected); else statusBar()->showMessage(QString::fromUtf8("Zuerst ein Bauteil anklicken"), 4000); });
    act(Icon::Ground, "Fixieren", QString::fromUtf8("Gewähltes Bauteil fixieren bzw. lösen"), {},
        [this] { if (m_selected >= 0) cmdToggleGround(m_selected); });
    act(Icon::Drive, "Bewegen", QString::fromUtf8("Gelenk bewegen: gewählte Abhängigkeit schieben oder drehen, mit Grenzen und Kollisionsprüfung"), {},
        [this] {
            const int mi = selectedConstraint();
            if (mi >= 0) cmdDrive(mi);
            else statusBar()->showMessage(QString::fromUtf8("Zuerst im Browser eine Abhängigkeit anklicken (z. B. Einfügen für ein Drehgelenk)."), 6000);
        });
    m_explodeAct = act(Icon::Explode, "Explosion", QString::fromUtf8("Explosionsansicht: Bauteile auseinanderziehen, animieren, als Zeichnung ausgeben"), QKeySequence("E"),
                       [this] { setExplode(m_explodeAct->isChecked()); });
    m_explodeAct->setCheckable(true);
    tb->addSeparator();
    act(Icon::PrintCheck, QString::fromUtf8("Kollision"), QString::fromUtf8("Bauteile auf Überschneidungen prüfen"), {},
        [this] { cmdInterference(); });
    act(Icon::Bom, QString::fromUtf8("Stückliste"), QString::fromUtf8("Stückliste anzeigen und als CSV speichern"), {},
        [this] { cmdBom(); });
    act(Icon::Drawing, "Zeichnung", QString::fromUtf8("Baugruppenzeichnung mit Positionsnummern und Stückliste (in der Explosionsansicht auseinandergezogen)"), {},
        [this] { cmdExplodeDrawing(); });
    act(Icon::Update, "Aktualisieren", QString::fromUtf8("Bauteile neu aus ihren Dateien laden"), QKeySequence("F5"),
        [this] { cmdReload(); });
    tb->addSeparator();
    act(Icon::PrintEnv, "Drucken", QString::fromUtf8("Alle Bauteile druckgerecht legen und auf das Druckbett verteilen"), {},
        [this] { cmdPrint(); });
    act(Icon::Disk, "Speichern", "Baugruppe speichern (Strg+S)", QKeySequence::Save, [this] { save(false); });
    act(Icon::Export, "Exportieren", QString::fromUtf8("Ganze Baugruppe als STEP oder STL"), {}, [this] { cmdExport(); });
    act(Icon::Fit, "Alles", "Alles zoomen (Pos1)", QKeySequence("Home"), [this] { m_view->fitAll(); });
    auto* esc = new QAction(this);
    esc->setShortcut(QKeySequence(Qt::Key_Escape));
    connect(esc, &QAction::triggered, this, [this] { if (m_mating) endMate(false); });
    addAction(esc);
    auto* saveAs = new QAction(this);
    saveAs->setShortcut(QKeySequence("Ctrl+Shift+S"));
    connect(saveAs, &QAction::triggered, this, [this] { save(true); });
    addAction(saveAs);

    // Browser
    m_tree = new QTreeWidget;
    m_tree->setHeaderHidden(true);
    m_tree->setIconSize(QSize(20, 20));
    m_tree->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& p) { showTreeMenu(p); });
    connect(m_tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* it, int) {
        const int ci = mateIndex(it, 1);
        if (ci >= 0) selectComponent(ci);
    });
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* it, int) {
        const int ci = mateIndex(it, 1);
        if (ci >= 0 && openPart) {
            QString f = fromStd(m_asm.components[static_cast<size_t>(ci)].file);
            if (QFileInfo(f).isRelative() && !baseDir().isEmpty()) f = QDir(baseDir()).absoluteFilePath(f);
            if (f.endsWith(".fwpart", Qt::CaseInsensitive)) openPart(f);
        }
        const int mi = mateIndex(it, 2);
        if (mi >= 0) cmdEditOffset(mi);
    });
    auto* dock = new QDockWidget("Modell", this);
    dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    dock->setWidget(m_tree);
    dock->setMinimumWidth(240);
    addDockWidget(Qt::LeftDockWidgetArea, dock);

    // Abhaengigkeit: Eigenschaftenfeld rechts
    m_mateDock = new QDockWidget(QString::fromUtf8("Abhängigkeit platzieren"), this);
    m_mateDock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    auto* w = new QWidget;
    auto* v = new QVBoxLayout(w);
    auto* typeRow = new QHBoxLayout;
    m_mateType = new QButtonGroup(this);
    const char* names[] = {"Passend", "Fluchtend", "Einfügen"};
    const char* tips[] = {"Flächen gegeneinander (Normalen entgegengesetzt) oder Achsen fluchtend",
                          "Flächen in einer Ebene, gleiche Richtung",
                          "Kreiskanten: gemeinsame Achse, Auflageflächen aufeinander (z. B. Bolzen in Bohrung)"};
    for (int i = 0; i < 3; ++i) {
        auto* b = new QToolButton;
        b->setText(QString::fromUtf8(names[i]));
        b->setToolTip(QString::fromUtf8(tips[i]));
        b->setCheckable(true);
        b->setMinimumWidth(78);
        m_mateType->addButton(b, i);
        typeRow->addWidget(b);
    }
    m_mateType->button(0)->setChecked(true);
    v->addLayout(typeRow);
    m_mateInfo = new QLabel;
    m_mateInfo->setWordWrap(true);
    m_mateInfo->setMinimumHeight(60);
    v->addWidget(m_mateInfo);
    auto* form = new QFormLayout;
    m_mateOffset = new QDoubleSpinBox;
    m_mateOffset->setRange(-10000, 10000);
    m_mateOffset->setDecimals(2);
    m_mateOffset->setSuffix(" mm");
    form->addRow("Abstand", m_mateOffset);
    m_mateFlip = new QCheckBox("Richtung umkehren");
    form->addRow(m_mateFlip);
    v->addLayout(form);
    auto* btns = new QHBoxLayout;
    auto* ok = new QPushButton("OK");
    auto* apply = new QPushButton("Anwenden");
    apply->setToolTip(QString::fromUtf8("Abhängigkeit anlegen und gleich die nächste wählen"));
    auto* cancel = new QPushButton("Abbrechen");
    btns->addWidget(ok);
    btns->addWidget(apply);
    btns->addWidget(cancel);
    v->addLayout(btns);
    v->addStretch();
    m_mateDock->setWidget(w);
    addDockWidget(Qt::RightDockWidgetArea, m_mateDock);
    m_mateDock->hide();
    connect(ok, &QPushButton::clicked, this, [this] { endMate(true); });
    connect(apply, &QPushButton::clicked, this, [this] { endMate(true); beginMate(); });
    connect(cancel, &QPushButton::clicked, this, [this] { endMate(false); });
    connect(m_mateType, &QButtonGroup::idClicked, this, [this](int id) {
        if (static_cast<int>(m_draft.type) == id) return;
        for (size_t i = 0; i < m_beforeMate.size() && i < m_asm.components.size(); ++i) m_asm.components[i].trsf = m_beforeMate[i];
        m_draft.type = static_cast<fw::MateType>(id);
        m_draft.a = m_draft.b = -1;
        m_pickStep = 0;
        setPickModes();
        updateMatePanel();
        displayComponents();
    });
    connect(m_mateOffset, &QDoubleSpinBox::valueChanged, this, [this](double d) { m_draft.offset = d; previewMate(); });
    connect(m_mateFlip, &QCheckBox::toggled, this, [this](bool on) { m_draft.flip = on; previewMate(); });

    // Explosionsansicht: Eigenschaftenfeld rechts
    m_explodeDock = new QDockWidget("Explosionsansicht", this);
    m_explodeDock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    {
        auto* ew = new QWidget;
        auto* ev = new QVBoxLayout(ew);
        auto* ef = new QFormLayout;
        m_explodeSlider = new QSlider(Qt::Horizontal);
        m_explodeSlider->setRange(0, 100);
        m_explodeSlider->setValue(100);
        ef->addRow(QString::fromUtf8("Ausmaß"), m_explodeSlider);
        auto* spread = new QDoubleSpinBox;
        spread->setRange(0, 10);
        spread->setSingleStep(0.1);
        spread->setDecimals(2);
        spread->setValue(m_asm.explodeSpread);
        spread->setToolTip(QString::fromUtf8("Faktor für den Abstand: automatisch = Bauteilgröße + 5 mm, radial = Abstand vom Mittelpunkt"));
        ef->addRow("Abstand", spread);
        auto* mode = new QComboBox;
        mode->addItems({QString::fromUtf8("Automatisch (nach Abhängigkeiten)"), QString::fromUtf8("Radial (vom Mittelpunkt)"),
                        QString::fromUtf8("Nur Z (übereinander)"), "Nur X", "Nur Y"});
        ef->addRow("Richtung", mode);
        ev->addLayout(ef);
        auto* hint = new QLabel(QString::fromUtf8("Bauteile mit der Maus ziehen, um sie von Hand weiter zu verschieben."));
        hint->setWordWrap(true);
        ev->addWidget(hint);
        auto* row = new QHBoxLayout;
        auto* play = new QPushButton("Abspielen");
        auto* reset = new QPushButton(QString::fromUtf8("Von Hand zurücksetzen"));
        row->addWidget(play);
        row->addWidget(reset);
        ev->addLayout(row);
        auto* drawing = new QPushButton(QString::fromUtf8("Zeichnung (PDF) …"));
        ev->addWidget(drawing);
        auto* exportBtn = new QPushButton(QString::fromUtf8("Als STEP exportieren …"));
        ev->addWidget(exportBtn);
        auto* close = new QPushButton(QString::fromUtf8("Beenden"));
        ev->addWidget(close);
        ev->addStretch();
        m_explodeDock->setWidget(ew);
        connect(m_explodeSlider, &QSlider::valueChanged, this, [this](int v) { m_explodeT = v / 100.0; displayComponents(); });
        connect(spread, &QDoubleSpinBox::valueChanged, this, [this](double v) { m_asm.explodeSpread = v; setModified(); displayComponents(); });
        connect(mode, &QComboBox::currentIndexChanged, this, [this](int i) { m_asm.explodeMode = i; setModified(); displayComponents(); });
        auto* timer = new QTimer(this);
        timer->setInterval(30);
        connect(timer, &QTimer::timeout, this, [this, timer] {
            const int v = m_explodeSlider->value() + 2;
            m_explodeSlider->setValue(std::min(100, v));
            if (v >= 100) timer->stop();
        });
        connect(play, &QPushButton::clicked, this, [this, timer] { m_explodeSlider->setValue(0); timer->start(); });
        connect(reset, &QPushButton::clicked, this, [this] {
            for (auto& c : m_asm.components) c.explode = gp_Vec();
            setModified();
            displayComponents();
        });
        connect(drawing, &QPushButton::clicked, this, [this] { cmdExplodeDrawing(); });
        connect(exportBtn, &QPushButton::clicked, this, [this] {
            const TopoDS_Shape sh = m_asm.explodedCompound(m_explodeT);
            if (sh.IsNull()) return;
            const QString path = QFileDialog::getSaveFileName(this, "Explosionsansicht exportieren",
                                                              fromStd(m_asm.name) + "-explosion.step", "STEP-Dateien (*.step *.stp)");
            if (!path.isEmpty() && !fw::exportStep(sh, QFile::encodeName(path).toStdString()))
                QMessageBox::warning(this, "Exportieren", "Die Datei konnte nicht geschrieben werden.");
        });
        connect(close, &QPushButton::clicked, this, [this] { m_explodeAct->setChecked(false); setExplode(false); });
        addDockWidget(Qt::RightDockWidgetArea, m_explodeDock);
        m_explodeDock->hide();
        // Werte nach dem Laden einer Datei uebernehmen
        connect(m_explodeDock, &QDockWidget::visibilityChanged, this, [this, spread, mode](bool vis) {
            if (!vis) return;
            const QSignalBlocker b1(spread), b2(mode);
            spread->setValue(m_asm.explodeSpread);
            mode->setCurrentIndex(m_asm.explodeMode);
        });
    }

    statusBar()->showMessage(QString::fromUtf8("Platzieren (P) setzt Bauteile ein, Abhängigkeit (C) verbindet sie. "
                                               "Bauteile lassen sich mit der linken Maustaste ziehen."));

    OcctView::DragHandler h;
    h.begin = [this](const Handle(AIS_InteractiveObject)& o) { return onPick(o); };
    h.move = [this](const QPointF& a, const QPointF& b) { onDrag(a, b); };
    h.end = [this] { onDragEnd(); };
    m_view->setDragHandler(h);
}

QString AssemblyWindow::baseDir() const
{
    return m_path.isEmpty() ? QString() : QFileInfo(m_path).absolutePath();
}

void AssemblyWindow::updateTitle()
{
    const QString n = m_path.isEmpty() ? fromStd(m_asm.name) + ".fwasm" : QFileInfo(m_path).fileName();
    setWindowTitle(QString::fromUtf8("%1%2 – FormWerk Baugruppe").arg(n, m_modified ? " *" : ""));
}

void AssemblyWindow::setModified()
{
    m_modified = true;
    m_clashes.clear();
    updateTitle();
}

bool AssemblyWindow::openFile(const QString& path)
{
    QFile f(path);
    fw::Assembly a;
    std::string err;
    if (!f.open(QIODevice::ReadOnly) || !a.fromText(f.readAll().toStdString(), &err)) {
        QMessageBox::warning(this, QString::fromUtf8("Baugruppe öffnen"),
                             QString::fromUtf8("Die Datei konnte nicht gelesen werden.\n%1").arg(fromStd(err)));
        return false;
    }
    m_asm = std::move(a);
    m_path = QFileInfo(path).absoluteFilePath();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_asm.loadAll(toStd(baseDir()));
    std::string serr;
    m_asm.solve(&serr);
    QApplication::restoreOverrideCursor();
    m_modified = false;
    updateTitle();
    refresh(true);
    if (fileSaved) fileSaved(m_path);
    return true;
}

void AssemblyWindow::refresh(bool fit)
{
    refreshBrowser();
    if (m_view->context().IsNull()) {
        QTimer::singleShot(50, this, [this, fit] { refresh(fit); });
        return;
    }
    displayComponents();
    if (fit) m_view->fitAll();
}

void AssemblyWindow::refreshBrowser()
{
    m_tree->clear();
    auto* root = new QTreeWidgetItem(m_tree, {fromStd(m_asm.name)});
    root->setIcon(0, makeIcon(Icon::Assembly));
    for (size_t i = 0; i < m_asm.components.size(); ++i) {
        const auto& c = m_asm.components[i];
        auto* it = new QTreeWidgetItem(root, {fromStd(c.name)});
        it->setIcon(0, makeIcon(c.grounded ? Icon::Ground : (fw::isStdPartRef(c.file) ? Icon::Library : Icon::Extrude)));
        it->setData(0, Qt::UserRole, 1);
        it->setData(0, Qt::UserRole + 1, static_cast<int>(i));
        QString tip = fromStd(c.file);
        if (!c.error.empty()) {
            it->setForeground(0, QColor(200, 30, 30));
            tip += "\n" + fromStd(c.error);
        }
        if (c.grounded) tip += "\nFixiert";
        if (std::find(m_clashes.begin(), m_clashes.end(), static_cast<int>(i)) != m_clashes.end()) {
            it->setForeground(0, QColor(200, 30, 30));
            tip += QString::fromUtf8("\nÜberschneidung mit einem anderen Bauteil");
        }
        it->setToolTip(0, tip);
        if (static_cast<int>(i) == m_selected) it->setSelected(true);
    }
    auto* folder = new QTreeWidgetItem(root, {QString::fromUtf8("Abhängigkeiten")});
    folder->setIcon(0, makeIcon(Icon::Mate));
    for (size_t i = 0; i < m_asm.constraints.size(); ++i) {
        const auto& c = m_asm.constraints[i];
        QString text = fromStd(c.name);
        if (c.drive) text += c.motion == fw::AssemblyConstraint::Motion::Rotate ? QString::fromUtf8(" ⟳") : QString::fromUtf8(" ⇄");
        if (std::abs(c.offset) > 1e-9) text += QString(" (%1 mm)").arg(QLocale().toString(c.offset, 'g', 6));
        auto* it = new QTreeWidgetItem(folder, {text});
        it->setIcon(0, makeIcon(Icon::Mate));
        it->setData(0, Qt::UserRole, 2);
        it->setData(0, Qt::UserRole + 1, static_cast<int>(i));
        auto compName = [this](int k) {
            return k >= 0 && k < static_cast<int>(m_asm.components.size()) ? fromStd(m_asm.components[static_cast<size_t>(k)].name) : QString("?");
        };
        QString tip = QString::fromUtf8("%1: %2 ↔ %3").arg(QString::fromUtf8(fw::mateTypeName(c.type)), compName(c.a), compName(c.b));
        if (c.suppressed) {
            it->setForeground(0, QColor(150, 150, 150));
            tip += QString::fromUtf8("\nUnterdrückt");
        } else if (m_asm.residual(c) > 1e-4) {
            it->setForeground(0, QColor(200, 30, 30));
            tip += QString::fromUtf8("\nNicht erfüllt");
        }
        it->setToolTip(0, tip);
    }
    m_tree->expandAll();
}

void AssemblyWindow::displayComponents()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (auto& a : m_ais) ctx->Remove(a, false);
    m_ais.clear();
    for (size_t i = 0; i < m_asm.components.size(); ++i) {
        const auto& c = m_asm.components[i];
        if (c.shape.IsNull()) { m_ais.emplace_back(); continue; }
        Handle(AIS_Shape) a = new AIS_Shape(c.shape);
        a->Attributes()->SetFaceBoundaryDraw(true);
        const bool clash = std::find(m_clashes.begin(), m_clashes.end(), static_cast<int>(i)) != m_clashes.end();
        a->SetColor(clash ? Quantity_Color(0.86, 0.18, 0.15, Quantity_TOC_RGB) : paletteColor(static_cast<int>(i)));
        ctx->Display(a, AIS_Shaded, 0, false);
        ctx->SetLocation(a, TopLoc_Location(m_explode ? m_asm.explodedTrsf(i, m_explodeT) : c.trsf));
        m_ais.push_back(a);
    }
    setPickModes();
    if (m_selected >= 0 && m_selected < static_cast<int>(m_ais.size()) && !m_mating && !m_ais[static_cast<size_t>(m_selected)].IsNull())
        ctx->AddOrRemoveSelected(m_ais[static_cast<size_t>(m_selected)], false);
    m_view->redraw();
}

void AssemblyWindow::setPickModes()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (const auto& a : m_ais) {
        if (a.IsNull()) continue;
        ctx->Deactivate(a);
        if (!m_mating) ctx->Activate(a, 0);
        else if (m_draft.type == fw::MateType::Insert) ctx->Activate(a, AIS_Shape::SelectionMode(TopAbs_EDGE));
        else ctx->Activate(a, AIS_Shape::SelectionMode(TopAbs_FACE));
    }
}

void AssemblyWindow::selectComponent(int idx)
{
    m_selected = idx;
    const auto& ctx = m_view->context();
    if (!ctx.IsNull() && !m_mating) {
        ctx->ClearSelected(false);
        if (idx >= 0 && idx < static_cast<int>(m_ais.size()) && !m_ais[static_cast<size_t>(idx)].IsNull())
            ctx->AddOrRemoveSelected(m_ais[static_cast<size_t>(idx)], false);
        m_view->redraw();
    }
    for (QTreeWidgetItemIterator it(m_tree); *it; ++it)
        (*it)->setSelected(mateIndex(*it, 1) == idx && idx >= 0);
    if (idx >= 0 && idx < static_cast<int>(m_asm.components.size()))
        statusBar()->showMessage(QString::fromUtf8("%1 – ziehen zum Verschieben, Doppelklick im Browser öffnet das Bauteil")
                                     .arg(fromStd(m_asm.components[static_cast<size_t>(idx)].name)), 5000);
}

bool AssemblyWindow::onPick(const Handle(AIS_InteractiveObject)& o)
{
    int idx = -1;
    for (size_t i = 0; i < m_ais.size(); ++i)
        if (!m_ais[i].IsNull() && m_ais[i] == o) idx = static_cast<int>(i);
    if (idx < 0) return false;
    if (m_explode) {
        selectComponent(idx);
        m_dragIdx = idx;
        m_dragExplode = m_asm.components[static_cast<size_t>(idx)].explode;
        m_dragMoved = false;
        return true;
    }
    if (!m_mating) {
        selectComponent(idx);
        m_dragIdx = m_asm.components[static_cast<size_t>(idx)].grounded ? -1 : idx;
        if (m_dragIdx >= 0) m_dragTrsf = m_asm.components[static_cast<size_t>(idx)].trsf;
        m_dragMoved = false;
        return true;
    }
    const auto& ctx = m_view->context();
    if (!ctx->HasDetectedShape()) return true;
    const auto& comp = m_asm.components[static_cast<size_t>(idx)];
    const TopoDS_Shape sub = localSubShape(comp.shape, comp.trsf, ctx->DetectedShape());
    if (sub.IsNull()) return true;
    const bool edge = sub.ShapeType() == TopAbs_EDGE;
    const gp_Pnt lp = edge ? fw::edgeMidpoint(TopoDS::Edge(sub)) : fw::facePoint(TopoDS::Face(sub));
    const fw::MateGeom g = fw::mateGeometry(comp, lp, edge);
    if (g.kind == fw::MateGeom::None || (m_draft.type == fw::MateType::Insert && g.kind != fw::MateGeom::Circle)) {
        m_mateInfo->setText(QString::fromUtf8("<span style='color:#b02020'>Diese Auswahl geht hier nicht.</span> %1")
                                .arg(m_draft.type == fw::MateType::Insert ? QString::fromUtf8("Bitte eine Kreiskante wählen.")
                                                                          : QString::fromUtf8("Bitte eine ebene oder zylindrische Fläche wählen.")));
        return true;
    }
    if (m_pickStep == 0 || m_pickStep == 2) {
        // neue erste Auswahl (nach Abschluss: neu beginnen)
        if (m_pickStep == 2)
            for (size_t i = 0; i < m_beforeMate.size() && i < m_asm.components.size(); ++i) m_asm.components[i].trsf = m_beforeMate[i];
        m_draft.a = idx;
        m_draft.pa = lp;
        m_draft.edgeA = edge;
        m_draft.b = -1;
        m_pickStep = 1;
        displayComponents();
    } else {
        if (idx == m_draft.a) {
            m_mateInfo->setText(QString::fromUtf8("Die zweite Auswahl muss auf einem anderen Bauteil liegen."));
            return true;
        }
        m_draft.b = idx;
        m_draft.pb = lp;
        m_draft.edgeB = edge;
        m_pickStep = 2;
        updateMatePanel();
        previewMate();
        return true;
    }
    updateMatePanel();
    return true;
}

void AssemblyWindow::onDrag(const QPointF& start, const QPointF& now)
{
    if (m_dragIdx < 0 || m_mating) return;
    const auto& v = m_view->view();
    const double scale = v->Convert(1);   // Weltlaenge je Pixel
    const Handle(Graphic3d_Camera)& cam = v->Camera();
    const gp_Dir up = cam->Up();
    const gp_Dir right = cam->Direction().Crossed(up);
    const gp_Vec d = gp_Vec(right) * ((now.x() - start.x()) * scale) - gp_Vec(up) * ((now.y() - start.y()) * scale);
    if (d.Magnitude() > 1e-9) m_dragMoved = true;
    if (m_explode) {
        auto& c = m_asm.components[static_cast<size_t>(m_dragIdx)];
        c.explode = m_dragExplode + d / std::max(0.05, m_explodeT);
        if (m_dragIdx < static_cast<int>(m_ais.size()) && !m_ais[static_cast<size_t>(m_dragIdx)].IsNull())
            m_view->context()->SetLocation(m_ais[static_cast<size_t>(m_dragIdx)],
                                           TopLoc_Location(m_asm.explodedTrsf(static_cast<size_t>(m_dragIdx), m_explodeT)));
        m_view->redraw();
        return;
    }
    gp_Trsf t;
    t.SetTranslation(d);
    auto& c = m_asm.components[static_cast<size_t>(m_dragIdx)];
    c.trsf = t.Multiplied(m_dragTrsf);
    if (m_dragIdx < static_cast<int>(m_ais.size()) && !m_ais[static_cast<size_t>(m_dragIdx)].IsNull())
        m_view->context()->SetLocation(m_ais[static_cast<size_t>(m_dragIdx)], TopLoc_Location(c.trsf));
    m_view->redraw();
}

void AssemblyWindow::onDragEnd()
{
    if (m_dragIdx < 0 || !m_dragMoved) { m_dragIdx = -1; return; }
    m_dragIdx = -1;
    if (m_explode) {
        setModified();
        return;
    }
    std::string err;
    m_asm.solve(&err);   // Abhaengigkeiten ziehen das Bauteil zurueck
    setModified();
    refresh();
}

void AssemblyWindow::updateMatePanel()
{
    auto compName = [this](int k) { return fromStd(m_asm.components[static_cast<size_t>(k)].name); };
    const bool ins = m_draft.type == fw::MateType::Insert;
    const QString what = ins ? QString::fromUtf8("Kreiskante") : QString::fromUtf8("Fläche");
    QString t;
    if (m_pickStep == 0) t = QString::fromUtf8("<b>1.</b> %1 am ersten Bauteil wählen.").arg(what);
    else if (m_pickStep == 1)
        t = QString::fromUtf8("✓ %1 an <b>%2</b><br><b>2.</b> %3 am zweiten Bauteil wählen.").arg(what, compName(m_draft.a), what);
    else
        t = QString::fromUtf8("✓ %1 ↔ %2<br>Abstand und Richtung anpassen, dann OK.").arg(compName(m_draft.a), compName(m_draft.b));
    m_mateInfo->setText(t);
}

void AssemblyWindow::previewMate()
{
    if (!m_mating || m_pickStep != 2) return;
    fw::Assembly tmp = m_asm;
    for (size_t i = 0; i < m_beforeMate.size() && i < tmp.components.size(); ++i) tmp.components[i].trsf = m_beforeMate[i];
    tmp.constraints.push_back(m_draft);
    std::string err;
    const bool ok = tmp.solve(&err);
    for (size_t i = 0; i < tmp.components.size(); ++i) m_asm.components[i].trsf = tmp.components[i].trsf;
    displayComponents();
    if (!ok) m_mateInfo->setText(QString::fromUtf8("<span style='color:#b02020'>%1</span>").arg(fromStd(err)));
    else updateMatePanel();
}

void AssemblyWindow::cmdConstraint()
{
    if (m_explode) {
        statusBar()->showMessage(QString::fromUtf8("In der Explosionsansicht keine Abhängigkeiten – zuerst Explosion beenden."), 5000);
        return;
    }
    if (m_asm.components.size() < 2) {
        QMessageBox::information(this, QString::fromUtf8("Abhängigkeit"), QString::fromUtf8("Zuerst mindestens zwei Bauteile platzieren."));
        return;
    }
    if (!m_mating) beginMate();
}

void AssemblyWindow::beginMate()
{
    m_mating = true;
    m_beforeMate.clear();
    for (const auto& c : m_asm.components) m_beforeMate.push_back(c.trsf);
    const auto type = static_cast<fw::MateType>(std::max(0, m_mateType->checkedId()));
    m_draft = fw::AssemblyConstraint{};
    m_draft.type = type;
    m_pickStep = 0;
    {
        const QSignalBlocker b1(m_mateOffset), b2(m_mateFlip);
        m_mateOffset->setValue(0);
        m_mateFlip->setChecked(false);
    }
    const auto& ctx = m_view->context();
    if (!ctx.IsNull()) ctx->ClearSelected(false);
    m_mateDock->show();
    setPickModes();
    updateMatePanel();
}

void AssemblyWindow::endMate(bool accept)
{
    if (!m_mating) return;
    for (size_t i = 0; i < m_beforeMate.size() && i < m_asm.components.size(); ++i) m_asm.components[i].trsf = m_beforeMate[i];
    if (accept && m_pickStep == 2) {
        const std::string base = fw::mateTypeName(m_draft.type);
        int n = 1;
        for (bool used = true; used; ) {
            used = false;
            for (const auto& c : m_asm.constraints) if (c.name == base + ":" + std::to_string(n)) { used = true; ++n; break; }
        }
        m_draft.name = base + ":" + std::to_string(n);
        m_asm.constraints.push_back(m_draft);
        std::string err;
        if (!m_asm.solve(&err)) {
            // Nicht erfuellbar: nicht uebernehmen (wie Inventor)
            m_asm.constraints.pop_back();
            for (size_t i = 0; i < m_beforeMate.size() && i < m_asm.components.size(); ++i) m_asm.components[i].trsf = m_beforeMate[i];
            QMessageBox::warning(this, QString::fromUtf8("Abhängigkeit"),
                                 QString::fromUtf8("Die Abhängigkeit wurde nicht angelegt.\n%1").arg(fromStd(err)));
        } else {
            setModified();
        }
    }
    m_mating = false;
    m_pickStep = 0;
    m_mateDock->hide();
    refresh();
}

void AssemblyWindow::cmdPlace()
{
    const QStringList files = QFileDialog::getOpenFileNames(this, "Bauteil platzieren", QSettings().value("letzterOrdner").toString(),
        QString::fromUtf8("Bauteile (*.fwpart *.step *.stp *.stl *.3mf);;FormWerk-Bauteil (*.fwpart);;STEP (*.step *.stp);;STL (*.stl);;3MF (*.3mf)"));
    if (files.isEmpty()) return;
    QSettings().setValue("letzterOrdner", QFileInfo(files.first()).absolutePath());
    std::vector<fw::Component> comps;
    for (const QString& f : files) {
        fw::Component c;
        c.file = toStd(QFileInfo(f).absoluteFilePath());
        c.name = toStd(QFileInfo(f).completeBaseName());
        comps.push_back(std::move(c));
    }
    placeComponents(std::move(comps));
}

void AssemblyWindow::cmdLibrary()
{
    PartLibraryDialog d(this);
    if (d.exec() != QDialog::Accepted) return;
    placeComponents(d.result());
}

// Bauteile laden und rechts neben die bisherige Baugruppe setzen (name = Grundname ohne ":n")
void AssemblyWindow::placeComponents(std::vector<fw::Component> comps)
{
    if (comps.empty()) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList errors;
    for (auto& c : comps) {
        Bnd_Box box;
        for (const auto& o : m_asm.components) if (!o.shape.IsNull()) BRepBndLib::Add(o.placed(), box);
        c.name = m_asm.nextComponentName(c.name);
        if (!fw::Assembly::loadComponent(c, toStd(baseDir()))) {
            errors << QString("%1: %2").arg(fromStd(c.name), fromStd(c.error));
            continue;
        }
        c.grounded = m_asm.components.empty();
        if (!box.IsVoid()) {
            double x0, y0, z0, x1, y1, z1, a0, b0, c0, a1, b1, c1;
            box.Get(x0, y0, z0, x1, y1, z1);
            Bnd_Box own;
            BRepBndLib::Add(c.shape, own);
            own.Get(a0, b0, c0, a1, b1, c1);
            c.trsf.SetTranslation(gp_Vec(x1 + 10 - a0, y0 - b0, z0 - c0));
        }
        m_asm.components.push_back(std::move(c));
    }
    QApplication::restoreOverrideCursor();
    if (!errors.isEmpty())
        QMessageBox::warning(this, "Bauteil platzieren", QString::fromUtf8("Nicht geladen:\n") + errors.join("\n"));
    setModified();
    m_selected = static_cast<int>(m_asm.components.size()) - 1;
    refresh(true);
}

void AssemblyWindow::cmdBom()
{
    // Stueckliste: gleiche Datei bzw. gleiches Normteil = eine Position
    struct Row { QString name, source; int count = 0; };
    std::vector<Row> rows;
    std::vector<std::string> keys;
    for (const auto& c : m_asm.components) {
        auto it = std::find(keys.begin(), keys.end(), c.file);
        if (it != keys.end()) { rows[static_cast<size_t>(it - keys.begin())].count++; continue; }
        keys.push_back(c.file);
        Row r;
        fw::StdPartSpec spec;
        if (fw::StdPartSpec::fromText(c.file, spec)) {
            r.name = fromStd(spec.displayName());
            r.source = QString::fromUtf8("Normteil");
        } else {
            r.name = QFileInfo(fromStd(c.file)).completeBaseName();
            r.source = fromStd(c.file);
        }
        r.count = 1;
        rows.push_back(r);
    }
    QDialog d(this);
    d.setWindowTitle(QString::fromUtf8("Stückliste – %1").arg(fromStd(m_asm.name)));
    d.resize(640, 420);
    auto* v = new QVBoxLayout(&d);
    auto* table = new QTableWidget(static_cast<int>(rows.size()), 4);
    table->setHorizontalHeaderLabels({"Pos.", "Menge", "Benennung", "Quelle"});
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    for (size_t i = 0; i < rows.size(); ++i) {
        const int r = static_cast<int>(i);
        table->setItem(r, 0, new QTableWidgetItem(QString::number(r + 1)));
        table->setItem(r, 1, new QTableWidgetItem(QString::number(rows[i].count)));
        table->setItem(r, 2, new QTableWidgetItem(rows[i].name));
        table->setItem(r, 3, new QTableWidgetItem(rows[i].source));
    }
    table->resizeColumnsToContents();
    table->horizontalHeader()->setStretchLastSection(true);
    v->addWidget(table);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* csv = bb->addButton(QString::fromUtf8("Als CSV speichern …"), QDialogButtonBox::ActionRole);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    connect(csv, &QPushButton::clicked, &d, [this, &d, rows] {
        const QString path = QFileDialog::getSaveFileName(&d, QString::fromUtf8("Stückliste speichern"),
                                                          fromStd(m_asm.name) + "-Stueckliste.csv", "CSV (*.csv)");
        if (path.isEmpty()) return;
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(&d, QString::fromUtf8("Stückliste"), "Die Datei konnte nicht geschrieben werden.");
            return;
        }
        // Semikolon und BOM: oeffnet sich in deutschem Excel direkt richtig
        QByteArray out = "\xEF\xBB\xBFPos.;Menge;Benennung;Quelle\r\n";
        auto q = [](QString t) { return "\"" + t.replace("\"", "\"\"") + "\""; };
        for (size_t i = 0; i < rows.size(); ++i)
            out += QString("%1;%2;%3;%4\r\n").arg(i + 1).arg(rows[i].count).arg(q(rows[i].name), q(rows[i].source)).toUtf8();
        f.write(out);
    });
    v->addWidget(bb);
    d.exec();
}

void AssemblyWindow::cmdMove(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(m_asm.components.size())) return;
    auto& c = m_asm.components[static_cast<size_t>(idx)];
    QDialog d(this);
    d.setWindowTitle(QString::fromUtf8("%1 verschieben").arg(fromStd(c.name)));
    auto* f = new QFormLayout(&d);
    auto spin = [&](const QString& suffix, double range) {
        auto* s = new QDoubleSpinBox;
        s->setRange(-range, range);
        s->setDecimals(2);
        s->setSuffix(suffix);
        return s;
    };
    QDoubleSpinBox* t[3];
    QDoubleSpinBox* r[3];
    const char* ax[] = {"X", "Y", "Z"};
    for (int i = 0; i < 3; ++i) { t[i] = spin(" mm", 10000); f->addRow(QString("Verschieben %1").arg(ax[i]), t[i]); }
    for (int i = 0; i < 3; ++i) { r[i] = spin(QString::fromUtf8(" °"), 360); f->addRow(QString("Drehen um %1").arg(ax[i]), r[i]); }
    if (c.grounded)
        f->addRow(new QLabel(QString::fromUtf8("Hinweis: das Bauteil ist fixiert; die Lage wird trotzdem geändert.")));
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    f->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    Bnd_Box box;
    BRepBndLib::Add(c.placed(), box);
    double x0, y0, z0, x1, y1, z1;
    box.Get(x0, y0, z0, x1, y1, z1);
    const gp_Pnt ctr((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
    const gp_Dir dirs[] = {gp::DX(), gp::DY(), gp::DZ()};
    gp_Trsf m;
    for (int i = 0; i < 3; ++i) {
        if (std::abs(r[i]->value()) < 1e-9) continue;
        gp_Trsf rot;
        rot.SetRotation(gp_Ax1(ctr, dirs[i]), r[i]->value() * std::acos(-1.0) / 180.0);
        m = rot.Multiplied(m);
    }
    gp_Trsf tr;
    tr.SetTranslation(gp_Vec(t[0]->value(), t[1]->value(), t[2]->value()));
    c.trsf = tr.Multiplied(m).Multiplied(c.trsf);
    std::string err;
    m_asm.solve(&err);
    setModified();
    refresh();
}

void AssemblyWindow::cmdToggleGround(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(m_asm.components.size())) return;
    auto& c = m_asm.components[static_cast<size_t>(idx)];
    c.grounded = !c.grounded;
    std::string err;
    m_asm.solve(&err);
    setModified();
    refresh();
}

void AssemblyWindow::cmdDelete(int idx)
{
    if (idx < 0 || idx >= static_cast<int>(m_asm.components.size())) return;
    auto& cs = m_asm.constraints;
    cs.erase(std::remove_if(cs.begin(), cs.end(), [idx](const fw::AssemblyConstraint& c) { return c.a == idx || c.b == idx; }), cs.end());
    for (auto& c : cs) {
        if (c.a > idx) --c.a;
        if (c.b > idx) --c.b;
    }
    m_asm.components.erase(m_asm.components.begin() + idx);
    m_selected = -1;
    setModified();
    refresh();
}

void AssemblyWindow::cmdReload()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_asm.loadAll(toStd(baseDir()));
    std::string err;
    const bool ok = m_asm.solve(&err);
    QApplication::restoreOverrideCursor();
    m_clashes.clear();
    refresh();
    statusBar()->showMessage(ok ? QString::fromUtf8("Bauteile neu geladen") : fromStd(err), 6000);
}

void AssemblyWindow::cmdInterference()
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    m_clashes.clear();
    QStringList pairs;
    const size_t n = m_asm.components.size();
    std::vector<TopoDS_Shape> placed(n);
    std::vector<Bnd_Box> boxes(n);
    for (size_t i = 0; i < n; ++i) {
        placed[i] = m_asm.components[i].placed();
        if (!placed[i].IsNull()) BRepBndLib::Add(placed[i], boxes[i]);
    }
    std::set<int> hit;
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j) {
            if (placed[i].IsNull() || placed[j].IsNull() || boxes[i].IsOut(boxes[j])) continue;
            try {
                BRepAlgoAPI_Common common(placed[i], placed[j]);
                if (!common.IsDone()) continue;
                GProp_GProps g;
                BRepGProp::VolumeProperties(common.Shape(), g);
                if (g.Mass() > 0.01) {
                    hit.insert(static_cast<int>(i));
                    hit.insert(static_cast<int>(j));
                    pairs << QString::fromUtf8("%1 ↔ %2: %3 mm³")
                                 .arg(fromStd(m_asm.components[i].name), fromStd(m_asm.components[j].name),
                                      QLocale().toString(g.Mass(), 'f', 1));
                }
            } catch (...) {
            }
        }
    m_clashes.assign(hit.begin(), hit.end());
    QApplication::restoreOverrideCursor();
    refresh();
    if (pairs.isEmpty())
        QMessageBox::information(this, QString::fromUtf8("Kollision prüfen"), QString::fromUtf8("Keine Überschneidungen gefunden."));
    else
        QMessageBox::warning(this, QString::fromUtf8("Kollision prüfen"),
                             QString::fromUtf8("Überschneidungen (rot markiert):\n") + pairs.join("\n"));
}

void AssemblyWindow::cmdExport()
{
    const TopoDS_Shape s = m_asm.compound();
    if (s.IsNull()) return;
    QString filter;
    const QString path = QFileDialog::getSaveFileName(this, "Baugruppe exportieren", fromStd(m_asm.name) + ".step",
                                                      "STEP-Dateien (*.step *.stp);;STL-Dateien (*.stl)", &filter);
    if (path.isEmpty()) return;
    bool ok = false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (path.endsWith(".stl", Qt::CaseInsensitive)) {
        BRepMesh_IncrementalMesh mesh(s, 0.01, false, 0.2, true);
        StlAPI_Writer w;
        w.ASCIIMode() = false;
        ok = w.Write(s, QFile::encodeName(path).constData());
    } else {
        ok = fw::exportStep(s, QFile::encodeName(path).toStdString());
    }
    QApplication::restoreOverrideCursor();
    if (!ok) QMessageBox::warning(this, "Baugruppe exportieren", "Die Datei konnte nicht geschrieben werden.");
}

void AssemblyWindow::cmdEditOffset(int ci)
{
    if (ci < 0 || ci >= static_cast<int>(m_asm.constraints.size())) return;
    auto& c = m_asm.constraints[static_cast<size_t>(ci)];
    bool ok = false;
    const double v = QInputDialog::getDouble(this, fromStd(c.name), "Abstand (mm)", c.offset, -10000, 10000, 2, &ok);
    if (!ok) return;
    c.offset = v;
    std::string err;
    if (!m_asm.solve(&err)) statusBar()->showMessage(fromStd(err), 8000);
    setModified();
    refresh();
}

void AssemblyWindow::cmdPrint()
{
    if (!printParts) return;
    // gleiche Dateien zusammenfassen
    struct Row { std::string file, name; TopoDS_Shape shape; int count = 0; bool norm = false; };
    std::vector<Row> rows;
    for (const auto& c : m_asm.components) {
        if (c.shape.IsNull()) continue;
        auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.file == c.file; });
        if (it != rows.end()) { ++it->count; continue; }
        Row r;
        r.file = c.file;
        r.name = c.name.substr(0, c.name.rfind(':'));
        r.shape = c.shape;
        r.count = 1;
        r.norm = fw::isStdPartRef(c.file);
        rows.push_back(r);
    }
    if (rows.empty()) {
        QMessageBox::information(this, "Drucken", QString::fromUtf8("Die Baugruppe enthält keine Bauteile."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Baugruppe drucken"));
    auto* v = new QVBoxLayout(&dlg);
    v->addWidget(new QLabel(QString::fromUtf8("Jedes Bauteil wird automatisch auf seine größte ebene Fläche gelegt\n"
                                              "und auf möglichst wenige Druckbetten verteilt.")));
    auto* table = new QTableWidget(static_cast<int>(rows.size()), 2);
    table->setHorizontalHeaderLabels({"Bauteil", "Anzahl"});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    for (size_t i = 0; i < rows.size(); ++i) {
        auto* item = new QTableWidgetItem(fromStd(rows[i].name) + (rows[i].norm ? QString::fromUtf8("  (Normteil)") : QString()));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(rows[i].norm ? Qt::Unchecked : Qt::Checked);
        table->setItem(static_cast<int>(i), 0, item);
        auto* sb = new QSpinBox;
        sb->setRange(0, 999);
        sb->setValue(rows[i].count);
        table->setCellWidget(static_cast<int>(i), 1, sb);
    }
    table->setMinimumSize(420, 220);
    v->addWidget(table);
    auto* sets = new QSpinBox;
    sets->setRange(1, 100);
    sets->setPrefix(QString::fromUtf8("Anzahl Baugruppen: "));
    v->addWidget(sets);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QString::fromUtf8("Zum Druckbett"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    std::vector<std::pair<std::string, TopoDS_Shape>> parts;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (table->item(static_cast<int>(i), 0)->checkState() != Qt::Checked) continue;
        const int n = static_cast<QSpinBox*>(table->cellWidget(static_cast<int>(i), 1))->value() * sets->value();
        for (int k = 0; k < n; ++k) parts.emplace_back(rows[i].name, rows[i].shape);
    }
    if (parts.empty()) return;
    printParts(fromStd(m_asm.name) + " Druck", parts);
}

int AssemblyWindow::selectedConstraint() const
{
    for (QTreeWidgetItem* it : m_tree->selectedItems()) {
        const int mi = mateIndex(it, 2);
        if (mi >= 0) return mi;
    }
    return -1;
}

void AssemblyWindow::setExplode(bool on)
{
    if (on && m_mating) endMate(false);
    m_explode = on;
    if (m_explodeAct) m_explodeAct->setChecked(on);
    m_explodeDock->setVisible(on);
    m_explodeT = m_explodeSlider->value() / 100.0;
    displayComponents();
    m_view->fitAll();
}

void AssemblyWindow::cmdExplodeDrawing()
{
    const double t = m_explode ? m_explodeT : 0.0;
    const TopoDS_Shape sh = m_asm.explodedCompound(t);
    if (sh.IsNull()) return;
    double mass = 0;
    // Positionen wie in der Stueckliste: gleiche Datei bzw. gleiches Normteil = eine Position
    std::vector<DrawingItem> items;
    std::vector<std::string> keys;
    for (size_t i = 0; i < m_asm.components.size(); ++i) {
        const auto& c = m_asm.components[i];
        if (c.shape.IsNull()) continue;
        auto it = std::find(keys.begin(), keys.end(), c.file);
        if (it != keys.end()) { items[static_cast<size_t>(it - keys.begin())].count++; continue; }
        keys.push_back(c.file);
        DrawingItem item;
        fw::StdPartSpec spec;
        if (fw::StdPartSpec::fromText(c.file, spec)) {
            item.name = fromStd(spec.displayName());
            item.source = QString::fromUtf8("Normteil");
        } else {
            item.name = QFileInfo(fromStd(c.file)).completeBaseName();
            item.source = QFileInfo(fromStd(c.file)).fileName();
        }
        item.shape = c.shape.Moved(TopLoc_Location(m_asm.explodedTrsf(i, t)));
        items.push_back(item);
    }
    DrawingDialog dlg(sh, fromStd(m_asm.name) + (m_explode ? QString::fromUtf8(" – Explosion") : QString()), QString(), mass, this, items);
    dlg.exec();
}

void AssemblyWindow::cmdDrive(int mi)
{
    if (mi < 0 || mi >= static_cast<int>(m_asm.constraints.size())) return;
    if (m_explode) setExplode(false);
    auto& c = m_asm.constraints[static_cast<size_t>(mi)];
    std::vector<gp_Trsf> base;
    for (const auto& comp : m_asm.components) base.push_back(comp.trsf);
    const double baseOffset = c.offset;
    const auto saved = c;

    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Bewegen  ›  %1").arg(fromStd(c.name)));
    auto* form = new QFormLayout(&dlg);
    auto* kind = new QComboBox;
    kind->addItems({QString::fromUtf8("Schieben (Abstand)"), QString::fromUtf8("Drehen (um Achse)")});
    kind->setCurrentIndex(c.drive ? static_cast<int>(c.motion) : (c.type == fw::MateType::Insert ? 1 : 0));
    form->addRow("Bewegung", kind);
    auto* lo = new QDoubleSpinBox;
    auto* hi = new QDoubleSpinBox;
    for (auto* sb : {lo, hi}) {
        sb->setRange(-100000, 100000);
        sb->setDecimals(2);
    }
    form->addRow("Von", lo);
    form->addRow("Bis", hi);
    auto* pos = new QSlider(Qt::Horizontal);
    pos->setRange(0, 1000);
    form->addRow("Lage", pos);
    auto* value = new QLabel;
    form->addRow("", value);
    auto* collide = new QCheckBox(QString::fromUtf8("Bei Kollision anhalten"));
    collide->setChecked(true);
    form->addRow(collide);
    auto* keep = new QCheckBox(QString::fromUtf8("Als Gelenk speichern (Bewegungsbereich merken)"));
    keep->setChecked(c.drive);
    form->addRow(keep);
    auto* status = new QLabel;
    status->setWordWrap(true);
    form->addRow(status);
    auto* row = new QHBoxLayout;
    auto* play = new QPushButton("Abspielen");
    auto* back = new QPushButton(QString::fromUtf8("Hin und zurück"));
    auto* close = new QPushButton(QString::fromUtf8("Schließen"));
    row->addWidget(play);
    row->addWidget(back);
    row->addStretch();
    row->addWidget(close);
    form->addRow(row);

    auto setRange = [&](bool initial) {
        const bool rot = kind->currentIndex() == 1;
        for (auto* sb : {lo, hi}) sb->setSuffix(rot ? QString::fromUtf8(" °") : " mm");
        if (initial && c.drive && static_cast<int>(c.motion) == kind->currentIndex()) {
            lo->setValue(c.lo);
            hi->setValue(c.hi);
        } else if (rot) {
            lo->setValue(0);
            hi->setValue(360);
        } else {
            lo->setValue(baseOffset);
            hi->setValue(baseOffset + 20);
        }
    };
    setRange(true);
    int clashAt = -1;
    auto apply = [&](int step) -> bool {
        const double t = step / 1000.0;
        const double v = lo->value() + (hi->value() - lo->value()) * t;
        c.motion = kind->currentIndex() == 1 ? fw::AssemblyConstraint::Motion::Rotate : fw::AssemblyConstraint::Motion::Slide;
        c.offset = baseOffset;
        std::string err;
        // Drehen: Winkel relativ zur Ausgangslage
        const int mover = m_asm.driveTo(static_cast<size_t>(mi), v, base, &err);
        const QLocale de(QLocale::German);
        value->setText(de.toString(v, 'f', 2) + (c.motion == fw::AssemblyConstraint::Motion::Rotate ? QString::fromUtf8(" °") : " mm"));
        if (mover < 0) {
            status->setText(QString::fromUtf8("<span style='color:#b02020'>Nicht möglich: %1</span>").arg(fromStd(err)));
            return false;
        }
        m_clashes.clear();
        if (collide->isChecked()) {
            for (size_t j = 0; j < m_asm.components.size(); ++j) {
                if (static_cast<int>(j) == mover) continue;
                const double vol = m_asm.clashVolume(static_cast<size_t>(mover), j);
                if (vol > 0.05) {
                    m_clashes = {mover, static_cast<int>(j)};
                    status->setText(QString::fromUtf8("<span style='color:#b02020'>Kollision bei %1 mit %2 (%3 mm³)</span>")
                                        .arg(value->text(), fromStd(m_asm.components[j].name), de.toString(vol, 'f', 1)));
                    displayComponents();
                    return false;
                }
            }
        }
        status->setText(QString::fromUtf8("Frei beweglich"));
        displayComponents();
        return true;
    };
    connect(kind, &QComboBox::currentIndexChanged, &dlg, [&] { setRange(false); apply(pos->value()); });
    connect(pos, &QSlider::valueChanged, &dlg, [&](int v) { apply(v); });
    auto run = [&](bool both) {
        clashAt = -1;
        const int steps = 120;
        for (int pass = 0; pass < (both ? 2 : 1); ++pass)
            for (int k = 0; k <= steps; ++k) {
                const int step = pass == 0 ? k * 1000 / steps : 1000 - k * 1000 / steps;
                const QSignalBlocker b(pos);
                pos->setValue(step);
                if (!apply(step)) { clashAt = step; return; }
                m_view->redraw();
                QApplication::processEvents();
                QThread::msleep(12);
                if (!dlg.isVisible()) return;
            }
    };
    connect(play, &QPushButton::clicked, &dlg, [&] { run(false); });
    connect(back, &QPushButton::clicked, &dlg, [&] { run(true); });
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    apply(0);
    dlg.exec();

    // Bewegung ist nur Vorschau: Ausgangslage wiederherstellen
    const bool store = keep->isChecked();
    const auto motion = kind->currentIndex() == 1 ? fw::AssemblyConstraint::Motion::Rotate : fw::AssemblyConstraint::Motion::Slide;
    c = saved;
    for (size_t i = 0; i < base.size() && i < m_asm.components.size(); ++i) m_asm.components[i].trsf = base[i];
    m_clashes.clear();
    if (store) {
        c.drive = true;
        c.motion = motion;
        c.lo = lo->value();
        c.hi = hi->value();
    } else {
        c.drive = false;
    }
    if (store != saved.drive || c.lo != saved.lo || c.hi != saved.hi || c.motion != saved.motion) setModified();
    refresh();
}

void AssemblyWindow::showTreeMenu(const QPoint& pos)
{
    QTreeWidgetItem* it = m_tree->itemAt(pos);
    QMenu menu(this);
    const int ci = mateIndex(it, 1);
    const int mi = mateIndex(it, 2);
    if (ci >= 0) {
        selectComponent(ci);
        const auto& c = m_asm.components[static_cast<size_t>(ci)];
        if (fromStd(c.file).endsWith(".fwpart", Qt::CaseInsensitive) && openPart)
            menu.addAction(makeIcon(Icon::OpenDoc), QString::fromUtf8("Bauteil öffnen"), this, [this, it] { emit m_tree->itemDoubleClicked(it, 0); });
        menu.addAction(makeIcon(Icon::Pan), QString::fromUtf8("Verschieben/Drehen …"), this, [this, ci] { cmdMove(ci); });
        QAction* g = menu.addAction(makeIcon(Icon::Ground), "Fixiert", this, [this, ci] { cmdToggleGround(ci); });
        g->setCheckable(true);
        g->setChecked(c.grounded);
        menu.addSeparator();
        menu.addAction(QString::fromUtf8("Löschen"), this, [this, ci] { cmdDelete(ci); });
    } else if (mi >= 0) {
        auto& c = m_asm.constraints[static_cast<size_t>(mi)];
        menu.addAction(QString::fromUtf8("Abstand bearbeiten …"), this, [this, mi] { cmdEditOffset(mi); });
        menu.addAction(makeIcon(Icon::Drive), QString::fromUtf8("Bewegen (Gelenk) …"), this, [this, mi] { cmdDrive(mi); });
        menu.addAction(QString::fromUtf8("Richtung umkehren"), this, [this, mi] {
            auto& k = m_asm.constraints[static_cast<size_t>(mi)];
            k.flip = !k.flip;
            std::string err;
            if (!m_asm.solve(&err)) statusBar()->showMessage(fromStd(err), 8000);
            setModified();
            refresh();
        });
        QAction* s = menu.addAction(QString::fromUtf8("Unterdrücken"), this, [this, mi] {
            auto& k = m_asm.constraints[static_cast<size_t>(mi)];
            k.suppressed = !k.suppressed;
            std::string err;
            m_asm.solve(&err);
            setModified();
            refresh();
        });
        s->setCheckable(true);
        s->setChecked(c.suppressed);
        menu.addSeparator();
        menu.addAction(QString::fromUtf8("Löschen"), this, [this, mi] {
            m_asm.constraints.erase(m_asm.constraints.begin() + mi);
            setModified();
            refresh();
        });
    } else {
        menu.addAction(makeIcon(Icon::PlaceComp), "Platzieren …", this, [this] { cmdPlace(); });
        menu.addAction(makeIcon(Icon::Library), QString::fromUtf8("Normteil …"), this, [this] { cmdLibrary(); });
        menu.addAction(makeIcon(Icon::Mate), QString::fromUtf8("Abhängigkeit …"), this, [this] { cmdConstraint(); });
    }
    menu.exec(m_tree->viewport()->mapToGlobal(pos));
}

bool AssemblyWindow::save(bool askPath)
{
    QString path = m_path;
    if (askPath || path.isEmpty()) {
        const QString start = path.isEmpty() ? QDir(QSettings().value("letzterOrdner").toString()).filePath(fromStd(m_asm.name) + ".fwasm") : path;
        path = QFileDialog::getSaveFileName(this, "Baugruppe speichern unter", start, "FormWerk-Baugruppe (*.fwasm)");
        if (path.isEmpty()) return false;
        if (!path.endsWith(".fwasm", Qt::CaseInsensitive)) path += ".fwasm";
    }
    // Relative Pfade auf den alten Ordner beziehen, damit sie im neuen stimmen
    const QString oldBase = baseDir();
    for (auto& c : m_asm.components)
        if (!fw::isStdPartRef(c.file) && QFileInfo(fromStd(c.file)).isRelative() && !oldBase.isEmpty())
            c.file = toStd(QDir(oldBase).absoluteFilePath(fromStd(c.file)));
    m_path = QFileInfo(path).absoluteFilePath();
    if (m_asm.name == "Baugruppe1" || askPath) m_asm.name = toStd(QFileInfo(path).completeBaseName());
    const QByteArray png = m_view && m_view->isVisible() ? m_view->thumbnailPng() : QByteArray();
    const std::vector<unsigned char> thumb(png.begin(), png.end());
    QFile f(m_path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(QByteArray::fromStdString(fw::withThumbnail(m_asm.toText(toStd(baseDir())), thumb))) < 0) {
        QMessageBox::warning(this, "Baugruppe speichern", "Die Datei konnte nicht geschrieben werden.");
        return false;
    }
    f.close();
    m_modified = false;
    updateTitle();
    refreshBrowser();
    if (fileSaved) fileSaved(m_path);
    statusBar()->showMessage("Gespeichert", 3000);
    return true;
}

bool AssemblyWindow::maybeSave()
{
    if (!m_modified) return true;
    const auto r = QMessageBox::question(this, "Baugruppe", QString::fromUtf8("Änderungen an der Baugruppe speichern?"),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (r == QMessageBox::Cancel) return false;
    if (r == QMessageBox::Save) return save(false);
    return true;
}

void AssemblyWindow::closeEvent(QCloseEvent* e)
{
    if (m_mating) endMate(false);
    if (maybeSave()) e->accept();
    else e->ignore();
}
