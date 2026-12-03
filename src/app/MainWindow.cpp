#include "app/MainWindow.h"
#include "app/Icons.h"

#include "app/Dialogs.h"
#include "app/OcctView.h"
#include "core/Thumbnail.h"
#include "app/Updater.h"
#include "app/RenderDialog.h"
#include "app/FemDialog.h"
#include "app/PropertyPanel.h"
#include "app/MarkingMenu.h"
#include "app/SketchCanvas.h"
#include "app/ToolpathPreview.h"
#include "app/CheckPreview.h"
#include "app/PrinterLink.h"
#include "app/PrinterMonitor.h"
#include "app/SpaceMouse.h"
#include "slicer/Calibration.h"
#include "slicer/Cost.h"
#include "core/ThreeMF.h"
#include "core/Lithophane.h"
#include "core/Gears.h"
#include "core/BoltConnection.h"
#include "slicer/PrintJobs.h"
#include <QTableWidget>
#include "slicer/Settings.h"
#include "core/PrintPlacement.h"
#include "core/Thread.h"
#include "core/Emboss.h"
#include "core/SweepLoft.h"
#include "core/RibDraft.h"
#include "core/Fit.h"
#include "app/DrawingView.h"
#include "app/AssemblyWindow.h"
#include "core/StandardParts.h"
#include "core/SheetMetal.h"
#include "core/Measure.h"

#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRep_Builder.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRep_Tool.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <GCPnts_TangentialDeflection.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <gp_Pln.hxx>
#include <TopoDS_Compound.hxx>
#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Prs3d_LineAspect.hxx>
#include <Prs3d_Drawer.hxx>

#include <QApplication>
#include <QClipboard>
#include <QFrame>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QButtonGroup>
#include <QAbstractButton>
#include <QComboBox>
#include <BRepBuilderAPI_Transform.hxx>
#include <QDir>
#include <QProgressDialog>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <map>
#include <sstream>
#include <set>
#include <STEPControl_Writer.hxx>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QGridLayout>
#include <QGroupBox>
#include <QMenu>
#include <tuple>
#include <cstdio>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QCloseEvent>
#include <QFileInfo>
#include <QProgressBar>
#include <QPushButton>
#include <QStyle>
#include <QtConcurrent/QtConcurrentRun>
#include <QActionGroup>
#include <QStackedWidget>
#include <QSettings>
#include <QLineEdit>
#include <QRegularExpression>
#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QInputDialog>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <QSlider>
#include <QScrollArea>
#include <QScrollBar>
#include <QStatusBar>
#include <QTabWidget>
#include <QTabBar>
#include <QListWidget>
#include <QDateTime>
#include <QLockFile>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QUrl>
#include <QCoreApplication>
#include "core/Recovery.h"
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

// Importiertes Dreiecksnetz (STL/3MF)? Dann keine Flaechenkanten zeichnen, sonst sieht man nur Dreiecke.
bool isTriangleMesh(const TopoDS_Shape& shape)
{
    int faces = 0, triangles = 0;
    for (TopExp_Explorer ex(shape, TopAbs_FACE); ex.More() && faces < 300; ex.Next()) {
        ++faces;
        int edges = 0;
        for (TopExp_Explorer e(ex.Current(), TopAbs_EDGE); e.More() && edges < 4; e.Next()) ++edges;
        if (edges == 3) ++triangles;
    }
    return faces >= 20 && triangles * 10 >= faces * 9;
}

QWidget* makePanel(const QString& title, const QList<QAction*>& actions)
{
    auto* panel = new QWidget;
    auto* v = new QVBoxLayout(panel);
    v->setContentsMargins(4, 2, 4, 0);
    v->setSpacing(0);
    auto* row = new QHBoxLayout;
    row->setSpacing(2);
    for (QAction* a : actions) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setIconSize(QSize(32, 32));
        b->setAutoRaise(true);
        if (a->menu()) b->setPopupMode(QToolButton::MenuButtonPopup); // Erstellungsarten wie in Inventor
        // Breite nach Inhalt (mit Pfeil), nie schmaler: sonst schieben sich Knoepfe uebereinander
        b->setMinimumWidth(std::max(52, b->sizeHint().width()));
        row->addWidget(b);
    }
    v->addLayout(row);
    auto* label = new QLabel(title);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet("color: #5a6270; font-size: 11px; border-top: 1px solid #d0d5dc; padding-top: 1px;");
    v->addWidget(label);
    return panel;
}

// Kleine Symbole in Zeilen (wie die Abhaengigkeiten in Inventor), Text als Tooltip
QWidget* makeSmallPanel(const QString& title, const QList<QAction*>& actions, int rows = 3, bool withText = false)
{
    auto* panel = new QWidget;
    auto* v = new QVBoxLayout(panel);
    v->setContentsMargins(4, 2, 4, 0);
    v->setSpacing(0);
    auto* grid = new QGridLayout;
    grid->setSpacing(1);
    const int cols = (static_cast<int>(actions.size()) + rows - 1) / rows;
    for (int i = 0; i < actions.size(); ++i) {
        QAction* a = actions[i];
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        b->setToolButtonStyle(withText ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly);
        b->setIconSize(QSize(18, 18));
        b->setFixedHeight(23); // drei Zeilen plus Gruppenname passen in die Leiste
        if (withText) {
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            a->setText(QString(a->text()).replace("-\n", "").replace("\n", " "));
        }
        b->setAutoRaise(true);
        if (a->toolTip().isEmpty() || a->toolTip() == a->text()) a->setToolTip(QString(a->text()).replace('\n', ' '));
        grid->addWidget(b, i % rows, i / rows);
    }
    (void)cols;
    v->addLayout(grid);
    v->addStretch();
    auto* label = new QLabel(title);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet("color: #5a6270; font-size: 11px; border-top: 1px solid #d0d5dc; padding-top: 1px;");
    v->addWidget(label);
    return panel;
}

// pinLast: die letzte Gruppe (z. B. "Beenden") bleibt immer sichtbar, auch wenn der Rest scrollt
QWidget* makeRibbonPage(const QList<QWidget*>& panels, bool pinLast = false)
{
    auto sep = [] {
        auto* f = new QFrame;
        f->setFrameShape(QFrame::VLine);
        f->setStyleSheet("color: #d0d5dc;");
        return f;
    };
    auto* page = new QWidget;
    auto* h = new QHBoxLayout(page);
    h->setContentsMargins(2, 2, 2, 2);
    h->setSpacing(6);
    const int n = static_cast<int>(panels.size()) - (pinLast ? 1 : 0);
    for (int i = 0; i < n; ++i) {
        if (i > 0) h->addWidget(sep());
        h->addWidget(panels[i]);
    }
    h->addStretch();
    // Ist das Fenster schmaler als die Leiste (kleiner Bildschirm, Windows-Skalierung 125 %),
    // wird gescrollt statt die Knoepfe uebereinander zu quetschen.
    auto* scroll = new QScrollArea;
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setStyleSheet("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"
                          "QScrollBar:horizontal { height: 7px; background: transparent; }"
                          "QScrollBar::handle:horizontal { background: #b8c0cc; border-radius: 3px; min-width: 40px; }"
                          "QScrollBar::add-line, QScrollBar::sub-line { width: 0; }");
    if (!pinLast) return scroll;
    auto* outer = new QWidget;
    auto* oh = new QHBoxLayout(outer);
    oh->setContentsMargins(0, 0, 2, 0);
    oh->setSpacing(6);
    oh->addWidget(scroll, 1);
    oh->addWidget(sep());
    oh->addWidget(panels.last(), 0, Qt::AlignTop);
    return outer;
}

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
{
    resize(1400, 900);

    m_view = new OcctView;
    m_canvas = new SketchCanvas;
    connect(m_canvas, &SketchCanvas::statusChanged, this, [this](const QString& t) { statusBar()->showMessage(t); });
    connect(m_view, &OcctView::hint, this, [this](const QString& t) {
        if (t.isEmpty()) statusBar()->showMessage("Bereit");
        else statusBar()->showMessage(t);
    });
    connect(m_view, &OcctView::contextMenuAt, this, [this](const QPoint& pos) { showViewContextMenu(pos); });
    connect(m_canvas, &SketchCanvas::contextMenuAt, this, [this](const QPoint& pos) { showSketchContextMenu(pos); });

    // Grafikbereich: 3D-Fenster mit Navigationsleiste rechts
    m_modelPage = new QWidget;
    auto* mh = new QHBoxLayout(m_modelPage);
    mh->setContentsMargins(0, 0, 0, 0);
    mh->setSpacing(0);
    mh->addWidget(m_view, 1);
    m_navBar = new QToolBar;
    m_navBar->setOrientation(Qt::Vertical);
    m_navBar->setIconSize(QSize(22, 22));
    m_navBar->setStyleSheet("QToolBar { background: #eef1f5; border-left: 1px solid #c8cdd5; spacing: 2px; padding: 4px 1px; }");
    mh->addWidget(m_navBar);

    m_homePage = buildHomePage();

    m_stack = new QStackedWidget;
    m_stack->addWidget(m_homePage);
    m_stack->addWidget(m_modelPage);
    m_stack->addWidget(m_canvas);

    // Dokument-Register unten wie in Inventor
    m_docTabs = new QTabBar;
    m_docTabs->setShape(QTabBar::RoundedSouth);
    m_docTabs->setDocumentMode(true);
    m_docTabs->setExpanding(false);
    m_docTabs->setDrawBase(false);
    m_docTabs->addTab(makeIcon(Icon::Home), QString());
    m_docTabs->setTabToolTip(0, "Startseite");
    connect(m_docTabs, &QTabBar::currentChanged, this, [this](int i) {
        if (m_syncingTabs) return;
        if (i == 0) showHome();
        else showModel();
    });

    auto* central = new QWidget;
    auto* cv = new QVBoxLayout(central);
    cv->setContentsMargins(0, 0, 0, 0);
    cv->setSpacing(0);
    cv->addWidget(m_stack, 1);
    cv->addWidget(m_docTabs);
    setCentralWidget(central);

    m_sliceWatcher = new QFutureWatcher<fw::SliceResult>(this);
    connect(m_sliceWatcher, &QFutureWatcher<fw::SliceResult>::finished, this, [this] { sliceFinished(); });
    m_progressBar = new QProgressBar;
    m_progressBar->setRange(0, 100);
    m_progressBar->setMaximumWidth(220);
    m_progressBar->setFormat("Slicen … %p %");
    m_progressBar->hide();
    m_cancelButton = new QPushButton("Abbrechen");
    m_cancelButton->hide();
    connect(m_cancelButton, &QPushButton::clicked, this, [this] { m_cancelSlice = true; });
    statusBar()->addPermanentWidget(m_progressBar);
    statusBar()->addPermanentWidget(m_cancelButton);
    m_printer = new PrinterLink(this);
    {
        // Passungs-Spiel, wie im Kalibrier-Assistenten abgestimmt
        QSettings st;
        auto& d = fw::fitDefaults();
        d.press = st.value("passung/fest", d.press).toDouble();
        d.slide = st.value("passung/gleit", d.slide).toDouble();
        d.loose = st.value("passung/lose", d.loose).toDouble();
    }
    m_printPoll = new QTimer(this);
    connect(m_printPoll, &QTimer::timeout, this, [this] { pollPrinter(); });
    m_printerStatus = new QLabel;
    m_printerStatus->setStyleSheet("padding: 0 6px; color: #1f5fbf;");
    m_printerStatus->hide();
    statusBar()->addPermanentWidget(m_printerStatus);
    m_progressTimer = new QTimer(this);
    connect(m_progressTimer, &QTimer::timeout, this, [this] {
        m_progressBar->setValue(static_cast<int>(m_sliceProgress.load() * 100));
    });

    // Druckermonitor (Kamera und Live-Status), rechts andockbar
    m_monitor = new PrinterMonitor(m_printer);
    m_monitorDock = new QDockWidget(QString::fromUtf8("Druckermonitor"), this);
    m_monitorDock->setObjectName("Druckermonitor");
    m_monitorDock->setWidget(m_monitor);
    m_monitorDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetClosable);
    addDockWidget(Qt::RightDockWidgetArea, m_monitorDock);
    m_monitorDock->hide();
    connect(m_monitorDock, &QDockWidget::visibilityChanged, this, [this](bool on) { m_monitor->setActive(on); });
    connect(m_monitor, &PrinterMonitor::setupRequested, this, [this] { if (cmdPrinterSetup()) m_monitor->reconnect(); });
    connect(m_monitor, &PrinterMonitor::message, this, [this](const QString& t) { statusBar()->showMessage(t, 8000); });
    connect(m_monitor, &PrinterMonitor::printFinished, this, [this](const QString& file) {
        statusBar()->showMessage(QString::fromUtf8("Druck fertig: %1").arg(file));
        QApplication::alert(this);
        recordPrintEnd(false);
    });
    connect(m_monitor, &PrinterMonitor::printCancelled, this, [this] { recordPrintEnd(true); });
    buildRibbon();
    buildBrowser();
    // 3D-Maus ueber Raw Input (Windows); FORMWERK_SPACEMOUSE_TEST spielt zum Pruefen ohne Geraet Bewegungen ab
    QTimer::singleShot(0, this, [this] { SpaceMouse::instance()->attach(this); });
    if (qEnvironmentVariableIsSet("FORMWERK_SPACEMOUSE_TEST")) {
        const QStringList v = qEnvironmentVariable("FORMWERK_SPACEMOUSE_TEST").split(',');
        if (v.size() == 6)
            QTimer::singleShot(4000, this, [v] {
                fw::SpaceMouseState st;
                for (int i = 0; i < 3; ++i) { st.t[static_cast<size_t>(i)] = v[i].toDouble(); st.r[static_cast<size_t>(i)] = v[i + 3].toDouble(); }
                SpaceMouse::instance()->inject(st);
                QTimer::singleShot(1000, SpaceMouse::instance(), [] { SpaceMouse::instance()->inject(fw::SpaceMouseState{}); });
            });
    }
    buildFileMenu();

    // Zuletzt verwendetes Druckprofil wiederherstellen
    QSettings settings;
    const QByteArray stored = settings.value("druckprofil").toByteArray();
    if (!stored.isEmpty()) {
        fw::PrinterProfile p;
        if (fw::deserializeProfile(stored.toStdString(), p)) m_profile = p;
    }
    m_profileLabel->setText(QString::fromStdString(m_profile.name));

    // Datei als Argument (z. B. Doppelklick auf eine .fwpart-Datei unter Windows)
    const QStringList args = QCoreApplication::arguments();
    if (args.size() > 1 && QFileInfo::exists(args.at(1))) {
        showHome();
        const QString path = args.at(1);
        QTimer::singleShot(0, this, [this, path] { openFile(path); });
    } else if (qEnvironmentVariableIsSet("FORMWERK_DEMO")) {
        loadDemoPart();
    } else {
        showHome();
    }

    setupAutoSave();
    QTimer::singleShot(400, this, [this] { checkRecovery(false); });

    m_updater = new Updater(this);
    m_updater->closeWindow = [this] { return close(); };
    m_updater->checkOnStartup();
}

QWidget* MainWindow::buildHomePage()
{
    auto* page = new QWidget;
    page->setObjectName("Startseite");
    page->setStyleSheet("#Startseite { background: #f2f4f7; }"
                        "QLabel#Titel { font-size: 22px; font-weight: bold; color: #26364d; }"
                        "QLabel#Abschnitt { font-size: 13px; font-weight: bold; color: #4a5568; margin-top: 10px; }"
                        "QToolButton { background: white; border: 1px solid #cfd5dd; border-radius: 4px; padding: 8px; font-size: 12px; }"
                        "QToolButton:hover { border-color: #2f6fbf; background: #eaf2fc; }"
                        "QListWidget { background: white; border: 1px solid #cfd5dd; font-size: 13px; }"
                        "QListWidget::item { padding: 6px; }"
                        "QListWidget::item:hover { background: #eaf2fc; }");
    auto* h = new QHBoxLayout(page);
    h->setContentsMargins(40, 30, 40, 30);
    h->setSpacing(40);

    auto* left = new QVBoxLayout;
    auto* title = new QLabel("FormWerk");
    title->setObjectName("Titel");
    left->addWidget(title);
    auto* newLabel = new QLabel("Neu");
    newLabel->setObjectName("Abschnitt");
    left->addWidget(newLabel);
    auto bigButton = [](const QIcon& icon, const QString& text) {
        auto* b = new QToolButton;
        b->setIcon(icon);
        b->setIconSize(QSize(48, 48));
        b->setText(text);
        b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        b->setFixedSize(120, 100);
        return b;
    };
    auto* row = new QHBoxLayout;
    auto* bPart = bigButton(makeIcon(Icon::Extrude), "Bauteil");
    bPart->setToolTip("Neues Bauteil (Strg+N)");
    connect(bPart, &QToolButton::clicked, this, [this] { cmdNew(); });
    auto* bDemo = bigButton(makeIcon(Icon::Revolve), "Beispiel");
    bDemo->setToolTip(QString::fromUtf8("Beispielbauteil öffnen"));
    connect(bDemo, &QToolButton::clicked, this, [this] { if (maybeSave()) loadDemoPart(); });
    auto* bAsm = bigButton(makeIcon(Icon::Assembly), "Baugruppe");
    bAsm->setToolTip(QString::fromUtf8("Neue Baugruppe: Bauteile platzieren und mit Abhängigkeiten verbinden"));
    connect(bAsm, &QToolButton::clicked, this, [this] { openAssembly({}); });
    row->addWidget(bPart);
    row->addWidget(bAsm);
    row->addWidget(bDemo);
    row->addStretch();
    left->addLayout(row);
    auto* openLabel = new QLabel(QString::fromUtf8("Öffnen"));
    openLabel->setObjectName("Abschnitt");
    left->addWidget(openLabel);
    auto* row2 = new QHBoxLayout;
    auto* bOpen = bigButton(makeIcon(Icon::OpenDoc), QString::fromUtf8("Öffnen …"));
    bOpen->setToolTip(QString::fromUtf8("Bauteil öffnen (Strg+O)"));
    connect(bOpen, &QToolButton::clicked, this, [this] { cmdOpen(); });
    row2->addWidget(bOpen);
    row2->addStretch();
    left->addLayout(row2);
    left->addStretch();
    h->addLayout(left);

    auto* right = new QVBoxLayout;
    auto* recentLabel = new QLabel("Zuletzt verwendet");
    recentLabel->setObjectName("Abschnitt");
    right->addWidget(recentLabel);
    m_recentList = new QListWidget;
    m_recentList->setIconSize(QSize(72, 72));
    m_recentList->setSpacing(2);
    connect(m_recentList, &QListWidget::itemActivated, this, [this](QListWidgetItem* it) {
        const QString path = it->data(Qt::UserRole).toString();
        if (path.endsWith(".fwasm", Qt::CaseInsensitive) || maybeSave()) openFile(path);
    });
    right->addWidget(m_recentList, 1);
    auto* hintLabel = new QLabel(QString::fromUtf8("Doppelklick öffnet die Datei."));
    hintLabel->setStyleSheet("color: #6b7380;");
    right->addWidget(hintLabel);
    h->addLayout(right, 1);
    return page;
}

QIcon MainWindow::fileThumbnail(const QString& path)
{
    // Vorschauzeile aus dem Dateianfang lesen; nach Pfad und Aenderungszeit zwischenspeichern
    static std::map<QString, std::pair<QDateTime, QIcon>> cache;
    const QFileInfo fi(path);
    if (!fi.exists()) return {};
    auto c = cache.find(path);
    if (c != cache.end() && c->second.first == fi.lastModified()) return c->second.second;
    QFile f(path);
    QIcon icon;
    if (f.open(QIODevice::ReadOnly)) {
        std::string head;
        for (int i = 0; i < 4 && !f.atEnd(); ++i) head += f.readLine().toStdString();
        const std::vector<unsigned char> png = fw::thumbnailOf(head);
        QImage img;
        if (!png.empty() && img.loadFromData(png.data(), static_cast<int>(png.size()), "PNG"))
            icon = QIcon(QPixmap::fromImage(img));
    }
    cache[path] = {fi.lastModified(), icon};
    return icon;
}

void MainWindow::refreshHomePage()
{
    m_recentList->clear();
    const QStringList list = QSettings().value("zuletztGeoeffnet").toStringList();
    for (const QString& path : list) {
        QFileInfo fi(path);
        QIcon icon = fileThumbnail(path);
        if (icon.isNull()) icon = makeIcon(fi.suffix().toLower() == "fwasm" ? Icon::Assembly : Icon::Extrude);
        auto* it = new QListWidgetItem(icon,
            QString("%1\n%2  ·  %3").arg(fi.completeBaseName(), fi.absolutePath(),
                fi.exists() ? fi.lastModified().toString("dd.MM.yyyy HH:mm") : QString::fromUtf8("nicht gefunden")));
        it->setData(Qt::UserRole, path);
        if (!fi.exists()) it->setForeground(Qt::gray);
        m_recentList->addItem(it);
    }
    if (list.isEmpty()) {
        auto* it = new QListWidgetItem(QString::fromUtf8("Noch keine Dateien geöffnet"));
        it->setFlags(Qt::NoItemFlags);
        m_recentList->addItem(it);
    }
}

void MainWindow::syncDocTabs(bool home)
{
    m_syncingTabs = true;
    if (m_docOpen && m_docTabs->count() < 2) m_docTabs->addTab(makeIcon(Icon::Extrude), QString());
    if (!m_docOpen && m_docTabs->count() > 1) m_docTabs->removeTab(1);
    if (m_docOpen) m_docTabs->setTabText(1, QString::fromStdString(m_doc.name()) + (m_modified ? "*" : ""));
    m_docTabs->setCurrentIndex(home || !m_docOpen ? 0 : 1);
    m_syncingTabs = false;
}

void MainWindow::showHome()
{
    endPlanePick();
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(true);
    refreshHomePage();
    m_stack->setCurrentWidget(m_homePage);
    m_ribbon->setVisible(false);
    m_browserDock->setVisible(false);
    for (QAction* a : m_docActions) a->setEnabled(m_docOpen);
    syncDocTabs(true);
    statusBar()->showMessage("Bereit");
}

void MainWindow::showModel()
{
    if (!m_docOpen) { showHome(); return; }
    m_stack->setCurrentWidget(m_editSketch ? static_cast<QWidget*>(m_canvas) : m_modelPage);
    m_ribbon->setVisible(true);
    m_browserDock->setVisible(true);
    for (QAction* a : m_docActions) a->setEnabled(true);
    syncDocTabs(false);
}

void MainWindow::setPageShown(QWidget* page, bool on)
{
    const int i = m_ribbon->indexOf(page);
    if (i >= 0) m_ribbon->setTabVisible(i, on);
}

void MainWindow::enterPrintEnvironment()
{
    if (m_inPrintEnv) { m_ribbon->setCurrentWidget(m_printPage); return; }
    m_inPrintEnv = true;
    setPageShown(m_printPage, true);
    m_ribbon->setCurrentWidget(m_printPage);
    statusBar()->showMessage(QString::fromUtf8("3D-Druck: Profil wählen, Modifikatoren setzen, slicen · \"3D-Druck beenden\" kehrt zum Modell zurück"), 8000);
    showSplitView();
}

void MainWindow::exitPrintEnvironment()
{
    if (!m_inPrintEnv) return;
    if (m_placeMode) endPlacement(false);
    m_inPrintEnv = false;
    if (m_printPreview) setPrintPreview(false);
    setPageShown(m_printPage, false);
    m_ribbon->setCurrentWidget(m_modelTabPage);
    clearSplitView();
    displayModel();
    m_view->redraw();
}

void MainWindow::setVisualStyle(int style)
{
    m_visualStyle = style;
    m_styleShaded->setChecked(style == 0);
    m_styleEdges->setChecked(style == 1);
    m_styleWire->setChecked(style == 2);
    if (!m_bodyAis.IsNull()) {
        applyBodyStyle();
        m_view->redraw();
    }
}

void MainWindow::applyBodyStyle()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull() || m_bodyAis.IsNull()) return;
    m_bodyAis->Attributes()->SetFaceBoundaryDraw(m_visualStyle == 1 && !isTriangleMesh(m_bodyAis->Shape()));
    m_bodyAis->SetToUpdate();
    if (ctx->IsDisplayed(m_bodyAis)) {
        ctx->SetDisplayMode(m_bodyAis, m_visualStyle == 2 ? AIS_WireFrame : AIS_Shaded, false);
        ctx->Redisplay(m_bodyAis, false);
    }
}

void MainWindow::showViewContextMenu(const QPoint& pos)
{
    if (m_pickingPlane || m_editFeature) return;
    auto* mm = new MarkingMenu(this);
    if (m_lastCommand) {
        auto* again = new QAction(m_lastCommand->icon(),
            QString::fromUtf8("Wiederholen: %1").arg(QString(m_lastCommand->text()).replace("-\n", "").replace('\n', ' ')), mm);
        QAction* last = m_lastCommand;
        again->setEnabled(last->isEnabled());
        connect(again, &QAction::triggered, last, &QAction::trigger);
        mm->setItem(MarkingMenu::N, again);
    }
    mm->setItem(MarkingMenu::NE, m_actSketch);
    mm->setItem(MarkingMenu::E, m_actExtrude);
    mm->setItem(MarkingMenu::SE, m_actRevolve);
    mm->setItem(MarkingMenu::S, m_actHome);
    mm->setItem(MarkingMenu::SW, m_actPrev);
    mm->setItem(MarkingMenu::W, m_actFit);
    mm->setItem(MarkingMenu::NW, m_inPrintEnv ? m_actExitPrint : m_actPrintEnv);
    mm->addOverflow(m_actHole);
    mm->addOverflow(m_actFillet);
    mm->addOverflow(m_actChamfer);
    mm->addOverflowSeparator();
    mm->addOverflow(m_actParams);
    mm->addOverflow(m_actMeasure);
    mm->addOverflow(m_actUpdate);
    mm->addOverflowSeparator();
    mm->addOverflow(m_styleShaded);
    mm->addOverflow(m_styleEdges);
    mm->addOverflow(m_styleWire);
    if (m_inPrintEnv) {
        mm->addOverflowSeparator();
        mm->addOverflow(m_actSlice);
        mm->addOverflow(m_actSaveGcode);
    }
    mm->popup(pos);
}

void MainWindow::showSketchContextMenu(const QPoint& pos)
{
    auto* mm = new MarkingMenu(this);
    auto& t = m_sketchToolActions; // 0 Auswaehlen, 1 Linie, 2 Rechteck, 3 Kreis, 4 Bogen, 5 Bemassung
    mm->setItem(MarkingMenu::N, t[1]);
    mm->setItem(MarkingMenu::NE, t[2]);
    mm->setItem(MarkingMenu::E, m_sketchFinish);
    mm->setItem(MarkingMenu::SE, t[5]);
    mm->setItem(MarkingMenu::S, m_sketchFit);
    mm->setItem(MarkingMenu::SW, t[4]);
    mm->setItem(MarkingMenu::W, t[3]);
    mm->setItem(MarkingMenu::NW, t[0]);
    mm->addOverflow(m_sketchConstr);
    mm->addOverflow(m_sketchDelete);
    mm->addOverflowSeparator();
    mm->addOverflow(m_sketchCancel);
    mm->popup(pos);
}

ValueEdit::Evaluator MainWindow::evaluator()
{
    return [this](const QString& text, double& value, QString& error) {
        std::string err;
        const bool ok = m_doc.evaluateExpression(text.toStdString(), value, &err);
        error = QString::fromStdString(err);
        return ok;
    };
}

void MainWindow::cmdParameters()
{
    m_doc.recompute(); // Namen vergeben, Werte aktuell
    ParameterDialog dlg(m_doc.parameters(), this);
    if (dlg.exec() != QDialog::Accepted) return;
    const std::string backup = m_doc.toText();
    m_doc.userParameters() = dlg.userParameters();
    try {
        for (const auto& [name, expr] : dlg.modelExpressions()) m_doc.setModelExpression(name, expr);
    } catch (const std::exception& e) {
        m_doc.fromText(backup);
        QMessageBox::warning(this, "Parameter", QString::fromUtf8("Ungültiger Wert: %1").arg(e.what()));
        return;
    }
    if (!m_doc.recompute() && !m_doc.errorFeature()) {
        const QString msg = QString::fromStdString(m_doc.errorMessage());
        m_doc.fromText(backup);
        rebuild();
        QMessageBox::warning(this, "Parameter", QString::fromUtf8("Die Parameter wurden nicht übernommen:\n%1").arg(msg));
        return;
    }
    rebuild();
}

void MainWindow::cmdDrawing()
{
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Zeichnung", QString::fromUtf8("Zuerst einen Körper modellieren."));
        return;
    }
    const auto mp = fw::massProperties(m_doc.body(), fw::materialDensity(m_doc.material()));
    DrawingDialog dlg(m_doc.body(), QString::fromStdString(m_doc.name()), QString::fromStdString(m_doc.material()), mp.mass, this);
    dlg.exec();
}

void MainWindow::cmdVariants()
{
    m_doc.recompute(); // Parameternamen vergeben
    VariantDialog dlg(m_doc, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_doc.variants() = dlg.table();
    if (dlg.activateRow() >= 0) activateVariant(dlg.activateRow());
    else rebuild();
    if (dlg.exportRequested()) exportVariants();
}

void MainWindow::activateVariant(int row)
{
    const std::string backup = m_doc.toText();
    std::string err;
    if (!m_doc.applyVariant(row, &err)) {
        m_doc.fromText(backup);
        QMessageBox::warning(this, "Varianten", QString::fromStdString(err));
        return;
    }
    if (!m_doc.recompute() && !m_doc.errorFeature()) {
        const QString msg = QString::fromStdString(m_doc.errorMessage());
        m_doc.fromText(backup);
        rebuild();
        QMessageBox::warning(this, "Varianten", QString::fromUtf8("Die Variante passt nicht:\n%1").arg(msg));
        return;
    }
    rebuild();
    statusBar()->showMessage(QString::fromUtf8("Variante „%1“ aktiv").arg(QString::fromStdString(m_doc.variants().rows[static_cast<size_t>(row)].name)), 5000);
}

void MainWindow::exportVariants()
{
    const auto& t = m_doc.variants();
    if (t.rows.empty()) return;
    bool ok = false;
    const QStringList formats{"STL (zum Drucken)", "STEP (für andere CAD-Programme)"};
    const QString fmt = QInputDialog::getItem(this, "Varianten exportieren", "Format", formats, 0, false, &ok);
    if (!ok) return;
    const bool step = fmt == formats[1];
    const QString dir = QFileDialog::getExistingDirectory(this, QString::fromUtf8("Ordner für die Varianten"));
    if (dir.isEmpty()) return;
    const std::string backup = m_doc.toText();
    QStringList done, failed;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (size_t i = 0; i < t.rows.size(); ++i) {
        const QString name = QString::fromStdString(t.rows[i].name);
        QString file = QString::fromStdString(m_doc.name()) + "-" + name;
        file.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), "_");
        const QString path = QDir(dir).filePath(file + (step ? ".step" : ".stl"));
        bool good = m_doc.applyVariant(static_cast<int>(i)) && m_doc.recompute() && !m_doc.body().IsNull();
        if (good) good = step ? m_doc.exportStep(path.toStdString()) : m_doc.exportStl(path.toStdString());
        (good ? done : failed) << name;
        m_doc.fromText(backup);
    }
    m_doc.recompute();
    QApplication::restoreOverrideCursor();
    QString msg = QString::fromUtf8("%1 von %2 Varianten gespeichert in\n%3").arg(done.size()).arg(t.rows.size()).arg(QDir::toNativeSeparators(dir));
    if (!failed.isEmpty()) msg += QString::fromUtf8("\n\nNicht berechenbar: %1").arg(failed.join(", "));
    QMessageBox::information(this, "Varianten exportieren", msg);
}

void MainWindow::cmdMeasure()
{
    const TopoDS_Shape& body = m_doc.body();
    if (body.IsNull()) {
        QMessageBox::information(this, "Physikalische Eigenschaften", QString::fromUtf8("Das Bauteil hat noch keinen Körper."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Physikalische Eigenschaften – %1").arg(QString::fromStdString(m_doc.name())));
    auto* form = new QFormLayout(&dlg);
    auto* material = new QComboBox;
    for (const auto& m : fw::materials())
        material->addItem(QString::fromUtf8("%1 (%2 g/cm³)").arg(QString::fromStdString(m.name), QString::fromStdString(fw::formatNumber(m.density, 2))),
                          QString::fromStdString(m.name));
    material->setCurrentIndex(std::max(0, material->findData(QString::fromStdString(m_doc.material()))));
    form->addRow("Werkstoff", material);
    auto* price = new QDoubleSpinBox;
    price->setRange(0, 1000);
    price->setDecimals(2);
    price->setSuffix(QString::fromUtf8(" €/kg"));
    price->setValue(m_profile.filamentCostPerKg);
    form->addRow("Filamentpreis", price);
    auto label = [&](const QString& name) {
        auto* l = new QLabel;
        l->setTextInteractionFlags(Qt::TextSelectableByMouse);
        form->addRow(name, l);
        return l;
    };
    QLabel* vol = label("Volumen");
    QLabel* area = label(QString::fromUtf8("Oberfläche"));
    QLabel* mass = label("Masse (massiv)");
    QLabel* fil = label("Filament (massiv)");
    QLabel* printed = label(QString::fromUtf8("Gedruckt (letztes Slicen)"));
    QLabel* cog = label("Schwerpunkt");
    QLabel* size = label("Abmessungen");
    auto* hint = new QLabel(QString::fromUtf8("„Massiv“ heißt 100 % Füllung. Der echte Druck ist mit Wänden und Infill meist deutlich leichter – "
                                              "nach dem Slicen steht der genaue Wert in der Zeile „Gedruckt“."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray");
    form->addRow(hint);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(bb);

    auto refresh = [&] {
        const std::string mat = material->currentData().toString().toStdString();
        const auto mp = fw::massProperties(body, fw::materialDensity(mat));
        auto n = [](double v, int d) { return QString::fromStdString(fw::formatNumber(v, d)); };
        vol->setText(QString::fromUtf8("%1 mm³  (%2 cm³)").arg(n(mp.volume, 1), n(mp.volume / 1000, 2)));
        area->setText(QString::fromUtf8("%1 mm²").arg(n(mp.area, 1)));
        mass->setText(QString::fromUtf8("%1 g  ·  %2 €").arg(n(mp.mass, 1), n(mp.mass / 1000 * price->value(), 2)));
        fil->setText(QString::fromUtf8("%1 m (1,75 mm)").arg(n(mp.filamentLength, 2)));
        if (m_slice.filamentGrams > 0)
            printed->setText(QString::fromUtf8("%1 g  ·  %2 m  ·  %3 €").arg(n(m_slice.filamentGrams, 1), n(m_slice.filamentMm / 1000, 2),
                                                                          n(m_slice.filamentCost, 2)));
        else
            printed->setText(QString::fromUtf8("– (noch nicht gesliced)"));
        cog->setText(QString::fromUtf8("X %1 · Y %2 · Z %3 mm").arg(n(mp.center.X(), 2), n(mp.center.Y(), 2), n(mp.center.Z(), 2)));
        size->setText(QString::fromUtf8("%1 × %2 × %3 mm").arg(n(mp.size[0], 2), n(mp.size[1], 2), n(mp.size[2], 2)));
    };
    refresh();
    QObject::connect(material, &QComboBox::currentIndexChanged, &dlg, refresh);
    QObject::connect(price, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    dlg.exec();
    const std::string mat = material->currentData().toString().toStdString();
    if (mat != m_doc.material()) {
        m_doc.setMaterial(mat);
        recordChange();
    }
}

// --- Lithophane / Bild-Relief ------------------------------------------------------------------

void MainWindow::cmdLithophane()
{
    if (m_editFeature || m_pickingPlane || m_editSketch) return;
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("Bild für Lithophane wählen"), QSettings().value("letzterOrdner").toString(),
                                                      "Bilder (*.png *.jpg *.jpeg *.bmp *.gif *.webp)");
    if (path.isEmpty()) return;
    QImage img(path);
    if (img.isNull()) {
        QMessageBox::warning(this, "Bild-Relief", "Das Bild konnte nicht gelesen werden.");
        return;
    }
    QSettings().setValue("letzterOrdner", QFileInfo(path).absolutePath());
    // Transparenz als Weiss behandeln, dann Graustufen
    {
        QImage flat(img.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, img);
        p.end();
        img = flat.convertToFormat(QImage::Format_Grayscale8);
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Bild-Relief – %1").arg(QFileInfo(path).fileName()));
    auto* top = new QHBoxLayout(&dlg);
    auto* preview = new QLabel;
    preview->setFixedSize(300, 300);
    preview->setAlignment(Qt::AlignCenter);
    preview->setStyleSheet("background: #20242a; border-radius: 4px;");
    top->addWidget(preview);
    auto* right = new QVBoxLayout;
    auto* form = new QFormLayout;
    auto* mode = new QComboBox;
    mode->addItem(QString::fromUtf8("Lithophane (im Gegenlicht ansehen)"));
    mode->addItem(QString::fromUtf8("Relief (hell = erhaben)"));
    form->addRow("Art", mode);
    auto* invert = new QCheckBox("Hell und dunkel tauschen");
    form->addRow(QString(), invert);
    auto box = [&](double v, double lo, double hi, int dec, const QString& suffix) {
        auto* b = new QDoubleSpinBox;
        b->setRange(lo, hi);
        b->setDecimals(dec);
        b->setValue(v);
        b->setSuffix(suffix);
        return b;
    };
    QSettings st;
    auto* width = box(st.value("relief/breite", 100).toDouble(), 10, 400, 1, " mm");
    auto* tmin = box(st.value("relief/min", 0.8).toDouble(), 0.2, 20, 2, " mm");
    auto* tmax = box(st.value("relief/max", 3.0).toDouble(), 0.5, 30, 2, " mm");
    auto* frame = box(st.value("relief/rahmen", 3.0).toDouble(), 0, 30, 1, " mm");
    auto* res = box(st.value("relief/raster", 0.4).toDouble(), 0.15, 2, 2, " mm");
    res->setToolTip(QString::fromUtf8("Rasterabstand: kleiner = feinere Details, aber größere Dateien und längeres Slicen. 0,4 mm passt zur Düse."));
    auto* curve = box(st.value("relief/biegung", 0.0).toDouble(), 0, 360, 0, QString::fromUtf8("°"));
    curve->setToolTip(QString::fromUtf8("0° = flach; z. B. 120° für einen Lampenschirm-Ausschnitt, 360° für einen Zylinder"));
    form->addRow("Breite", width);
    form->addRow(QString::fromUtf8("Dünnste Stelle"), tmin);
    form->addRow(QString::fromUtf8("Dickste Stelle"), tmax);
    form->addRow("Rahmen", frame);
    form->addRow("Raster", res);
    form->addRow("Biegung", curve);
    right->addLayout(form);
    auto* info = new QLabel;
    info->setWordWrap(true);
    right->addWidget(info);
    auto* hint = new QLabel(QString::fromUtf8("Tipp: Lithophanes hochkant drucken (3D-Druck › Lage), mit 100 % Füllung "
                                              "und hellem Filament. Kontrastreiche Fotos wirken am besten."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray");
    right->addWidget(hint);
    right->addStretch();
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(QString::fromUtf8("Erzeugen"));
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    right->addWidget(bb);
    top->addLayout(right);

    auto refresh = [&] {
        // Vorschau so, wie es im Gegenlicht aussieht (Lithophane) bzw. als Hoehenbild
        QImage pv = img.scaled(preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        if (invert->isChecked()) pv.invertPixels();
        preview->setPixmap(QPixmap::fromImage(pv));
        const double w = width->value() + 2 * frame->value();
        const double h = width->value() * (img.height() - 1) / std::max(1, img.width() - 1) + 2 * frame->value();
        const double n = (w / res->value() + 1) * (h / res->value() + 1);
        info->setText(QString::fromUtf8("Größe: %1 × %2 mm, Dicke %3–%4 mm\nca. %5 Tausend Dreiecke")
                          .arg(QLocale().toString(w, 'f', 1), QLocale().toString(h, 'f', 1), QLocale().toString(tmin->value(), 'f', 1),
                               QLocale().toString(tmax->value(), 'f', 1))
                          .arg(static_cast<int>(2 * n / 1000)));
    };
    refresh();
    for (QDoubleSpinBox* b : {width, tmin, tmax, frame, res, curve}) QObject::connect(b, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    QObject::connect(invert, &QCheckBox::toggled, &dlg, refresh);
    if (dlg.exec() != QDialog::Accepted) return;
    st.setValue("relief/breite", width->value());
    st.setValue("relief/min", tmin->value());
    st.setValue("relief/max", tmax->value());
    st.setValue("relief/rahmen", frame->value());
    st.setValue("relief/raster", res->value());
    st.setValue("relief/biegung", curve->value());

    fw::LithophaneOptions o;
    o.mode = mode->currentIndex() == 0 ? fw::LithophaneOptions::Mode::Lithophane : fw::LithophaneOptions::Mode::Relief;
    o.invert = invert->isChecked();
    o.width = width->value();
    o.minThickness = tmin->value();
    o.maxThickness = tmax->value();
    o.frame = frame->value();
    o.resolution = res->value();
    o.curveAngle = curve->value();
    // Bild nur so fein wie das Raster abtasten
    const int cols = std::max(2, std::min(img.width(), static_cast<int>(o.width / o.resolution) + 1));
    const QImage small = img.scaled(cols, std::max(2, static_cast<int>(std::lround(static_cast<double>(cols) * img.height() / img.width()))),
                                    Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    std::vector<double> gray(static_cast<size_t>(small.width()) * static_cast<size_t>(small.height()));
    for (int y = 0; y < small.height(); ++y) {
        const uchar* line = small.constScanLine(y);
        for (int x = 0; x < small.width(); ++x) gray[static_cast<size_t>(y) * static_cast<size_t>(small.width()) + static_cast<size_t>(x)] = line[x] / 255.0;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage(QString::fromUtf8("Erzeuge Bild-Relief …"));
    QApplication::processEvents();
    TopoDS_Shape shape;
    QString error;
    try {
        shape = fw::makeLithophane(gray, small.width(), small.height(), o);
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
    }
    QApplication::restoreOverrideCursor();
    statusBar()->clearMessage();
    if (shape.IsNull()) {
        QMessageBox::warning(this, "Bild-Relief", QString::fromUtf8("Das Relief konnte nicht erzeugt werden.\n%1").arg(error));
        return;
    }
    const std::string source = QFileInfo(path).fileName().toStdString();
    const std::string base = o.mode == fw::LithophaneOptions::Mode::Lithophane ? "Lithophane" : "Relief";
    if (!m_docOpen) {
        if (!maybeSave()) return;
        exitPrintEnvironment();
        m_doc.clear(QFileInfo(path).completeBaseName().toStdString());
        m_filePath.clear();
        m_slice = fw::SliceResult{};
        resetHistory();
        m_docOpen = true;
        showModel();
    }
    m_doc.addFeature(std::make_shared<fw::ImportFeature>(m_doc.nextName(base), shape, source));
    rebuild(true);
    m_modified = true;
    updateTitle();
    m_view->fitAll();
}

// --- Zahnrad- und Federgenerator ---------------------------------------------------------------

namespace {

// Vorschau: Stirnschnitt der Zahnraeder bzw. Seitenansicht der Feder
QPixmap generatorPreview(int kind, const fw::GearParams& g, bool pair, int teeth2, const fw::RackParams& r,
                         const fw::SpringParams& sp, const fw::SpiralSpringParams& ss, QString* error)
{
    QPixmap pm(360, 260);
    pm.fill(QColor(250, 251, 253));
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    std::vector<QPolygonF> polys;
    std::vector<std::pair<QPointF, double>> circles; // Bohrungen / Teilkreise
    try {
        if (kind == 0) {
            auto add = [&](const fw::GearParams& gp, double dx, double rot) {
                QPolygonF poly;
                const double c = std::cos(rot), s = std::sin(rot);
                for (const auto& [x, y] : fw::gearProfile(gp)) poly << QPointF(dx + c * x - s * y, c * y + s * x);
                polys.push_back(poly);
                circles.push_back({QPointF(dx, 0), gp.bore / 2});
            };
            add(g, 0, 0);
            if (pair) {
                fw::GearParams g2 = g;
                g2.teeth = teeth2;
                g2.helixAngle = -g.helixAngle;
                add(g2, fw::gearCenterDistance(g, teeth2), fw::matingGearRotation(teeth2));
            }
        } else if (kind == 1) {
            // Zahnstange: Kontur aus dem Koerper waere aufwendig, daher direkt zeichnen
            const double pitch = M_PI * r.module, ta = std::tan(r.pressureAngle * M_PI / 180);
            const double s = pitch / 2 - r.backlash, tipHalf = std::max(0.05 * r.module, s / 2 - r.module * ta),
                         rootHalf = s / 2 + 1.25 * r.module * ta;
            QPolygonF poly;
            poly << QPointF(0, -1.25 * r.module - r.height) << QPointF(r.teeth * pitch, -1.25 * r.module - r.height);
            for (int k = r.teeth - 1; k >= 0; --k) {
                const double c = (k + 0.5) * pitch;
                poly << QPointF(std::min(c + rootHalf, (k + 1) * pitch), -1.25 * r.module) << QPointF(c + tipHalf, r.module)
                     << QPointF(c - tipHalf, r.module) << QPointF(std::max(c - rootHalf, k * pitch), -1.25 * r.module);
            }
            polys.push_back(poly);
        } else if (kind == 2) {
            // Seitenansicht: Zickzack der Drahtmitte
            const double axial = sp.rectangular ? sp.wireHeight : sp.wire;
            const double R = sp.outerDiameter / 2 - sp.wire / 2;
            const double pitch = (sp.length - axial) / std::max(0.25, sp.coils);
            QPolygonF line;
            const int steps = std::max(8, static_cast<int>(sp.coils * 24));
            for (int i = 0; i <= steps; ++i) {
                const double a = sp.coils * 2 * M_PI * i / steps;
                line << QPointF(R * std::cos(a), axial / 2 + pitch * a / (2 * M_PI));
            }
            p.save();
            const double sc = std::min(300.0 / (sp.outerDiameter + 2), 220.0 / (sp.length + 2));
            p.translate(180, 240);
            p.scale(sc, -sc);
            p.setPen(QPen(QColor(64, 96, 140), std::max(sp.wire, 0.2), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(line);
            p.setPen(QPen(QColor(140, 150, 165), 0, Qt::DashLine));
            p.drawLine(QPointF(-sp.outerDiameter / 2 - 1, 0), QPointF(sp.outerDiameter / 2 + 1, 0));
            p.drawLine(QPointF(-sp.outerDiameter / 2 - 1, sp.length), QPointF(sp.outerDiameter / 2 + 1, sp.length));
            p.restore();
            return pm;
        } else {
            const double hubR = ss.innerDiameter / 2 + ss.hubWall;
            const double gap = (ss.outerDiameter / 2 - ss.strip - hubR) / std::max(0.25, ss.turns);
            QPolygonF poly;
            const int steps = std::max(60, static_cast<int>(ss.turns * 72));
            for (int i = 0; i <= steps; ++i) {
                const double a = ss.turns * 2 * M_PI * i / steps, rr = hubR + gap * a / (2 * M_PI);
                poly << QPointF(rr * std::cos(a), rr * std::sin(a));
            }
            const double sc = 220.0 / (ss.outerDiameter + 4);
            p.translate(180, 130);
            p.scale(sc, -sc);
            p.setPen(QPen(QColor(64, 96, 140), std::max(ss.strip, 0.2)));
            p.drawPolyline(poly);
            p.setBrush(QColor(196, 208, 224));
            p.setPen(QPen(QColor(64, 96, 140), 0));
            p.drawEllipse(QPointF(0, 0), hubR, hubR);
            p.setBrush(QColor(250, 251, 253));
            p.drawEllipse(QPointF(0, 0), ss.innerDiameter / 2, ss.innerDiameter / 2);
            return pm;
        }
    } catch (const std::exception& e) {
        if (error) *error = QString::fromUtf8(e.what());
        p.setPen(QColor(180, 40, 40));
        p.drawText(pm.rect(), Qt::AlignCenter | Qt::TextWordWrap, QString::fromUtf8(e.what()));
        return pm;
    }
    QRectF box;
    for (const auto& poly : polys) box = box.isNull() ? poly.boundingRect() : box.united(poly.boundingRect());
    const double sc = std::min(330.0 / box.width(), 230.0 / box.height());
    p.translate(180 - box.center().x() * sc, 130 + box.center().y() * sc);
    p.scale(sc, -sc);
    for (const auto& poly : polys) {
        p.setPen(QPen(QColor(40, 60, 90), 0));
        p.setBrush(QColor(196, 208, 224));
        p.drawPolygon(poly);
    }
    for (const auto& [c, rr] : circles) {
        if (rr <= 0) continue;
        p.setBrush(QColor(250, 251, 253));
        p.drawEllipse(c, rr, rr);
    }
    return pm;
}

} // namespace

void MainWindow::insertGeneratedBody(const TopoDS_Shape& shape, const std::string& base, const std::string& source)
{
    if (!m_docOpen) {
        if (!maybeSave()) return;
        exitPrintEnvironment();
        m_doc.clear(base);
        m_filePath.clear();
        m_slice = fw::SliceResult{};
        resetHistory();
        m_docOpen = true;
        showModel();
    }
    m_doc.addFeature(std::make_shared<fw::ImportFeature>(m_doc.nextName(base), shape, source));
    rebuild(true);
    m_modified = true;
    updateTitle();
    m_view->fitAll();
}

void MainWindow::cmdGenerator(int startTab)
{
    if (m_editFeature || m_pickingPlane || m_editSketch) return;
    QSettings st;
    st.beginGroup("generator");
    QDialog dlg(this);
    dlg.setWindowTitle(startTab >= 2 ? "Federgenerator" : "Zahnradgenerator");
    auto* lay = new QHBoxLayout(&dlg);
    auto* tabs = new QTabWidget;
    lay->addWidget(tabs, 1);
    auto* right = new QVBoxLayout;
    auto* preview = new QLabel;
    preview->setFixedSize(360, 260);
    preview->setFrameShape(QFrame::StyledPanel);
    right->addWidget(preview);
    auto* info = new QLabel;
    info->setWordWrap(true);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->setMinimumHeight(110);
    info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    right->addWidget(info);
    right->addStretch();
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(QString::fromUtf8("Einfügen"));
    right->addWidget(box);
    lay->addLayout(right);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    std::vector<std::function<void()>> savers;
    auto spin = [&](QFormLayout* f, const QString& label, const QString& key, double def, double lo, double hi,
                    double step, int dec, const QString& suffix, const QString& tip = {}) {
        auto* s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setSingleStep(step);
        s->setSuffix(suffix);
        s->setValue(st.value(key, def).toDouble());
        if (!tip.isEmpty()) s->setToolTip(tip);
        f->addRow(label, s);
        savers.push_back([&st, s, key] { st.setValue(key, s->value()); });
        return s;
    };
    auto ispin = [&](QFormLayout* f, const QString& label, const QString& key, int def, int lo, int hi) {
        auto* s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(st.value(key, def).toInt());
        f->addRow(label, s);
        savers.push_back([&st, s, key] { st.setValue(key, s->value()); });
        return s;
    };
    auto check = [&](QFormLayout* f, const QString& label, const QString& key, bool def) {
        auto* c = new QCheckBox(label);
        c->setChecked(st.value(key, def).toBool());
        f->addRow(QString(), c);
        savers.push_back([&st, c, key] { st.setValue(key, c->isChecked()); });
        return c;
    };
    const QString mm = " mm", deg = QString::fromUtf8(" °");

    // Stirnrad
    auto* pg = new QWidget;
    auto* fg = new QFormLayout(pg);
    auto* gModule = spin(fg, "Modul", "modul", 1.0, 0.3, 10, 0.25, 2, mm, QString::fromUtf8("Zahngröße; beide Räder eines Paares brauchen denselben Modul. Für FDM ab 1 mm."));
    auto* gTeeth = ispin(fg, QString::fromUtf8("Zähne"), "zaehne", 20, 6, 300);
    auto* gWidth = spin(fg, "Breite", "breite", 8, 1, 200, 1, 1, mm);
    auto* gType = new QComboBox;
    gType->addItems({"Geradverzahnt", QString::fromUtf8("Schrägverzahnt"), "Pfeilverzahnt (Doppelschräg)"});
    gType->setCurrentIndex(st.value("art", 0).toInt());
    fg->addRow("Verzahnung", gType);
    auto* gHelix = spin(fg, QString::fromUtf8("Schrägungswinkel"), "schraeg", 20, 5, 45, 1, 0, deg);
    auto* gPressure = spin(fg, "Eingriffswinkel", "eingriff", 20, 14.5, 30, 0.5, 1, deg);
    auto* gBacklash = spin(fg, "Flankenspiel", "spiel", 0.15, 0, 1, 0.05, 2, mm, QString::fromUtf8("Macht jeden Zahn etwas dünner, damit gedruckte Räder nicht klemmen"));
    auto* gBore = spin(fg, "Bohrung", "bohrung", 5, 0, 100, 0.5, 2, mm, "0 = keine Bohrung");
    auto* gFlat = check(fg, QString::fromUtf8("D-Abflachung (Motorwelle)"), "abflachung", false);
    auto* gHub = spin(fg, QString::fromUtf8("Naben-Ø"), "nabe", 0, 0, 200, 1, 1, mm, "0 = keine Nabe");
    auto* gHubH = spin(fg, QString::fromUtf8("Nabenhöhe"), "nabeh", 5, 0, 100, 1, 1, mm);
    auto* gPair = check(fg, "Gegenrad mit erzeugen", "paar", false);
    auto* gTeeth2 = ispin(fg, QString::fromUtf8("Zähne Gegenrad"), "zaehne2", 40, 6, 300);
    tabs->addTab(pg, "Stirnrad");

    // Zahnstange
    auto* pr = new QWidget;
    auto* fr = new QFormLayout(pr);
    auto* rModule = spin(fr, "Modul", "zs_modul", 1.0, 0.3, 10, 0.25, 2, mm);
    auto* rTeeth = ispin(fr, QString::fromUtf8("Zähne"), "zs_zaehne", 20, 1, 500);
    auto* rWidth = spin(fr, "Breite", "zs_breite", 8, 1, 200, 1, 1, mm);
    auto* rHeight = spin(fr, QString::fromUtf8("Rückenhöhe"), "zs_ruecken", 5, 0.5, 100, 0.5, 1, mm);
    auto* rPressure = spin(fr, "Eingriffswinkel", "zs_eingriff", 20, 14.5, 30, 0.5, 1, deg);
    auto* rBacklash = spin(fr, "Flankenspiel", "zs_spiel", 0.15, 0, 1, 0.05, 2, mm);
    tabs->addTab(pr, "Zahnstange");

    // Druckfeder
    auto* ps = new QWidget;
    auto* fs = new QFormLayout(ps);
    auto* sOuter = spin(fs, QString::fromUtf8("Außen-Ø"), "df_aussen", 20, 3, 300, 1, 1, mm);
    auto* sRect = check(fs, QString::fromUtf8("Rechteckquerschnitt (für den 3D-Druck)"), "df_rechteck", true);
    auto* sWire = spin(fs, QString::fromUtf8("Draht-Ø / Breite"), "df_draht", 2, 0.4, 30, 0.1, 2, mm);
    auto* sWireH = spin(fs, QString::fromUtf8("Höhe Querschnitt"), "df_drahth", 1.6, 0.4, 30, 0.1, 2, mm);
    auto* sLen = spin(fs, QString::fromUtf8("Länge (entspannt)"), "df_laenge", 30, 2, 500, 1, 1, mm);
    auto* sCoils = spin(fs, "Windungen", "df_windungen", 6, 0.5, 100, 0.5, 1, "");
    auto* sGround = check(fs, "Enden plan", "df_plan", true);
    auto* sRings = check(fs, QString::fromUtf8("Geschlossene Endringe"), "df_ringe", true);
    auto* sLeft = check(fs, QString::fromUtf8("Linksgängig"), "df_links", false);
    tabs->addTab(ps, "Druckfeder");

    // Spiralfeder
    auto* pss = new QWidget;
    auto* fss = new QFormLayout(pss);
    auto* qInner = spin(fss, QString::fromUtf8("Bohrung Innenring"), "sf_innen", 5, 0.5, 100, 0.5, 1, mm);
    auto* qHub = spin(fss, QString::fromUtf8("Wand Innenring"), "sf_wand", 2, 0.5, 30, 0.5, 1, mm);
    auto* qOuter = spin(fss, QString::fromUtf8("Außen-Ø"), "sf_aussen", 40, 10, 400, 1, 1, mm);
    auto* qStrip = spin(fss, "Banddicke", "sf_band", 0.8, 0.3, 10, 0.1, 2, mm, QString::fromUtf8("Mehrere Düsenbreiten sind stabiler, z. B. 0,8 mm = 2 Linien"));
    auto* qTurns = spin(fss, "Windungen", "sf_windungen", 4, 0.5, 30, 0.5, 1, "");
    auto* qHeight = spin(fss, QString::fromUtf8("Höhe"), "sf_hoehe", 5, 0.5, 100, 0.5, 1, mm);
    auto* qLoop = check(fss, QString::fromUtf8("Öse am äußeren Ende"), "sf_oese", true);
    tabs->addTab(pss, "Spiralfeder");
    tabs->setCurrentIndex(std::clamp(startTab, 0, 3));

    fw::GearParams g;
    fw::RackParams r;
    fw::SpringParams sp;
    fw::SpiralSpringParams ss;
    auto collect = [&] {
        g.module = gModule->value();
        g.teeth = gTeeth->value();
        g.width = gWidth->value();
        g.helixAngle = gType->currentIndex() == 0 ? 0 : gHelix->value();
        g.herringbone = gType->currentIndex() == 2;
        g.pressureAngle = gPressure->value();
        g.backlash = gBacklash->value();
        g.bore = gBore->value();
        g.boreFlat = gFlat->isChecked() && g.bore > 0 ? g.bore * 0.4 : 0; // 5 mm Welle: Flaeche bei 2 mm (4,5-mm-Mass ueber Flaeche)
        g.hubDiameter = gHub->value();
        g.hubHeight = gHub->value() > 0 ? gHubH->value() : 0;
        r.module = rModule->value();
        r.teeth = rTeeth->value();
        r.width = rWidth->value();
        r.height = rHeight->value();
        r.pressureAngle = rPressure->value();
        r.backlash = rBacklash->value();
        sp.outerDiameter = sOuter->value();
        sp.wire = sWire->value();
        sp.wireHeight = sWireH->value();
        sp.rectangular = sRect->isChecked();
        sp.length = sLen->value();
        sp.coils = sCoils->value();
        sp.groundEnds = sGround->isChecked();
        sp.endRings = sRings->isChecked();
        sp.leftHand = sLeft->isChecked();
        ss.innerDiameter = qInner->value();
        ss.hubWall = qHub->value();
        ss.outerDiameter = qOuter->value();
        ss.strip = qStrip->value();
        ss.turns = qTurns->value();
        ss.height = qHeight->value();
        ss.outerLoop = qLoop->isChecked();
    };
    auto refresh = [&] {
        collect();
        gHelix->setEnabled(gType->currentIndex() > 0);
        gHubH->setEnabled(gHub->value() > 0);
        gTeeth2->setEnabled(gPair->isChecked());
        gFlat->setEnabled(gBore->value() > 0);
        sWireH->setEnabled(sRect->isChecked());
        const int t = tabs->currentIndex();
        dlg.setWindowTitle(t >= 2 ? "Federgenerator" : "Zahnradgenerator");
        QString err;
        preview->setPixmap(generatorPreview(t, g, gPair->isChecked(), gTeeth2->value(), r, sp, ss, &err));
        QLocale de(QLocale::German);
        auto n = [&](double v) { return de.toString(v, 'f', 2); };
        QString text;
        if (t == 0) {
            const fw::GearInfo gi = fw::gearInfo(g);
            text = QString::fromUtf8("Teilkreis-Ø: %1 mm<br>Kopfkreis-Ø: %2 mm<br>Fußkreis-Ø: %3 mm")
                       .arg(n(gi.pitchDiameter), n(gi.tipDiameter), n(gi.rootDiameter));
            if (gPair->isChecked()) {
                const double a = fw::gearCenterDistance(g, gTeeth2->value());
                text += QString::fromUtf8("<br><b>Achsabstand: %1 mm</b><br>Übersetzung: %2 : 1")
                            .arg(n(a), de.toString(double(gTeeth2->value()) / g.teeth, 'f', 3));
            }
            if (g.teeth < 17 && g.helixAngle == 0)
                text += QString::fromUtf8("<br><span style='color:#a05a00'>Unter 17 Zähnen werden die Zahnfüße schmal (Unterschnitt).</span>");
        } else if (t == 1) {
            text = QString::fromUtf8("Länge: %1 mm<br>Teilung: %2 mm<br>Passt zu Stirnrädern mit Modul %3")
                       .arg(n(r.teeth * M_PI * r.module), n(M_PI * r.module), n(r.module));
        } else if (t == 2) {
            const double axial = sp.rectangular ? sp.wireHeight : sp.wire;
            const double block = (sp.coils + 1) * axial;
            text = QString::fromUtf8("Innen-Ø: %1 mm<br>Steigung: %2 mm<br>Blocklänge (zusammengedrückt): ca. %3 mm<br>Federweg: ca. %4 mm")
                       .arg(n(sp.outerDiameter - 2 * sp.wire), n((sp.length - axial) / std::max(0.25, sp.coils)), n(block), n(std::max(0.0, sp.length - block)));
        } else {
            text = QString::fromUtf8("Flach liegend drucken. Innenring auf die Welle, Öse am Gehäuse einhängen.");
        }
        if (!err.isEmpty()) text += "<br><span style='color:#b02020'>" + err.toHtmlEscaped() + "</span>";
        info->setText(text);
        box->button(QDialogButtonBox::Ok)->setEnabled(err.isEmpty());
    };
    for (QObject* o : {static_cast<QObject*>(pg), static_cast<QObject*>(pr), static_cast<QObject*>(ps), static_cast<QObject*>(pss)}) {
        for (QObject* c : o->children()) {
            if (auto* d = dynamic_cast<QDoubleSpinBox*>(c)) connect(d, &QDoubleSpinBox::valueChanged, &dlg, refresh);
            else if (auto* i = dynamic_cast<QSpinBox*>(c)) connect(i, &QSpinBox::valueChanged, &dlg, refresh);
            else if (auto* cb = dynamic_cast<QCheckBox*>(c)) connect(cb, &QCheckBox::toggled, &dlg, refresh);
            else if (auto* co = dynamic_cast<QComboBox*>(c)) connect(co, &QComboBox::currentIndexChanged, &dlg, refresh);
        }
    }
    connect(tabs, &QTabWidget::currentChanged, &dlg, refresh);
    refresh();
    if (dlg.exec() != QDialog::Accepted) return;
    for (auto& s : savers) s();
    st.setValue("art", gType->currentIndex());
    collect();

    const int t = tabs->currentIndex();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage(t >= 2 ? "Feder wird erzeugt …" : "Zahnrad wird erzeugt …");
    QApplication::processEvents();
    QString error;
    std::vector<std::pair<TopoDS_Shape, std::string>> bodies;
    QLocale de(QLocale::German);
    try {
        if (t == 0) {
            const QString name = QString("Zahnrad m%1 z%2").arg(de.toString(g.module), QString::number(g.teeth));
            bodies.push_back({fw::makeGear(g), name.toStdString()});
            if (gPair->isChecked()) {
                fw::GearParams g2 = g;
                g2.teeth = gTeeth2->value();
                g2.helixAngle = -g.helixAngle; // Gegenrad mit entgegengesetzter Schraegung
                gp_Trsf rot, mv;
                rot.SetRotation(gp_Ax1(gp::Origin(), gp::DZ()), fw::matingGearRotation(g2.teeth));
                mv.SetTranslation(gp_Vec(fw::gearCenterDistance(g, g2.teeth), 0, 0));
                const TopoDS_Shape s2 = BRepBuilderAPI_Transform(fw::makeGear(g2), mv * rot, true).Shape();
                bodies.push_back({s2, QString("Zahnrad m%1 z%2").arg(de.toString(g.module), QString::number(g2.teeth)).toStdString()});
            }
        } else if (t == 1) {
            bodies.push_back({fw::makeRack(r), QString("Zahnstange m%1 z%2").arg(de.toString(r.module), QString::number(r.teeth)).toStdString()});
        } else if (t == 2) {
            bodies.push_back({fw::makeCompressionSpring(sp), QString::fromUtf8("Druckfeder Ø%1 x %2").arg(de.toString(sp.outerDiameter), de.toString(sp.length)).toStdString()});
        } else {
            bodies.push_back({fw::makeSpiralSpring(ss), QString::fromUtf8("Spiralfeder Ø%1").arg(de.toString(ss.outerDiameter)).toStdString()});
        }
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
    }
    QApplication::restoreOverrideCursor();
    statusBar()->clearMessage();
    if (bodies.empty()) {
        QMessageBox::warning(this, dlg.windowTitle(), QString::fromUtf8("Der Körper konnte nicht erzeugt werden.\n%1").arg(error));
        return;
    }
    const std::string base = t == 0 ? "Zahnrad" : t == 1 ? "Zahnstange" : t == 2 ? "Druckfeder" : "Spiralfeder";
    // Neben den vorhandenen Koerper legen: ueberlappende Booleans mit Verzahnungen dauern sehr lange
    gp_Trsf place;
    if (m_docOpen && !m_doc.body().IsNull()) {
        Bnd_Box have, add;
        BRepBndLib::Add(m_doc.body(), have);
        for (const auto& b : bodies) BRepBndLib::Add(b.first, add);
        if (!have.IsVoid() && !add.IsVoid()) {
            double hx0, hy0, hz0, hx1, hy1, hz1, ax0, ay0, az0, ax1, ay1, az1;
            have.Get(hx0, hy0, hz0, hx1, hy1, hz1);
            add.Get(ax0, ay0, az0, ax1, ay1, az1);
            place.SetTranslation(gp_Vec(hx0 - ax0, hy1 + 5 - ay0, hz0 - az0));
        }
    }
    for (const auto& [shape, source] : bodies)
        insertGeneratedBody(place.Form() == gp_Identity ? shape : BRepBuilderAPI_Transform(shape, place, true).Shape(), base, source);
}

// --- Schraubverbindungs-Assistent ---------------------------------------------------------------

void MainWindow::cmdBoltConnection()
{
    if (m_editFeature || m_pickingPlane || m_editSketch) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Schraubverbindung", QString::fromUtf8("Schraubverbindungen brauchen einen vorhandenen Körper."));
        return;
    }
    std::vector<fw::SketchPtr> cands;
    for (const auto& s : sketches())
        if (!fw::HoleFeature("", s).centers().empty()) cands.push_back(s);
    if (cands.empty()) {
        QMessageBox::information(this, "Schraubverbindung",
            QString::fromUtf8("Bitte zuerst eine Skizze mit Mittelpunkten auf der Fläche erstellen, auf der die Schraubenköpfe sitzen\n"
                              "(Skizze ▸ Punkt)."));
        return;
    }
    QSettings st;
    st.beginGroup("schraubverbindung");
    QDialog dlg(this);
    dlg.setWindowTitle("Schraubverbindung");
    auto* lay = new QHBoxLayout(&dlg);
    auto* left = new QVBoxLayout;
    lay->addLayout(left, 1);
    auto* fPlace = new QGroupBox("Platzierung");
    auto* place = new QFormLayout(fPlace);
    auto* sketchBox = new QComboBox;
    int pre = static_cast<int>(cands.size()) - 1;
    for (size_t i = 0; i < cands.size(); ++i) {
        sketchBox->addItem(makeIcon(Icon::Sketch), QString::fromStdString(cands[i]->name()));
        if (!m_doc.isUsed(cands[i])) pre = static_cast<int>(i); // letzte unverbrauchte Skizze
    }
    sketchBox->setCurrentIndex(pre);
    place->addRow("Skizze", sketchBox);
    auto* flip = new QCheckBox("Richtung umkehren");
    place->addRow("", flip);
    left->addWidget(fPlace);

    auto* fScrew = new QGroupBox("Verbindung");
    auto* form = new QFormLayout(fScrew);
    auto* sizeBox = new QComboBox;
    for (const auto& m : fw::metricSizes()) sizeBox->addItem(QString::fromUtf8(m.name));
    sizeBox->setCurrentText(st.value("groesse", "M3").toString());
    form->addRow("Gewinde", sizeBox);
    auto* headBox = new QComboBox;
    headBox->addItem(makeIcon(Icon::Library), "Zylinderschraube ISO 4762");
    headBox->addItem(makeIcon(Icon::Library), "Senkschraube ISO 10642");
    headBox->addItem(makeIcon(Icon::Library), "Sechskantschraube ISO 4017");
    headBox->setCurrentIndex(st.value("kopf", 0).toInt());
    form->addRow("Schraube", headBox);
    auto* sink = new QCheckBox("Kopf versenken");
    sink->setChecked(st.value("versenken", true).toBool());
    form->addRow("", sink);
    auto* mateBox = new QComboBox;
    mateBox->addItem("Mutter in Tasche (Austrittsseite)");
    mateBox->addItem(QString::fromUtf8("Mutter außen mit Scheibe"));
    mateBox->addItem("Einschmelzmutter (Schraube kommt vom Gegenteil)");
    mateBox->addItem("Direkt in Kunststoff (Kernloch)");
    mateBox->setCurrentIndex(st.value("gegen", 0).toInt());
    form->addRow(QString::fromUtf8("Gegenstück"), mateBox);
    left->addWidget(fScrew);
    left->addStretch();

    auto* right = new QVBoxLayout;
    lay->addLayout(right, 1);
    auto* info = new QLabel;
    info->setWordWrap(true);
    info->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    info->setMinimumWidth(320);
    info->setFrameShape(QFrame::StyledPanel);
    info->setStyleSheet("QLabel { background: white; padding: 8px; }");
    right->addWidget(info, 1);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText("Erstellen");
    auto* bCopy = box->addButton(QString::fromUtf8("Stückliste kopieren"), QDialogButtonBox::ActionRole);
    right->addWidget(box);
    connect(box, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    fw::BoltPlan plan;
    fw::BoltJoint joint;
    auto refresh = [&] {
        const auto sk = cands[static_cast<size_t>(std::max(0, sketchBox->currentIndex()))];
        fw::HoleFeature probe("", sk);
        probe.flip = flip->isChecked();
        const auto cs = probe.centers();
        double tMin = 1e9, tMax = 0;
        for (const auto& c : cs) {
            const double t = fw::materialThickness(m_doc.body(), c, probe.direction());
            tMin = std::min(tMin, t);
            tMax = std::max(tMax, t);
        }
        if (cs.empty()) tMin = 0;
        joint.size = sizeBox->currentText().toStdString();
        joint.head = static_cast<fw::BoltJoint::Head>(headBox->currentIndex());
        joint.mate = static_cast<fw::BoltJoint::Mate>(mateBox->currentIndex());
        joint.sinkHead = sink->isChecked();
        const bool through = mateBox->currentIndex() <= 1;
        headBox->setEnabled(through);
        sink->setEnabled(through && headBox->currentIndex() != 1);
        plan = fw::planBolt(joint, tMin, static_cast<int>(cs.size()));
        QLocale de(QLocale::German);
        QString html = QString::fromUtf8("<b>%1 Schraubstelle(n)</b><br>Materialstärke: %2 mm")
                           .arg(cs.size()).arg(de.toString(tMin, 'f', 1));
        if (tMax - tMin > 0.1) html += QString::fromUtf8(" bis %1 mm (berechnet für die dünnste Stelle)").arg(de.toString(tMax, 'f', 1));
        html += "<br><br><b>Bohrung</b><br>";
        if (plan.ok) {
            html += QString::fromUtf8("Ø %1 mm %2").arg(de.toString(plan.diameter), plan.through ? QString::fromUtf8("durchgehend")
                                                                                              : QString::fromUtf8("%1 mm tief").arg(de.toString(plan.depth)));
            if (plan.holeKind == 1) html += QString::fromUtf8("<br>Senkung Ø %1 × %2 mm").arg(de.toString(plan.cbDiameter), de.toString(plan.cbDepth));
            if (plan.holeKind == 2) html += QString::fromUtf8("<br>Kegelsenkung 90°, Ø %1 mm").arg(de.toString(plan.csDiameter));
            if (plan.exitPocket) html += QString::fromUtf8("<br>Muttertasche SW %1, %2 mm tief").arg(de.toString(plan.exitWidth), de.toString(plan.exitDepth));
        }
        html += "<br><br>" + QString::fromStdString(plan.note).toHtmlEscaped();
        if (!plan.bom.empty()) {
            html += QString::fromUtf8("<br><br><b>Stückliste</b>");
            for (const auto& b : plan.bom) html += "<br>" + QString::fromStdString(b).toHtmlEscaped();
        }
        if (!plan.ok) html = "<span style='color:#b02020'>" + html + "</span>";
        info->setText(html);
        box->button(QDialogButtonBox::Ok)->setEnabled(plan.ok && !cs.empty());
        bCopy->setEnabled(!plan.bom.empty());
    };
    connect(sketchBox, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(flip, &QCheckBox::toggled, &dlg, refresh);
    connect(sizeBox, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(headBox, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(mateBox, &QComboBox::currentIndexChanged, &dlg, refresh);
    connect(sink, &QCheckBox::toggled, &dlg, refresh);
    connect(bCopy, &QPushButton::clicked, &dlg, [&] {
        QStringList lines;
        for (const auto& b : plan.bom) lines << QString::fromStdString(b);
        QApplication::clipboard()->setText(lines.join("\n"));
        bCopy->setText("Kopiert");
    });
    refresh();
    if (dlg.exec() != QDialog::Accepted || !plan.ok) return;
    st.setValue("groesse", sizeBox->currentText());
    st.setValue("kopf", headBox->currentIndex());
    st.setValue("versenken", sink->isChecked());
    st.setValue("gegen", mateBox->currentIndex());

    auto h = std::make_shared<fw::HoleFeature>(m_doc.nextName("Schraubverbindung"), cands[static_cast<size_t>(sketchBox->currentIndex())]);
    h->flip = flip->isChecked();
    h->kind = static_cast<fw::HoleFeature::Kind>(plan.holeKind);
    h->diameter = plan.diameter;
    h->throughAll = plan.through;
    h->depth = plan.through ? 10.0 : plan.depth;
    h->tipAngle = plan.flatBottom || plan.through ? 0.0 : 118.0;
    if (plan.holeKind == 1) { h->cbDiameter = plan.cbDiameter; h->cbDepth = plan.cbDepth; }
    if (plan.holeKind == 2) { h->csDiameter = plan.csDiameter; h->csAngle = 90; }
    h->exitPocket = plan.exitPocket;
    h->exitWidth = plan.exitWidth;
    h->exitDepth = plan.exitDepth;
    m_doc.addFeature(h);
    rebuild(true);
    m_modified = true;
    updateTitle();
    if (!plan.bom.empty()) {
        QStringList lines;
        for (const auto& b : plan.bom) lines << QString::fromStdString(b);
        statusBar()->showMessage(QString::fromUtf8("Benötigt: %1").arg(lines.join(", ")), 15000);
    }
}

// --- Druck-Warteschlange und Druckstatistik ----------------------------------------------------

namespace {

QString jobsDir() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Warteschlange"; }
QString printLogPath() { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/druckprotokoll.txt"; }

std::string readAll(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll().toStdString() : std::string();
}

void writeAll(const QString& path, const std::string& text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QByteArray::fromStdString(text));
}

std::vector<fw::QueueJob> loadQueue() { return fw::queueFromText(readAll(jobsDir() + "/warteschlange.txt")); }
void saveQueue(const std::vector<fw::QueueJob>& q) { writeAll(jobsDir() + "/warteschlange.txt", fw::queueToText(q)); }
std::vector<fw::PrintRecord> loadPrintLog() { return fw::printLogFromText(readAll(printLogPath())); }
void savePrintLog(const std::vector<fw::PrintRecord>& l) { writeAll(printLogPath(), fw::printLogToText(l)); }

QString hoursText(double seconds)
{
    const int min = static_cast<int>(seconds / 60.0 + 0.5);
    return QString("%1:%2 h").arg(min / 60).arg(min % 60, 2, 10, QChar('0'));
}

// Balkendiagramm der Druckstunden je Monat
class MonthChart : public QWidget {
public:
    explicit MonthChart(const fw::PrintStats& s, QWidget* parent = nullptr) : QWidget(parent), m_s(s) { setMinimumHeight(170); }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), Qt::white);
        const QRectF area(36, 12, width() - 48, height() - 40);
        double mx = 1;
        for (const auto& m : m_s.months) mx = std::max(mx, m.hours);
        mx = std::ceil(mx / 4.0) * 4.0; // ganzzahlige Teilstriche
        p.setPen(QColor(220, 224, 230));
        QFont f = font();
        f.setPixelSize(10);
        p.setFont(f);
        for (int i = 0; i <= 4; ++i) {
            const double y = area.bottom() - area.height() * i / 4;
            p.setPen(QColor(226, 230, 236));
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            p.setPen(QColor(110, 118, 130));
            p.drawText(QRectF(0, y - 7, area.left() - 6, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(mx * i / 4)));
        }
        p.drawText(QRectF(0, 0, 60, 12), Qt::AlignLeft | Qt::AlignTop, "Stunden");
        const int n = static_cast<int>(m_s.months.size());
        const double slot = area.width() / std::max(1, n), bw = slot * 0.62;
        static const char* names[] = {"Jan", "Feb", QT_TR_NOOP("Mär"), "Apr", "Mai", "Jun", "Jul", "Aug", "Sep", "Okt", "Nov", "Dez"};
        for (int i = 0; i < n; ++i) {
            const auto& m = m_s.months[static_cast<size_t>(i)];
            const double h = area.height() * m.hours / mx;
            const QRectF bar(area.left() + slot * i + (slot - bw) / 2, area.bottom() - h, bw, h);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(47, 111, 191));
            if (h > 0) p.drawRoundedRect(bar.adjusted(0, 0, 0, std::min(3.0, h)), 2, 2);
            p.setPen(QColor(90, 98, 110));
            p.drawText(QRectF(area.left() + slot * i, area.bottom() + 4, slot, 14), Qt::AlignHCenter | Qt::AlignTop,
                       QString::fromUtf8(names[(m.month + 11) % 12]));
            if (m.prints > 0)
                p.drawText(QRectF(area.left() + slot * i, area.bottom() + 17, slot, 14), Qt::AlignHCenter | Qt::AlignTop,
                           QString::number(m.prints) + QString::fromUtf8("×"));
        }
    }
private:
    fw::PrintStats m_s;
};

} // namespace

void MainWindow::recordPrintStart(const QString& name, double seconds, double grams, double cost)
{
    auto log = loadPrintLog();
    // Ein noch als laufend markierter alter Druck ist offenbar ohne Rueckmeldung zu Ende gegangen
    fw::finishRunning(log, fw::PrintRecord::Result::Done, QDateTime::currentSecsSinceEpoch());
    fw::PrintRecord r;
    r.name = name.toStdString();
    r.printer = (PrinterLink::kindName(m_printer->config().kind) + " " + m_printer->config().url).toStdString();
    r.start = QDateTime::currentSecsSinceEpoch();
    r.seconds = seconds;
    r.grams = grams;
    r.cost = cost;
    log.push_back(r);
    savePrintLog(log);
}

void MainWindow::recordPrintEnd(bool cancelled)
{
    auto log = loadPrintLog();
    if (!fw::finishRunning(log, cancelled ? fw::PrintRecord::Result::Cancelled : fw::PrintRecord::Result::Done,
                           QDateTime::currentSecsSinceEpoch()))
        return;
    savePrintLog(log);
    if (cancelled) return;
    const auto q = loadQueue();
    if (q.empty()) return;
    auto* box = new QMessageBox(QMessageBox::Information, QString::fromUtf8("Druck fertig"),
        QString::fromUtf8("Der Druck ist fertig. Nächster Auftrag in der Warteschlange: „%1“ (%2).\n\n"
                          "Druckbett abräumen und dann in der Warteschlange starten.")
            .arg(QString::fromStdString(q.front().name), hoursText(q.front().seconds)),
        QMessageBox::NoButton, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    auto* open = box->addButton(QString::fromUtf8("Warteschlange öffnen"), QMessageBox::AcceptRole);
    box->addButton(QString::fromUtf8("Später"), QMessageBox::RejectRole);
    connect(open, &QPushButton::clicked, this, [this] { QTimer::singleShot(0, this, [this] { cmdPrintQueue(); }); });
    box->open();
}

void MainWindow::cmdAddToQueue()
{
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdAddToQueue(); });
        return;
    }
    auto q = loadQueue();
    fw::QueueJob j;
    j.id = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz").toStdString();
    j.name = gcodeBaseName().toStdString();
    j.gcodeFile = (jobsDir() + "/" + QString::fromStdString(j.id) + ".gcode").toStdString();
    j.profile = m_profile.name;
    j.seconds = m_slice.estimatedSeconds;
    j.grams = m_slice.filamentGrams;
    j.cost = fw::printCost(m_slice, m_profile).total;
    j.added = QDateTime::currentSecsSinceEpoch();
    writeAll(QString::fromStdString(j.gcodeFile), m_slice.gcode);
    q.push_back(j);
    saveQueue(q);
    double total = 0;
    for (const auto& x : q) total += x.seconds;
    statusBar()->showMessage(QString::fromUtf8("„%1“ in die Warteschlange gestellt (%2 Aufträge, zusammen %3)")
                                 .arg(QString::fromStdString(j.name)).arg(q.size()).arg(hoursText(total)), 8000);
}

void MainWindow::cmdPrintQueue()
{
    QDialog dlg(this);
    dlg.setWindowTitle("Druck-Warteschlange");
    dlg.resize(760, 420);
    auto* lay = new QVBoxLayout(&dlg);
    auto* table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({"Auftrag", "Druckzeit", "Filament", "Kosten", QString::fromUtf8("Hinzugefügt")});
    table->verticalHeader()->setVisible(true);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    lay->addWidget(table, 1);
    auto* sum = new QLabel;
    lay->addWidget(sum);
    auto* row = new QHBoxLayout;
    auto* bAdd = new QPushButton(makeIcon(Icon::Slice), QString::fromUtf8("Aktuellen Druck hinzufügen"));
    auto* bUp = new QPushButton(QString::fromUtf8("▲"));
    auto* bDown = new QPushButton(QString::fromUtf8("▼"));
    auto* bDel = new QPushButton("Entfernen");
    auto* bSave = new QPushButton(QString::fromUtf8("G-Code speichern …"));
    auto* bStart = new QPushButton(makeIcon(Icon::PrintSend), "Am Drucker starten");
    bUp->setFixedWidth(36);
    bDown->setFixedWidth(36);
    bStart->setDefault(true);
    for (QWidget* w : {static_cast<QWidget*>(bAdd), static_cast<QWidget*>(bUp), static_cast<QWidget*>(bDown),
                       static_cast<QWidget*>(bDel), static_cast<QWidget*>(bSave)})
        row->addWidget(w);
    row->addStretch();
    row->addWidget(bStart);
    lay->addLayout(row);
    auto* hint = new QLabel(QString::fromUtf8("Der nächste Auftrag startet nie von selbst: erst das Druckbett abräumen, dann starten. "
                                              "Ist ein Druck fertig, meldet FormWerk den nächsten Auftrag."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #5a6270;");
    lay->addWidget(hint);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(close);

    std::vector<fw::QueueJob> q = loadQueue();
    QLocale de(QLocale::German);
    auto fill = [&](int select) {
        table->setRowCount(static_cast<int>(q.size()));
        double t = 0, g = 0, c = 0;
        for (size_t i = 0; i < q.size(); ++i) {
            const auto& j = q[i];
            const int r = static_cast<int>(i);
            table->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(j.name)));
            table->item(r, 0)->setToolTip(QString::fromUtf8("Profil: %1").arg(QString::fromStdString(j.profile)));
            table->setItem(r, 1, new QTableWidgetItem(hoursText(j.seconds)));
            table->setItem(r, 2, new QTableWidgetItem(de.toString(j.grams, 'f', 1) + " g"));
            table->setItem(r, 3, new QTableWidgetItem(de.toString(j.cost, 'f', 2) + QString::fromUtf8(" €")));
            table->setItem(r, 4, new QTableWidgetItem(QDateTime::fromSecsSinceEpoch(j.added).toString("dd.MM. HH:mm")));
            t += j.seconds;
            g += j.grams;
            c += j.cost;
        }
        sum->setText(q.empty() ? QString::fromUtf8("Die Warteschlange ist leer.")
                               : QString::fromUtf8("%1 Aufträge · zusammen %2 · %3 g Filament · %4 €")
                                     .arg(q.size()).arg(hoursText(t), de.toString(g, 'f', 0), de.toString(c, 'f', 2)));
        if (select >= 0 && select < static_cast<int>(q.size())) table->selectRow(select);
        else if (!q.empty()) table->selectRow(0);
    };
    auto current = [&] { return table->currentRow(); };
    auto update = [&] {
        const int r = current();
        const bool has = r >= 0 && r < static_cast<int>(q.size());
        bUp->setEnabled(has && r > 0);
        bDown->setEnabled(has && r + 1 < static_cast<int>(q.size()));
        bDel->setEnabled(has);
        bSave->setEnabled(has);
        bStart->setEnabled(has);
    };
    connect(table, &QTableWidget::itemSelectionChanged, &dlg, update);
    fill(0);
    update();
    connect(bAdd, &QPushButton::clicked, &dlg, [&] {
        dlg.accept();
        QTimer::singleShot(0, this, [this] {
            if (m_slice.ok) { cmdAddToQueue(); cmdPrintQueue(); }
            else startSlice([this] { if (m_slice.ok) { cmdAddToQueue(); cmdPrintQueue(); } });
        });
    });
    bAdd->setEnabled(m_docOpen);
    auto move = [&](int d) {
        const int r = current();
        if (r < 0 || r + d < 0 || r + d >= static_cast<int>(q.size())) return;
        std::swap(q[static_cast<size_t>(r)], q[static_cast<size_t>(r + d)]);
        saveQueue(q);
        fill(r + d);
    };
    connect(bUp, &QPushButton::clicked, &dlg, [&] { move(-1); });
    connect(bDown, &QPushButton::clicked, &dlg, [&] { move(1); });
    connect(bDel, &QPushButton::clicked, &dlg, [&] {
        const int r = current();
        if (r < 0) return;
        if (QMessageBox::question(&dlg, "Entfernen", QString::fromUtf8("„%1“ aus der Warteschlange entfernen?")
                                      .arg(QString::fromStdString(q[static_cast<size_t>(r)].name))) != QMessageBox::Yes)
            return;
        QFile::remove(QString::fromStdString(q[static_cast<size_t>(r)].gcodeFile));
        q.erase(q.begin() + r);
        saveQueue(q);
        fill(r);
    });
    connect(bSave, &QPushButton::clicked, &dlg, [&] {
        const int r = current();
        if (r < 0) return;
        const auto& j = q[static_cast<size_t>(r)];
        const QString path = QFileDialog::getSaveFileName(&dlg, "G-Code speichern", QString::fromStdString(j.name) + ".gcode", "G-Code (*.gcode)");
        if (path.isEmpty()) return;
        QFile::remove(path);
        if (!QFile::copy(QString::fromStdString(j.gcodeFile), path))
            QMessageBox::warning(&dlg, "G-Code speichern", "Die Datei konnte nicht geschrieben werden.");
    });
    connect(bStart, &QPushButton::clicked, &dlg, [&] {
        const int r = current();
        if (r < 0) return;
        if (!m_printer->configured() && !cmdPrinterSetup()) return;
        if (!m_printer->configured()) return;
        const fw::QueueJob j = q[static_cast<size_t>(r)];
        if (QMessageBox::question(&dlg, "Am Drucker starten",
                QString::fromUtf8("„%1“ an %2 senden und drucken?\n\nIst das Druckbett frei?")
                    .arg(QString::fromStdString(j.name), PrinterLink::kindName(m_printer->config().kind))) != QMessageBox::Yes)
            return;
        QFile f(QString::fromStdString(j.gcodeFile));
        if (!f.open(QIODevice::ReadOnly)) {
            QMessageBox::warning(&dlg, "Warteschlange", QString::fromUtf8("Der G-Code des Auftrags fehlt."));
            return;
        }
        const QByteArray gcode = f.readAll();
        f.close();
        statusBar()->showMessage(QString::fromUtf8("Sende „%1“ an den Drucker …").arg(QString::fromStdString(j.name)));
        m_printer->upload(gcode, QString::fromStdString(j.name) + ".gcode", true, [this, j](bool ok, QString msg) {
            if (!ok) {
                statusBar()->clearMessage();
                QMessageBox::warning(this, "Warteschlange", msg);
                return;
            }
            statusBar()->showMessage(msg, 8000);
            recordPrintStart(QString::fromStdString(j.name), j.seconds, j.grams, j.cost);
            auto rest = loadQueue();
            rest.erase(std::remove_if(rest.begin(), rest.end(), [&](const fw::QueueJob& x) { return x.id == j.id; }), rest.end());
            saveQueue(rest);
            QFile::remove(QString::fromStdString(j.gcodeFile));
            m_printPoll->start(5000);
            pollPrinter();
            m_monitorDock->show();
        });
        dlg.accept();
    });
    dlg.exec();
}

void MainWindow::cmdPrintStats()
{
    auto log = loadPrintLog();
    QDialog dlg(this);
    dlg.setWindowTitle("Druckstatistik");
    dlg.resize(820, 600);
    auto* lay = new QVBoxLayout(&dlg);
    auto* tiles = new QHBoxLayout;
    lay->addLayout(tiles);
    auto* chartHost = new QVBoxLayout;
    lay->addLayout(chartHost);
    auto* table = new QTableWidget(0, 6);
    table->setHorizontalHeaderLabels({"Druck", "Start", "Dauer", "Filament", "Kosten", "Ergebnis"});
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    lay->addWidget(table, 1);
    auto* row = new QHBoxLayout;
    auto* result = new QComboBox;
    for (auto r : {fw::PrintRecord::Result::Done, fw::PrintRecord::Result::Cancelled, fw::PrintRecord::Result::Failed})
        result->addItem(QString::fromUtf8(fw::printResultName(r)), static_cast<int>(r));
    auto* bSet = new QPushButton("Ergebnis setzen");
    bSet->setToolTip(QString::fromUtf8("Z. B. einen misslungenen Druck als „fehlgeschlagen“ eintragen"));
    auto* bDel = new QPushButton(QString::fromUtf8("Eintrag löschen"));
    auto* bCsv = new QPushButton(QString::fromUtf8("Als CSV speichern …"));
    row->addWidget(new QLabel(QString::fromUtf8("Gewählter Druck:")));
    row->addWidget(result);
    row->addWidget(bSet);
    row->addWidget(bDel);
    row->addStretch();
    row->addWidget(bCsv);
    lay->addLayout(row);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(close, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(close);

    QLocale de(QLocale::German);
    QWidget* chart = nullptr;
    auto fill = [&] {
        const fw::PrintStats st = fw::printStats(log, QDateTime::currentSecsSinceEpoch(), 12);
        while (QLayoutItem* it = tiles->takeAt(0)) {
            delete it->widget();
            delete it;
        }
        auto tile = [&](const QString& value, const QString& label) {
            auto* w = new QLabel(QString("<div style='font-size:20px; font-weight:bold; color:#26364d'>%1</div>"
                                         "<div style='color:#5a6270'>%2</div>").arg(value, label));
            w->setStyleSheet("QLabel { background: white; border: 1px solid #d5dbe3; border-radius: 4px; padding: 8px 12px; }");
            tiles->addWidget(w, 1);
        };
        tile(QString::number(st.prints), "Drucke");
        tile(de.toString(st.hours, 'f', 1) + " h", "Druckzeit");
        tile(st.grams >= 1000 ? de.toString(st.grams / 1000, 'f', 2) + " kg" : de.toString(st.grams, 'f', 0) + " g", "Filament");
        tile(de.toString(st.cost, 'f', 2) + QString::fromUtf8(" €"), "Kosten");
        tile(st.prints > 0 ? de.toString(st.successRate() * 100, 'f', 0) + " %" : QString::fromUtf8("–"),
             QString::fromUtf8("Erfolgsquote (%1 fertig, %2 abgebrochen, %3 fehlgeschlagen)").arg(st.done).arg(st.cancelled).arg(st.failed));
        delete chart;
        chart = new MonthChart(st);
        chartHost->addWidget(chart);
        table->setRowCount(static_cast<int>(log.size()));
        // neueste zuerst
        for (size_t k = 0; k < log.size(); ++k) {
            const auto& r = log[log.size() - 1 - k];
            const int i = static_cast<int>(k);
            table->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(r.name)));
            table->item(i, 0)->setToolTip(QString::fromStdString(r.printer));
            table->setItem(i, 1, new QTableWidgetItem(QDateTime::fromSecsSinceEpoch(r.start).toString("dd.MM.yyyy HH:mm")));
            table->setItem(i, 2, new QTableWidgetItem(hoursText(r.actualSeconds())));
            table->setItem(i, 3, new QTableWidgetItem(de.toString(r.grams, 'f', 1) + " g"));
            table->setItem(i, 4, new QTableWidgetItem(de.toString(r.cost, 'f', 2) + QString::fromUtf8(" €")));
            auto* res = new QTableWidgetItem(QString::fromUtf8(fw::printResultName(r.result)));
            if (r.result == fw::PrintRecord::Result::Failed) res->setForeground(QColor(176, 32, 32));
            else if (r.result == fw::PrintRecord::Result::Done) res->setForeground(QColor(32, 128, 64));
            table->setItem(i, 5, res);
        }
        for (int c = 1; c <= 5; ++c) table->resizeColumnToContents(c);
    };
    fill();
    auto selected = [&]() -> int {
        const int r = table->currentRow();
        return r < 0 || r >= static_cast<int>(log.size()) ? -1 : static_cast<int>(log.size()) - 1 - r;
    };
    connect(bSet, &QPushButton::clicked, &dlg, [&] {
        const int i = selected();
        if (i < 0) return;
        auto& r = log[static_cast<size_t>(i)];
        r.result = static_cast<fw::PrintRecord::Result>(result->currentData().toInt());
        if (r.end <= r.start) r.end = r.start + static_cast<std::int64_t>(r.seconds);
        savePrintLog(log);
        fill();
    });
    connect(bDel, &QPushButton::clicked, &dlg, [&] {
        const int i = selected();
        if (i < 0) return;
        if (QMessageBox::question(&dlg, "Druckstatistik", QString::fromUtf8("Diesen Eintrag löschen?")) != QMessageBox::Yes) return;
        log.erase(log.begin() + i);
        savePrintLog(log);
        fill();
    });
    connect(bCsv, &QPushButton::clicked, &dlg, [&] {
        const QString path = QFileDialog::getSaveFileName(&dlg, "Druckstatistik speichern", "Druckstatistik.csv", "CSV (*.csv)");
        if (path.isEmpty()) return;
        // UTF-8 mit BOM, damit Excel die Umlaute richtig zeigt
        writeAll(path, "\xEF\xBB\xBF" + fw::printLogCsv(log));
    });
    dlg.exec();
}

// --- SpaceMouse -----------------------------------------------------------------------------

void MainWindow::cmdSpaceMouse()
{
    SpaceMouse* sm = SpaceMouse::instance();
    sm->rescan();
    QDialog dlg(this);
    dlg.setWindowTitle("SpaceMouse");
    auto* v = new QVBoxLayout(&dlg);
    auto* status = new QLabel;
    status->setWordWrap(true);
    if (!sm->supported())
        status->setText(QString::fromUtf8("Die SpaceMouse wird unter Windows unterstützt."));
    else if (sm->deviceName().isEmpty())
        status->setText(QString::fromUtf8("<b>Kein Gerät gefunden.</b> SpaceMouse anstecken (bzw. Funkempfänger) und den Dialog neu öffnen."));
    else
        status->setText(QString::fromUtf8("<b>Gefunden: %1</b><br>Kappe bewegen: die Balken unten zeigen die Achsen.").arg(sm->deviceName()));
    v->addWidget(status);

    fw::SpaceMouseOptions opt = sm->options();
    auto* form = new QFormLayout;
    auto* speed = new QSlider(Qt::Horizontal);
    speed->setRange(10, 300);
    speed->setValue(static_cast<int>(opt.speed * 100));
    auto* speedLabel = new QLabel;
    auto* speedRow = new QHBoxLayout;
    speedRow->addWidget(speed, 1);
    speedRow->addWidget(speedLabel);
    form->addRow("Empfindlichkeit", speedRow);
    auto* pan = new QCheckBox("Verschieben");
    auto* zoom = new QCheckBox("Zoomen");
    auto* rot = new QCheckBox("Drehen");
    auto* dom = new QCheckBox(QString::fromUtf8("Nur stärkste Achse"));
    dom->setToolTip(QString::fromUtf8("Nur die Bewegung mit dem größten Ausschlag verwenden – hilft am Anfang gegen ungewolltes Mitdrehen"));
    pan->setChecked(opt.pan);
    zoom->setChecked(opt.zoom);
    rot->setChecked(opt.rotate);
    dom->setChecked(opt.dominant);
    auto* hor = new QCheckBox("Horizont halten");
    hor->setToolTip(QString::fromUtf8("Kappe drehen dreht das Modell um die senkrechte Achse, ohne es schief zu stellen"));
    hor->setChecked(opt.horizon);
    auto* modes = new QHBoxLayout;
    for (QCheckBox* c : {pan, zoom, rot, dom, hor}) modes->addWidget(c);
    modes->addStretch();
    form->addRow("Bewegungen", modes);
    v->addLayout(form);

    // Je Achse: Live-Balken und "umkehren"
    auto* grid = new QGridLayout;
    const QStringList names = {QString::fromUtf8("Links/rechts"), "Hoch/runter", "Zoom (vor/zurück)", QString::fromUtf8("Kippen"),
                               "Drehen", "Rollen"};
    std::vector<QProgressBar*> bars;
    std::vector<QCheckBox*> inv;
    for (int i = 0; i < 6; ++i) {
        grid->addWidget(new QLabel(names[i]), i, 0);
        auto* b = new QProgressBar;
        b->setRange(-100, 100);
        b->setValue(0);
        b->setTextVisible(false);
        b->setFixedHeight(12);
        grid->addWidget(b, i, 1);
        auto* c = new QCheckBox("umkehren");
        c->setChecked(opt.invert[static_cast<size_t>(i)]);
        grid->addWidget(c, i, 2);
        bars.push_back(b);
        inv.push_back(c);
    }
    grid->setColumnStretch(1, 1);
    auto* axes = new QGroupBox("Achsen");
    axes->setLayout(grid);
    v->addWidget(axes);
    auto* buttons = new QLabel;
    v->addWidget(buttons);
    auto* hint = new QLabel(QString::fromUtf8("Das Modell folgt der Kappe wie in Inventor. Tasten: links Startansicht, rechts Einpassen "
                                              "(SpaceMouse Pro zusätzlich Oben/Rechts/Vorne). Läuft direkt über Windows (Raw Input), "
                                              "ein 3Dconnexion-Treiber ist nicht nötig."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray");
    v->addWidget(hint);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    v->addWidget(bb);

    auto apply = [&] {
        fw::SpaceMouseOptions o = sm->options();
        o.speed = speed->value() / 100.0;
        o.pan = pan->isChecked();
        o.zoom = zoom->isChecked();
        o.rotate = rot->isChecked();
        o.dominant = dom->isChecked();
        o.horizon = hor->isChecked();
        for (size_t i = 0; i < 6; ++i) o.invert[i] = inv[i]->isChecked();
        sm->setOptions(o);
        speedLabel->setText(QString::fromUtf8("%1 %").arg(speed->value()));
    };
    apply();
    QObject::connect(speed, &QSlider::valueChanged, &dlg, apply);
    for (QCheckBox* c : {pan, zoom, rot, dom, hor}) QObject::connect(c, &QCheckBox::toggled, &dlg, apply);
    for (QCheckBox* c : inv) QObject::connect(c, &QCheckBox::toggled, &dlg, apply);
    auto live = [&] {
        const fw::SpaceMouseMotion m = fw::spaceMouseMotion(sm->state(), sm->options());
        const double vals[6] = {m.tx, m.ty, m.tz, m.rx, m.ry, m.rz};
        const double sp = std::max(0.1, sm->options().speed);
        for (int i = 0; i < 6; ++i) bars[static_cast<size_t>(i)]->setValue(static_cast<int>(std::clamp(vals[i] / sp, -1.0, 1.0) * 100));
        QStringList pressed;
        for (int bit = 0; bit < 32; ++bit)
            if ((sm->state().buttons >> bit) & 1u) pressed << QString::number(bit + 1);
        buttons->setText(QString::fromUtf8("Gedrückte Tasten: %1").arg(pressed.isEmpty() ? QString::fromUtf8("–") : pressed.join(", ")));
    };
    live();
    QObject::connect(sm, &SpaceMouse::rawChanged, &dlg, live);
    dlg.exec();
}

// --- Kostenrechnung ------------------------------------------------------------------------

void MainWindow::cmdCost()
{
    if (!m_slice.ok || m_slice.filamentGrams <= 0) {
        // Ohne Slicen keine Druckzeit: erst slicen, dann die Rechnung zeigen
        startSlice([this] { if (m_slice.ok) cmdCost(); });
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Kosten – %1").arg(QString::fromStdString(m_doc.name())));
    auto* top = new QHBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto box = [&](const QString& label, double v, double mx, int dec, const QString& suffix) {
        auto* b = new QDoubleSpinBox;
        b->setRange(0, mx);
        b->setDecimals(dec);
        b->setSuffix(suffix);
        b->setValue(v);
        form->addRow(label, b);
        return b;
    };
    auto* price = box("Filamentpreis", m_profile.filamentCostPerKg, 1000, 2, QString::fromUtf8(" €/kg"));
    auto* watts = box("Leistung des Druckers", m_profile.printerWatts, 3000, 0, " W");
    auto* power = box("Strompreis", m_profile.electricityPrice, 5, 3, QString::fromUtf8(" €/kWh"));
    auto* wear = box(QString::fromUtf8("Verschleiß"), m_profile.machineCostPerHour, 10, 2, QString::fromUtf8(" €/h"));
    auto* extra = box("Aufschlag", m_profile.costSurchargePercent, 500, 0, " %");
    extra->setToolTip(QString::fromUtf8("z. B. für Fehldrucke oder als Gewinn beim Verkauf"));
    auto* parts = new QSpinBox;
    parts->setRange(1, 10000);
    int onPlate = 1;
    if (const int idx = plateIndex(); idx >= 0 && idx < static_cast<int>(ensurePlates().plates.size()))
        onPlate = static_cast<int>(m_plates.plates[static_cast<size_t>(idx)].parts.size());
    else if (importJob())
        onPlate = static_cast<int>(ensureSplit() ? m_split.parts.size() : 1);
    parts->setValue(std::max(1, onPlate));
    parts->setSuffix(QString::fromUtf8(" Stück"));
    form->addRow("Teile in diesem Druck", parts);
    auto* hint = new QLabel(QString::fromUtf8("Leistung am besten mit einem Steckdosen-Messgerät ermitteln. "
                                              "Ender 3 V2 mit Heizbett: etwa 100–150 W."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: gray");
    form->addRow(hint);
    top->addLayout(form, 1);

    auto* right = new QVBoxLayout;
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(6);
    const QStringList names = {"Druckzeit", "Filament", "Strom", QString::fromUtf8("Verschleiß"), "Aufschlag", "Summe", "Je Teil"};
    std::vector<QLabel*> calc, amount;
    for (int r = 0; r < names.size(); ++r) {
        auto* n = new QLabel(names[r]);
        auto* c = new QLabel;
        c->setStyleSheet("color: #556");
        auto* a = new QLabel;
        a->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (r >= 5) {
            n->setStyleSheet(r == 6 ? "font-weight: bold; font-size: 15px;" : "font-weight: bold;");
            a->setStyleSheet(r == 6 ? "font-weight: bold; font-size: 15px; color: #1f5fa8;" : "font-weight: bold;");
        }
        const int row = r >= 5 ? r + 1 : r;
        grid->addWidget(n, row, 0);
        grid->addWidget(c, row, 1);
        grid->addWidget(a, row, 2);
        calc.push_back(c);
        amount.push_back(a);
    }
    auto* line = new QFrame;
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    grid->addWidget(line, 5, 0, 1, 3);
    right->addLayout(grid);
    // Anteile als Balken
    auto* bar = new QLabel;
    bar->setFixedHeight(16);
    right->addWidget(bar);
    auto* legend = new QLabel;
    legend->setStyleSheet("font-size: 11px; color: #556");
    right->addWidget(legend);
    right->addStretch();
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    auto* copy = bb->addButton("Kopieren", QDialogButtonBox::ActionRole);
    auto* keep = bb->addButton(QString::fromUtf8("Als Standard speichern"), QDialogButtonBox::ActionRole);
    keep->setToolTip(QString::fromUtf8("Preise und Leistung im Druckprofil speichern"));
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    right->addWidget(bb);
    top->addLayout(right, 1);

    auto profile = [&] {
        fw::PrinterProfile p = m_profile;
        p.filamentCostPerKg = price->value();
        p.printerWatts = watts->value();
        p.electricityPrice = power->value();
        p.machineCostPerHour = wear->value();
        p.costSurchargePercent = extra->value();
        return p;
    };
    auto n = [](double v, int d) { return QString::fromStdString(fw::formatNumber(v, d)); };
    auto eur = [&](double v) { return n(v, 2) + QString::fromUtf8(" €"); };
    auto refresh = [&] {
        const fw::PrinterProfile p = profile();
        const fw::PrintCost c = fw::printCost(m_slice, p, parts->value());
        const int minutes = static_cast<int>(c.hours * 60.0 + 0.5);
        amount[0]->setText(QString("%1 h %2 min").arg(minutes / 60).arg(minutes % 60));
        calc[0]->setText(QString::fromUtf8("%1 Schichten").arg(m_slice.layers.size()));
        calc[1]->setText(QString::fromUtf8("%1 g × %2 €/kg").arg(n(c.grams, 1), n(p.filamentCostPerKg, 2)));
        amount[1]->setText(eur(c.filament));
        calc[2]->setText(QString::fromUtf8("%1 kWh × %2 €/kWh").arg(n(c.kWh, 3), n(p.electricityPrice, 3)));
        amount[2]->setText(eur(c.energy));
        calc[3]->setText(QString::fromUtf8("%1 h × %2 €/h").arg(n(c.hours, 2), n(p.machineCostPerHour, 2)));
        amount[3]->setText(eur(c.machine));
        calc[4]->setText(QString::fromUtf8("%1 %").arg(n(p.costSurchargePercent, 0)));
        amount[4]->setText(eur(c.surcharge));
        calc[5]->setText(QString());
        amount[5]->setText(eur(c.total));
        calc[6]->setText(c.parts > 1 ? QString::fromUtf8("%1 Stück").arg(c.parts) : QString::fromUtf8("1 Stück"));
        amount[6]->setText(eur(c.perPart()));
        // Balken: Anteile Filament / Strom / Verschleiss / Aufschlag
        const double total = std::max(1e-9, c.total);
        const double shares[] = {c.filament / total, c.energy / total, c.machine / total, c.surcharge / total};
        static const char* colors[] = {"#4f9a63", "#e0a63a", "#6d86b0", "#b07ab0"};
        QPixmap pm(260, 16);
        pm.fill(Qt::transparent);
        QPainter painter(&pm);
        double x = 0;
        for (int k = 0; k < 4; ++k) {
            const double w = shares[k] * pm.width();
            painter.fillRect(QRectF(x, 0, w, 16), QColor(colors[k]));
            x += w;
        }
        painter.end();
        bar->setPixmap(pm);
        legend->setText(QString::fromUtf8("<span style='color:%1'>■</span> Filament %2 %  <span style='color:%3'>■</span> Strom %4 %  "
                                          "<span style='color:%5'>■</span> Verschleiß %6 %")
                            .arg(colors[0], n(shares[0] * 100, 0), colors[1], n(shares[1] * 100, 0), colors[2], n(shares[2] * 100, 0)));
    };
    refresh();
    for (QDoubleSpinBox* b : {price, watts, power, wear, extra}) QObject::connect(b, &QDoubleSpinBox::valueChanged, &dlg, refresh);
    QObject::connect(parts, &QSpinBox::valueChanged, &dlg, refresh);
    QObject::connect(copy, &QPushButton::clicked, &dlg, [&] {
        const fw::PrinterProfile p = profile();
        QApplication::clipboard()->setText(QString::fromStdString(m_doc.name()) + "\n" +
                                           QString::fromStdString(fw::costReport(fw::printCost(m_slice, p, parts->value()), p)));
        copy->setText("Kopiert");
    });
    QObject::connect(keep, &QPushButton::clicked, &dlg, [&] {
        const fw::PrinterProfile p = profile();
        m_profile.filamentCostPerKg = p.filamentCostPerKg;
        m_profile.printerWatts = p.printerWatts;
        m_profile.electricityPrice = p.electricityPrice;
        m_profile.machineCostPerHour = p.machineCostPerHour;
        m_profile.costSurchargePercent = p.costSurchargePercent;
        QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
        keep->setText("Gespeichert");
    });
    dlg.exec();
}

// --- Kalibrier-Assistent --------------------------------------------------------------------

void MainWindow::cmdCalibrate()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Kalibrier-Assistent – %1").arg(QString::fromStdString(m_profile.name)));
    auto* top = new QVBoxLayout(&dlg);
    auto* intro = new QLabel(QString::fromUtf8(
        "Testdruck erzeugen, drucken, ansehen bzw. messen und das Ergebnis übernehmen. "
        "Übernommene Werte landen im aktuellen Druckprofil."));
    intro->setWordWrap(true);
    top->addWidget(intro);
    auto* tabs = new QTabWidget;
    top->addWidget(tabs);
    auto* status = new QLabel;
    status->setWordWrap(true);
    status->setStyleSheet("color: #2e7d32");
    top->addWidget(status);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    top->addWidget(bb);

    auto hint = [](const QString& t) {
        auto* l = new QLabel(t);
        l->setWordWrap(true);
        l->setStyleSheet("color: #5a6270");
        return l;
    };
    auto spinI = [](int lo, int hi, int v, const QString& suffix) {
        auto* s = new QSpinBox;
        s->setRange(lo, hi);
        s->setValue(v);
        s->setSuffix(suffix);
        return s;
    };
    auto spinD = [](double lo, double hi, double v, double step, int dec, const QString& suffix) {
        auto* s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(dec);
        s->setSingleStep(step);
        s->setValue(v);
        s->setSuffix(suffix);
        return s;
    };
    auto saveProfile = [this] {
        QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
        m_profileLabel->setText(QString::fromStdString(m_profile.name));
        m_slice = fw::SliceResult{};
        if (m_printPreview) setPrintPreview(false);
    };
    auto writeFile = [&dlg](const QString& title, const QString& name, const std::string& text) {
        const QString path = QFileDialog::getSaveFileName(&dlg, title, name, "G-Code (*.gcode)");
        if (path.isEmpty()) return QString();
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            QMessageBox::warning(&dlg, title, "Die Datei konnte nicht geschrieben werden.");
            return QString();
        }
        f.write(QByteArray::fromStdString(text));
        return path;
    };
    // Testdruck slicen und speichern; Rueckgabe: Kurzinfo fuer die Statuszeile
    auto sliceAndSave = [&](const fw::CalibrationPrint& cp, const QString& fileName) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const fw::SliceResult r = fw::slice(cp.shape, cp.profile);
        QApplication::restoreOverrideCursor();
        if (!r.ok) {
            QMessageBox::warning(&dlg, QString::fromStdString(cp.name), QString::fromStdString(r.error));
            return;
        }
        const QString path = writeFile(QString::fromStdString(cp.name), fileName, r.gcode);
        if (path.isEmpty()) return;
        const int min = static_cast<int>(r.estimatedSeconds / 60.0 + 0.5);
        status->setText(QString::fromUtf8("%1 gespeichert: %2 · %3 Schichten · ca. %4 h %5 min · %6 g")
                            .arg(QString::fromStdString(cp.name), QFileInfo(path).fileName())
                            .arg(r.layers.size()).arg(min / 60).arg(min % 60).arg(r.filamentGrams, 0, 'f', 1));
    };
    // Testdruck slicen und in der Schichtvorschau zeigen (Dialog schliesst sich)
    auto preview = [&](const fw::CalibrationPrint& cp) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        fw::SliceResult r = fw::slice(cp.shape, cp.profile);
        QApplication::restoreOverrideCursor();
        if (!r.ok) {
            QMessageBox::warning(&dlg, QString::fromStdString(cp.name), QString::fromStdString(r.error));
            return;
        }
        dlg.accept();
        enterPrintEnvironment();
        if (m_printPreview) setPrintPreview(false);
        m_slice = std::move(r);
        setPrintPreview(true);
        const int min = static_cast<int>(m_slice.estimatedSeconds / 60.0 + 0.5);
        statusBar()->showMessage(QString::fromUtf8("Vorschau %1: %2 Schichten · ca. %3 h %4 min · %5 g – „G-Code speichern“ sichert diesen Testdruck, „Slicen“ kehrt zum Bauteil zurück")
                                     .arg(QString::fromStdString(cp.name)).arg(m_slice.layers.size()).arg(min / 60).arg(min % 60)
                                     .arg(m_slice.filamentGrams, 0, 'f', 1));
    };
    auto genRow = [](QPushButton* gen, QPushButton* prev) {
        auto* row = new QHBoxLayout;
        row->addWidget(gen, 1);
        row->addWidget(prev);
        return row;
    };
    auto sectionList = [](const fw::CalibrationPrint& cp) {
        QStringList rows;
        for (int i = static_cast<int>(cp.sections.size()) - 1; i >= 0; --i) {
            const auto& sct = cp.sections[static_cast<size_t>(i)];
            rows << QString::fromUtf8("%1 – %2 mm: <b>%3</b>").arg(sct.z0, 0, 'f', 1).arg(sct.z1, 0, 'f', 1).arg(QString::fromStdString(sct.label));
        }
        return rows.join("<br>");
    };

    // 1. Temperaturturm
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Ein Turm aus Blöcken mit Brücke und 45°-Überhang, vorne steht die Temperatur. "
                                         "Unten am heißesten, nach oben kühler. Nimm die Temperatur des schönsten Blocks: "
                                         "glatte Wände, saubere Brücke, kaum Fäden.")));
        auto* hot = spinI(170, 300, std::min(300, m_profile.nozzleTemp + 20), QString::fromUtf8(" °C"));
        auto* cold = spinI(160, 290, std::max(160, m_profile.nozzleTemp - 10), QString::fromUtf8(" °C"));
        auto* step = spinI(1, 20, 5, QString::fromUtf8(" °C"));
        f->addRow(QString::fromUtf8("Unten (heiß)"), hot);
        f->addRow(QString::fromUtf8("Oben (kühl)"), cold);
        f->addRow("Schritt", step);
        auto* table = new QLabel;
        table->setTextFormat(Qt::RichText);
        f->addRow(QString::fromUtf8("Blöcke"), table);
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für den Turm speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(fw::temperatureTower(m_profile, hot->value(), cold->value(), step->value())); });
        auto* best = new QComboBox;
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        auto* row = new QHBoxLayout;
        row->addWidget(best, 1);
        row->addWidget(apply);
        f->addRow(QString::fromUtf8("Bester Block"), row);
        auto refresh = [=] {
            const auto cp = fw::temperatureTower(m_profile, hot->value(), cold->value(), step->value());
            const int keep = best->currentData().toInt();
            best->clear();
            for (const auto& sct : cp.sections) best->addItem(QString::fromStdString(sct.label), static_cast<int>(sct.value));
            const int idx = best->findData(keep ? keep : m_profile.nozzleTemp);
            best->setCurrentIndex(idx >= 0 ? idx : 0);
            table->setText(QString::fromUtf8("%1 Blöcke, %2 mm hoch").arg(cp.sections.size()).arg(cp.sections.back().z1, 0, 'f', 0));
        };
        refresh();
        for (QSpinBox* sb : {hot, cold, step}) connect(sb, &QSpinBox::valueChanged, &dlg, refresh);
        connect(gen, &QPushButton::clicked, &dlg, [=] {
            const auto cp = fw::temperatureTower(m_profile, hot->value(), cold->value(), step->value());
            sliceAndSave(cp, QString("temperaturturm_%1-%2.gcode").arg(hot->value()).arg(cold->value()));
        });
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            const int t = best->currentData().toInt();
            m_profile.nozzleTemp = t;
            m_profile.nozzleTempFirstLayer = t + 5;
            saveProfile();
            status->setText(QString::fromUtf8("Übernommen: Düse %1 °C, erste Schicht %2 °C.").arg(t).arg(t + 5));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), "Temperatur");
    }

    // 2. Rueckzug
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Zwei Säulen, zwischen denen die Düse ständig hin und her fährt. Alle 5 mm wird der Rückzug länger "
                                         "(Kerben an der linken Säule zählen). Nimm den kürzesten Abschnitt ohne Fäden.")));
        auto* from = spinD(0, 10, 2, 0.5, 1, " mm");
        auto* to = spinD(0.5, 12, 7, 0.5, 1, " mm");
        auto* step = spinD(0.2, 3, 1, 0.1, 1, " mm");
        f->addRow("Unten", from);
        f->addRow("Oben", to);
        f->addRow("Schritt", step);
        auto* table = new QLabel;
        table->setTextFormat(Qt::RichText);
        f->addRow("Abschnitte", table);
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für den Rückzugstest speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(fw::retractionTest(m_profile, from->value(), to->value(), step->value())); });
        auto* best = new QComboBox;
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        auto* row = new QHBoxLayout;
        row->addWidget(best, 1);
        row->addWidget(apply);
        f->addRow(QString::fromUtf8("Bester Abschnitt"), row);
        auto refresh = [=] {
            const auto cp = fw::retractionTest(m_profile, from->value(), to->value(), step->value());
            best->clear();
            for (const auto& sct : cp.sections) best->addItem(QString::fromStdString(sct.label), sct.value);
            table->setText(sectionList(cp));
        };
        refresh();
        for (QDoubleSpinBox* sb : {from, to, step}) connect(sb, &QDoubleSpinBox::valueChanged, &dlg, refresh);
        connect(gen, &QPushButton::clicked, &dlg, [=] {
            const auto cp = fw::retractionTest(m_profile, from->value(), to->value(), step->value());
            sliceAndSave(cp, "rueckzugstest.gcode");
        });
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            m_profile.retractLength = best->currentData().toDouble();
            saveProfile();
            status->setText(QString::fromUtf8("Übernommen: Rückzug %1 mm.").arg(m_profile.retractLength, 0, 'f', 1));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), QString::fromUtf8("Rückzug"));
    }
    // 2b. Linear / Pressure Advance
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Hohler Turm mit scharfen Ecken, schnell gedruckt. Alle 5 mm steigt der Wert (Kerben links zählen). "
                                         "Zu wenig: Ecken beulen aus, Linienenden dick. Zu viel: Ecken abgerundet, Lücken nach Ecken. "
                                         "Nimm den Abschnitt mit den saubersten Ecken. Marlin braucht eine Firmware mit Linear Advance.")));
        auto* mode = new QComboBox;
        mode->addItems({"Marlin (M900 K)", "Klipper (SET_PRESSURE_ADVANCE)"});
        mode->setCurrentIndex(m_profile.pressureAdvanceMode == 2 ? 1 : 0);
        auto* from = spinD(0, 2, 0, 0.01, 3, "");
        auto* to = spinD(0, 2, 1.0, 0.01, 3, "");
        auto* step = spinD(0.005, 0.5, 0.1, 0.005, 3, "");
        f->addRow("Firmware", mode);
        f->addRow("Unten", from);
        f->addRow("Oben", to);
        f->addRow("Schritt", step);
        auto* table = new QLabel;
        table->setTextFormat(Qt::RichText);
        f->addRow("Abschnitte", table);
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für den Turm speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        auto make = [=] { return fw::pressureAdvanceTower(m_profile, mode->currentIndex() + 1, from->value(), to->value(), step->value()); };
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(make()); });
        auto* best = new QComboBox;
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        auto* row = new QHBoxLayout;
        row->addWidget(best, 1);
        row->addWidget(apply);
        f->addRow(QString::fromUtf8("Bester Abschnitt"), row);
        auto refresh = [=] {
            const auto cp = make();
            best->clear();
            for (const auto& sct : cp.sections) best->addItem(QString::fromStdString(sct.label), sct.value);
            table->setText(sectionList(cp));
        };
        refresh();
        for (QDoubleSpinBox* sb : {from, to, step}) connect(sb, &QDoubleSpinBox::valueChanged, &dlg, refresh);
        connect(mode, &QComboBox::currentIndexChanged, &dlg, [=](int i) {
            // typische Bereiche: Marlin Bowden K 0..1, Klipper Bowden 0..1 (Direkt: kleiner)
            refresh();
            (void)i;
        });
        connect(gen, &QPushButton::clicked, &dlg, [=] { sliceAndSave(make(), "linear-advance-turm.gcode"); });
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            m_profile.pressureAdvanceMode = mode->currentIndex() + 1;
            m_profile.pressureAdvance = best->currentData().toDouble();
            saveProfile();
            status->setText(QString::fromUtf8("Übernommen: %1 %2.").arg(mode->currentIndex() == 1 ? "Pressure Advance" : "Linear Advance K")
                                .arg(m_profile.pressureAdvance, 0, 'f', 3));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), "Linear Advance");
    }

    // 3. Fluss
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        const double expected = fw::flowCubeWall(m_profile);
        f->addRow(hint(QString::fromUtf8("Ein hohler 20-mm-Würfel ohne Deckel mit genau zwei Wandlinien. Die Wand mit dem Messschieber "
                                         "an mehreren Stellen messen und den Mittelwert eintragen. Soll: %1 mm.")
                           .arg(QString::fromStdString(fw::formatNumber(expected, 2)))));
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für den Flusstest speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(fw::flowCube(m_profile)); });
        auto* measured = spinD(0.2, 3, expected, 0.01, 2, " mm");
        f->addRow("Gemessene Wand", measured);
        auto* result = new QLabel;
        f->addRow("Neuer Fluss", result);
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        f->addRow(apply);
        auto refresh = [=] {
            const double nf = fw::flowFromMeasurement(m_profile.flowPercent, expected, measured->value());
            result->setText(QString::fromUtf8("<b>%1 %</b> (bisher %2 %)").arg(nf, 0, 'f', 1).arg(m_profile.flowPercent, 0, 'f', 1));
        };
        refresh();
        connect(measured, &QDoubleSpinBox::valueChanged, &dlg, refresh);
        connect(gen, &QPushButton::clicked, &dlg, [=] { sliceAndSave(fw::flowCube(m_profile), "flusstest.gcode"); });
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            m_profile.flowPercent = std::round(fw::flowFromMeasurement(m_profile.flowPercent, expected, measured->value()) * 10) / 10;
            saveProfile();
            refresh();
            measured->setValue(expected);
            status->setText(QString::fromUtf8("Übernommen: Fluss %1 %.").arg(m_profile.flowPercent, 0, 'f', 1));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), "Fluss");
    }

    // 4. Massstab
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Ein beliebiges gedrucktes Teil nachmessen und die echten Maße eintragen – FormWerk rechnet daraus den "
                                         "Maßstab je Achse. Am genauesten mit dem Maßstab-Kreuz (80 × 80 mm, Turm 20 mm hoch): die Arme an den "
                                         "Enden messen, nicht am verbreiterten Fuß.")));
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für das Maßstab-Kreuz speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        auto* fromPart = new QPushButton(QString::fromUtf8("Soll-Maße vom aktuellen Bauteil übernehmen"));
        f->addRow(fromPart);
        auto* grid = new QGridLayout;
        grid->addWidget(new QLabel("<b>Achse</b>"), 0, 0);
        grid->addWidget(new QLabel("<b>Soll</b>"), 0, 1);
        grid->addWidget(new QLabel("<b>Gemessen</b>"), 0, 2);
        grid->addWidget(new QLabel(QString::fromUtf8("<b>Neuer Maßstab</b>")), 0, 3);
        QDoubleSpinBox* soll[3];
        QDoubleSpinBox* ist[3];
        QLabel* res[3];
        const double defaults[3] = {80, 80, 20};
        const char* axes[3] = {"X", "Y", "Z"};
        for (int a = 0; a < 3; ++a) {
            grid->addWidget(new QLabel(axes[a]), a + 1, 0);
            soll[a] = spinD(0, 1000, defaults[a], 0.1, 2, " mm");
            ist[a] = spinD(0, 1000, defaults[a], 0.05, 2, " mm");
            res[a] = new QLabel;
            grid->addWidget(soll[a], a + 1, 1);
            grid->addWidget(ist[a], a + 1, 2);
            grid->addWidget(res[a], a + 1, 3);
        }
        f->addRow(grid);
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        f->addRow(apply);
        auto current = [this](int a) { return a == 0 ? m_profile.scaleX : a == 1 ? m_profile.scaleY : m_profile.scaleZ; };
        auto refresh = [=] {
            for (int a = 0; a < 3; ++a) {
                const double nv = fw::scaleFromMeasurement(current(a), soll[a]->value(), ist[a]->value());
                res[a]->setText(QString::fromUtf8("<b>%1 %</b> (bisher %2 %)").arg(nv, 0, 'f', 2).arg(current(a), 0, 'f', 2));
            }
        };
        refresh();
        for (int a = 0; a < 3; ++a) {
            connect(soll[a], &QDoubleSpinBox::valueChanged, &dlg, refresh);
            connect(ist[a], &QDoubleSpinBox::valueChanged, &dlg, refresh);
        }
        connect(gen, &QPushButton::clicked, &dlg, [=] { sliceAndSave(fw::scaleCross(m_profile), "massstab-kreuz.gcode"); });
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(fw::scaleCross(m_profile)); });
        connect(fromPart, &QPushButton::clicked, &dlg, [=] {
            const TopoDS_Shape body = placedPrintBody();
            if (body.IsNull()) {
                status->setText(QString::fromUtf8("Es ist noch kein Bauteil vorhanden."));
                return;
            }
            Bnd_Box bx;
            BRepBndLib::AddOptimal(body, bx, Standard_False, Standard_False);
            double x0, y0, z0, x1, y1, z1;
            bx.Get(x0, y0, z0, x1, y1, z1);
            const double size[3] = {x1 - x0, y1 - y0, z1 - z0};
            for (int a = 0; a < 3; ++a) {
                soll[a]->setValue(size[a]);
                ist[a]->setValue(size[a]);
            }
            status->setText(QString::fromUtf8("Soll-Maße aus der Drucklage des Bauteils übernommen. Jetzt die gemessenen Maße eintragen."));
        });
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            double nv[3];
            for (int a = 0; a < 3; ++a) nv[a] = std::round(fw::scaleFromMeasurement(current(a), soll[a]->value(), ist[a]->value()) * 100) / 100;
            m_profile.scaleX = nv[0];
            m_profile.scaleY = nv[1];
            m_profile.scaleZ = nv[2];
            saveProfile();
            for (int a = 0; a < 3; ++a) ist[a]->setValue(soll[a]->value());
            refresh();
            status->setText(QString::fromUtf8("Übernommen: Maßstab X %1 %, Y %2 %, Z %3 %. Gilt ab dem nächsten Slicen für alle Teile.")
                                .arg(nv[0], 0, 'f', 2).arg(nv[1], 0, 'f', 2).arg(nv[2], 0, 'f', 2));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), QString::fromUtf8("Maßstab"));
    }

    // 5. Passung
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Eine Platte mit sechs Bohrungen Ø10 (Ziffer 0–5 = +0,0 … +0,5 mm) und ein Bolzen Ø10. "
                                         "Den Bolzen in jede Bohrung stecken und eintragen, wo er fest sitzt, wo er sich gut drehen "
                                         "lässt und wo er deutlich Spiel hat. Das gilt dann für Passung und Bohrung › Passung.")));
        auto* gen = new QPushButton(QString::fromUtf8("G-Code für den Passungstest speichern …"));
        auto* prev = new QPushButton("Vorschau");
        f->addRow(genRow(gen, prev));
        connect(prev, &QPushButton::clicked, &dlg, [=] { preview(fw::fitTest(m_profile)); });
        connect(gen, &QPushButton::clicked, &dlg, [=] { sliceAndSave(fw::fitTest(m_profile), "passungstest.gcode"); });
        auto holeBox = [](double current) {
            auto* b = new QComboBox;
            for (int i = 0; i < 6; ++i)
                b->addItem(QString::fromUtf8("Bohrung %1  (+%2 mm)").arg(i).arg(QLocale(QLocale::German).toString(fw::fitTestClearance(i), 'f', 1)));
            b->setCurrentIndex(std::clamp(static_cast<int>(std::lround(current * 10)), 0, 5));
            return b;
        };
        auto* press = holeBox(fw::fitDefaults().press);
        auto* slide = holeBox(fw::fitDefaults().slide);
        auto* loose = holeBox(fw::fitDefaults().loose);
        f->addRow(QString::fromUtf8("Sitzt fest (Presspassung)"), press);
        f->addRow(QString::fromUtf8("Dreht/gleitet leicht"), slide);
        f->addRow(QString::fromUtf8("Deutlich Spiel (lose)"), loose);
        auto* apply = new QPushButton(QString::fromUtf8("Übernehmen"));
        f->addRow(apply);
        connect(apply, &QPushButton::clicked, &dlg, [=] {
            auto& d = fw::fitDefaults();
            d.press = fw::fitTestClearance(press->currentIndex());
            d.slide = std::max(d.press, fw::fitTestClearance(slide->currentIndex()));
            d.loose = std::max(d.slide, fw::fitTestClearance(loose->currentIndex()));
            QSettings st;
            st.setValue("passung/fest", d.press);
            st.setValue("passung/gleit", d.slide);
            st.setValue("passung/lose", d.loose);
            auto mm = [](double v) { return QLocale(QLocale::German).toString(v, 'f', 1); };
            status->setText(QString::fromUtf8("Übernommen: fest +%1, gleitend +%2, lose +%3 mm (gilt für neue Passungen).")
                                .arg(mm(d.press), mm(d.slide), mm(d.loose)));
        });
        tabs->addTab(w, makeIcon(Icon::Clearance), "Passung");
    }

    // 6. E-Schritte
    {
        auto* w = new QWidget;
        auto* f = new QFormLayout(w);
        f->addRow(hint(QString::fromUtf8("Prüft, ob der Extruder wirklich so viel Filament fördert wie verlangt. "
                                         "Bowden-Schlauch dranlassen, Filament 120 mm über dem Extrudereingang markieren, "
                                         "Test-G-Code drucken (fördert 100 mm), dann den Abstand zur Markierung messen. "
                                         "Ender 3 V2 ab Werk: 93 Schritte/mm (am Display unter Bewegung › Schritte/mm).")));
        auto* gen = new QPushButton(QString::fromUtf8("Test-G-Code speichern …"));
        f->addRow(gen);
        auto* current = spinD(10, 2000, 93, 0.1, 2, " Schritte/mm");
        auto* rest = spinD(0, 120, 20, 0.5, 1, " mm");
        f->addRow("Aktuell im Drucker", current);
        f->addRow(QString::fromUtf8("Rest bis zur Markierung"), rest);
        auto* result = new QLabel;
        f->addRow("Neue E-Schritte", result);
        auto* save = new QPushButton(QString::fromUtf8("G-Code zum Speichern der E-Schritte …"));
        f->addRow(save);
        auto value = [=] { return fw::eStepsFromMeasurement(current->value(), 100, 120 - rest->value()); };
        auto refresh = [=] {
            result->setText(QString::fromUtf8("<b>%1</b> (gefördert %2 mm statt 100 mm)").arg(value(), 0, 'f', 2).arg(120 - rest->value(), 0, 'f', 1));
        };
        refresh();
        connect(current, &QDoubleSpinBox::valueChanged, &dlg, refresh);
        connect(rest, &QDoubleSpinBox::valueChanged, &dlg, refresh);
        connect(gen, &QPushButton::clicked, &dlg, [=] {
            const QString p = writeFile("E-Schritte-Test", "e-schritte-test.gcode", fw::eStepsTestGcode(m_profile.nozzleTemp, 100));
            if (!p.isEmpty()) status->setText(QString::fromUtf8("Test-G-Code gespeichert: %1").arg(QFileInfo(p).fileName()));
        });
        connect(save, &QPushButton::clicked, &dlg, [=] {
            const QString p = writeFile("E-Schritte speichern", "e-schritte-setzen.gcode", fw::eStepsSaveGcode(value()));
            if (!p.isEmpty())
                status->setText(QString::fromUtf8("Gespeichert: %1 – einmal „drucken“, dann sind die E-Schritte im Drucker gespeichert (M500).")
                                    .arg(QFileInfo(p).fileName()));
        });
        tabs->addTab(w, makeIcon(Icon::Calibrate), "E-Schritte");
    }
    dlg.resize(660, 540);
    dlg.exec();
}

// --- Druckgerecht pruefen -------------------------------------------------------------------

void MainWindow::cmdPrintCheck()
{
    if (m_editFeature || m_pickingPlane || m_placeMode || m_measureMode || m_checkMode) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, QString::fromUtf8("Druckgerecht prüfen"), QString::fromUtf8("Das Bauteil hat noch keinen Körper."));
        return;
    }
    if (m_printPreview) setPrintPreview(false);
    m_checkMode = true;
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_browser->setEnabled(false);
    m_panel->begin(makeIcon(Icon::PrintCheck), QString::fromUtf8("Druckgerecht prüfen"));
    QSettings st;
    auto spin = [&](QFormLayout* f, const QString& name, const QString& key, double def, double lo, double hi, double step,
                    int dec, const QString& suffix) {
        auto* sb = new QDoubleSpinBox;
        sb->setRange(lo, hi);
        sb->setDecimals(dec);
        sb->setSingleStep(step);
        sb->setSuffix(suffix);
        sb->setValue(st.value("druckpruefung/" + key, def).toDouble());
        f->addRow(name, sb);
        connect(sb, &QDoubleSpinBox::valueChanged, this, [this, key](double v) {
            QSettings().setValue("druckpruefung/" + key, v);
            runPrintCheck();
        });
        return sb;
    };
    auto* opts = m_panel->addSection("Grenzwerte");
    m_checkAngle = spin(opts, QString::fromUtf8("Überhang ab"), "winkel", m_profile.supportAngle > 0 ? m_profile.supportAngle : 45, 10, 89, 5, 0,
                        QString::fromUtf8("°"));
    m_checkWall = spin(opts, QString::fromUtf8("Wand mindestens"), "wand", 2 * m_profile.lineWidth, 0.2, 5, 0.1, 2, " mm");
    m_checkHole = spin(opts, QString::fromUtf8("Loch mindestens"), "loch", 2.0, 0.5, 10, 0.5, 1, QString::fromUtf8(" mm Ø"));
    auto* sec = m_panel->addSection("Ergebnis");
    m_checkResult = new QLabel;
    m_checkResult->setTextFormat(Qt::RichText);
    m_checkResult->setWordWrap(true);
    m_checkResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sec->addRow(m_checkResult);
    m_panel->setMessage(QString::fromUtf8("Geprüft wird in der Lage, die unter 3D-Druck › Ausrichten eingestellt ist. Esc oder OK beendet."), false);
    m_panel->finish();
    m_panelDock->show();
    m_panelDock->raise();
    m_panelCancel->setEnabled(true);
    m_panelOk->setEnabled(true);
    runPrintCheck();
}

void MainWindow::runPrintCheck()
{
    if (!m_checkMode) return;
    const auto& ctx = m_view->context();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    fw::PrintCheckOptions opt;
    opt.overhangAngle = m_checkAngle->value();
    opt.minWall = m_checkWall->value();
    opt.warnWall = opt.minWall * 1.5;
    opt.minHole = m_checkHole->value();
    const TopoDS_Shape& body = m_doc.body();
    const fw::PrintPlacement pl = m_doc.placement(-1);
    // erst das alte Bild entfernen: es zeigt auf m_check
    if (!m_checkAis.IsNull()) ctx->Remove(m_checkAis, false);
    m_checkAis.Nullify();
    m_check = fw::checkPrintability(body, opt, fw::placementRotation(pl, body));
    QApplication::restoreOverrideCursor();

    if (!m_bodyAis.IsNull()) ctx->Erase(m_bodyAis, false);
    m_checkAis = CheckPreview::build(m_check, body);
    ctx->Display(m_checkAis, AIS_Shaded, -1, false);
    ctx->UpdateCurrentViewer();

    auto n = [](double v, int d) { return QString::fromStdString(fw::formatNumber(v, d)); };
    auto swatch = [](fw::CheckClass c) {
        const Quantity_Color q = CheckPreview::colorOf(c);
        double r, g, b;
        q.Values(r, g, b, Quantity_TOC_sRGB);
        return QString("<span style='background:%1'>&nbsp;&nbsp;&nbsp;&nbsp;</span>")
            .arg(QColor::fromRgbF(static_cast<float>(r), static_cast<float>(g), static_cast<float>(b)).name());
    };
    QString html = "<table cellspacing=4>";
    auto row = [&](fw::CheckClass c, const QString& name, const QString& value, bool bad) {
        html += QString("<tr><td>%1</td><td>%2</td><td><b style='color:%3'>%4</b></td></tr>")
                    .arg(swatch(c), name, bad ? "#c0392b" : "#2e7d32", value);
    };
    row(fw::CheckClass::Overhang, QString::fromUtf8("Überhänge"),
        m_check.overhangArea < 1 ? QString::fromUtf8("keine") : QString::fromUtf8("%1 mm² – Stützen nötig").arg(n(m_check.overhangArea, 0)),
        m_check.overhangArea >= 1);
    row(fw::CheckClass::Thin, QString::fromUtf8("Zu dünn"),
        m_check.thinArea < 0.5 ? QString::fromUtf8("nichts")
                               : QString::fromUtf8("%1 mm², dünnste Stelle %2 mm").arg(n(m_check.thinArea, 0), n(m_check.minThickness, 2)),
        m_check.thinArea >= 0.5);
    row(fw::CheckClass::Warn, QString::fromUtf8("Knapp"),
        m_check.warnArea < 0.5 ? QString::fromUtf8("nichts") : QString::fromUtf8("%1 mm² (nur 2–3 Linien)").arg(n(m_check.warnArea, 0)), false);
    QString holes = QString::fromUtf8("keine");
    if (!m_check.smallHoles.empty()) {
        QStringList ds;
        for (const auto& h : m_check.smallHoles) ds << QString::fromUtf8("Ø %1%2").arg(n(h.diameter, 2), h.horizontal ? QString::fromUtf8(" waagerecht") : QString());
        holes = QString::fromUtf8("%1: %2").arg(m_check.smallHoles.size()).arg(ds.join(", "));
    }
    row(fw::CheckClass::SmallHole, QString::fromUtf8("Kleine Löcher"), holes, !m_check.smallHoles.empty());
    row(fw::CheckClass::Bed, QString::fromUtf8("Auflage"),
        m_check.bedArea <= 1 ? QString::fromUtf8("keine ebene Fläche auf dem Bett") : QString::fromUtf8("%1 mm²").arg(n(m_check.bedArea, 0)),
        m_check.bedArea <= 1);
    html += "</table>";
    QStringList tips;
    if (m_check.overhangArea >= 1)
        tips << QString::fromUtf8("Überhänge: Stützen einschalten, das Teil unter 3D-Druck › Ausrichten anders hinlegen oder Kanten unten mit einer Fase (45°) statt einer Rundung versehen.");
    if (m_check.thinArea >= 0.5)
        tips << QString::fromUtf8("Rote Stellen sind dünner als zwei Düsenbreiten und werden lückenhaft oder gar nicht gedruckt.");
    if (!m_check.smallHoles.empty())
        tips << QString::fromUtf8("Kleine Löcher werden meist zu eng: größer modellieren und nachbohren.");
    if (m_check.bedArea <= 1)
        tips << QString::fromUtf8("Ohne ebene Auflage hält das Teil schlecht: eine Fläche aufs Bett legen oder Brim verwenden.");
    else if (m_check.height > 0 && m_check.bedArea < 0.05 * m_check.height * m_check.height)
        tips << QString::fromUtf8("Kleine Auflage für ein hohes Teil: Brim verwenden, damit es nicht umkippt.");
    if (tips.isEmpty())
        html += QString::fromUtf8("<p style='color:#2e7d32'><b>Das Teil ist gut druckbar.</b></p>");
    else
        html += "<ul style='margin-left:-20px'><li>" + tips.join("</li><li>") + "</li></ul>";
    m_checkResult->setText(html);
    m_checkResult->setMinimumHeight(m_checkResult->heightForWidth(std::max(240, m_checkResult->width())) + 12);
    m_panel->finish();
    statusBar()->showMessage(QString::fromUtf8("Druckprüfung: %1 Dreiecke ausgewertet").arg(m_check.cls.size()), 5000);
}

void MainWindow::endPrintCheck()
{
    if (!m_checkMode) return;
    m_checkMode = false;
    const auto& ctx = m_view->context();
    if (!m_checkAis.IsNull()) ctx->Remove(m_checkAis, false);
    m_checkAis.Nullify();
    m_check = fw::PrintCheckResult();
    m_checkResult = nullptr;
    m_checkAngle = m_checkWall = m_checkHole = nullptr;
    m_panelDock->hide();
    m_panelCancel->setEnabled(false);
    m_panelOk->setEnabled(false);
    for (QAction* a : m_modelActions) a->setEnabled(true);
    m_browser->setEnabled(true);
    displayModel();
    ctx->UpdateCurrentViewer();
}

// --- Messen ---------------------------------------------------------------------------------

void MainWindow::cmdMeasureTool()
{
    if (m_editFeature || m_pickingPlane || m_placeMode || m_measureMode || m_checkMode) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Messen", QString::fromUtf8("Das Bauteil hat noch keinen Körper."));
        return;
    }
    if (m_printPreview) setPrintPreview(false);
    m_measureMode = true;
    m_measurePicks.clear();
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_browser->setEnabled(false);
    m_panel->begin(makeIcon(Icon::Measure), "Messen");
    auto* sec = m_panel->addSection("Ergebnis");
    m_measureResult = new QLabel;
    m_measureResult->setTextFormat(Qt::RichText);
    m_measureResult->setTextInteractionFlags(Qt::TextSelectableByMouse);
    sec->addRow(m_measureResult);
    auto* clear = new QPushButton("Neu beginnen");
    sec->addRow(clear);
    connect(clear, &QPushButton::clicked, m_panel, [this] { m_measurePicks.clear(); updateMeasure(); });
    m_panel->setMessage(QString::fromUtf8("Fläche, Kante oder Eckpunkt anklicken. Mit einer zweiten Auswahl erscheinen Abstand und Winkel, "
                                          "ein dritter Klick beginnt neu. Esc beendet."), false);
    m_panel->finish();
    m_panelDock->show();
    m_panelDock->raise();
    m_panelCancel->setEnabled(true);
    m_panelOk->setEnabled(true);

    const auto& ctx = m_view->context();
    if (!ctx.IsNull() && !m_bodyAis.IsNull()) {
        ctx->Deactivate(m_bodyAis);
        ctx->Activate(m_bodyAis, AIS_Shape::SelectionMode(TopAbs_VERTEX));
        ctx->Activate(m_bodyAis, AIS_Shape::SelectionMode(TopAbs_EDGE));
        ctx->Activate(m_bodyAis, AIS_Shape::SelectionMode(TopAbs_FACE));
    }
    m_view->setDragHandler({
        [this](const Handle(AIS_InteractiveObject)& o) {
            const auto& c = m_view->context();
            if (m_bodyAis.IsNull() || o != m_bodyAis || !c->HasDetectedShape()) return false;
            if (m_measurePicks.size() >= 2) m_measurePicks.clear();
            m_measurePicks.push_back(c->DetectedShape());
            updateMeasure();
            return true;
        },
        [](const QPointF&, const QPointF&) {},
        [] {},
    });
    updateMeasure();
}

void MainWindow::updateMeasure()
{
    const auto& ctx = m_view->context();
    if (!ctx.IsNull()) {
        if (!m_measureSelAis.IsNull()) ctx->Remove(m_measureSelAis, false);
        if (!m_measureLineAis.IsNull()) ctx->Remove(m_measureLineAis, false);
    }
    m_measureSelAis.Nullify();
    m_measureLineAis.Nullify();
    QString html;
    auto table = [](const fw::MeasureLines& lines) {
        QString t = "<table cellspacing=3>";
        for (const auto& [k, v] : lines)
            t += QString("<tr><td style='color:#5a6270'>%1</td><td><b>%2</b></td></tr>").arg(QString::fromStdString(k), QString::fromStdString(v));
        return t + "</table>";
    };
    if (m_measurePicks.empty()) {
        html = QString::fromUtf8("<i>Noch nichts gewählt.</i>");
    } else {
        if (m_measurePicks.size() == 1) {
            html += QString("<p style='margin:4px 0'><b>%1</b></p>").arg(QString::fromStdString(fw::shapeLabel(m_measurePicks[0])));
            html += table(fw::measureOne(m_measurePicks[0]));
        } else {
            // Zwei Auswahlen: je eine Zeile mit dem wichtigsten Wert, darunter Abstand und Winkel
            for (size_t i = 0; i < m_measurePicks.size(); ++i) {
                const auto one = fw::measureOne(m_measurePicks[i]);
                html += QString("<p style='margin:2px 0'>%1. %2 · %3</p>").arg(i + 1)
                            .arg(QString::fromStdString(fw::shapeLabel(m_measurePicks[i])),
                                 one.empty() ? QString() : QString::fromStdString(one.front().second));
            }
        }
        if (m_measurePicks.size() == 2) {
            gp_Pnt p1, p2;
            const auto two = fw::measureTwo(m_measurePicks[0], m_measurePicks[1], &p1, &p2);
            html += QString::fromUtf8("<p style='margin:6px 0 2px 0'><b>Zwischen 1 und 2</b></p>") + table(two);
            if (!ctx.IsNull() && p1.Distance(p2) > 1e-6) {
                m_measureLineAis = new AIS_Shape(BRepBuilderAPI_MakeEdge(p1, p2).Edge());
                m_measureLineAis->SetColor(Quantity_Color(0.95, 0.55, 0.05, Quantity_TOC_sRGB));
                m_measureLineAis->SetWidth(3.0);
                m_measureLineAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
                ctx->Display(m_measureLineAis, AIS_WireFrame, -1, false);
            }
        }
        if (!ctx.IsNull()) {
            TopoDS_Compound comp;
            BRep_Builder b;
            b.MakeCompound(comp);
            for (const auto& s : m_measurePicks) b.Add(comp, s);
            m_measureSelAis = new AIS_Shape(comp);
            m_measureSelAis->SetColor(Quantity_Color(0.10, 0.45, 0.95, Quantity_TOC_sRGB));
            m_measureSelAis->SetWidth(4.0);
            m_measureSelAis->SetTransparency(0.45);
            m_measureSelAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
            ctx->Display(m_measureSelAis, AIS_Shaded, -1, false);
        }
    }
    if (m_measureResult) {
        m_measureResult->setText(html);
        // Platz fuer das Ergebnis: Eigenschaftsfenster an den Inhalt anpassen
        m_measureResult->setMinimumHeight(m_measureResult->sizeHint().height() + 24);
        m_panel->finish();
        QTimer::singleShot(0, this, [this] {
            if (m_measureMode) resizeDocks({m_panelDock}, {m_panel->sizeHint().height() + 30}, Qt::Vertical);
        });
    }
    if (!ctx.IsNull()) ctx->UpdateCurrentViewer();
}

void MainWindow::endMeasure()
{
    if (!m_measureMode) return;
    m_measureMode = false;
    m_measurePicks.clear();
    updateMeasure();
    m_measureResult = nullptr;
    m_view->clearDragHandler();
    m_panelDock->hide();
    m_panelCancel->setEnabled(false);
    m_panelOk->setEnabled(false);
    for (QAction* a : m_modelActions) a->setEnabled(true);
    m_browser->setEnabled(true);
    displayModel();
    m_view->context()->UpdateCurrentViewer();
}

void MainWindow::buildRibbon()
{
    auto act = [this](const QString& text, Icon icon, const QKeySequence& key, auto slot) {
        auto* a = new QAction(makeIcon(icon), text, this);
        const QString plain = QString(text).replace("-\n", "").replace("\n", " ");
        if (!key.isEmpty()) {
            a->setShortcut(key);
            a->setToolTip(QString("%1 (%2)").arg(plain, key.toString(QKeySequence::NativeText)));
        } else {
            a->setToolTip(plain);
        }
        connect(a, &QAction::triggered, this, slot);
        addAction(a);
        return a;
    };

    // --- 3D-Modell
    auto* aSketch = act("2D-Skizze\nerstellen", Icon::Sketch, QKeySequence("S"), [this] { cmdNewSketch(); });
    auto* aExtrude = act("Extrusion", Icon::Extrude, QKeySequence("E"), [this] { cmdExtrude(); });
    auto* aRevolve = act("Drehung", Icon::Revolve, QKeySequence("R"), [this] { cmdRevolve(); });
    auto* aHole = act("Bohrung", Icon::Hole, QKeySequence("H"), [this] { cmdHole(); });
    auto* aFillet = act("Rundung", Icon::Fillet, QKeySequence("F"), [this] { cmdEdgeFeature(true); });
    auto* aChamfer = act("Fase", Icon::Chamfer, QKeySequence("Ctrl+Shift+K"), [this] { cmdEdgeFeature(false); });
    auto* aShell = act("Wandung", Icon::Shell, {}, [this] { cmdShell(); });
    aShell->setToolTip(QString::fromUtf8("Wandung: Körper aushöhlen, gewählte Flächen bleiben offen"));
    auto* aThread = act("Gewinde", Icon::Thread, {}, [this] { cmdThread(); });
    aThread->setToolTip(QString::fromUtf8("Gewinde: echtes, druckbares Gewinde auf Bolzen oder in Bohrung (metrisch, G, Trapez, Rund)"));
    auto* aFitAct = act("Passung", Icon::Clearance, {}, [this] { cmdFit(); });
    aFitAct->setToolTip(QString::fromUtf8("Passung: Spiel an Bohrungen und Bolzen zugeben – fest, gleitend oder lose, abgestimmt auf deinen Drucker"));
    auto* aSweep = act("Sweeping", Icon::Sweep, {}, [this] { cmdSweep(); });
    aSweep->setToolTip(QString::fromUtf8("Sweeping: Profil entlang eines Pfades (Kurve in einer zweiten Skizze) führen"));
    auto* aLoft = act("Erhebung", Icon::Loft, {}, [this] { cmdLoft(); });
    aLoft->setToolTip(QString::fromUtf8("Erhebung: Übergang durch die Profile mehrerer Skizzen, z. B. Quadrat unten, Kreis oben"));
    auto* aRib = act("Rippe", Icon::Rib, {}, [this] { cmdRib(); });
    aRib->setToolTip(QString::fromUtf8("Rippe: offene Skizzenlinie mit Dicke bis zum Körper verlängern (Versteifung)"));
    auto* aDraft = act(QString::fromUtf8("Flächen-\nverjüngung"), Icon::Draft, {}, [this] { cmdDraft(); });
    aDraft->setToolTip(QString::fromUtf8("Flächenverjüngung (Formschräge): Seitenflächen um einen Winkel gegen die Zugrichtung neigen"));
    auto* aEmboss = act(QString::fromUtf8("Prägen"), Icon::Emboss, {}, [this] { cmdEmboss(); });
    aEmboss->setToolTip(QString::fromUtf8("Prägen: Skizzentext oder Kontur erhaben aufsetzen oder vertieft gravieren"));
    auto* aRectPat = act("Rechteckig", Icon::RectPattern, QKeySequence("Ctrl+Shift+R"), [this] { cmdPattern(false); });
    auto* aCircPat = act("Rund", Icon::CircPattern, QKeySequence("Ctrl+Shift+O"), [this] { cmdPattern(true); });
    auto* aMirror = act("Spiegeln", Icon::Mirror, QKeySequence("Ctrl+Shift+M"), [this] { cmdMirror(); });
    aRectPat->setToolTip("Rechteckige Anordnung (Ctrl+Shift+R)");
    aCircPat->setToolTip("Runde Anordnung (Ctrl+Shift+O)");
    m_actHole = aHole; m_actFillet = aFillet; m_actChamfer = aChamfer;
    // Arbeitselemente: Pfeil am Knopf waehlt die Art
    auto* aWorkPlane = act("Ebene", Icon::WorkPlane, {}, [this] { cmdWorkPlane(0); });
    aWorkPlane->setToolTip(QString::fromUtf8("Arbeitsebene: Versatz, Winkel oder Mittelebene – für Skizzen und Spiegeln"));
    {
        auto* menu = new QMenu(this);
        menu->addAction(makeIcon(Icon::WorkPlane), QString::fromUtf8("Versatz von Ebene"), this, [this] { cmdWorkPlane(0); });
        menu->addAction(makeIcon(Icon::WorkPlane), QString::fromUtf8("Winkel zur Ebene (um Achse oder Kante)"), this, [this] { cmdWorkPlane(1); });
        menu->addAction(makeIcon(Icon::WorkPlane), QString::fromUtf8("Mittelebene zwischen zwei Ebenen"), this, [this] { cmdWorkPlane(2); });
        aWorkPlane->setMenu(menu);
    }
    auto* aWorkAxis = act("Achse", Icon::WorkAxis, {}, [this] { cmdWorkAxis(0); });
    aWorkAxis->setToolTip(QString::fromUtf8("Arbeitsachse: durch Zylinder, Kante oder als Schnitt zweier Ebenen – für runde Muster"));
    {
        auto* menu = new QMenu(this);
        menu->addAction(makeIcon(Icon::WorkAxis), QString::fromUtf8("Durch Zylinder, Kante oder Achse"), this, [this] { cmdWorkAxis(0); });
        menu->addAction(makeIcon(Icon::WorkAxis), QString::fromUtf8("Schnittlinie zweier Ebenen"), this, [this] { cmdWorkAxis(1); });
        aWorkAxis->setMenu(menu);
    }
    auto* aSheetFace = act("Fläche", Icon::SheetFace, {}, [this] { cmdSheetFace(); });
    aSheetFace->setToolTip(QString::fromUtf8("Blech-Fläche: geschlossene Skizze in Blechdicke extrudieren (Grundblech)"));
    auto* aFlange = act("Lasche", Icon::Flange, {}, [this] { cmdFlange(); });
    aFlange->setToolTip(QString::fromUtf8("Lasche: an geraden Blechkanten eine gebogene Lasche anfügen (Länge, Winkel, Biegeradius, K-Faktor)"));
    auto* aFlat = act("Abwicklung", Icon::FlatPattern, {}, [this] { cmdFlatPattern(); });
    aFlat->setToolTip(QString::fromUtf8("Abwicklung: Blechteil flach ausrollen, Zuschnittmaße anzeigen, als DXF oder STEP speichern"));
    auto* aPrintEnv = act("3D-Druck", Icon::PrintEnv, {}, [this] { enterPrintEnvironment(); });
    for (QAction* a : {aSketch, aExtrude, aRevolve, aHole, aFillet, aChamfer, aShell, aThread, aFitAct, aEmboss, aSweep, aLoft, aRib, aDraft, aRectPat, aCircPat, aMirror, aWorkPlane, aWorkAxis, aSheetFace, aFlange})
        connect(a, &QAction::triggered, this, [this, a] { m_lastCommand = a; });
    aPrintEnv->setToolTip(QString::fromUtf8("3D-Druck-Umgebung: Druckeinstellungen, Modifikatoren, Slicen, G-Code"));

    // --- Prüfen / Verwalten
    auto* aMeasure = act("Physikalische\nEigenschaften", Icon::Properties, {}, [this] { cmdMeasure(); });
    aMeasure->setToolTip(QString::fromUtf8("Volumen, Masse je nach Werkstoff, Filamentbedarf, Schwerpunkt und Abmessungen"));
    auto* aPrintCheck = act("Druckgerecht\nprüfen", Icon::PrintCheck, {}, [this] { cmdPrintCheck(); });
    aPrintCheck->setToolTip(QString::fromUtf8("Druckgerecht prüfen: Überhänge, zu dünne Wände, zu kleine Löcher und die Auflagefläche farbig am Modell zeigen"));
    auto* aMeasureTool = act("Messen", Icon::Measure, QKeySequence("M"), [this] { cmdMeasureTool(); });
    aMeasureTool->setToolTip(QString::fromUtf8("Messen (M): Fläche, Kante oder Punkt anklicken – mit zweiter Auswahl Abstand und Winkel"));
    auto* aUpdate = act("Neu\nerstellen", Icon::Update, QKeySequence("Ctrl+Shift+Q"), [this] { rebuild(); });
    auto* aParams = act("Parameter", Icon::Measure, {}, [this] { cmdParameters(); });
    aParams->setIcon(makeIcon(Icon::Params));
    aParams->setToolTip(QString::fromUtf8("Parameter: Bemaßungen und Werte mit Gleichungen verknüpfen, Benutzerparameter anlegen"));
    m_actParams = aParams;
    auto* aDrawing = act("Zeichnung", Icon::Drawing, {}, [this] { cmdDrawing(); });
    aDrawing->setToolTip(QString::fromUtf8("Zeichnung: technische Zeichnung mit Ansichten, verdeckten Kanten, Bemaßung und Schriftfeld – als PDF speichern"));
    auto* aVariants = act("Varianten", Icon::Variants, {}, [this] { cmdVariants(); });
    aVariants->setToolTip(QString::fromUtf8("Varianten: dasselbe Bauteil in mehreren Größen oder Ausführungen (Tabelle wie iParts), alle auf einmal exportieren"));
    aUpdate->setToolTip("Alle Features neu berechnen");

    // --- Ansicht und Navigation (Kuerzel wie in Inventor)
    auto* aHome = act("Ausgangs-\nansicht", Icon::Home, QKeySequence(Qt::Key_F6), [this] { m_view->homeView(); });
    auto* aFit = act("Alles\nzoomen", Icon::Fit, QKeySequence(Qt::Key_Home), [this] { m_view->fitAll(); });
    auto* aPrev = act("Vorherige\nAnsicht", Icon::PrevView, QKeySequence(Qt::Key_F5), [this] { m_view->previousView(); });
    auto* aPan = act("Pan", Icon::Pan, {}, [this] { m_view->setNavMode(OcctView::NavMode::Pan, true); m_view->setFocus(); });
    aPan->setToolTip(QString::fromUtf8("Pan (F2 gedrückt halten + linke Maustaste, oder mittlere Maustaste)"));
    auto* aZoom = act("Zoom", Icon::Zoom, {}, [this] { m_view->setNavMode(OcctView::NavMode::Zoom, true); m_view->setFocus(); });
    aZoom->setToolTip(QString::fromUtf8("Zoom (F3 gedrückt halten + linke Maustaste, oder Mausrad)"));
    auto* aOrbit = act("Orbit", Icon::Orbit, {}, [this] { m_view->setNavMode(OcctView::NavMode::Orbit, true); m_view->setFocus(); });
    aOrbit->setToolTip(QString::fromUtf8("Orbit (F4 gedrückt halten + linke Maustaste, oder Umschalt + mittlere Maustaste)"));
    auto* aTop = act("Oben", Icon::Top, {}, [this] { m_view->setStandardView(V3d_Zpos); });
    auto* aFront = act("Vorne", Icon::Front, {}, [this] { m_view->setStandardView(V3d_Yneg); });
    auto* aRight = act("Rechts", Icon::Right, {}, [this] { m_view->setStandardView(V3d_Xpos); });
    m_styleShaded = act("Schattiert", Icon::Shaded, {}, [this] { setVisualStyle(0); });
    m_styleEdges = act("Mit Kanten", Icon::Edges, {}, [this] { setVisualStyle(1); });
    m_styleWire = act("Drahtkörper", Icon::Wire, {}, [this] { setVisualStyle(2); });
    for (QAction* a : {m_styleShaded, m_styleEdges, m_styleWire}) a->setCheckable(true);
    m_styleEdges->setChecked(true);
    auto* aPersp = act("Perspektive", Icon::Persp, {}, [] {});
    aPersp->setCheckable(true);
    connect(aPersp, &QAction::toggled, this, [this](bool on) { m_view->setPerspective(on); });
    auto* aSpaceMouse = act("SpaceMouse", Icon::SpaceMouse, {}, [this] { cmdSpaceMouse(); });
    aSpaceMouse->setToolTip(QString::fromUtf8("3Dconnexion SpaceMouse: Empfindlichkeit, Achsen und Tasten einstellen, Gerät prüfen"));
    auto* aRender = act("Rendern", Icon::Render, {}, [this] { cmdRender(); });
    aRender->setToolTip(QString::fromUtf8("Fotorealistisches Bild mit Pfadverfolgung: Material (PLA, PETG, Metall), Licht, Boden mit Schatten; als PNG speichern"));
    m_docActions.push_back(aRender);
    auto* aSection = m_actSection = act("Schnitt-\nansicht", Icon::Section, QKeySequence("Ctrl+Shift+S"), [] {});
    aSection->setCheckable(true);
    aSection->setToolTip(QString::fromUtf8("Schnittansicht: Modell an einer Ebene aufschneiden, um Innenleben und Wandstärken zu sehen"));
    connect(aSection, &QAction::toggled, this, [this](bool on) { showSectionDialog(on); });

    for (QAction* a : {aPan, aZoom, aOrbit, aFit, aPrev, aHome}) m_navBar->addAction(a);
    m_actSketch = aSketch; m_actExtrude = aExtrude; m_actRevolve = aRevolve; m_actHome = aHome;
    m_actPrev = aPrev; m_actFit = aFit; m_actPrintEnv = aPrintEnv; m_actMeasure = aMeasure; m_actUpdate = aUpdate;

    // --- 3D-Druck (kontextuelles Register der Umgebung)
    auto* aSlice = act("Slicen", Icon::Slice, QKeySequence("Ctrl+R"), [this] { cmdSlice(); });
    m_previewAction = act("Druck-\nvorschau", Icon::Preview, {}, [this] { setPrintPreview(!m_printPreview); });
    m_previewAction->setCheckable(true);
    auto* aSave = act("G-Code\nspeichern", Icon::Save, QKeySequence("Ctrl+G"), [this] { cmdSaveGcode(); });
    {
        auto* menu = new QMenu(this);
        menu->addAction(makeIcon(Icon::Save), QString::fromUtf8("G-Code speichern …"), this, [this] { cmdSaveGcode(); });
        menu->addAction(makeIcon(Icon::SdCard), QString::fromUtf8("Auf SD-Karte speichern"), this, [this] { cmdSaveToSd(); });
        menu->addAction(makeIcon(Icon::PrintSend), QString::fromUtf8("An Drucker senden (OctoPrint/Klipper) …"), this, [this] { cmdSendToPrinter(); });
        menu->addAction(QString::fromUtf8("Als 3MF-Projekt speichern (für andere Slicer) …"), this, [this] { cmdExport3mf(); });
        menu->addSeparator();
        menu->addAction(QString::fromUtf8("Druckerverbindung einrichten …"), this, [this] { cmdPrinterSetup(); });
        menu->addAction(makeIcon(Icon::Monitor), QString::fromUtf8("Druckermonitor (Kamera, Live-Status)"), this, [this] { m_monitorDock->show(); m_monitorDock->raise(); });
        aSave->setMenu(menu);
    }
    auto* aSettings = act("Druckein-\nstellungen", Icon::Settings, {}, [this] { cmdPrintSettings(); });
    auto* aCalibrate = act("Kalibrieren", Icon::Calibrate, {}, [this] { cmdCalibrate(); });
    aCalibrate->setToolTip(QString::fromUtf8("Kalibrier-Assistent: Temperaturturm, Rückzugstest, Flusstest und E-Schritte – das Ergebnis direkt ins Profil übernehmen"));
    auto* aExitPrint = act("3D-Druck\nbeenden", Icon::Close, {}, [this] { exitPrintEnvironment(); });
    auto* aMonitor = m_monitorDock->toggleViewAction();
    aMonitor->setText(QString::fromUtf8("Drucker-\nmonitor"));
    aMonitor->setIcon(makeIcon(Icon::Monitor));
    aMonitor->setToolTip(QString::fromUtf8("Druckermonitor: Kamerabild, Fortschritt, Schicht und Temperaturen live; Druck anhalten oder abbrechen"));
    auto* aQueue = act("Warte-\nschlange", Icon::Queue, {}, [this] { cmdPrintQueue(); });
    aQueue->setToolTip(QString::fromUtf8("Druck-Warteschlange: Aufträge sammeln, ordnen und nacheinander am Drucker starten; Druckstatistik"));
    {
        auto* menu = new QMenu(this);
        menu->addAction(makeIcon(Icon::Queue), QString::fromUtf8("Aktuellen Druck zur Warteschlange hinzufügen"), this, [this] { cmdAddToQueue(); });
        menu->addAction(QString::fromUtf8("Warteschlange öffnen …"), this, [this] { cmdPrintQueue(); });
        menu->addSeparator();
        menu->addAction(makeIcon(Icon::Stats), QString::fromUtf8("Druckstatistik …"), this, [this] { cmdPrintStats(); });
        aQueue->setMenu(menu);
    }
    auto* aCost = act("Kosten", Icon::Cost, {}, [this] { cmdCost(); });
    aCost->setToolTip(QString::fromUtf8("Kostenrechnung: Filament, Strom und Verschleiß für diesen Druck und je Teil"));
    m_actExitPrint = aExitPrint; m_actSlice = aSlice; m_actSaveGcode = aSave;

    auto* aColor = act("Farbwechsel", Icon::ColorChange, {}, [this] { cmdColorChange(); });
    aColor->setToolTip(QString::fromUtf8("Ab der angezeigten Schicht mit einer anderen Filamentfarbe weiterdrucken (M600)"));
    auto* aEvent = act("Ereignis", Icon::Pause, {}, [this] { cmdAddEventAtLayer(); });
    aEvent->setToolTip(QString::fromUtf8("Pause, Filamentwechsel, Temperatur o. Ä. ab der angezeigten Schicht einfügen"));

    auto* aZone = act("Infill-\nZone", Icon::Fit, {}, [this] { cmdAddModifier(fw::PrintModifier::Role::InfillZone); });
    auto* aEnforce = act(QString::fromUtf8("Stütze\nerzwingen"), Icon::Slice, {}, [this] { cmdAddModifier(fw::PrintModifier::Role::SupportEnforcer); });
    auto* aBlock = act(QString::fromUtf8("Stütze\nsperren"), Icon::Cancel, {}, [this] { cmdAddModifier(fw::PrintModifier::Role::SupportBlocker); });
    aZone->setIcon(modifierIcon(QColor(60, 160, 90)));
    aEnforce->setIcon(modifierIcon(QColor(40, 170, 200)));
    aBlock->setIcon(modifierIcon(QColor(210, 70, 60)));

    m_modelActions = {aZone, aEnforce, aBlock, aSketch, aExtrude, aRevolve, aHole, aSlice, m_previewAction, aSave,
                      aSettings, aEvent, aPrintEnv, aMeasure, aMeasureTool, aUpdate, aExitPrint, aParams, aVariants, aDrawing,
                      aFillet, aChamfer, aShell, aThread, aFitAct, aEmboss, aSweep, aLoft, aRib, aDraft, aRectPat, aCircPat, aMirror, aWorkPlane, aWorkAxis, aSheetFace, aFlange, aFlat};
    m_docActions = {aSheetFace, aFlange, aFlat, aSketch, aExtrude, aRevolve, aHole, aFillet, aChamfer, aShell, aThread, aFitAct, aEmboss, aSweep, aLoft, aRib, aDraft, aRectPat, aCircPat, aMirror, aWorkPlane, aWorkAxis, aPrintEnv, aMeasure, aMeasureTool, aUpdate, aHome, aFit, aPrev, aPan, aZoom, aOrbit,
                    aTop, aFront, aRight, aSlice, aSave, aEvent, aZone, aEnforce, aBlock, m_previewAction};

    // --- Skizze (kontextuelles Register, nur im Skizzenmodus sichtbar)
    auto* toolGroup = new QActionGroup(this);
    auto tool = [this, toolGroup](const QString& text, const QIcon& icon, SketchCanvas::Tool t, const QString& key = {}) {
        auto* a = new QAction(icon, text, this);
        a->setCheckable(true);
        a->setData(static_cast<int>(t));
        a->setToolTip(key.isEmpty() ? QString(text).replace("\n", " ") : QString("%1 (%2)").arg(QString(text).replace("\n", " "), key));
        toolGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, t] { m_canvas->setTool(t); m_canvas->setFocus(); });
        m_sketchToolActions.push_back(a);
        return a;
    };
    auto* sSelect = tool("Auswählen", makeIcon(Icon::Select), SketchCanvas::Tool::Select, "Esc");
    auto* sLine = tool("Linie", makeIcon(Icon::Line), SketchCanvas::Tool::Line, "L");
    auto* sRect = tool("Rechteck", makeIcon(Icon::Rect), SketchCanvas::Tool::Rectangle, "R");
    auto* sCircle = tool("Kreis", makeIcon(Icon::Circle), SketchCanvas::Tool::Circle, "C");
    auto* sArc = tool("Bogen", makeIcon(Icon::Arc), SketchCanvas::Tool::Arc, "A");
    auto* sPoint = tool("Punkt", makeIcon(Icon::Point), SketchCanvas::Tool::Point);
    auto* sPolygon = tool("Polygon", makeIcon(Icon::Polygon), SketchCanvas::Tool::Polygon);
    connect(sPolygon, &QAction::triggered, this, [this] {
        bool ok = false;
        const int n = QInputDialog::getInt(this, "Polygon", "Anzahl der Ecken:", m_canvas->polygonSides(), 3, 64, 1, &ok);
        if (ok) m_canvas->setPolygonSides(n);
        m_canvas->setFocus();
    });
    auto* sSlot = tool("Langloch", makeIcon(Icon::Slot), SketchCanvas::Tool::Slot);
    sSlot->setToolTip(QString::fromUtf8("Langloch (Mitte zu Mitte)"));
    auto* sFillet = tool("Rundung", makeIcon(Icon::SketchFillet), SketchCanvas::Tool::SketchFillet);
    sFillet->setToolTip(QString::fromUtf8("Skizzenrundung: Ecke zwischen zwei Linien abrunden"));
    sPoint->setToolTip("Punkt: Mittelpunkt, z. B. für Bohrungen");
    // Erstellungsarten: Pfeil am Knopf oeffnet die Auswahl, die gewaehlte Art wird zum Knopf
    auto variants = [this](QAction* main, SketchCanvas::Tool t,
                           const QList<std::tuple<QString, QIcon, int>>& items) {
        auto* menu = new QMenu(this);
        for (const auto& [text, icon, v] : items) {
            auto* va = menu->addAction(icon, text);
            connect(va, &QAction::triggered, this, [this, main, t, v, icon, text] {
                m_canvas->setVariant(t, v);
                main->setIcon(icon);
                main->setToolTip(text);
                main->setChecked(true);
                m_canvas->setTool(t);
                m_canvas->setVariant(t, v);
                m_canvas->setFocus();
            });
        }
        main->setMenu(menu);
    };
    variants(sRect, SketchCanvas::Tool::Rectangle, {
        {QString::fromUtf8("Rechteck zwei Punkte"), makeIcon(Icon::Rect), 0},
        {QString::fromUtf8("Rechteck drei Punkte"), makeIcon(Icon::Rect3), 1},
        {QString::fromUtf8("Rechteck zwei Punkte Mittelpunkt"), makeIcon(Icon::RectCenter), 2},
        {QString::fromUtf8("Rechteck drei Punkte Mittelpunkt"), makeIcon(Icon::Rect3Center), 3}});
    variants(sCircle, SketchCanvas::Tool::Circle, {
        {QString::fromUtf8("Kreis Mittelpunkt"), makeIcon(Icon::Circle), 0},
        {QString::fromUtf8("Kreis tangential (drei Linien)"), makeIcon(Icon::CircleTangent), 1}});
    variants(sArc, SketchCanvas::Tool::Arc, {
        {QString::fromUtf8("Bogen drei Punkte"), makeIcon(Icon::Arc3), 0},
        {QString::fromUtf8("Bogen Mittelpunkt"), makeIcon(Icon::Arc), 1},
        {QString::fromUtf8("Bogen tangential"), makeIcon(Icon::ArcTangent), 2}});
    variants(sPolygon, SketchCanvas::Tool::Polygon, {
        {QString::fromUtf8("Polygon einbeschrieben (Ecken auf dem Kreis)"), makeIcon(Icon::Polygon), 0},
        {QString::fromUtf8("Polygon umschrieben (Seiten berühren den Kreis)"), makeIcon(Icon::PolygonOut), 1}});
    auto* sSpline = tool("Spline", makeIcon(Icon::Spline), SketchCanvas::Tool::Spline);
    sSpline->setToolTip(QString::fromUtf8("Spline: glatte Kurve durch Punkte (Doppelklick beendet, Klick auf den ersten Punkt schließt)"));
    auto* sText = tool("Text", makeIcon(Icon::Text), SketchCanvas::Tool::Text, "T");
    sText->setToolTip(QString::fromUtf8("Text (T): Einfügepunkt klicken, Text und Schrift eingeben. Im Bauteil mit „Prägen“ erhaben oder vertieft."));
    // Ellipse steht wie in Inventor unter "Kreis"
    {
        auto* ea = sCircle->menu()->addAction(makeIcon(Icon::Ellipse), QString::fromUtf8("Ellipse"));
        connect(ea, &QAction::triggered, this, [this] { m_canvas->setTool(SketchCanvas::Tool::Ellipse); m_canvas->setFocus(); });
    }
    auto* sTrim = tool("Stutzen", makeIcon(Icon::Trim), SketchCanvas::Tool::Trim, "X");
    auto* sExtend = tool("Dehnen", makeIcon(Icon::Extend), SketchCanvas::Tool::Extend);
    auto* sOffset = tool("Versatz", makeIcon(Icon::Offset), SketchCanvas::Tool::Offset, "O");
    sOffset->setToolTip(QString::fromUtf8("Versatz: Kontur im Abstand kopieren (O)"));
    auto* sMirror = tool("Spiegeln", makeIcon(Icon::SketchMirror), SketchCanvas::Tool::Mirror);
    sMirror->setToolTip(QString::fromUtf8("Spiegeln: Geometrie wählen, dann Spiegellinie anklicken"));
    auto* sRectPat = tool("Rechteckig", makeIcon(Icon::SketchRectPattern), SketchCanvas::Tool::RectPattern);
    sRectPat->setToolTip(QString::fromUtf8("Rechteckiges Muster: Geometrie wählen, Enter, Anzahl und Abstand"));
    auto* sCircPat = tool("Rund", makeIcon(Icon::SketchCircPattern), SketchCanvas::Tool::CircPattern);
    sCircPat->setToolTip(QString::fromUtf8("Rundes Muster: Geometrie wählen, Enter, Mittelpunkt anklicken"));
    auto* sDim = tool("Bemaßung", makeIcon(Icon::Dim), SketchCanvas::Tool::Dimension, "D");
    auto* cCoin = tool("Koinzident", makeIcon(Icon::Coincident), SketchCanvas::Tool::Coincident);
    auto* cH = tool("Horizontal", makeIcon(Icon::Horizontal), SketchCanvas::Tool::Horizontal);
    auto* cV = tool("Vertikal", makeIcon(Icon::Vertical), SketchCanvas::Tool::Vertical);
    auto* cPar = tool("Parallel", makeIcon(Icon::Parallel), SketchCanvas::Tool::Parallel);
    auto* cPerp = tool("Senkrecht", makeIcon(Icon::Perpendicular), SketchCanvas::Tool::Perpendicular);
    auto* cTan = tool("Tangential", makeIcon(Icon::Tangent), SketchCanvas::Tool::Tangent);
    auto* cEq = tool("Gleich", makeIcon(Icon::Equal), SketchCanvas::Tool::Equal);
    auto* cFix = tool("Fixieren", makeIcon(Icon::Fix), SketchCanvas::Tool::Fix);
    auto* cMid = tool("Mittelpunkt", makeIcon(Icon::Midpoint), SketchCanvas::Tool::Midpoint);
    auto* sConstr = new QAction(makeIcon(Icon::Construction), "Konstruk-\ntion", this);
    sConstr->setToolTip("Gewähltes Objekt zu Konstruktionsgeometrie machen (zählt nicht zum Profil)");
    connect(sConstr, &QAction::triggered, this, [this] { m_canvas->toggleConstruction(); });
    auto* sShow = new QAction(makeIcon(Icon::ShowConstraints), QString::fromUtf8("Abhängig-\nkeiten"), this);
    sShow->setCheckable(true);
    sShow->setChecked(true);
    connect(sShow, &QAction::toggled, this, [this](bool on) { m_canvas->setShowConstraints(on); });
    auto* sFinish = new QAction(makeIcon(Icon::Finish), "Skizze\nfertig stellen", this);
    connect(sFinish, &QAction::triggered, this, [this] { finishSketch(true); });
    auto* sCancel = new QAction(makeIcon(Icon::Cancel), "Abbrechen", this);
    connect(sCancel, &QAction::triggered, this, [this] { finishSketch(false); });
    m_sketchFinish = sFinish;
    m_sketchCancel = sCancel;
    m_sketchConstr = sConstr;
    m_sketchFit = new QAction(makeIcon(Icon::Fit), "Alles zoomen", this);
    connect(m_sketchFit, &QAction::triggered, this, [this] { m_canvas->fit(); });
    m_sketchDelete = new QAction(makeIcon(Icon::Cancel), QString::fromUtf8("Löschen"), this);
    connect(m_sketchDelete, &QAction::triggered, this, [this] { m_canvas->deleteSelection(); });
    connect(m_canvas, &SketchCanvas::toolChanged, this, [this] {
        for (QAction* a : m_sketchToolActions)
            a->setChecked(a->data().toInt() == static_cast<int>(m_canvas->tool()));
    });

    m_layerSlider = new QSlider(Qt::Horizontal);
    m_layerSlider->setMinimumWidth(150);
    m_layerSlider->setEnabled(false);
    m_layerLabel = new QLabel("Schicht: –");
    {
        QFont lf = m_layerLabel->font();
        lf.setPixelSize(11);
        m_layerLabel->setFont(lf);
    }
    m_layerLabel->setMinimumWidth(QFontMetrics(m_layerLabel->font()).horizontalAdvance(QString::fromUtf8("888/888 · Z 888.88 · h 0.28 mm ⚑")) + 8);
    connect(m_layerSlider, &QSlider::valueChanged, this, [this] { updatePreview(); });
    auto* layerPanel = new QWidget;
    auto* lv = new QVBoxLayout(layerPanel);
    auto* sliderRow = new QHBoxLayout;
    auto* sliderCol = new QVBoxLayout;
    sliderCol->addWidget(m_layerLabel);
    sliderCol->addWidget(m_layerSlider);
    m_colorViewBox = new QCheckBox("Filamentfarben");
    m_colorViewBox->setStyleSheet("font-size: 11px;");
    m_colorViewBox->setToolTip(QString::fromUtf8("Vorschau in den Farben der Filamentwechsel statt nach Linienart"));
    connect(m_colorViewBox, &QCheckBox::toggled, this, [this] { updatePreview(); });
    sliderCol->addWidget(m_colorViewBox);
    sliderRow->addLayout(sliderCol);
    auto* colorButton = new QToolButton;
    colorButton->setDefaultAction(aColor);
    colorButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    colorButton->setIconSize(QSize(32, 32));
    colorButton->setAutoRaise(true);
    colorButton->setMinimumWidth(76);
    sliderRow->addWidget(colorButton);
    auto* eventButton = new QToolButton;
    eventButton->setDefaultAction(aEvent);
    eventButton->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    eventButton->setIconSize(QSize(32, 32));
    eventButton->setAutoRaise(true);
    eventButton->setMinimumWidth(64);
    sliderRow->addWidget(eventButton);
    lv->addLayout(sliderRow);
    auto* lt = new QLabel("Schichtvorschau");
    lt->setAlignment(Qt::AlignCenter);
    lt->setStyleSheet("color: #5a6270; font-size: 11px; border-top: 1px solid #d0d5dc;");
    lv->addWidget(lt);

    m_ribbon = new QTabWidget;
    m_ribbon->setDocumentMode(true);

    // Kontextuelle Register stehen wie in Inventor ganz vorne
    m_sketchPage = makeRibbonPage({makePanel("Erstellen", {sSelect, sLine, sRect, sCircle, sArc, sPolygon, sSlot, sSpline, sText, sPoint}),
                                   makeSmallPanel("Ändern", {sTrim, sExtend, sOffset, sFillet}, 3, true),
                                   makeSmallPanel("Muster", {sRectPat, sCircPat, sMirror}, 3, true),
                                   makePanel("Bemaßung", {sDim}),
                                   makeSmallPanel("Abhängig machen", {cCoin, cH, cV, cPar, cPerp, cTan, cEq, cFix, cMid}),
                                   makeSmallPanel("Format", {sConstr, sShow}, 3, true),
                                   makePanel("Beenden", {sFinish, sCancel})}, true);
    m_ribbon->addTab(m_sketchPage, "Skizze");

    m_profileLabel = new QLabel;
    m_profileLabel->setWordWrap(true);
    m_profileLabel->setMaximumWidth(170);
    m_profileLabel->setStyleSheet("font-size: 11px;");
    auto* printerPanel = makePanel(QString::fromUtf8("Creality Ender 3 V2"), {aSettings, aSlice});
    static_cast<QHBoxLayout*>(static_cast<QVBoxLayout*>(printerPanel->layout())->itemAt(0)->layout())->insertWidget(0, m_profileLabel);
    auto* aSplit = act("Teilen", Icon::Split, {}, [this] { cmdSplit(); });
    aSplit->setToolTip(QString::fromUtf8("Zu großes Bauteil für den Bauraum teilen, mit Passstiften, Zapfen, Schwalbenschwanz oder Schraube"));
    auto* aSaveAll = act("Alle Teile\nspeichern", Icon::SaveAll, {}, [this] { cmdSaveAllGcode(); });
    aSaveAll->setToolTip(QString::fromUtf8("Alle Teile slicen: angeordnet auf möglichst wenigen Betten oder jedes Teil als eigene G-Code-Datei"));
    auto* splitPanel = makePanel("Teilen", {aSplit, aSaveAll});
    auto* aPlace = act("Lage", Icon::Place, {}, [this] { cmdPlacement(false); });
    aPlace->setToolTip(QString::fromUtf8("Druckteil auf dem Bett drehen und verschieben"));
    auto* aLayFlat = act(QString::fromUtf8("Fläche\naufs Bett"), Icon::LayFlat, {}, [this] { cmdPlacement(true); });
    aLayFlat->setToolTip(QString::fromUtf8("Eine Fläche des Teils anklicken: sie wird zur Unterseite auf dem Druckbett"));
    m_docActions.push_back(aPlace);
    m_docActions.push_back(aLayFlat);
    {
        m_partCombo = new QComboBox;
        m_partCombo->setMinimumWidth(160);
        m_partCombo->setToolTip(QString::fromUtf8("Teil, das geslict und gespeichert wird"));
        connect(m_partCombo, &QComboBox::activated, this, [this](int i) {
            if (i == m_activePart) return;
            m_activePart = i;
            m_slice = fw::SliceResult{};
            const bool wasPreview = m_printPreview;
            if (m_printPreview) setPrintPreview(false);
            showSplitView();
            m_view->fitAll();
            if (wasPreview) startSlice({});
        });
        auto* box = new QWidget;
        auto* bl = new QVBoxLayout(box);
        bl->setContentsMargins(4, 6, 4, 0);
        auto* t = new QLabel("Druckteil:");
        t->setStyleSheet("font-size: 11px;");
        bl->addWidget(t);
        bl->addWidget(m_partCombo);
        bl->addStretch();
        static_cast<QHBoxLayout*>(static_cast<QVBoxLayout*>(splitPanel->layout())->itemAt(0)->layout())->insertWidget(1, box);
    }
    refreshPartCombo();
    m_docActions.push_back(aSplit);
    m_docActions.push_back(aCost);
    m_docActions.push_back(aSaveAll);
    m_printPage = makeRibbonPage({printerPanel, splitPanel, makePanel("Ausrichten", {aPlace, aLayFlat}),
                                  makePanel("Modifikatoren", {aZone, aEnforce, aBlock}),
                                  makePanel("Ergebnis", {m_previewAction, aSave, aCost, aQueue, aMonitor}), layerPanel,
                                  makePanel("Beenden", {aExitPrint})}, true);
    m_ribbon->addTab(m_printPage, "3D-Druck");

    auto* aBolt = act("Schraub-\nverbindung", Icon::Bolt, {}, [this] { cmdBoltConnection(); });
    aBolt->setToolTip(QString::fromUtf8("Schraubverbindung: Bohrung, Kopfsenkung und Muttertasche passend zur Normschraube, mit Schraubenlänge und Stückliste"));
    m_modelActions.push_back(aBolt);
    auto* aGear = act("Zahnrad", Icon::Gear, {}, [this] { cmdGenerator(0); });
    aGear->setToolTip(QString::fromUtf8("Zahnradgenerator: Stirnrad (gerade, schräg, Pfeil), Zahnradpaar mit Achsabstand, Zahnstange"));
    m_modelActions.push_back(aGear);
    auto* aSpring = act("Feder", Icon::Spring, {}, [this] { cmdGenerator(2); });
    aSpring->setToolTip(QString::fromUtf8("Federgenerator: Druckfeder (rund oder rechteckig) und Spiralfeder"));
    m_modelActions.push_back(aSpring);
    m_modelTabPage = makeRibbonPage({makePanel("Skizze", {aSketch}),
                                     makePanel("Erstellen", {aExtrude, aRevolve, aSweep, aLoft, aRib, aEmboss}),
                                     makePanel("Ändern", {aHole, aFillet, aChamfer, aShell, aDraft, aThread, aFitAct}),
                                     makePanel("Arbeitselemente", {aWorkPlane, aWorkAxis}),
                                     makePanel("Muster", {aRectPat, aCircPat, aMirror})});
    m_ribbon->addTab(m_modelTabPage, "3D-Modell");
    m_ribbon->addTab(makeRibbonPage({makePanel("Skizze", {aSketch}), makePanel("Erstellen", {aSheetFace, aFlange}),
                                     makePanel("Abwicklung", {aFlat})}), "Blech");
    m_ribbon->addTab(makeRibbonPage({makePanel("Befestigen", {aBolt}), makePanel(QString::fromUtf8("Kraftübertragung"), {aGear}), makePanel("Federn", {aSpring})}), "Konstruktion");
    auto* aFem = act("Belastung\n(FEM)", Icon::Fem, {}, [this] { cmdFem(); });
    aFem->setToolTip(QString::fromUtf8("Festigkeitsanalyse: Flächen festhalten und belasten, Spannungen und Verformung berechnen, Sicherheitsfaktor"));
    m_docActions.push_back(aFem);
    m_ribbon->addTab(makeRibbonPage({makePanel("Messen", {aMeasureTool}), makePanel("Eigenschaften", {aMeasure}),
                                     makePanel("Simulation", {aFem}), makePanel("3D-Druck", {aPrintCheck, aCalibrate})}), QString::fromUtf8("Prüfen"));
    auto* aImportRibbon = act("Importieren", Icon::OpenDoc, {}, [this] { cmdImport(); });
    aImportRibbon->setToolTip(QString::fromUtf8("STEP- oder STL-Datei als Körper einfügen"));
    m_modelActions.push_back(aImportRibbon);
    m_docActions.push_back(aImportRibbon);
    auto* aLitho = act(QString::fromUtf8("Bild-\nRelief"), Icon::Lithophane, {}, [this] { cmdLithophane(); });
    aLitho->setToolTip(QString::fromUtf8("Lithophane oder Relief aus einem Foto: im Gegenlicht erscheint das Bild"));
    m_modelActions.push_back(aLitho);
    auto* aHistory = act("Verlauf", Icon::History, {}, [this] { showHistory(); });
    aHistory->setToolTip(QString::fromUtf8("Verlauf: alle Arbeitsschritte als Liste, Doppelklick springt zu einem früheren Stand"));
    m_ribbon->addTab(makeRibbonPage({makePanel("Aktualisieren", {aUpdate}), makePanel("Verlauf", {aHistory}), makePanel("Parameter", {aParams, aVariants}), makePanel("Zeichnung", {aDrawing}),
                                     makePanel("Einfügen", {aImportRibbon, aLitho})}), "Verwalten");
    m_ribbon->addTab(makeRibbonPage({makePanel("Darstellung", {m_styleShaded, m_styleEdges, m_styleWire, aPersp}),
                                     makePanel("Navigieren", {aPan, aZoom, aOrbit, aFit, aPrev, aHome}),
                                     makePanel("Ansichten", {aTop, aFront, aRight}),
                                     makePanel("Schnitt", {aSection}),
                                     makePanel("Bild", {aRender}),
                                     makePanel("3D-Maus", {aSpaceMouse})}),
                     "Ansicht");
    m_ribbon->addTab(makeRibbonPage({makePanel("Fertigung", {aPrintEnv})}), "Umgebungen");

    setPageShown(m_sketchPage, false);
    setPageShown(m_printPage, false);
    m_ribbon->setCurrentWidget(m_modelTabPage);
    m_ribbon->setFixedHeight(118);
    // Wird ein Register gescrollt (Fenster zu schmal), Platz fuer die Bildlaufleiste schaffen,
    // damit die Gruppennamen nicht verdeckt werden
    auto fitRibbonHeight = [this] {
        QWidget* cur = m_ribbon->currentWidget();
        auto* sa = qobject_cast<QScrollArea*>(cur);
        if (!sa && cur) sa = cur->findChild<QScrollArea*>();
        const bool bar = sa && sa->horizontalScrollBar()->maximum() > 0;
        m_ribbon->setFixedHeight(bar ? 130 : 118);
    };
    connect(m_ribbon, &QTabWidget::currentChanged, this, fitRibbonHeight);
    for (int i = 0; i < m_ribbon->count(); ++i)
        if (auto* sa = m_ribbon->widget(i)->findChild<QScrollArea*>(); sa || (sa = qobject_cast<QScrollArea*>(m_ribbon->widget(i))))
            connect(sa->horizontalScrollBar(), &QScrollBar::rangeChanged, this, fitRibbonHeight);
    m_ribbon->setStyleSheet("QTabWidget::pane { background: #f4f6f9; border-bottom: 1px solid #c8cdd5; }");
}

void MainWindow::buildFileMenu()
{
    auto* fileButton = new QToolButton;
    fileButton->setText("Datei");
    fileButton->setPopupMode(QToolButton::InstantPopup);
    fileButton->setStyleSheet("QToolButton { background: #2f6fbf; color: white; padding: 3px 14px; font-weight: bold; border: none; }"
                              "QToolButton::menu-indicator { image: none; }");
    auto* menu = new QMenu(fileButton);
    auto add = [this, menu](const QIcon& icon, const QString& text, const QKeySequence& key, auto slot) {
        QAction* a = menu->addAction(icon, text, this, slot);
        a->setShortcut(key);
        addAction(a);
        return a;
    };
    auto* aNew = add(makeIcon(Icon::NewDoc), "Neu", QKeySequence::New, [this] { cmdNew(); });
    add(makeIcon(Icon::Assembly), "Neue Baugruppe", {}, [this] { openAssembly({}); });
    auto* aOpen = add(makeIcon(Icon::OpenDoc), QString::fromUtf8("Öffnen …"), QKeySequence::Open, [this] { cmdOpen(); });
    m_recentMenu = menu->addMenu(QString::fromUtf8("Zuletzt verwendet"));
    menu->addSeparator();
    auto* aSave = add(makeIcon(Icon::Disk), "Speichern", QKeySequence::Save, [this] { cmdSave(); });
    auto* aSaveAs = add(QIcon(), "Speichern unter …", QKeySequence("Ctrl+Shift+S"), [this] { cmdSaveAs(); });
    add(QIcon(), "Automatisch sichern …", {}, [this] { cmdAutoSaveSettings(); });
    menu->addSeparator();
    auto* exportMenu = menu->addMenu(makeIcon(Icon::Export), "Exportieren");
    QAction* aStl = exportMenu->addAction("STL-Datei …", this, [this] { cmdExportStl(); });
    QAction* aStep = exportMenu->addAction("STEP-Datei …", this, [this] { cmdExportStep(); });
    QAction* a3mf = exportMenu->addAction(QString::fromUtf8("3MF-Datei (mit Farben und Druckeinstellungen) …"), this, [this] { cmdExport3mf(); });
    auto* aImport = add(makeIcon(Icon::OpenDoc), "Importieren (STEP, STL, 3MF) …", {}, [this] { cmdImport(); });
    menu->insertAction(exportMenu->menuAction(), aImport);
    QAction* aGcode = exportMenu->addAction("G-Code …", this, [this] { cmdSaveGcode(); });
    QAction* aDrawPdf = exportMenu->addAction(makeIcon(Icon::Drawing), "Zeichnung (PDF) …", this, [this] { cmdDrawing(); });
    menu->addSeparator();
    auto* aClose = add(makeIcon(Icon::Close), QString::fromUtf8("Schließen"), QKeySequence("Ctrl+W"), [this] { cmdCloseDoc(); });
    menu->addSeparator();
    add(QIcon(), "Nach Updates suchen …", {}, [this] { m_updater->checkNow(); });
    add(QIcon(), "Über FormWerk …", {}, [this] {
        QMessageBox::about(this, "Über FormWerk",
            QString::fromUtf8("<b>FormWerk %1</b><br>CAD und Slicer für den Ender 3 V2.<br><br>"
                              "Mit Qt %2 und Open CASCADE.").arg(Updater::currentVersion(), QString::fromLatin1(qVersion())));
    });
    add(QIcon(), "Beenden", QKeySequence("Ctrl+Q"), [this] { close(); });
    fileButton->setMenu(menu);
    updateRecentMenu();
    for (QAction* a : {aSave, aSaveAs, aStl, aStep, a3mf, aGcode, aDrawPdf, aClose}) m_docActions.push_back(a);

    m_undoAction = new QAction(makeIcon(Icon::Undo), QString::fromUtf8("Rückgängig"), this);
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_undoAction->setToolTip(QString::fromUtf8("Rückgängig (Strg+Z)"));
    connect(m_undoAction, &QAction::triggered, this, [this] { cmdUndo(); });
    addAction(m_undoAction);
    m_redoAction = new QAction(makeIcon(Icon::Redo), "Wiederholen", this);
    m_redoAction->setShortcuts({QKeySequence::Redo, QKeySequence("Ctrl+Y")});
    m_redoAction->setToolTip("Wiederholen (Strg+Y)");
    connect(m_redoAction, &QAction::triggered, this, [this] { cmdRedo(); });
    addAction(m_redoAction);
    auto* aHomePage = new QAction(makeIcon(Icon::Home), "Startseite", this);
    aHomePage->setToolTip("Startseite");
    connect(aHomePage, &QAction::triggered, this, [this] { showHome(); });

    // Schnellzugriff-Werkzeugkasten oberhalb der Register
    auto* quick = new QWidget;
    quick->setObjectName("Schnellzugriff");
    quick->setStyleSheet("#Schnellzugriff { background: #dde3ea; border-bottom: 1px solid #c3cad3; }"
                         "QToolButton { border: none; padding: 1px; } QToolButton:hover { background: #c9d3de; }");
    auto* qh = new QHBoxLayout(quick);
    qh->setContentsMargins(6, 1, 6, 1);
    qh->setSpacing(1);
    auto* appLabel = new QLabel("<b>FormWerk</b>");
    appLabel->setStyleSheet("color: #26364d; padding-right: 8px;");
    qh->addWidget(appLabel);
    for (QAction* a : {aHomePage, aNew, aOpen, aSave, m_undoAction, m_redoAction, m_actParams}) {
        auto* b = new QToolButton;
        b->setDefaultAction(a);
        if (a == m_undoAction) {
            auto* hm = new QMenu(b);
            connect(hm, &QMenu::aboutToShow, this, [this, hm] { fillHistoryMenu(hm); });
            b->setMenu(hm);
            b->setPopupMode(QToolButton::MenuButtonPopup);
        }
        b->setIconSize(QSize(18, 18));
        b->setToolTip(a->toolTip().isEmpty() ? a->text() : a->toolTip());
        qh->addWidget(b);
    }
    qh->addStretch();
    m_titleLabel = new QLabel;
    m_titleLabel->setStyleSheet("color: #3b4656;");
    qh->addWidget(m_titleLabel);
    qh->addStretch();

    auto* top = new QWidget;
    auto* tv = new QVBoxLayout(top);
    tv->setContentsMargins(0, 0, 0, 0);
    tv->setSpacing(0);
    tv->addWidget(quick);
    tv->addWidget(m_ribbon);
    setMenuWidget(top);

    auto* corner = new QWidget;
    auto* h = new QHBoxLayout(corner);
    h->setContentsMargins(0, 0, 8, 0);
    h->addWidget(fileButton);
    m_ribbon->setCornerWidget(corner, Qt::TopLeftCorner);
    updateTitle();
}

void MainWindow::buildBrowser()
{
    m_browser = new QTreeWidget;
    m_browser->setHeaderHidden(true);
    m_browser->setContextMenuPolicy(Qt::CustomContextMenu);
    m_browser->setMinimumWidth(240);

    connect(m_browser, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (item->data(0, Qt::UserRole + 4).isValid()) {
            const int v = item->data(0, Qt::UserRole + 4).toInt();
            if (m_editFeature || m_editSketch) return;
            if (v < 0) cmdVariants();
            else activateVariant(v - 1);
            return;
        }
        if (item->data(0, Qt::UserRole + 1).toBool()) { cmdEditModifier(item->data(0, Qt::UserRole).toInt()); return; }
        if (auto f = featureOf(item)) cmdEditFeature(f);
    });
    connect(m_browser, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTreeWidgetItem* item = m_browser->itemAt(pos);
        if (item && item->data(0, Qt::UserRole + 4).isValid()) {
            const int v = item->data(0, Qt::UserRole + 4).toInt();
            QMenu menu;
            if (v > 0) menu.addAction(makeIcon(Icon::Variants), "Aktivieren", this, [this, v] { activateVariant(v - 1); });
            menu.addAction(QString::fromUtf8("Varianten bearbeiten …"), this, [this] { cmdVariants(); });
            menu.addAction(QString::fromUtf8("Alle Varianten exportieren …"), this, [this] { exportVariants(); });
            menu.exec(m_browser->viewport()->mapToGlobal(pos));
            return;
        }
        if (item && item->data(0, Qt::UserRole + 2).toInt() > 0) {
            const auto plane = static_cast<fw::SketchPlane>(item->data(0, Qt::UserRole + 2).toInt() - 1);
            QMenu menu;
            menu.addAction(makeIcon(Icon::Sketch), "Neue Skizze", this, [this, plane] {
                enterSketch(std::make_shared<fw::Sketch>(m_doc.nextName("Skizze"), plane), true);
            });
            menu.exec(m_browser->viewport()->mapToGlobal(pos));
            return;
        }
        if (item && item->data(0, Qt::UserRole + 1).toBool()) {
            const int idx = item->data(0, Qt::UserRole).toInt();
            QMenu menu;
            menu.addAction("Bearbeiten", this, [this, idx] { cmdEditModifier(idx); });
            menu.addAction(QString::fromUtf8("Löschen"), this, [this, idx] {
                m_doc.modifiers().erase(m_doc.modifiers().begin() + idx);
                rebuild();
            });
            menu.exec(m_browser->viewport()->mapToGlobal(pos));
            return;
        }
        if (item && item->data(0, Qt::UserRole + 3).toBool()) {
            QMenu menu;
            menu.addAction(makeIcon(Icon::EndOfPart), "Bauteilende ans Ende verschieben", this, [this] {
                m_doc.setEndOfPart(-1);
                rebuild();
            })->setEnabled(m_doc.endOfPart() < static_cast<int>(m_doc.features().size()));
            menu.exec(m_browser->viewport()->mapToGlobal(pos));
            return;
        }
        auto f = featureOf(item);
        if (!f) return;
        QMenu menu;
        menu.addAction(f->type() == fw::FeatureType::Sketch ? "Skizze bearbeiten" : "Feature bearbeiten",
                       this, [this, f] { cmdEditFeature(f); });
        menu.addAction("Umbenennen", this, [this, item] { m_browser->editItem(item); });
        if (auto sk = std::dynamic_pointer_cast<fw::Sketch>(f)) {
            const bool shown = sk->visibility() == fw::Sketch::Visibility::Shown ||
                               (sk->visibility() == fw::Sketch::Visibility::Auto && !m_doc.isUsed(sk));
            QAction* vis = menu.addAction("Sichtbarkeit", this, [this, sk, shown] {
                sk->setVisibility(shown ? fw::Sketch::Visibility::Hidden : fw::Sketch::Visibility::Shown);
                rebuild();
            });
            vis->setCheckable(true);
            vis->setChecked(shown);
        }
        auto wpf = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(f);
        auto waf = std::dynamic_pointer_cast<fw::WorkAxisFeature>(f);
        if (wpf && wpf->isValid()) {
            menu.addAction(makeIcon(Icon::Sketch), "Neue Skizze", this, [this, wpf] {
                auto s = std::make_shared<fw::Sketch>(m_doc.nextName("Skizze"), wpf->frame());
                s->setWorkPlane(wpf);
                enterSketch(s, true);
            });
        }
        if (wpf || waf) {
            const bool shown = wpf ? wpf->visible : waf->visible;
            QAction* vis = menu.addAction("Sichtbarkeit", this, [this, wpf, waf, shown] {
                if (wpf) wpf->visible = !shown;
                if (waf) waf->visible = !shown;
                recordChange();
                displayModel();
                refreshBrowser();
                m_view->redraw();
            });
            vis->setCheckable(true);
            vis->setChecked(shown);
        }
        menu.addAction(makeIcon(Icon::EndOfPart), "Bauteilende hierher verschieben", this, [this, f] {
            const auto& fs = m_doc.features();
            const int i = static_cast<int>(std::find(fs.begin(), fs.end(), f) - fs.begin());
            m_doc.setEndOfPart(i + 1);
            rebuild();
        });
        menu.addAction(f->isSuppressed() ? QString::fromUtf8("Unterdrückung aufheben") : QString::fromUtf8("Unterdrücken"),
                       this, [this, f] { cmdToggleSuppress(f); });
        menu.addSeparator();
        menu.addAction(QString::fromUtf8("Löschen"), this, [this, f] { cmdDeleteFeature(f); });
        menu.exec(m_browser->viewport()->mapToGlobal(pos));
    });

    m_browser->setEditTriggers(QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed);
    connect(m_browser, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        auto f = featureOf(item);
        if (!f) return;
        const std::string name = item->text(0).trimmed().toStdString();
        if (name == f->name()) return;
        if (!m_doc.rename(f, name)) {
            statusBar()->showMessage(QString::fromUtf8("Der Name ist ungültig oder schon vergeben."), 5000);
            QTimer::singleShot(0, this, [this] { refreshBrowser(); });
            return;
        }
        QTimer::singleShot(0, this, [this] { rebuild(); });
    });
    m_browser->viewport()->installEventFilter(this);

    auto* dock = m_browserDock = new QDockWidget("Modell", this);
    dock->setObjectName("Modellbrowser");
    dock->setWidget(m_browser);
    dock->setFeatures(QDockWidget::DockWidgetMovable);
    addDockWidget(Qt::LeftDockWidgetArea, dock);

    // Eigenschaften-Palette (oberhalb des Browsers, nur waehrend eines Befehls)
    m_panel = new PropertyPanel;
    connect(m_panel, &PropertyPanel::accepted, this, [this] { endFeatureEdit(true); });
    connect(m_panel, &PropertyPanel::rejected, this, [this] { endFeatureEdit(false); });
    m_panelDock = new QDockWidget("Eigenschaften", this);
    m_panelDock->setObjectName("Eigenschaften");
    m_panelDock->setWidget(m_panel);
    m_panel->setMinimumWidth(320); // feste Breite: das Grafikfenster springt nicht beim Wechsel der Palette
    m_panelDock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
    addDockWidget(Qt::LeftDockWidgetArea, m_panelDock);
    splitDockWidget(m_panelDock, dock, Qt::Vertical);
    m_panelDock->hide();

    // Esc / Enter beenden den Befehl auch, wenn der Fokus im Grafikfenster liegt
    m_panelCancel = new QAction(this);
    m_panelCancel->setShortcut(Qt::Key_Escape);
    m_panelCancel->setEnabled(false);
    connect(m_panelCancel, &QAction::triggered, this, [this] {
        if (m_pickingPlane) endPlanePick();
        else if (m_view->navMode() != OcctView::NavMode::None) m_view->setNavMode(OcctView::NavMode::None, false);
        else endFeatureEdit(false);
    });
    addAction(m_panelCancel);
    m_panelOk = new QAction(this);
    m_panelOk->setShortcuts({QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter)});
    m_panelOk->setEnabled(false);
    connect(m_panelOk, &QAction::triggered, this, [this] { endFeatureEdit(true); });
    addAction(m_panelOk);

    m_previewTimer = new QTimer(this);
    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(30);
    connect(m_previewTimer, &QTimer::timeout, this, [this] { previewFeature(); });
}

void MainWindow::loadDemoPart()
{
    // Beispielteil: Platte mit Bohrung und aufgesetztem Zapfen
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.clear("Beispiel");
    m_filePath.clear();
    m_slice = fw::SliceResult{};
    auto sk1 = std::make_shared<fw::Sketch>("Skizze1", fw::SketchPlane::XY);
    sk1->addRectangle(0, 0, 60, 40);
    sk1->addCircle(15, 20, 6);
    m_doc.addFeature(sk1);
    m_doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion1", sk1, 8.0));

    auto sk2 = std::make_shared<fw::Sketch>("Skizze2", fw::SketchPlane::XY, 8.0);
    sk2->addCircle(42, 20, 10);
    m_doc.addFeature(sk2);
    m_doc.addFeature(std::make_shared<fw::ExtrudeFeature>("Extrusion2", sk2, 15.0));

    resetHistory();
    m_docOpen = true;
    m_modified = false;
    showModel();
    QTimer::singleShot(150, this, [this] { rebuild(true); m_modified = false; updateTitle(); });
}

std::vector<fw::SketchPtr> MainWindow::sketches() const
{
    std::vector<fw::SketchPtr> out;
    for (const auto& f : m_doc.features())
        if (auto s = std::dynamic_pointer_cast<fw::Sketch>(f)) out.push_back(s);
    return out;
}

fw::FeaturePtr MainWindow::featureOf(QTreeWidgetItem* item) const
{
    auto it = m_itemFeature.find(item);
    return it == m_itemFeature.end() ? nullptr : it->second;
}

void MainWindow::rebuild(bool fit)
{
    // Verlauf fuer Rueckgaengig: Zustand vor der Aenderung merken
    const std::string text = m_doc.toText();
    if (text != m_lastText) {
        if (!m_restoring) {
            m_undo.push_back(m_lastText);
            if (m_undo.size() > 200) m_undo.erase(m_undo.begin());
            m_redo.clear();
        }
        m_lastText = text;
        m_modified = true;
    }
    ++m_generation;
    updateTitle();

    const bool ok = m_doc.recompute();
    m_slice = fw::SliceResult{}; // Slicing ist nach Modellaenderung veraltet
    if (m_printPreview) setPrintPreview(false);

    refreshBrowser();
    if (m_view->context().IsNull()) return;
    displayModel();
    if (m_inPrintEnv) showSplitView();
    if (fit) m_view->fitAll();
    else m_view->redraw();

    if (!ok) {
        statusBar()->showMessage(m_doc.errorFeature()
            ? QString::fromUtf8("Fehler in %1: %2").arg(QString::fromStdString(m_doc.errorFeature()->name()),
                                                       QString::fromStdString(m_doc.errorMessage()))
            : QString::fromUtf8("Fehler: %1").arg(QString::fromStdString(m_doc.errorMessage())), 8000);
    }
}

void MainWindow::displayModel()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;

    if (!m_bodyAis.IsNull()) ctx->Remove(m_bodyAis, false);
    for (auto& s : m_sketchAis) ctx->Remove(s, false);
    m_sketchAis.clear();
    m_bodyAis.Nullify();

    if (!m_doc.body().IsNull()) {
        m_bodyAis = new AIS_Shape(m_doc.body());
        m_bodyAis->SetColor(Quantity_Color(0.72, 0.76, 0.82, Quantity_TOC_sRGB));
        m_bodyAis->SetMaterial(Graphic3d_NameOfMaterial_Steel);
        // Importierte Dreiecksnetze: keine Dreieckskanten zeichnen (sonst wird alles schwarz)
        int faceCount = 0;
        for (TopExp_Explorer ex(m_doc.body(), TopAbs_FACE); ex.More() && faceCount <= 2000; ex.Next()) ++faceCount;
        m_bodyAis->Attributes()->SetFaceBoundaryDraw(m_visualStyle == 1 && faceCount <= 2000 && !isTriangleMesh(m_doc.body()));
        m_bodyAis->Attributes()->SetFaceBoundaryAspect(
            new Prs3d_LineAspect(Quantity_NOC_GRAY15, Aspect_TOL_SOLID, 1.0));
        ctx->Display(m_bodyAis, m_visualStyle == 2 ? AIS_WireFrame : AIS_Shaded, 0, false);
    }

    // Skizzen nur anzeigen, solange sie von keinem Feature verbraucht werden (wie in Inventor)
    for (const auto& s : sketches()) {
        const bool shown = s->visibility() == fw::Sketch::Visibility::Shown ||
                           (s->visibility() == fw::Sketch::Visibility::Auto && !m_doc.isUsed(s));
        if (!shown || (s->isEmpty() && !s->hasCenterPoints()) || m_doc.isAfterEndOfPart(s)) continue;
        Handle(AIS_Shape) a = new AIS_Shape(s->wireframe());
        a->SetColor(Quantity_NOC_ORANGE);
        a->SetWidth(2.0);
        ctx->Display(a, AIS_WireFrame, -1, false);
        m_sketchAis.push_back(a);
    }

    displayWorkFeatures();
    displayModifiers(gp_Vec());
}

bool MainWindow::eventFilter(QObject* obj, QEvent* ev)
{
    // Bauteilende im Browser mit der Maus verschieben
    if (m_browser && obj == m_browser->viewport()) {
        if (ev->type() == QEvent::MouseButtonPress) {
            auto* me = static_cast<QMouseEvent*>(ev);
            QTreeWidgetItem* it = m_browser->itemAt(me->position().toPoint());
            if (me->button() == Qt::LeftButton && it && it->data(0, Qt::UserRole + 3).toBool() && m_browser->isEnabled()) {
                m_draggingEnd = true;
                m_browser->viewport()->setCursor(Qt::SplitVCursor);
                return true;
            }
        } else if (ev->type() == QEvent::MouseMove && m_draggingEnd) {
            return true;
        } else if (ev->type() == QEvent::MouseButtonRelease && m_draggingEnd) {
            m_draggingEnd = false;
            m_browser->viewport()->unsetCursor();
            auto* me = static_cast<QMouseEvent*>(ev);
            QTreeWidgetItem* it = m_browser->itemAt(me->position().toPoint());
            // Auf ein Feature (oder dessen Skizze) fallen lassen: Bauteilende danach
            while (it && it->parent() && it->parent()->parent()) it = it->parent();
            if (auto f = featureOf(it)) {
                const auto& fs = m_doc.features();
                int i = static_cast<int>(std::find(fs.begin(), fs.end(), f) - fs.begin());
                const QRect r = m_browser->visualItemRect(it);
                if (me->position().y() < r.center().y()) --i; // obere Haelfte: davor
                m_doc.setEndOfPart(i + 1);
                rebuild();
            } else if (it && it->text(0) == "Ursprung") {
                m_doc.setEndOfPart(0);
                rebuild();
            }
            return true;
        }
    }
    return QMainWindow::eventFilter(obj, ev);
}

void MainWindow::refreshBrowser()
{
    const QSignalBlocker block(m_browser);
    m_browser->clear();
    m_itemFeature.clear();

    auto* root = new QTreeWidgetItem(m_browser, {QString::fromStdString(m_doc.name())});
    root->setIcon(0, makeIcon(Icon::Extrude));
    auto* origin = new QTreeWidgetItem(root, {"Ursprung"});
    for (const char* n : {"YZ-Ebene", "XZ-Ebene", "XY-Ebene", "X-Achse", "Y-Achse", "Z-Achse", "Mittelpunkt"}) {
        auto* it = new QTreeWidgetItem(origin, {n});
        const QString name(n);
        if (name == "XY-Ebene") it->setData(0, Qt::UserRole + 2, 1 + static_cast<int>(fw::SketchPlane::XY));
        if (name == "XZ-Ebene") it->setData(0, Qt::UserRole + 2, 1 + static_cast<int>(fw::SketchPlane::XZ));
        if (name == "YZ-Ebene") it->setData(0, Qt::UserRole + 2, 1 + static_cast<int>(fw::SketchPlane::YZ));
    }

    // Varianten: Doppelklick schaltet um
    if (!m_doc.variants().empty()) {
        auto* vn = new QTreeWidgetItem(root, {"Varianten"});
        vn->setIcon(0, makeIcon(Icon::Variants));
        vn->setData(0, Qt::UserRole + 4, -1);
        vn->setToolTip(0, QString::fromUtf8("Doppelklick: Varianten-Tabelle bearbeiten"));
        const auto& vt = m_doc.variants();
        for (size_t i = 0; i < vt.rows.size(); ++i) {
            const bool active = static_cast<int>(i) == vt.active;
            auto* it = new QTreeWidgetItem(vn, {QString::fromStdString(vt.rows[i].name)});
            it->setData(0, Qt::UserRole + 4, static_cast<int>(i) + 1);
            if (active) {
                it->setIcon(0, makeIcon(Icon::Variants));
            } else {
                QPixmap blank(16, 16);
                blank.fill(Qt::transparent);
                it->setIcon(0, QIcon(blank));
            }
            QFont f = it->font(0);
            f.setBold(active);
            it->setFont(0, f);
            it->setToolTip(0, active ? QString::fromUtf8("Aktive Variante") : QString::fromUtf8("Doppelklick: diese Variante aktivieren"));
        }
        vn->setExpanded(true);
    }

    // Skizzen werden unter dem Feature einsortiert, das sie verbraucht
    std::map<fw::Sketch*, QTreeWidgetItem*> placed;
    auto sketchItem = [&](const fw::SketchPtr& s, QTreeWidgetItem* parent) {
        auto* it = new QTreeWidgetItem(parent, {QString::fromStdString(s->name())});
        it->setIcon(0, makeIcon(Icon::Sketch));
        it->setFlags(it->flags() | Qt::ItemIsEditable);
        if (s->visibility() == fw::Sketch::Visibility::Hidden ||
            (s->visibility() == fw::Sketch::Visibility::Auto && m_doc.isUsed(s)))
            it->setToolTip(0, "Ausgeblendet");
        if (m_doc.isAfterEndOfPart(s)) it->setForeground(0, Qt::gray);
        m_itemFeature[it] = s;
        placed[s.get()] = it;
        return it;
    };

    const int eop = m_doc.endOfPart();
    QTreeWidgetItem* endItem = nullptr;
    auto placeEnd = [&] {
        endItem = new QTreeWidgetItem(root, {"Bauteilende"});
        endItem->setIcon(0, makeIcon(Icon::EndOfPart));
        endItem->setData(0, Qt::UserRole + 3, true);
        endItem->setToolTip(0, QString::fromUtf8("Bauteilende: ziehen oder per Rechtsklick verschieben. "
                                                 "Features darunter werden nicht berechnet."));
    };
    int index = -1;
    for (const auto& f : m_doc.features()) {
        ++index;
        if (!endItem && index >= eop) placeEnd();
        QString label = QString::fromStdString(f->name());
        Icon icon = Icon::Sketch;
        fw::SketchPtr used, used2;
        std::vector<fw::SketchPtr> usedMore;
        if (auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(f)) { icon = Icon::Extrude; used = e->sketch(); }
        else if (auto r = std::dynamic_pointer_cast<fw::RevolveFeature>(f)) { icon = Icon::Revolve; used = r->sketch(); }
        else if (auto h = std::dynamic_pointer_cast<fw::HoleFeature>(f)) { icon = Icon::Hole; used = h->sketch(); }
        else if (f->type() == fw::FeatureType::Fillet) icon = Icon::Fillet;
        else if (f->type() == fw::FeatureType::Chamfer) icon = Icon::Chamfer;
        else if (f->type() == fw::FeatureType::Mirror) icon = Icon::Mirror;
        else if (f->type() == fw::FeatureType::Shell) icon = Icon::Shell;
        else if (f->type() == fw::FeatureType::Thread) icon = Icon::Thread;
        else if (auto em = std::dynamic_pointer_cast<fw::EmbossFeature>(f)) { icon = Icon::Emboss; used = em->sketch; }
        else if (auto sw = std::dynamic_pointer_cast<fw::SweepFeature>(f)) { icon = Icon::Sweep; used = sw->profile; used2 = sw->path; }
        else if (auto lo = std::dynamic_pointer_cast<fw::LoftFeature>(f)) { icon = Icon::Loft; usedMore = lo->sections; }
        else if (auto rb = std::dynamic_pointer_cast<fw::RibFeature>(f)) { icon = Icon::Rib; used = rb->sketch; }
        else if (f->type() == fw::FeatureType::Draft) icon = Icon::Draft;
        else if (f->type() == fw::FeatureType::Fit) icon = Icon::Clearance;
        else if (f->type() == fw::FeatureType::Flange) icon = Icon::Flange;
        else if (f->type() == fw::FeatureType::WorkPlane) icon = Icon::WorkPlane;
        else if (f->type() == fw::FeatureType::WorkAxis) icon = Icon::WorkAxis;
        else if (f->type() == fw::FeatureType::Import) icon = Icon::OpenDoc;
        else if (auto pt = std::dynamic_pointer_cast<fw::PatternFeature>(f))
            icon = pt->kind == fw::PatternFeature::Kind::Circular ? Icon::CircPattern : Icon::RectPattern;
        else if (auto s = std::dynamic_pointer_cast<fw::Sketch>(f)) {
            if (!m_doc.isUsed(s)) sketchItem(s, root);
            continue;
        }

        auto* it = new QTreeWidgetItem(root, {label});
        it->setIcon(0, makeIcon(icon));
        it->setFlags(it->flags() | Qt::ItemIsEditable);
        m_itemFeature[it] = f;
        if (used) usedMore.insert(usedMore.begin(), used);
        if (used2) usedMore.push_back(used2);
        for (const auto& u : usedMore)
            if (u && !placed.count(u.get())) sketchItem(u, it);
        if (index >= eop) it->setForeground(0, Qt::gray);

        if (f->isSuppressed()) {
            QFont font = it->font(0);
            font.setStrikeOut(true);
            it->setFont(0, font);
            it->setForeground(0, Qt::gray);
        }
        if (m_doc.errorFeature() == f) {
            it->setForeground(0, Qt::red);
            it->setToolTip(0, QString::fromStdString(m_doc.errorMessage()));
        }
    }
    if (!endItem) placeEnd();
    if (!m_doc.modifiers().empty()) {
        auto* modRoot = new QTreeWidgetItem(root, {"Druck-Modifikatoren"});
        modRoot->setIcon(0, makeIcon(Icon::Slice));
        for (size_t i = 0; i < m_doc.modifiers().size(); ++i) {
            const auto& mod = m_doc.modifiers()[i];
            QString label = QString::fromStdString(mod.name) + " (" + QString::fromUtf8(fw::modifierRoleName(mod.role));
            if (mod.role == fw::PrintModifier::Role::InfillZone) label += QString(", %1 %").arg(qRound(mod.infillDensity * 100));
            label += ")";
            auto* it = new QTreeWidgetItem(modRoot, {label});
            it->setData(0, Qt::UserRole, static_cast<int>(i));
            it->setData(0, Qt::UserRole + 1, true);
            it->setIcon(0, modifierIcon(mod.role == fw::PrintModifier::Role::InfillZone ? QColor(60, 160, 90)
                                        : mod.role == fw::PrintModifier::Role::SupportEnforcer ? QColor(40, 170, 200)
                                                                                           : QColor(210, 70, 60)));
        }
        modRoot->setExpanded(true);
    }
    root->setExpanded(true);
}

void MainWindow::cmdNewSketch()
{
    if (m_editFeature || m_editSketch || m_pickingPlane) return;
    if (m_printPreview) setPrintPreview(false);
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) {
        NewSketchDialog dlg(this);
        if (dlg.exec() != QDialog::Accepted) return;
        enterSketch(std::make_shared<fw::Sketch>(m_doc.nextName("Skizze"), dlg.plane(), dlg.offset()), true);
        return;
    }

    // Wie in Inventor: Ursprungsebenen einblenden, Ebene oder ebene Flaeche anklicken
    m_pickingPlane = true;
    double half = 15.0;
    if (!m_doc.body().IsNull()) {
        Bnd_Box box;
        BRepBndLib::Add(m_doc.body(), box);
        double x0, y0, z0, x1, y1, z1;
        box.Get(x0, y0, z0, x1, y1, z1);
        for (double v : {x0, y0, z0, x1, y1, z1}) half = std::max(half, std::abs(v) * 0.6);
    }
    const fw::SketchPlane types[3] = {fw::SketchPlane::XY, fw::SketchPlane::XZ, fw::SketchPlane::YZ};
    for (fw::SketchPlane t : types) {
        const gp_Pln pln(fw::Sketch("", t).plane());
        Handle(AIS_Shape) a = new AIS_Shape(BRepBuilderAPI_MakeFace(pln, -half, half, -half, half).Face());
        a->SetColor(Quantity_Color(0.96, 0.72, 0.30, Quantity_TOC_sRGB));
        a->SetTransparency(0.72);
        ctx->Display(a, AIS_Shaded, 0, false);
        m_planeAis.push_back(a);
        m_planeWork.push_back(nullptr);
    }
    // Arbeitsebenen ebenfalls waehlbar
    for (const auto& f : m_doc.features()) {
        auto wp = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(f);
        if (!wp || !wp->isValid() || m_doc.isAfterEndOfPart(f)) continue;
        const gp_Ax3& fr = wp->frame();
        // um die Projektion der Bauteilmitte zentrieren (wie die normale Anzeige)
        gp_Pnt c = fr.Location();
        if (!m_doc.body().IsNull()) {
            Bnd_Box bb;
            BRepBndLib::Add(m_doc.body(), bb);
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            const gp_Pnt m((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
            const gp_Vec n(fr.Direction());
            c = m.Translated(n * -gp_Vec(fr.Location(), m).Dot(n));
        }
        const gp_Pln pln(gp_Ax3(c, fr.Direction(), fr.XDirection()));
        Handle(AIS_Shape) a = new AIS_Shape(BRepBuilderAPI_MakeFace(pln, -half * 0.8, half * 0.8, -half * 0.8, half * 0.8).Face());
        a->SetColor(Quantity_Color(0.96, 0.55, 0.10, Quantity_TOC_sRGB));
        a->SetTransparency(0.6);
        ctx->Display(a, AIS_Shaded, 0, false);
        m_planeAis.push_back(a);
        m_planeWork.push_back(wp);
    }
    for (auto& a : m_workAis) ctx->Remove(a, false);
    m_workAis.clear();
    if (!m_bodyAis.IsNull() && ctx->IsDisplayed(m_bodyAis)) {
        ctx->Deactivate(m_bodyAis);
        ctx->Activate(m_bodyAis, AIS_Shape::SelectionMode(TopAbs_FACE));
    }
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_browser->setEnabled(false);
    m_panelCancel->setEnabled(true);
    m_view->setDragHandler({[this](const Handle(AIS_InteractiveObject)& o) { return pickSketchPlane(o); }, {}, {}});
    statusBar()->showMessage(QString::fromUtf8("2D-Skizze: Ursprungs- oder Arbeitsebene oder ebene Fläche des Bauteils anklicken · Esc bricht ab"));
    if (m_doc.body().IsNull()) m_view->fitAll(); // leeres Bauteil: auf die Ebenen zoomen
    else m_view->redraw();
}

bool MainWindow::pickSketchPlane(const Handle(AIS_InteractiveObject)& picked)
{
    fw::SketchPtr sketch;
    const std::string name = m_doc.nextName("Skizze");
    const fw::SketchPlane types[3] = {fw::SketchPlane::XY, fw::SketchPlane::XZ, fw::SketchPlane::YZ};
    for (size_t i = 0; i < m_planeAis.size(); ++i) {
        if (picked != m_planeAis[i]) continue;
        if (i < m_planeWork.size() && m_planeWork[i]) {
            sketch = std::make_shared<fw::Sketch>(name, m_planeWork[i]->frame());
            sketch->setWorkPlane(m_planeWork[i]);
        } else if (i < 3) {
            sketch = std::make_shared<fw::Sketch>(name, types[i]);
        }
    }

    const auto& ctx = m_view->context();
    if (!sketch && picked == m_bodyAis && ctx->HasDetectedShape()) {
        const TopoDS_Shape shape = ctx->DetectedShape();
        if (shape.ShapeType() != TopAbs_FACE) return true;
        const TopoDS_Face face = TopoDS::Face(shape);
        BRepAdaptor_Surface surf(face);
        if (surf.GetType() != GeomAbs_Plane) {
            statusBar()->showMessage(QString::fromUtf8("Skizzen gehen nur auf ebenen Flächen · Esc bricht ab"));
            return true;
        }
        const gp_Pln pln = surf.Plane();
        gp_Dir n = pln.Axis().Direction();
        if (face.Orientation() == TopAbs_REVERSED) n.Reverse(); // nach aussen zeigen
        // Skizzen-X waagerecht legen, damit "oben" in der Skizze auch oben im Bauteil ist
        const gp_Dir x = std::abs(n.Z()) < 0.99 ? gp_Dir(gp::DZ().Crossed(n)) : gp::DX();
        const double d = gp_Vec(pln.Location(), gp::Origin()).Dot(gp_Vec(n));
        const gp_Pnt o = gp::Origin().Translated(gp_Vec(n) * -d);
        const double tol = 1e-9;
        if (n.IsEqual(gp::DZ(), tol) && x.IsEqual(gp::DX(), tol))
            sketch = std::make_shared<fw::Sketch>(name, fw::SketchPlane::XY, o.Z());
        else if (n.IsEqual(-gp::DY(), tol) && x.IsEqual(gp::DX(), tol))
            sketch = std::make_shared<fw::Sketch>(name, fw::SketchPlane::XZ, o.Y());
        else if (n.IsEqual(gp::DX(), tol) && x.IsEqual(gp::DY(), tol))
            sketch = std::make_shared<fw::Sketch>(name, fw::SketchPlane::YZ, o.X());
        else
            sketch = std::make_shared<fw::Sketch>(name, gp_Ax3(o, n, x));
    }
    if (!sketch) return false;
    // Erst nach dem Klick umschalten (der Griff-Handler darf sich nicht selbst loeschen)
    QTimer::singleShot(0, this, [this, sketch] {
        endPlanePick();
        enterSketch(sketch, true);
    });
    return true;
}

void MainWindow::endPlanePick()
{
    if (!m_pickingPlane) return;
    m_pickingPlane = false;
    const auto& ctx = m_view->context();
    for (auto& a : m_planeAis) ctx->Remove(a, false);
    m_planeAis.clear();
    m_planeWork.clear();
    displayWorkFeatures();
    if (!m_bodyAis.IsNull() && ctx->IsDisplayed(m_bodyAis)) {
        ctx->Deactivate(m_bodyAis);
        ctx->Activate(m_bodyAis, 0);
    }
    m_view->clearDragHandler();
    m_panelCancel->setEnabled(false);
    for (QAction* a : m_modelActions) a->setEnabled(true);
    m_browser->setEnabled(true);
    statusBar()->showMessage("Bereit");
    m_view->redraw();
}

std::vector<SketchCanvas::RefLine> MainWindow::referenceFor(const fw::Sketch& sk) const
{
    std::vector<SketchCanvas::RefLine> out;
    const TopoDS_Shape& body = m_doc.body();
    if (body.IsNull()) return out;
    const gp_Ax3 ax = sk.plane();
    const gp_Vec X(ax.XDirection()), Y(ax.YDirection()), N(ax.Direction());
    const gp_Pnt O = ax.Location();
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(body, TopAbs_EDGE, edges);
    for (int i = 1; i <= edges.Extent(); ++i) {
        const TopoDS_Edge& e = TopoDS::Edge(edges(i));
        if (BRep_Tool::Degenerated(e)) continue;
        BRepAdaptor_Curve c(e);
        GCPnts_TangentialDeflection disc(c, 0.15, 0.05);
        SketchCanvas::RefLine r;
        double maxDist = 0;
        for (int k = 1; k <= disc.NbPoints(); ++k) {
            const gp_Vec v(O, disc.Value(k));
            r.pts << QPointF(v.Dot(X), v.Dot(Y));
            maxDist = std::max(maxDist, std::abs(v.Dot(N)));
        }
        r.inPlane = maxDist < 1e-4;
        if (r.pts.size() > 1) out.push_back(std::move(r));
    }
    return out;
}

void MainWindow::enterSketch(const fw::SketchPtr& sketch, bool isNew)
{
    if (m_printPreview) setPrintPreview(false);
    m_editSketch = sketch;
    m_editSketchIsNew = isNew;
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_undoAction->setEnabled(false);
    m_redoAction->setEnabled(false);
    setPageShown(m_sketchPage, true);
    const int si = m_ribbon->indexOf(m_sketchPage);
    for (int i = 0; i < m_ribbon->count(); ++i) m_ribbon->setTabEnabled(i, i == si);
    m_ribbon->setCurrentWidget(m_sketchPage);
    m_stack->setCurrentWidget(m_canvas);
    m_canvas->setReference(referenceFor(*sketch));
    m_canvas->setParameters([this](const std::string& n, double& v) { return m_doc.parameterValue(n, v); },
                            m_doc.nextParameterIndex());
    m_canvas->begin(*sketch);
    m_canvas->setFocus();
    m_browser->setEnabled(false);
}

void MainWindow::finishSketch(bool accept)
{
    if (!m_editSketch) return;
    fw::SketchPtr sketch = m_editSketch;
    m_editSketch.reset();
    for (QAction* a : m_modelActions) a->setEnabled(true);
    for (int i = 0; i < m_ribbon->count(); ++i) m_ribbon->setTabEnabled(i, true);
    setPageShown(m_sketchPage, false);
    m_ribbon->setCurrentWidget(m_inPrintEnv ? m_printPage : m_modelTabPage);
    m_stack->setCurrentWidget(m_modelPage);
    m_browser->setEnabled(true);
    statusBar()->showMessage("Bereit");

    if (accept) {
        sketch->geometry() = m_canvas->geometry();
        if (m_editSketchIsNew && !sketch->isEmpty()) m_doc.addFeature(sketch);
    }
    rebuild();
}

fw::SketchPtr MainWindow::defaultProfileSketch() const
{
    // Wie Inventor: die zuletzt erstellte, noch nicht verbrauchte Skizze vorschlagen
    auto sk = sketches();
    for (auto it = sk.rbegin(); it != sk.rend(); ++it)
        if (!m_doc.isUsed(*it) && !(*it)->isEmpty()) return *it;
    return sk.empty() ? nullptr : sk.back();
}

void MainWindow::cmdExtrude()
{
    if (m_editFeature || m_pickingPlane) return;
    auto sk = defaultProfileSketch();
    if (!sk) {
        QMessageBox::information(this, "Extrusion", "Bitte zuerst eine 2D-Skizze erstellen.");
        return;
    }
    const std::string backup = m_doc.toText();
    auto f = std::make_shared<fw::ExtrudeFeature>(m_doc.nextName("Extrusion"), sk, 10.0,
                                                  m_doc.body().IsNull() ? fw::BooleanOp::Join : fw::BooleanOp::Join);
    m_doc.addFeature(f);
    beginFeatureEdit(f, true, backup);
}

void MainWindow::cmdRevolve()
{
    if (m_editFeature || m_pickingPlane) return;
    auto sk = defaultProfileSketch();
    if (!sk) {
        QMessageBox::information(this, "Drehung", "Bitte zuerst eine 2D-Skizze erstellen.");
        return;
    }
    const std::string backup = m_doc.toText();
    auto f = std::make_shared<fw::RevolveFeature>(m_doc.nextName("Drehung"), sk, fw::RevolveAxis::SketchY, 360.0);
    m_doc.addFeature(f);
    beginFeatureEdit(f, true, backup);
}

// --- Bohrung, Rundung, Fase, Muster, Spiegeln ------------------------------------

std::vector<fw::FeaturePtr> MainWindow::patternCandidates(const fw::FeaturePtr& f) const
{
    std::vector<fw::FeaturePtr> out;
    const int end = m_doc.endOfPart();
    int i = 0;
    for (const auto& o : m_doc.features()) {
        if (o == f || i++ >= end) break;
        if (dynamic_cast<const fw::ToolFeature*>(o.get())) out.push_back(o);
    }
    return out;
}

void MainWindow::cmdHole()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Bohrung", QString::fromUtf8("Bohrungen brauchen einen vorhandenen Körper."));
        return;
    }
    // Wie Inventor: die letzte unverbrauchte Skizze mit Mittelpunkten (oder Kreisen) vorschlagen
    fw::SketchPtr sketch;
    auto sk = sketches();
    for (auto it = sk.rbegin(); it != sk.rend() && !sketch; ++it)
        if (!m_doc.isUsed(*it) && !fw::HoleFeature("", *it).centers().empty()) sketch = *it;
    if (!sketch) {
        QMessageBox::information(this, "Bohrung",
            QString::fromUtf8("Bitte zuerst eine Skizze mit Mittelpunkten erstellen\n"
                              "(Skizze ▸ Punkt, z. B. auf einer Fläche des Bauteils)."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto h = std::make_shared<fw::HoleFeature>(m_doc.nextName("Bohrung"), sketch);
    m_doc.addFeature(h);
    beginFeatureEdit(h, true, backup);
}

void MainWindow::cmdEdgeFeature(bool fillet)
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, fillet ? "Rundung" : "Fase", QString::fromUtf8("Zuerst einen Körper erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    fw::FeaturePtr f;
    if (fillet) f = std::make_shared<fw::FilletFeature>(m_doc.nextName("Rundung"), 2.0);
    else f = std::make_shared<fw::ChamferFeature>(m_doc.nextName("Fase"), 1.0);
    m_doc.addFeature(f);
    beginFeatureEdit(f, true, backup);
}

void MainWindow::cmdSheetFace()
{
    if (m_editFeature || m_pickingPlane) return;
    auto sk = defaultProfileSketch();
    if (!sk) {
        QMessageBox::information(this, QString::fromUtf8("Fläche"), QString::fromUtf8("Bitte zuerst eine 2D-Skizze mit geschlossener Kontur erstellen (Blech › Skizze)."));
        return;
    }
    const double t = QSettings().value("blech/dicke", 2.0).toDouble();
    const std::string backup = m_doc.toText();
    auto f = std::make_shared<fw::ExtrudeFeature>(m_doc.nextName(QString::fromUtf8("Blechfläche").toStdString()), sk, t, fw::BooleanOp::Join);
    m_doc.addFeature(f);
    beginFeatureEdit(f, true, backup);
    statusBar()->showMessage(QString::fromUtf8("Blechdicke %1 mm – der Abstand ist die Dicke; Laschen übernehmen sie automatisch.")
                                 .arg(QLocale(QLocale::German).toString(t)), 6000);
}

void MainWindow::cmdFlange()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Lasche", QString::fromUtf8("Zuerst ein Grundblech erstellen (Blech › Fläche)."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto f = std::make_shared<fw::FlangeFeature>(m_doc.nextName("Lasche"), 10.0);
    f->radius = QSettings().value("blech/radius", 2.0).toDouble();
    m_doc.addFeature(f);
    beginFeatureEdit(f, true, backup);
}

void MainWindow::cmdFlatPattern()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Abwicklung", QString::fromUtf8("Es ist noch kein Blechteil vorhanden."));
        return;
    }
    std::string err;
    std::vector<fw::BendLine> bends;
    const TopoDS_Shape flat = fw::flatPattern(m_doc, &err, &bends);
    if (flat.IsNull()) {
        QMessageBox::warning(this, "Abwicklung", QString::fromUtf8("Abwicklung nicht möglich: %1").arg(QString::fromStdString(err)));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Abwicklung  ›  %1").arg(QString::fromStdString(m_doc.name())));
    dlg.resize(820, 620);
    auto* lay = new QVBoxLayout(&dlg);
    auto* view = new OcctView(&dlg);
    lay->addWidget(view, 1);
    Bnd_Box bx;
    BRepBndLib::AddOptimal(flat, bx, Standard_False, Standard_False);
    double x0, y0, z0, x1, y1, z1;
    bx.Get(x0, y0, z0, x1, y1, z1);
    const QLocale de(QLocale::German);
    double ext[3] = {x1 - x0, y1 - y0, z1 - z0};
    const V3d_TypeOfOrientation look = (ext[2] <= ext[0] && ext[2] <= ext[1]) ? V3d_Zpos : (ext[1] <= ext[0] ? V3d_Yneg : V3d_Xpos);
    std::sort(ext, ext + 3);
    auto* info = new QLabel(QString::fromUtf8("Zuschnitt: %1 × %2 mm, Blechdicke %3 mm, %4 Biegung(en). Biegelinien gestrichelt, Biegezugabe nach K-Faktor.")
                                .arg(de.toString(ext[2], 'f', 2), de.toString(ext[1], 'f', 2), de.toString(ext[0], 'f', 2)).arg(bends.size() / 2));
    lay->addWidget(info);
    auto* row = new QHBoxLayout;
    auto* dxf = new QPushButton(QString::fromUtf8("Als DXF speichern …"));
    auto* step = new QPushButton(QString::fromUtf8("Als STEP speichern …"));
    auto* close = new QPushButton(QString::fromUtf8("Schließen"));
    row->addWidget(dxf);
    row->addWidget(step);
    row->addStretch();
    row->addWidget(close);
    lay->addLayout(row);
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    const QString base = (m_doc.name().empty() ? QString("blech") : QString::fromStdString(m_doc.name())) + "-abwicklung";
    connect(dxf, &QPushButton::clicked, &dlg, [this, &dlg, flat, base, bends] {
        const QString path = QFileDialog::getSaveFileName(&dlg, "DXF speichern", base + ".dxf", "DXF (*.dxf)");
        if (path.isEmpty()) return;
        if (!fw::writeFlatDxf(flat, QFile::encodeName(path).toStdString(), bends))
            QMessageBox::warning(&dlg, "DXF", QString::fromUtf8("Die Datei konnte nicht geschrieben werden."));
        else statusBar()->showMessage(QString::fromUtf8("Abwicklung gespeichert: %1").arg(path), 5000);
    });
    connect(step, &QPushButton::clicked, &dlg, [this, &dlg, flat, base] {
        const QString path = QFileDialog::getSaveFileName(&dlg, "STEP speichern", base + ".step", "STEP (*.step *.stp)");
        if (path.isEmpty()) return;
        STEPControl_Writer w;
        if (w.Transfer(flat, STEPControl_AsIs) != IFSelect_RetDone || w.Write(QFile::encodeName(path).constData()) != IFSelect_RetDone)
            QMessageBox::warning(&dlg, "STEP", QString::fromUtf8("Die Datei konnte nicht geschrieben werden."));
        else statusBar()->showMessage(QString::fromUtf8("Abwicklung gespeichert: %1").arg(path), 5000);
    });
    dlg.show();
    QTimer::singleShot(0, &dlg, [view, flat, look, bends] {
        if (view->context().IsNull()) return;
        Handle(AIS_Shape) ais = new AIS_Shape(flat);
        ais->SetColor(Quantity_Color(0.62, 0.68, 0.76, Quantity_TOC_sRGB));
        ais->Attributes()->SetFaceBoundaryDraw(true);
        ais->Attributes()->FaceBoundaryAspect()->SetColor(Quantity_NOC_BLACK);
        view->context()->Display(ais, AIS_Shaded, 0, false);
        ais->SetMaterial(Graphic3d_NOM_PLASTER);
        view->context()->Deactivate(ais);
        if (!bends.empty()) {
            TopoDS_Compound comp;
            BRep_Builder bb;
            bb.MakeCompound(comp);
            for (const auto& l : bends)
                if (l.a.Distance(l.b) > 1e-6) bb.Add(comp, BRepBuilderAPI_MakeEdge(l.a, l.b).Edge());
            Handle(AIS_Shape) lines = new AIS_Shape(comp);
            lines->SetColor(Quantity_Color(0.85, 0.45, 0.10, Quantity_TOC_sRGB));
            lines->Attributes()->SetWireAspect(new Prs3d_LineAspect(Quantity_Color(0.85, 0.45, 0.10, Quantity_TOC_sRGB), Aspect_TOL_DASH, 1.5));
            lines->SetZLayer(Graphic3d_ZLayerId_Topmost);
            view->context()->Display(lines, AIS_WireFrame, -1, false);
        }
        view->setStandardView(look);
        view->fitAll();
    });
    dlg.exec();
}

void MainWindow::cmdShell()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Wandung", QString::fromUtf8("Zuerst einen Körper erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto sh = std::make_shared<fw::ShellFeature>(m_doc.nextName("Wandung"), 2.0);
    m_doc.addFeature(sh);
    beginFeatureEdit(sh, true, backup);
}

void MainWindow::cmdThread()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Gewinde", QString::fromUtf8("Zuerst einen Körper mit Bolzen oder Bohrung erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto th = std::make_shared<fw::ThreadFeature>(m_doc.nextName("Gewinde"));
    m_doc.addFeature(th);
    beginFeatureEdit(th, true, backup);
}

void MainWindow::cmdFit()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Passung", QString::fromUtf8("Zuerst einen Körper mit Bolzen oder Bohrung erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto fi = std::make_shared<fw::FitFeature>(m_doc.nextName("Passung"));
    fi->kind = fw::FitKind::Slide;
    fi->clearance = fw::fitDefaults().slide;
    m_doc.addFeature(fi);
    beginFeatureEdit(fi, true, backup);
}

void MainWindow::cmdEmboss()
{
    if (m_editFeature || m_pickingPlane) return;
    // Bevorzugt die letzte unverbrauchte Skizze mit Text
    fw::SketchPtr sk;
    auto all = sketches();
    for (auto it = all.rbegin(); it != all.rend() && !sk; ++it)
        if (!m_doc.isUsed(*it) && (*it)->hasText()) sk = *it;
    if (!sk) sk = defaultProfileSketch();
    if (!sk) {
        QMessageBox::information(this, QString::fromUtf8("Prägen"),
                                 QString::fromUtf8("Bitte zuerst eine Skizze mit Text (Skizze › Text) oder einer geschlossenen Kontur erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto em = std::make_shared<fw::EmbossFeature>(m_doc.nextName(QString::fromUtf8("Prägung").toStdString()), sk);
    em->mode = m_doc.body().IsNull() ? fw::EmbossFeature::Mode::Raise : fw::EmbossFeature::Mode::Raise;
    m_doc.addFeature(em);
    beginFeatureEdit(em, true, backup);
}

void MainWindow::cmdSweep()
{
    if (m_editFeature || m_pickingPlane) return;
    // Wie Inventor: zuletzt erstellte unverbrauchte Skizzen; die mit geschlossenem Profil wird Profil, die andere Pfad
    std::vector<fw::SketchPtr> free;
    for (const auto& s : sketches())
        if (!m_doc.isUsed(s) && !s->isEmpty()) free.push_back(s);
    if (free.size() < 2) {
        QMessageBox::information(this, "Sweeping", QString::fromUtf8(
            "Sweeping braucht zwei Skizzen: ein geschlossenes Profil und einen Pfad (Linien, Bögen oder Spline) "
            "auf einer anderen Ebene, z. B. Kreis auf XY und Pfad auf XZ."));
        return;
    }
    auto hasProfile = [](const fw::SketchPtr& s) {
        try { return !s->profile().IsNull(); } catch (...) { return false; }
    };
    fw::SketchPtr profile, path;
    for (auto it = free.rbegin(); it != free.rend(); ++it) {
        if (!profile && hasProfile(*it)) profile = *it;
        else if (!path) path = *it;
    }
    if (!profile) profile = free[free.size() - 2];
    if (!path) path = free.back() == profile ? free[free.size() - 2] : free.back();
    const std::string backup = m_doc.toText();
    auto sw = std::make_shared<fw::SweepFeature>(m_doc.nextName("Sweeping"), profile, path);
    m_doc.addFeature(sw);
    beginFeatureEdit(sw, true, backup);
}

void MainWindow::cmdRib()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Rippe", QString::fromUtf8("Rippen brauchen einen vorhandenen Körper."));
        return;
    }
    auto sk = defaultProfileSketch();
    if (!sk || m_doc.isUsed(sk)) {
        QMessageBox::information(this, "Rippe", QString::fromUtf8(
            "Bitte zuerst eine Skizze mit einer offenen Linie zeichnen, z. B. quer über eine Innenecke (Skizze auf einer Ebene durch die Rippenmitte)."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto rb = std::make_shared<fw::RibFeature>(m_doc.nextName("Rippe"), sk);
    // Liegt die Skizze parallel zum Boden (z. B. von oben gezeichnet), wird die Rippe senkrecht nach unten gezogen
    rb->direction = std::abs(sk->plane().Direction().Z()) > 0.99 ? fw::RibFeature::Direction::Perpendicular
                                                                   : fw::RibFeature::Direction::Parallel;
    m_doc.addFeature(rb);
    beginFeatureEdit(rb, true, backup);
}

void MainWindow::cmdDraft()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, QString::fromUtf8("Flächenverjüngung"), QString::fromUtf8("Zuerst einen Körper erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto dr = std::make_shared<fw::DraftFeature>(m_doc.nextName(QString::fromUtf8("Flächenverjüngung").toStdString()));
    m_doc.addFeature(dr);
    beginFeatureEdit(dr, true, backup);
}

void MainWindow::cmdLoft()
{
    if (m_editFeature || m_pickingPlane) return;
    std::vector<fw::SketchPtr> free;
    for (const auto& s : sketches())
        if (!m_doc.isUsed(s) && !s->isEmpty()) free.push_back(s);
    if (free.size() < 2) {
        QMessageBox::information(this, "Erhebung", QString::fromUtf8(
            "Eine Erhebung braucht mindestens zwei Skizzen mit geschlossenem Profil auf verschiedenen (meist parallelen) Ebenen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto lo = std::make_shared<fw::LoftFeature>(m_doc.nextName("Erhebung"));
    lo->sections = free;
    m_doc.addFeature(lo);
    beginFeatureEdit(lo, true, backup);
}

void MainWindow::cmdPattern(bool circular)
{
    if (m_editFeature || m_pickingPlane) return;
    const auto cands = patternCandidates(nullptr);
    if (cands.empty()) {
        QMessageBox::information(this, "Muster", QString::fromUtf8("Es gibt noch kein Feature, das angeordnet werden kann."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto p = std::make_shared<fw::PatternFeature>(
        m_doc.nextName(circular ? "Runde Anordnung" : "Rechteckige Anordnung"),
        circular ? fw::PatternFeature::Kind::Circular : fw::PatternFeature::Kind::Rectangular);
    p->sources = {cands.back()};
    m_doc.addFeature(p);
    beginFeatureEdit(p, true, backup);
}

void MainWindow::cmdMirror()
{
    if (m_editFeature || m_pickingPlane) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Spiegeln", QString::fromUtf8("Zuerst einen Körper erstellen."));
        return;
    }
    const std::string backup = m_doc.toText();
    auto mf = std::make_shared<fw::MirrorFeature>(m_doc.nextName("Spiegeln"));
    const auto cands = patternCandidates(nullptr);
    if (!cands.empty()) mf->sources = {cands.back()};
    m_doc.addFeature(mf);
    beginFeatureEdit(mf, true, backup);
}

namespace {
ValueEdit* paramEdit(const fw::FeaturePtr& f, const std::string& key, double value, const QString& unit, ValueEdit::Evaluator ev)
{
    auto* e = new ValueEdit(unit, std::move(ev));
    QString expr;
    for (const auto& s : f->params()) if (s.key == key) expr = QString::fromStdString(s.ref->expr);
    e->setExpression(expr, value);
    return e;
}

void storeExpr(const fw::FeaturePtr& f, const std::string& key, const ValueEdit* e)
{
    for (const auto& s : f->params()) if (s.key == key) s.ref->expr = e->expression().toStdString();
}

QComboBox* axisCombo(fw::WorldAxis a)
{
    auto* c = new QComboBox;
    c->addItems({"X-Achse", "Y-Achse", "Z-Achse"});
    c->setCurrentIndex(static_cast<int>(a));
    return c;
}
} // namespace

bool MainWindow::buildModifyPanel(const fw::FeaturePtr& f)
{
    if (buildWorkPanel(f)) return true;
    const QString name = QString::fromStdString(f->name());
    auto sk = sketches();
    auto featureList = [this](const fw::FeaturePtr& self, const std::vector<fw::FeaturePtr>& chosen) {
        auto* list = new QListWidget;
        list->setMaximumHeight(110);
        for (const auto& c : patternCandidates(self)) {
            auto* it = new QListWidgetItem(QString::fromStdString(c->name()), list);
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
            it->setCheckState(std::find(chosen.begin(), chosen.end(), c) != chosen.end() ? Qt::Checked : Qt::Unchecked);
            it->setData(Qt::UserRole, QString::fromStdString(c->name()));
        }
        return list;
    };
    auto checkedFeatures = [this](QListWidget* list) {
        std::vector<fw::FeaturePtr> out;
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->checkState() != Qt::Checked) continue;
            const std::string n = list->item(i)->data(Qt::UserRole).toString().toStdString();
            for (const auto& o : m_doc.features()) if (o->name() == n) out.push_back(o);
        }
        return out;
    };

    if (auto h = std::dynamic_pointer_cast<fw::HoleFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Hole), QString::fromUtf8("Bohrung  ›  %1").arg(name));
        auto* place = m_panel->addSection("Platzierung");
        auto* sketchBox = new QComboBox;
        for (size_t i = 0; i < sk.size(); ++i) {
            sketchBox->addItem(makeIcon(Icon::Sketch), QString::fromStdString(sk[i]->name()));
            if (sk[i] == h->sketch()) sketchBox->setCurrentIndex(static_cast<int>(i));
        }
        place->addRow("Skizze", sketchBox);
        auto* centers = new QLabel;
        place->addRow("Mittelpunkte", centers);
        auto* flip = new QCheckBox("Richtung umkehren");
        flip->setChecked(h->flip);
        place->addRow("", flip);

        auto* type = m_panel->addSection("Typ");
        // Normteile: Vorlage setzt druckgerechte Masse (Einschmelzmutter, Schraube, Mutter, Magnet)
        auto* norm = new QComboBox;
        norm->addItem(QString::fromUtf8("– eigene Maße –"));
        struct Preset { QString text; int kind; double dia, depth, cbd, cbdepth, csd; bool through; QString tip; };
        auto presets = std::make_shared<std::vector<Preset>>();
        for (const auto& m : fw::metricSizes()) {
            const QString n = QString::fromUtf8(m.name);
            if (m.insertLen > 0)
                presets->push_back({QString::fromUtf8("Einschmelzmutter %1").arg(n), 0, m.insertHole, m.insertLen + 1.0, 0, 0, 0, false,
                                    QString::fromUtf8("Aufnahme Ø %1 mm, %2 mm tief (Einsatz %3 mm lang + 1 mm). Richtwerte – je nach Hersteller anpassen.")
                                        .arg(QLocale(QLocale::German).toString(m.insertHole), QLocale(QLocale::German).toString(m.insertLen + 1.0),
                                             QLocale(QLocale::German).toString(m.insertLen))});
        }
        for (const auto& m : fw::metricSizes())
            presets->push_back({QString::fromUtf8("Durchgangsbohrung %1").arg(QString::fromUtf8(m.name)), 0, m.clearance, 10, 0, 0, 0, true,
                                QString::fromUtf8("ISO 273 mittel: Ø %1 mm").arg(QLocale(QLocale::German).toString(m.clearance))});
        for (const auto& m : fw::metricSizes())
            presets->push_back({QString::fromUtf8("Zylinderschraube %1 versenkt (ISO 4762)").arg(QString::fromUtf8(m.name)), 1, m.clearance, 10,
                                m.headD + 1.0, m.headK + 0.4, 0, true,
                                QString::fromUtf8("Senkung Ø %1 mm, %2 mm tief für den Kopf").arg(QLocale(QLocale::German).toString(m.headD + 1.0),
                                                                                                  QLocale(QLocale::German).toString(m.headK + 0.4))});
        for (const auto& m : fw::metricSizes())
            presets->push_back({QString::fromUtf8("Senkschraube %1 (ISO 10642)").arg(QString::fromUtf8(m.name)), 2, m.clearance, 10, 0, 0, m.cskD + 0.4, true,
                                QString::fromUtf8("Kegelsenkung 90°, Ø %1 mm").arg(QLocale(QLocale::German).toString(m.cskD + 0.4))});
        for (const auto& m : fw::metricSizes())
            presets->push_back({QString::fromUtf8("Muttertasche %1 (ISO 4032)").arg(QString::fromUtf8(m.name)), 3, m.clearance, 10,
                                m.nutS + 0.3, m.nutM + 0.3, 0, true,
                                QString::fromUtf8("Sechskant SW %1 mm, %2 mm tief, dazu Durchgangsbohrung").arg(QLocale(QLocale::German).toString(m.nutS + 0.3),
                                                                                                             QLocale(QLocale::German).toString(m.nutM + 0.3))});
        for (auto [md, mh] : {std::pair{5.0, 2.0}, {6.0, 3.0}, {8.0, 2.0}, {8.0, 3.0}, {10.0, 2.0}, {10.0, 3.0}, {12.0, 3.0}, {15.0, 3.0}, {20.0, 3.0}})
            presets->push_back({QString::fromUtf8("Magnet %1 × %2").arg(QLocale(QLocale::German).toString(md), QLocale(QLocale::German).toString(mh)), 0,
                                md + 0.2, mh + 0.2, 0, 0, 0, false, QString::fromUtf8("Tasche Ø %1 mm, %2 mm tief (je 0,2 mm Luft)")
                                    .arg(QLocale(QLocale::German).toString(md + 0.2), QLocale(QLocale::German).toString(mh + 0.2))});
        for (const auto& pr : *presets) norm->addItem(pr.text);
        norm->setToolTip(QString::fromUtf8("Normteil wählen: setzt Typ, Durchmesser und Tiefe passend für den 3D-Druck"));
        auto* normInfo = new QLabel;
        normInfo->setWordWrap(true);
        normInfo->setStyleSheet("color: #5a6270;");
        type->addRow("Normteil", norm);
        type->addRow("", normInfo);
        auto* kindGroup = new QButtonGroup(m_panel);
        type->addRow("Senkung", PropertyPanel::choiceRow(kindGroup,
            {{holeTypeIcon(0), "Keine"}, {holeTypeIcon(1), "Senkung"}, {holeTypeIcon(2), "Kegelsenkung"}, {holeTypeIcon(3), "Muttertasche"}},
            static_cast<int>(h->kind)));
        auto* dia = paramEdit(f, "dia", h->diameter, "mm", evaluator());
        type->addRow("Durchmesser", dia);
        auto* cbd = paramEdit(f, "cbd", h->cbDiameter, "mm", evaluator());
        auto* cbdepth = paramEdit(f, "cbdepth", h->cbDepth, "mm", evaluator());
        auto* csd = paramEdit(f, "csd", h->csDiameter, "mm", evaluator());
        auto* csangle = paramEdit(f, "csangle", h->csAngle, QString::fromUtf8("°"), evaluator());
        type->addRow("Senkungs-Ø", cbd);
        type->addRow("Senkungstiefe", cbdepth);
        type->addRow("Kegelsenkungs-Ø", csd);
        type->addRow("Kegelwinkel", csangle);
        auto* exitBox = new QCheckBox(QString::fromUtf8("Muttertasche an der Austrittsseite"));
        exitBox->setChecked(h->exitPocket);
        exitBox->setToolTip(QString::fromUtf8("Sechskanttasche dort, wo die Bohrung den Körper verlässt (nur bei „Durch alle“)"));
        type->addRow("", exitBox);
        auto* exitW = new QDoubleSpinBox;
        exitW->setRange(1, 60);
        exitW->setDecimals(2);
        exitW->setSuffix(" mm");
        exitW->setValue(h->exitWidth);
        auto* exitD = new QDoubleSpinBox;
        exitD->setRange(0.2, 60);
        exitD->setDecimals(2);
        exitD->setSuffix(" mm");
        exitD->setValue(h->exitDepth);
        type->addRow(QString::fromUtf8("Tasche SW"), exitW);
        type->addRow("Taschentiefe", exitD);

        auto* beh = m_panel->addSection("Verhalten");
        auto* endGroup = new QButtonGroup(m_panel);
        beh->addRow("Abschluss", PropertyPanel::choiceRow(endGroup,
            {{textIcon("|-|"), "Abstand"}, {textIcon(QString::fromUtf8("⇣")), "Durch alle"}}, h->throughAll ? 1 : 0));
        auto* depth = paramEdit(f, "depth", h->depth, "mm", evaluator());
        beh->addRow("Tiefe", depth);
        auto* tipGroup = new QButtonGroup(m_panel);
        beh->addRow("Bohrspitze", PropertyPanel::choiceRow(tipGroup,
            {{textIcon("_"), "Flach"}, {textIcon("V"), QString::fromUtf8("118°")}}, h->tipAngle > 0 ? 1 : 0));

        auto* fitSec = m_panel->addSection("Passung");
        auto* fitBox = new QComboBox;
        for (int i = 0; i <= 4; ++i) fitBox->addItem(QString::fromUtf8(fw::fitName(static_cast<fw::FitKind>(i))));
        fitBox->setCurrentIndex(static_cast<int>(h->fit));
        fitBox->setToolTip(QString::fromUtf8("Bohrung für ein Gegenstück (Bolzen, Welle, Lager) um das Spiel größer bohren.\n"
                                             "Die Werte stimmt Prüfen › Kalibrieren › Passung auf deinen Drucker ab."));
        fitSec->addRow("Art", fitBox);
        auto* fitClr = new QDoubleSpinBox;
        fitClr->setRange(0, 3);
        fitClr->setDecimals(2);
        fitClr->setSingleStep(0.05);
        fitClr->setSuffix(" mm");
        fitClr->setValue(h->fit == fw::FitKind::None ? 0.0 : h->fitClearance);
        fitClr->setToolTip(QString::fromUtf8("Spiel im Durchmesser"));
        fitSec->addRow("Spiel (Ø)", fitClr);
        auto* fitInfo = new QLabel;
        fitSec->addRow("Gebohrt", fitInfo);

        auto layoutRows = [=] {
            const int k = kindGroup->checkedId();
            const auto fk = static_cast<fw::FitKind>(fitBox->currentIndex());
            fitSec->setRowVisible(fitClr, fk != fw::FitKind::None);
            fitSec->setRowVisible(fitInfo, fk != fw::FitKind::None);
            fitClr->setEnabled(fk == fw::FitKind::Custom);
            fitInfo->setText(QString::fromUtf8("Ø %1 mm").arg(QLocale(QLocale::German).toString(h->drillDiameter(), 'f', 2)));
            type->setRowVisible(cbd, k == 1 || k == 3);
            type->setRowVisible(cbdepth, k == 1 || k == 3);
            type->setRowVisible(normInfo, !normInfo->text().isEmpty());
            type->setRowVisible(csd, k == 2);
            type->setRowVisible(csangle, k == 2);
            type->setRowVisible(exitW, exitBox->isChecked());
            type->setRowVisible(exitD, exitBox->isChecked());
            const bool through = endGroup->checkedId() == 1;
            beh->setRowVisible(depth, !through);
            for (auto* b : tipGroup->buttons()) b->setEnabled(!through);
            centers->setText(QString::number(h->centers().size()));
        };
        auto apply = [this, h, f, sk, sketchBox, flip, kindGroup, dia, cbd, cbdepth, csd, csangle, endGroup, depth, tipGroup, fitBox, fitClr, exitBox, exitW, exitD, layoutRows] {
            h->exitPocket = exitBox->isChecked();
            h->exitWidth = exitW->value();
            h->exitDepth = exitD->value();
            const int si = sketchBox->currentIndex();
            if (si >= 0 && si < static_cast<int>(sk.size())) h->setSketch(sk[static_cast<size_t>(si)]);
            h->flip = flip->isChecked();
            h->kind = static_cast<fw::HoleFeature::Kind>(kindGroup->checkedId());
            h->throughAll = endGroup->checkedId() == 1;
            h->diameter = dia->value();
            h->cbDiameter = cbd->value();
            h->cbDepth = cbdepth->value();
            h->csDiameter = csd->value();
            h->csAngle = csangle->value();
            h->depth = depth->value();
            h->tipAngle = tipGroup->checkedId() == 1 ? 118.0 : 0.0;
            h->fit = static_cast<fw::FitKind>(fitBox->currentIndex());
            h->fitClearance = fitClr->value();
            storeExpr(f, "dia", dia); storeExpr(f, "cbd", cbd); storeExpr(f, "cbdepth", cbdepth);
            storeExpr(f, "csd", csd); storeExpr(f, "csangle", csangle); storeExpr(f, "depth", depth);
            layoutRows();
            schedulePreview();
        };
        connect(sketchBox, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(flip, &QCheckBox::toggled, m_panel, apply);
        for (auto* g : {kindGroup, endGroup, tipGroup}) connect(g, &QButtonGroup::idClicked, m_panel, apply);
        for (auto* e : {dia, cbd, cbdepth, csd, csangle, depth}) connect(e, &ValueEdit::valueEdited, m_panel, apply);
        connect(fitBox, &QComboBox::currentIndexChanged, m_panel, [fitBox, fitClr, apply] {
            const auto fk = static_cast<fw::FitKind>(fitBox->currentIndex());
            if (fk != fw::FitKind::Custom) {
                QSignalBlocker b(fitClr);
                fitClr->setValue(fw::fitDefaults().of(fk));
            }
            apply();
        });
        connect(fitClr, &QDoubleSpinBox::valueChanged, m_panel, apply);
        connect(exitBox, &QCheckBox::toggled, m_panel, apply);
        connect(exitW, &QDoubleSpinBox::valueChanged, m_panel, apply);
        connect(exitD, &QDoubleSpinBox::valueChanged, m_panel, apply);
        connect(norm, &QComboBox::currentIndexChanged, m_panel, [=](int i) {
            if (i <= 0 || i > static_cast<int>(presets->size())) { normInfo->clear(); layoutRows(); return; }
            const Preset& pr = (*presets)[static_cast<size_t>(i - 1)];
            kindGroup->button(pr.kind)->setChecked(true);
            dia->setValue(pr.dia);
            depth->setValue(pr.depth);
            if (pr.kind == 1 || pr.kind == 3) { cbd->setValue(pr.cbd); cbdepth->setValue(pr.cbdepth); }
            if (pr.kind == 2) { csd->setValue(pr.csd); csangle->setValue(90); }
            endGroup->button(pr.through ? 1 : 0)->setChecked(true);
            tipGroup->button(0)->setChecked(true); // flacher Grund: Einsatz bzw. Magnet liegt plan auf
            {
                QSignalBlocker b(fitBox);
                fitBox->setCurrentIndex(0);
            }
            normInfo->setText(pr.tip);
            apply();
        });
        layoutRows();
        m_editDistance = dia; // erhaelt den Fokus
        return true;
    }

    if (auto fl = std::dynamic_pointer_cast<fw::FlangeFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Flange), QString::fromUtf8("Lasche  ›  %1").arg(name));
        auto* sec = m_panel->addSection("Kanten");
        m_edgeCount = new QLabel;
        sec->addRow("Gewählt", m_edgeCount);
        auto* clear = new QPushButton("Auswahl aufheben");
        sec->addRow("", clear);
        auto* form = m_panel->addSection("Form");
        auto* len = paramEdit(f, "size", fl->size, "mm", evaluator());
        form->addRow(QString::fromUtf8("Länge"), len);
        auto* ang = paramEdit(f, "a", fl->angle, QString::fromUtf8("°"), evaluator());
        form->addRow("Winkel", ang);
        auto* flip = new QCheckBox(QString::fromUtf8("Zur anderen Seite biegen"));
        flip->setChecked(fl->flip);
        form->addRow("", flip);
        auto* bend = m_panel->addSection("Biegung");
        auto* rad = paramEdit(f, "r", fl->radius, "mm", evaluator());
        bend->addRow("Innenradius", rad);
        auto* kf = new QDoubleSpinBox;
        kf->setRange(0, 1);
        kf->setDecimals(2);
        kf->setSingleStep(0.01);
        kf->setValue(fl->kFactor);
        kf->setToolTip(QString::fromUtf8("Lage der neutralen Faser (0 = innen, 0,5 = Mitte). Stahl/Alu meist 0,33–0,44."));
        bend->addRow("K-Faktor", kf);
        auto apply = [this, fl, f, len, ang, rad, kf, flip] {
            fl->size = len->value();
            fl->angle = ang->value();
            fl->radius = rad->value();
            fl->kFactor = kf->value();
            fl->flip = flip->isChecked();
            storeExpr(f, "size", len);
            storeExpr(f, "a", ang);
            storeExpr(f, "r", rad);
            QSettings().setValue("blech/radius", fl->radius);
            schedulePreview();
        };
        connect(clear, &QPushButton::clicked, m_panel, [this, fl] { fl->edges.clear(); previewFeature(); });
        for (ValueEdit* v : {len, ang, rad}) connect(v, &ValueEdit::valueEdited, m_panel, apply);
        connect(kf, &QDoubleSpinBox::valueChanged, m_panel, apply);
        connect(flip, &QCheckBox::toggled, m_panel, apply);
        m_editDistance = nullptr;
        return true;
    }

    if (auto e = std::dynamic_pointer_cast<fw::EdgeFeature>(f)) {
        const bool fillet = f->type() == fw::FeatureType::Fillet;
        m_panel->begin(makeIcon(fillet ? Icon::Fillet : Icon::Chamfer),
                       QString::fromUtf8("%1  ›  %2").arg(fillet ? "Rundung" : "Fase", name));
        auto* sec = m_panel->addSection("Kanten");
        m_edgeCount = new QLabel;
        sec->addRow("Gewählt", m_edgeCount);
        auto* clear = new QPushButton("Auswahl aufheben");
        sec->addRow("", clear);
        auto* size = paramEdit(f, "size", e->size, "mm", evaluator());
        sec->addRow(fillet ? "Radius" : "Abstand", size);
        connect(clear, &QPushButton::clicked, m_panel, [this, e] { e->edges.clear(); previewFeature(); });
        connect(size, &ValueEdit::valueEdited, m_panel, [this, e, f, size] {
            e->size = size->value();
            storeExpr(f, "size", size);
            schedulePreview();
        });
        m_editDistance = nullptr;
        return true;
    }

    if (auto dr = std::dynamic_pointer_cast<fw::DraftFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Draft), QString::fromUtf8("Flächenverjüngung  ›  %1").arg(name));
        auto* sec = m_panel->addSection("Flächen");
        m_edgeCount = new QLabel;
        sec->addRow("Gewählt", m_edgeCount);
        auto* clear = new QPushButton("Auswahl aufheben");
        sec->addRow("", clear);
        auto* beh = m_panel->addSection("Zugrichtung");
        auto* plane = new QComboBox;
        std::vector<fw::GeomRef> refs;
        for (int i = 0; i < 3; ++i) {
            plane->addItem(makeIcon(Icon::WorkPlane), QString::fromUtf8(fw::originPlaneName(i)));
            refs.push_back(fw::GeomRef::originRef(i));
        }
        for (const auto& o : m_doc.features()) {
            if (o == f) break;
            if (o->type() != fw::FeatureType::WorkPlane) continue;
            plane->addItem(makeIcon(Icon::WorkPlane), QString::fromStdString(o->name()));
            refs.push_back(fw::GeomRef::workRef(o));
        }
        for (size_t i = 0; i < refs.size(); ++i) {
            const auto& r = refs[i];
            if (r.kind == dr->fixedPlane.kind && r.origin == dr->fixedPlane.origin && r.work == dr->fixedPlane.work)
                plane->setCurrentIndex(static_cast<int>(i));
        }
        plane->setToolTip(QString::fromUtf8("Feste Ebene: dort bleiben die Flächen stehen, ihre Normale ist die Zugrichtung"));
        beh->addRow("Feste Ebene", plane);
        auto* flip = new QCheckBox("Richtung umkehren");
        flip->setChecked(dr->flip);
        beh->addRow("", flip);
        auto* a = paramEdit(f, "a", dr->angle, QString::fromUtf8("°"), evaluator());
        beh->addRow("Winkel", a);
        connect(clear, &QPushButton::clicked, m_panel, [this, dr] { dr->faces.clear(); previewFeature(); });
        auto apply = [this, dr, f, a, plane, refs, flip] {
            dr->angle = a->value();
            storeExpr(f, "a", a);
            if (plane->currentIndex() >= 0) dr->fixedPlane = refs[static_cast<size_t>(plane->currentIndex())];
            dr->flip = flip->isChecked();
            schedulePreview();
        };
        connect(a, &ValueEdit::valueEdited, m_panel, apply);
        connect(plane, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(flip, &QCheckBox::toggled, m_panel, apply);
        m_editDistance = a;
        return true;
    }

    if (auto rb = std::dynamic_pointer_cast<fw::RibFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Rib), QString::fromUtf8("Rippe  ›  %1").arg(name));
        auto* in = m_panel->addSection("Eingabegeometrie");
        auto* profile = new QComboBox;
        auto sks = sketches();
        for (size_t i = 0; i < sks.size(); ++i) {
            profile->addItem(makeIcon(Icon::Sketch), QString::fromStdString(sks[i]->name()));
            if (sks[i] == rb->sketch) profile->setCurrentIndex(static_cast<int>(i));
        }
        in->addRow("Profil", profile);
        auto* beh = m_panel->addSection("Verhalten");
        auto* dirGroup = new QButtonGroup(m_panel);
        beh->addRow("Richtung", PropertyPanel::choiceRow(dirGroup,
            {{directionIcon(0), QString::fromUtf8("Parallel zur Skizzenebene (Dicke quer zur Skizze)")},
             {directionIcon(1), QString::fromUtf8("Senkrecht zur Skizzenebene (Dicke in der Skizze)")}}, static_cast<int>(rb->direction)));
        auto* t = paramEdit(f, "t", rb->thickness, "mm", evaluator());
        beh->addRow("Dicke", t);
        auto apply = [this, rb, f, t, dirGroup, profile] {
            auto all = sketches();
            if (profile->currentIndex() >= 0 && profile->currentIndex() < static_cast<int>(all.size()))
                rb->sketch = all[static_cast<size_t>(profile->currentIndex())];
            rb->thickness = t->value();
            rb->direction = static_cast<fw::RibFeature::Direction>(dirGroup->checkedId());
            storeExpr(f, "t", t);
            schedulePreview();
        };
        connect(profile, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(t, &ValueEdit::valueEdited, m_panel, apply);
        connect(dirGroup, &QButtonGroup::idClicked, m_panel, apply);
        m_editDistance = t;
        return true;
    }

    if (auto sh = std::dynamic_pointer_cast<fw::ShellFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Shell), QString::fromUtf8("Wandung  ›  %1").arg(name));
        auto* sec = m_panel->addSection("Flächen entfernen");
        m_edgeCount = new QLabel;
        sec->addRow("Gewählt", m_edgeCount);
        auto* clear = new QPushButton("Auswahl aufheben");
        sec->addRow("", clear);
        auto* beh = m_panel->addSection("Verhalten");
        auto* dirGroup = new QButtonGroup(m_panel);
        beh->addRow("Richtung", PropertyPanel::choiceRow(dirGroup,
            {{directionIcon(1), "Innen"}, {directionIcon(0), QString::fromUtf8("Außen")}}, sh->outside ? 1 : 0));
        auto* t = paramEdit(f, "t", sh->thickness, "mm", evaluator());
        beh->addRow("Dicke", t);
        connect(clear, &QPushButton::clicked, m_panel, [this, sh] { sh->faces.clear(); previewFeature(); });
        auto apply = [this, sh, f, t, dirGroup] {
            sh->thickness = t->value();
            sh->outside = dirGroup->checkedId() == 1;
            storeExpr(f, "t", t);
            schedulePreview();
        };
        connect(t, &ValueEdit::valueEdited, m_panel, apply);
        connect(dirGroup, &QButtonGroup::idClicked, m_panel, apply);
        m_editDistance = t;
        return true;
    }

    if (auto fi = std::dynamic_pointer_cast<fw::FitFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Clearance), QString::fromUtf8("Passung  ›  %1").arg(name));
        auto* sec = m_panel->addSection(QString::fromUtf8("Flächen"));
        m_edgeCount = new QLabel;
        sec->addRow("Gewählt", m_edgeCount);
        auto* clear = new QPushButton(QString::fromUtf8("Auswahl leeren"));
        sec->addRow("", clear);
        auto* fit = m_panel->addSection("Passung");
        auto* kindBox = new QComboBox;
        for (int i = 1; i <= 4; ++i) kindBox->addItem(QString::fromUtf8(fw::fitName(static_cast<fw::FitKind>(i))));
        kindBox->setCurrentIndex(std::max(0, static_cast<int>(fi->kind) - 1));
        fit->addRow("Art", kindBox);
        auto* clr = paramEdit(f, "c", fi->clearance, "mm", evaluator());
        clr->setToolTip(QString::fromUtf8("Spiel im Durchmesser: Bohrungen werden so viel größer, Bolzen so viel kleiner.\n"
                                          "Werden beide Teile gedruckt, das Spiel nur an einem davon zugeben."));
        fit->addRow("Spiel (Ø)", clr);
        auto* hint = new QLabel(QString::fromUtf8("Werte abstimmen: Prüfen › Kalibrieren › Passung"));
        hint->setWordWrap(true);
        hint->setStyleSheet("color: palette(mid);");
        fit->addRow(hint);
        auto layoutRows = [kindBox, clr] {
            clr->setEnabled(static_cast<fw::FitKind>(kindBox->currentIndex() + 1) == fw::FitKind::Custom);
        };
        auto apply = [this, fi, f, kindBox, clr, layoutRows] {
            fi->kind = static_cast<fw::FitKind>(kindBox->currentIndex() + 1);
            fi->clearance = clr->value();
            storeExpr(f, "c", clr);
            layoutRows();
            schedulePreview();
        };
        connect(kindBox, &QComboBox::currentIndexChanged, m_panel, [kindBox, clr, apply] {
            const auto k = static_cast<fw::FitKind>(kindBox->currentIndex() + 1);
            if (k != fw::FitKind::Custom) clr->setValue(fw::fitDefaults().of(k));
            apply();
        });
        connect(clr, &ValueEdit::valueEdited, m_panel, apply);
        connect(clear, &QPushButton::clicked, m_panel, [this, fi] { fi->faces.clear(); previewFeature(); });
        layoutRows();
        m_editDistance = nullptr;
        return true;
    }

    if (auto th = std::dynamic_pointer_cast<fw::ThreadFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Thread), QString::fromUtf8("Gewinde  ›  %1").arg(name));
        auto* loc = m_panel->addSection("Position");
        m_edgeCount = new QLabel;
        loc->addRow("Fläche", m_edgeCount);
        auto* fullLen = new QCheckBox(QString::fromUtf8("Ganze Länge"));
        fullLen->setChecked(th->length <= 0);
        loc->addRow("", fullLen);
        auto* len = paramEdit(f, "len", th->length > 0 ? th->length : 10.0, "mm", evaluator());
        len->setEnabled(th->length > 0);
        loc->addRow(QString::fromUtf8("Länge"), len);
        auto* off = paramEdit(f, "off", th->offset, "mm", evaluator());
        loc->addRow("Versatz", off);
        auto* flipStart = new QCheckBox(QString::fromUtf8("Am anderen Ende beginnen"));
        flipStart->setChecked(th->flipStart);
        loc->addRow("", flipStart);

        auto* spec = m_panel->addSection("Gewinde");
        auto* fam = new QComboBox;
        for (int i = 0; i < 4; ++i) fam->addItem(QString::fromUtf8(fw::threadFamilyName(static_cast<fw::ThreadFamily>(i))));
        fam->setCurrentIndex(static_cast<int>(th->family));
        spec->addRow("Art", fam);
        auto* sizeBox = new QComboBox;
        auto fillSizes = [sizeBox](fw::ThreadFamily fm, const std::string& current) {
            QSignalBlocker b(sizeBox);
            sizeBox->clear();
            sizeBox->addItem(QString::fromUtf8("Automatisch (nach Durchmesser)"), QString());
            for (const auto& z : fw::threadSizes(fm)) {
                const QString n = QString::fromStdString(z.name);
                sizeBox->addItem(QString::fromUtf8("%1  (P %2)").arg(n).arg(QLocale(QLocale::German).toString(z.pitch, 'g', 3)), n);
            }
            const int i = sizeBox->findData(QString::fromStdString(current));
            sizeBox->setCurrentIndex(i < 0 ? 0 : i);
        };
        fillSizes(th->family, th->size);
        spec->addRow(QString::fromUtf8("Größe"), sizeBox);
        auto* pitch = new QDoubleSpinBox;
        pitch->setRange(0, 20);
        pitch->setDecimals(3);
        pitch->setSingleStep(0.25);
        pitch->setSuffix(" mm");
        pitch->setSpecialValueText("Norm");
        pitch->setValue(th->pitch);
        spec->addRow("Steigung", pitch);
        auto* left = new QCheckBox("Linksgewinde");
        left->setChecked(th->leftHand);
        spec->addRow("", left);

        auto* print = m_panel->addSection("Ausführung");
        auto* mode = new QComboBox;
        mode->addItem(QString::fromUtf8("Normprofil (passt zu Metallteilen)"));
        mode->addItem(QString::fromUtf8("Druckoptimiert (45°-Flanken, beide Teile drucken)"));
        mode->addItem(QString::fromUtf8("Nur Kernloch / Bolzen zum Schneiden"));
        mode->setCurrentIndex(static_cast<int>(th->mode));
        print->addRow(mode);
        auto* clr = paramEdit(f, "c", th->clearance, "mm", evaluator());
        clr->setToolTip(QString::fromUtf8("Spiel je Seite zum Gegenstück (gedruckt: 0,1–0,25 mm)"));
        print->addRow(QString::fromUtf8("Spiel je Seite"), clr);

        auto apply = [this, th, f, fullLen, len, off, flipStart, fam, sizeBox, pitch, left, mode, clr] {
            len->setEnabled(!fullLen->isChecked());
            th->length = fullLen->isChecked() ? 0.0 : len->value();
            th->offset = off->value();
            th->flipStart = flipStart->isChecked();
            th->family = static_cast<fw::ThreadFamily>(fam->currentIndex());
            th->size = sizeBox->currentData().toString().toStdString();
            th->pitch = pitch->value();
            th->leftHand = left->isChecked();
            th->mode = static_cast<fw::ThreadFeature::Mode>(mode->currentIndex());
            th->clearance = clr->value();
            storeExpr(f, "len", len);
            storeExpr(f, "off", off);
            storeExpr(f, "c", clr);
            schedulePreview();
        };
        connect(fam, &QComboBox::currentIndexChanged, m_panel, [fillSizes, fam, apply] {
            fillSizes(static_cast<fw::ThreadFamily>(fam->currentIndex()), std::string());
            apply();
        });
        connect(fullLen, &QCheckBox::toggled, m_panel, apply);
        connect(flipStart, &QCheckBox::toggled, m_panel, apply);
        connect(left, &QCheckBox::toggled, m_panel, apply);
        connect(sizeBox, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(mode, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(pitch, &QDoubleSpinBox::valueChanged, m_panel, apply);
        for (ValueEdit* e : {len, off, clr}) connect(e, &ValueEdit::valueEdited, m_panel, apply);
        m_editDistance = nullptr;
        return true;
    }

    if (auto p = std::dynamic_pointer_cast<fw::PatternFeature>(f)) {
        const bool circ = p->kind == fw::PatternFeature::Kind::Circular;
        m_panel->begin(makeIcon(circ ? Icon::CircPattern : Icon::RectPattern),
                       QString::fromUtf8("Muster  ›  %1").arg(name));
        auto* src = m_panel->addSection("Features");
        auto* list = featureList(f, p->sources);
        src->addRow(list);
        std::function<void()> apply;
        if (circ) {
            auto* sec = m_panel->addSection("Platzierung");
            auto* axis = axisCombo(p->axis);
            const auto waxes = workFeaturesBefore(f, fw::FeatureType::WorkAxis);
            for (const auto& w : waxes) {
                axis->addItem(makeIcon(Icon::WorkAxis), QString::fromStdString(w->name()));
                if (w == p->workAxis) axis->setCurrentIndex(axis->count() - 1);
            }
            sec->addRow("Drehachse", axis);
            auto* count = new QSpinBox;
            count->setRange(2, 360);
            count->setValue(p->count);
            sec->addRow("Anzahl", count);
            auto* angle = paramEdit(f, "angle", p->angle, QString::fromUtf8("°"), evaluator());
            sec->addRow("Winkel", angle);
            apply = [this, p, f, list, axis, count, angle, checkedFeatures, waxes] {
                p->sources = checkedFeatures(list);
                const int ai = axis->currentIndex();
                p->workAxis = ai >= 3 ? waxes[static_cast<size_t>(ai - 3)] : nullptr;
                if (ai < 3) p->axis = static_cast<fw::WorldAxis>(ai);
                p->count = count->value();
                p->angle = angle->value();
                storeExpr(f, "angle", angle);
                schedulePreview();
            };
            connect(axis, &QComboBox::currentIndexChanged, m_panel, apply);
            connect(count, &QSpinBox::valueChanged, m_panel, apply);
            connect(angle, &ValueEdit::valueEdited, m_panel, apply);
        } else {
            auto direction = [&](const QString& title, fw::WorldAxis a, bool flipped, int n, const std::string& key, double s) {
                auto* sec = m_panel->addSection(title);
                auto* axis = axisCombo(a);
                auto* flip = new QCheckBox("Umkehren");
                flip->setChecked(flipped);
                auto* row = new QWidget;
                auto* hl = new QHBoxLayout(row);
                hl->setContentsMargins(0, 0, 0, 0);
                hl->addWidget(axis, 1);
                hl->addWidget(flip);
                sec->addRow("Richtung", row);
                auto* count = new QSpinBox;
                count->setRange(1, 500);
                count->setValue(n);
                sec->addRow("Anzahl", count);
                auto* spacing = paramEdit(f, key, s, "mm", evaluator());
                sec->addRow("Abstand", spacing);
                return std::make_tuple(sec, axis, flip, count, spacing);
            };
            auto [sec1, axis1, flip1, count1, sp1] = direction("Richtung 1", p->dir1, p->flip1, p->count1, "s1", p->spacing1);
            auto* use2 = new QCheckBox("Richtung 2 verwenden");
            use2->setChecked(p->useDir2);
            sec1->addRow("", use2);
            auto [sec2, axis2, flip2, count2, sp2] = direction("Richtung 2", p->dir2, p->flip2, p->count2, "s2", p->spacing2);
            for (QWidget* w : {static_cast<QWidget*>(axis2), static_cast<QWidget*>(flip2), static_cast<QWidget*>(count2), static_cast<QWidget*>(sp2)})
                w->setEnabled(p->useDir2);
            apply = [this, p, f, list, axis1 = axis1, flip1 = flip1, count1 = count1, sp1 = sp1, use2,
                     axis2 = axis2, flip2 = flip2, count2 = count2, sp2 = sp2, checkedFeatures] {
                p->sources = checkedFeatures(list);
                p->dir1 = static_cast<fw::WorldAxis>(axis1->currentIndex());
                p->flip1 = flip1->isChecked();
                p->count1 = count1->value();
                p->spacing1 = sp1->value();
                p->useDir2 = use2->isChecked();
                p->dir2 = static_cast<fw::WorldAxis>(axis2->currentIndex());
                p->flip2 = flip2->isChecked();
                p->count2 = count2->value();
                p->spacing2 = sp2->value();
                for (QWidget* w : {static_cast<QWidget*>(axis2), static_cast<QWidget*>(flip2), static_cast<QWidget*>(count2), static_cast<QWidget*>(sp2)})
                    w->setEnabled(p->useDir2);
                storeExpr(f, "s1", sp1);
                storeExpr(f, "s2", sp2);
                schedulePreview();
            };
            for (auto* c : {axis1, axis2}) connect(c, &QComboBox::currentIndexChanged, m_panel, apply);
            for (auto* c : {flip1, flip2, use2}) connect(c, &QCheckBox::toggled, m_panel, apply);
            for (auto* c : {count1, count2}) connect(c, &QSpinBox::valueChanged, m_panel, apply);
            for (auto* c : {sp1, sp2}) connect(c, &ValueEdit::valueEdited, m_panel, apply);
        }
        connect(list, &QListWidget::itemChanged, m_panel, apply);
        return true;
    }

    if (auto mf = std::dynamic_pointer_cast<fw::MirrorFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Mirror), QString::fromUtf8("Spiegeln  ›  %1").arg(name));
        auto* src = m_panel->addSection("Eingabe");
        auto* modeGroup = new QButtonGroup(m_panel);
        src->addRow("Spiegeln", PropertyPanel::choiceRow(modeGroup,
            {{makeIcon(Icon::Extrude), "Features"}, {makeIcon(Icon::Mirror), QString::fromUtf8("Volumenkörper")}},
            mf->sources.empty() ? 1 : 0));
        auto* list = featureList(f, mf->sources);
        list->setEnabled(!mf->sources.empty());
        src->addRow(list);
        auto* plane = new QComboBox;
        plane->addItems({"XY-Ebene", "XZ-Ebene", "YZ-Ebene"});
        plane->setCurrentIndex(mf->plane);
        const auto wplanes = workFeaturesBefore(f, fw::FeatureType::WorkPlane);
        for (const auto& w : wplanes) {
            plane->addItem(makeIcon(Icon::WorkPlane), QString::fromStdString(w->name()));
            if (w == mf->workPlane) plane->setCurrentIndex(plane->count() - 1);
        }
        src->addRow("Spiegelebene", plane);
        auto apply = [this, mf, list, modeGroup, plane, checkedFeatures, wplanes] {
            const bool body = modeGroup->checkedId() == 1;
            list->setEnabled(!body);
            const int pi = plane->currentIndex();
            mf->workPlane = pi >= 3 ? wplanes[static_cast<size_t>(pi - 3)] : nullptr;
            if (pi < 3) mf->plane = pi;
            if (body) {
                mf->sources.clear();
            } else {
                auto chosen = checkedFeatures(list);
                if (chosen.empty()) {
                    m_panel->setMessage(QString::fromUtf8("Mindestens ein Feature anhaken."), true);
                    return;
                }
                mf->sources = chosen;
            }
            schedulePreview();
        };
        connect(modeGroup, &QButtonGroup::idClicked, m_panel, apply);
        connect(list, &QListWidget::itemChanged, m_panel, apply);
        connect(plane, &QComboBox::currentIndexChanged, m_panel, apply);
        return true;
    }
    return false;
}

void MainWindow::clearEdgeSelection()
{
    const auto& ctx = m_view->context();
    if (!ctx.IsNull()) {
        if (!m_edgeBaseAis.IsNull()) ctx->Remove(m_edgeBaseAis, false);
        if (!m_edgeSelAis.IsNull()) ctx->Remove(m_edgeSelAis, false);
    }
    m_edgeBaseAis.Nullify();
    m_edgeSelAis.Nullify();
    m_edgeCount = nullptr;
}

// Gewaehlte Kanten bzw. Flaechen des Feature in Bearbeitung (Rundung/Fase bzw. Wandung)
std::vector<gp_Pnt>* MainWindow::pickPoints() const
{
    if (auto e = std::dynamic_pointer_cast<fw::EdgeFeature>(m_editFeature)) return &e->edges;
    if (auto sh = std::dynamic_pointer_cast<fw::ShellFeature>(m_editFeature)) return &sh->faces;
    if (auto th = std::dynamic_pointer_cast<fw::ThreadFeature>(m_editFeature)) return &th->faces;
    if (auto fi = std::dynamic_pointer_cast<fw::FitFeature>(m_editFeature)) return &fi->faces;
    if (auto dr = std::dynamic_pointer_cast<fw::DraftFeature>(m_editFeature)) return &dr->faces;
    return nullptr;
}

// Gewaehlte Profilbereiche der Extrusion/Drehung in Bearbeitung
std::vector<gp_Pnt>* MainWindow::regionPicks() const
{
    if (auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(m_editFeature)) return &e->profilePicksRef();
    if (auto r = std::dynamic_pointer_cast<fw::RevolveFeature>(m_editFeature)) return &r->profilePicksRef();
    if (auto em = std::dynamic_pointer_cast<fw::EmbossFeature>(m_editFeature)) return &em->picks;
    if (auto sw = std::dynamic_pointer_cast<fw::SweepFeature>(m_editFeature)) return &sw->picks;
    return nullptr;
}

namespace {
fw::SketchPtr sketchOf(const fw::FeaturePtr& f)
{
    if (auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(f)) return e->sketch();
    if (auto r = std::dynamic_pointer_cast<fw::RevolveFeature>(f)) return r->sketch();
    if (auto em = std::dynamic_pointer_cast<fw::EmbossFeature>(f)) return em->sketch;
    if (auto sw = std::dynamic_pointer_cast<fw::SweepFeature>(f)) return sw->profile;
    return nullptr;
}

// Welche Bereiche sind gewaehlt? (ohne Auswahl: Standard wie beim Berechnen)
std::vector<bool> regionSelection(const std::vector<fw::Sketch::Region>& regs, const std::vector<gp_Pnt>& picks)
{
    std::vector<bool> sel(regs.size(), false);
    for (size_t i = 0; i < regs.size(); ++i) {
        if (picks.empty()) { sel[i] = regs[i].level % 2 == 1; continue; }
        for (const auto& p : picks) {
            BRepClass_FaceClassifier cls(regs[i].face, p, 1e-6);
            if (cls.State() == TopAbs_IN) { sel[i] = true; break; }
        }
    }
    return sel;
}
} // namespace

void MainWindow::showRegionSelection()
{
    std::vector<gp_Pnt>* picks = regionPicks();
    const fw::SketchPtr sk = sketchOf(m_editFeature);
    const auto& ctx = m_view->context();
    clearEdgeSelection();
    if (!picks || !sk || ctx.IsNull()) return;
    std::vector<fw::Sketch::Region> regs;
    try { regs = sk->regions(); } catch (...) { return; }
    if (regs.size() < 2) return; // nur ein Bereich: nichts zu waehlen
    const auto sel = regionSelection(regs, *picks);

    TopoDS_Compound all, chosen;
    BRep_Builder bb;
    bb.MakeCompound(all);
    bb.MakeCompound(chosen);
    for (size_t i = 0; i < regs.size(); ++i) {
        bb.Add(all, regs[i].face);
        if (sel[i]) bb.Add(chosen, regs[i].face);
    }
    if (!m_bodyAis.IsNull()) ctx->Deactivate(m_bodyAis);
    m_edgeBaseAis = new AIS_Shape(all);
    m_edgeBaseAis->SetColor(Quantity_Color(0.95, 0.75, 0.35, Quantity_TOC_sRGB));
    m_edgeBaseAis->SetTransparency(0.75);
    m_edgeBaseAis->Attributes()->SetFaceBoundaryDraw(true); // Bereichsgrenzen sichtbar
    m_edgeBaseAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
    ctx->Display(m_edgeBaseAis, AIS_Shaded, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    m_edgeSelAis = new AIS_Shape(chosen);
    m_edgeSelAis->SetColor(Quantity_Color(0.10, 0.45, 0.95, Quantity_TOC_sRGB));
    m_edgeSelAis->SetTransparency(0.5);
    m_edgeSelAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
    ctx->Display(m_edgeSelAis, AIS_Shaded, -1, false);
    ctx->Deactivate(m_edgeSelAis);
}

bool MainWindow::pickRegion(const Handle(AIS_InteractiveObject)& picked)
{
    std::vector<gp_Pnt>* picks = regionPicks();
    const fw::SketchPtr sk = sketchOf(m_editFeature);
    const auto& ctx = m_view->context();
    if (!picks || !sk || m_edgeBaseAis.IsNull() || picked != m_edgeBaseAis || !ctx->HasDetectedShape()) return false;
    const TopoDS_Shape s = ctx->DetectedShape();
    if (s.ShapeType() != TopAbs_FACE) return false;
    std::vector<fw::Sketch::Region> regs;
    try { regs = sk->regions(); } catch (...) { return false; }
    auto sel = regionSelection(regs, *picks);
    const gp_Pnt p = fw::facePoint(TopoDS::Face(s));
    for (size_t i = 0; i < regs.size(); ++i) {
        BRepClass_FaceClassifier cls(regs[i].face, p, 1e-6);
        if (cls.State() == TopAbs_IN) { sel[i] = !sel[i]; break; }
    }
    picks->clear();
    for (size_t i = 0; i < regs.size(); ++i)
        if (sel[i]) picks->push_back(fw::facePoint(regs[i].face));
    if (picks->empty()) picks->push_back(gp_Pnt(1e9, 1e9, 1e9)); // bewusst nichts gewaehlt
    return true; // Vorschau folgt beim Loslassen
}

void MainWindow::showEdgeSelection()
{
    std::vector<gp_Pnt>* pts = pickPoints();
    const bool faces = std::dynamic_pointer_cast<fw::ShellFeature>(m_editFeature) != nullptr
                       || std::dynamic_pointer_cast<fw::ThreadFeature>(m_editFeature) != nullptr
                       || std::dynamic_pointer_cast<fw::FitFeature>(m_editFeature) != nullptr
                       || std::dynamic_pointer_cast<fw::DraftFeature>(m_editFeature) != nullptr;
    const auto& ctx = m_view->context();
    if (!pts || ctx.IsNull()) return;
    QLabel* count = m_edgeCount;
    clearEdgeSelection();
    m_edgeCount = count;

    // Kanten/Flaechen des Koerpers vor dem Feature waehlbar machen; der Vorschaukoerper selbst nicht
    const TopoDS_Shape base = m_doc.bodyBefore(m_editFeature);
    if (base.IsNull()) return;
    if (!m_bodyAis.IsNull()) ctx->Deactivate(m_bodyAis);
    m_edgeBaseAis = new AIS_Shape(base);
    m_edgeBaseAis->SetColor(Quantity_NOC_GRAY30);
    m_edgeBaseAis->SetWidth(1.5);
    if (faces) {
        ctx->Display(m_edgeBaseAis, AIS_WireFrame, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    } else {
        ctx->Display(m_edgeBaseAis, AIS_WireFrame, AIS_Shape::SelectionMode(TopAbs_EDGE), false);
        // Flaechen ebenfalls waehlbar: sie verdecken Kanten auf der Rueckseite (Klick auf eine Flaeche waehlt nichts)
        ctx->Activate(m_edgeBaseAis, AIS_Shape::SelectionMode(TopAbs_FACE));
    }

    // Auswahl hervorheben
    TopoDS_Compound comp;
    BRep_Builder bb;
    bb.MakeCompound(comp);
    int found = 0;
    if (faces) {
        for (const gp_Pnt& p : *pts) {
            const TopoDS_Shape f = fw::faceAt(base, p, 0.5);
            if (!f.IsNull()) { bb.Add(comp, f); ++found; }
        }
    } else {
        TopTools_IndexedMapOfShape map;
        TopExp::MapShapes(base, TopAbs_EDGE, map);
        for (const gp_Pnt& p : *pts) {
            const TopoDS_Shape v = BRepBuilderAPI_MakeVertex(p).Shape();
            for (int i = 1; i <= map.Extent(); ++i) {
                BRepExtrema_DistShapeShape d(v, map(i));
                if (d.IsDone() && d.Value() < 0.5) { bb.Add(comp, map(i)); ++found; break; }
            }
        }
    }
    if (found) {
        m_edgeSelAis = new AIS_Shape(comp);
        m_edgeSelAis->SetColor(Quantity_Color(0.10, 0.45, 0.95, Quantity_TOC_sRGB));
        if (faces) {
            m_edgeSelAis->SetTransparency(0.45);
            ctx->Display(m_edgeSelAis, AIS_Shaded, -1, false);
        } else {
            m_edgeSelAis->SetWidth(4.0);
            m_edgeSelAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
            ctx->Display(m_edgeSelAis, AIS_WireFrame, -1, false);
        }
    }
    if (m_edgeCount)
        m_edgeCount->setText(faces ? QString::fromUtf8("%1 Fläche(n)").arg(pts->size())
                                   : QString::fromUtf8("%1 Kante(n)").arg(pts->size()));
}

bool MainWindow::pickEdge(const Handle(AIS_InteractiveObject)& picked)
{
    std::vector<gp_Pnt>* pts = pickPoints();
    const bool thread = std::dynamic_pointer_cast<fw::ThreadFeature>(m_editFeature) != nullptr;
    const bool fitPick = std::dynamic_pointer_cast<fw::FitFeature>(m_editFeature) != nullptr;
    const bool faces = thread || fitPick || std::dynamic_pointer_cast<fw::ShellFeature>(m_editFeature) != nullptr
                       || std::dynamic_pointer_cast<fw::DraftFeature>(m_editFeature) != nullptr;
    const auto& ctx = m_view->context();
    if (!pts || m_edgeBaseAis.IsNull() || picked != m_edgeBaseAis || !ctx->HasDetectedShape()) return false;
    const TopoDS_Shape s = ctx->DetectedShape();
    if (s.ShapeType() != (faces ? TopAbs_FACE : TopAbs_EDGE)) return false;
    if (thread) {
        // Gewinde: genau eine Zylinderflaeche
        if (BRepAdaptor_Surface(TopoDS::Face(s)).GetType() != GeomAbs_Cylinder) {
            statusBar()->showMessage(QString::fromUtf8("Bitte eine zylindrische Fläche wählen (Bolzen oder Bohrung)."), 4000);
            return true;
        }
        pts->assign(1, fw::facePoint(TopoDS::Face(s)));
        return true;
    }
    if (fitPick && BRepAdaptor_Surface(TopoDS::Face(s)).GetType() != GeomAbs_Cylinder) {
        statusBar()->showMessage(QString::fromUtf8("Bitte zylindrische Flächen wählen (Bolzen oder Bohrungen)."), 4000);
        return true;
    }
    // Bereits gewaehlt? Dann wieder entfernen
    for (auto it = pts->begin(); it != pts->end(); ++it) {
        BRepExtrema_DistShapeShape d(BRepBuilderAPI_MakeVertex(*it).Shape(), s);
        if (d.IsDone() && d.Value() < (faces ? 0.05 : 0.5)) {
            pts->erase(it);
            return true; // Vorschau folgt beim Loslassen
        }
    }
    pts->push_back(faces ? fw::facePoint(TopoDS::Face(s)) : fw::edgeMidpoint(TopoDS::Edge(s)));
    return true;
}

void MainWindow::cmdEditFeature(const fw::FeaturePtr& f)
{
    if (m_editFeature) return;
    if (auto s = std::dynamic_pointer_cast<fw::Sketch>(f)) {
        enterSketch(s, false);
    } else if (f->type() == fw::FeatureType::Import) {
        statusBar()->showMessage(QString::fromUtf8("Importierte Körper haben keine bearbeitbaren Werte."), 5000);
    } else {
        beginFeatureEdit(f, false, m_doc.toText());
    }
}

namespace {
} // namespace

void MainWindow::beginFeatureEdit(const fw::FeaturePtr& f, bool isNew, const std::string& backup)
{
    if (m_printPreview) setPrintPreview(false);
    m_editFeature = f;
    m_editIsNew = isNew;
    m_editBackup = backup;
    m_editDistance = nullptr;
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_undoAction->setEnabled(false);
    m_redoAction->setEnabled(false);
    m_browser->setEnabled(false);

    auto sk = sketches();
    auto profileCombo = [&](const fw::SketchPtr& current) {
        auto* c = new QComboBox;
        for (const auto& s : sk) c->addItem(makeIcon(Icon::Sketch), QString::fromStdString(s->name()));
        for (size_t i = 0; i < sk.size(); ++i)
            if (sk[i] == current) c->setCurrentIndex(static_cast<int>(i));
        return c;
    };
    auto sketchAt = [this](int i) { auto s = sketches(); return i >= 0 && i < static_cast<int>(s.size()) ? s[static_cast<size_t>(i)] : nullptr; };

    if (auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Extrude), QString::fromUtf8("Extrusion  ›  %1").arg(QString::fromStdString(e->name())));
        auto* in = m_panel->addSection("Eingabegeometrie");
        auto* profile = profileCombo(e->sketch());
        in->addRow("Profil", profile);

        auto* beh = m_panel->addSection("Verhalten");
        auto* dirGroup = new QButtonGroup(m_panel);
        const int dir = e->symmetric() ? 2 : (e->distance() < 0 ? 1 : 0);
        beh->addRow("Richtung", PropertyPanel::choiceRow(dirGroup,
            {{directionIcon(0), "Standard"}, {directionIcon(1), "Umgekehrt"}, {directionIcon(2), "Symmetrisch"}}, dir));
        auto* dist = new ValueEdit("mm", evaluator());
        dist->setExpression(QString::fromStdString(e->distanceRef().expr), std::abs(e->distance()));
        beh->addRow("Abstand A", dist);
        m_editDistance = dist;
        m_editDirGroup = dirGroup;

        auto* out = m_panel->addSection("Ausgabe");
        auto* opGroup = new QButtonGroup(m_panel);
        out->addRow("Boolesch", PropertyPanel::choiceRow(opGroup,
            {{opIcon(fw::BooleanOp::Join), "Verbinden"}, {opIcon(fw::BooleanOp::Cut), "Differenz"},
             {opIcon(fw::BooleanOp::Intersect), "Schnittmenge"}}, static_cast<int>(e->operation())));

        auto apply = [this, e, profile, dirGroup, dist, opGroup, sketchAt] {
            if (auto s = sketchAt(profile->currentIndex())) e->setSketch(s);
            const int d = dirGroup->checkedId();
            e->setDistance(d == 1 ? -dist->value() : dist->value());
            e->distanceRef().expr = dist->expression().toStdString();
            e->setSymmetric(d == 2);
            e->setOperation(static_cast<fw::BooleanOp>(opGroup->checkedId()));
            schedulePreview();
        };
        connect(profile, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(dirGroup, &QButtonGroup::idClicked, m_panel, apply);
        connect(dist, &ValueEdit::valueEdited, m_panel, apply);
        connect(opGroup, &QButtonGroup::idClicked, m_panel, apply);
        m_panel->setMessage(QString::fromUtf8("Tipp: Pfeil im Grafikfenster ziehen, um den Abstand zu ändern."), false);
    } else if (auto r = std::dynamic_pointer_cast<fw::RevolveFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Revolve), QString::fromUtf8("Drehung  ›  %1").arg(QString::fromStdString(r->name())));
        auto* in = m_panel->addSection("Eingabegeometrie");
        auto* profile = profileCombo(r->sketch());
        in->addRow("Profil", profile);
        auto* axis = new QComboBox;
        axis->addItems({"X-Achse der Skizze", "Y-Achse der Skizze"});
        axis->setCurrentIndex(r->axis() == fw::RevolveAxis::SketchX ? 0 : 1);
        in->addRow("Achse", axis);

        auto* beh = m_panel->addSection("Verhalten");
        auto* extentGroup = new QButtonGroup(m_panel);
        const bool full = r->angle() >= 359.999;
        beh->addRow(QString::fromUtf8("Ausdehnung"), PropertyPanel::choiceRow(extentGroup,
            {{textIcon("360"), "Voll"}, {textIcon(QString::fromUtf8("∠")), "Winkel"}}, full ? 0 : 1));
        auto* angle = new ValueEdit(QString::fromUtf8("°"), evaluator());
        angle->setExpression(QString::fromStdString(r->angleRef().expr), full ? 180.0 : r->angle());
        angle->setEnabled(!full);
        beh->addRow("Winkel A", angle);

        auto* out = m_panel->addSection("Ausgabe");
        auto* opGroup = new QButtonGroup(m_panel);
        out->addRow("Boolesch", PropertyPanel::choiceRow(opGroup,
            {{opIcon(fw::BooleanOp::Join), "Verbinden"}, {opIcon(fw::BooleanOp::Cut), "Differenz"},
             {opIcon(fw::BooleanOp::Intersect), "Schnittmenge"}}, static_cast<int>(r->operation())));

        auto apply = [this, r, profile, axis, extentGroup, angle, opGroup, sketchAt] {
            if (auto s = sketchAt(profile->currentIndex())) r->setSketch(s);
            r->setAxis(axis->currentIndex() == 0 ? fw::RevolveAxis::SketchX : fw::RevolveAxis::SketchY);
            const bool full = extentGroup->checkedId() == 0;
            angle->setEnabled(!full);
            r->setAngle(full ? 360.0 : angle->value());
            r->angleRef().expr = full ? std::string() : angle->expression().toStdString();
            r->setOperation(static_cast<fw::BooleanOp>(opGroup->checkedId()));
            schedulePreview();
        };
        connect(profile, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(axis, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(extentGroup, &QButtonGroup::idClicked, m_panel, apply);
        connect(angle, &ValueEdit::valueEdited, m_panel, apply);
        connect(opGroup, &QButtonGroup::idClicked, m_panel, apply);
    } else if (auto sw = std::dynamic_pointer_cast<fw::SweepFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Sweep), QString::fromUtf8("Sweeping  ›  %1").arg(QString::fromStdString(sw->name())));
        auto* in = m_panel->addSection("Eingabegeometrie");
        auto* profile = profileCombo(sw->profile);
        in->addRow("Profil", profile);
        auto* pathBox = profileCombo(sw->path);
        in->addRow("Pfad", pathBox);
        auto* beh = m_panel->addSection("Verhalten");
        auto* orientGroup = new QButtonGroup(m_panel);
        beh->addRow("Ausrichtung", PropertyPanel::choiceRow(orientGroup,
            {{textIcon(QString::fromUtf8("↷")), QString::fromUtf8("Pfad folgen (Profil bleibt senkrecht zum Pfad)")},
             {textIcon(QString::fromUtf8("⇉")), QString::fromUtf8("Parallel (Profil behält seine Lage)")}}, static_cast<int>(sw->orientation)));
        auto* out = m_panel->addSection("Ausgabe");
        auto* opGroup = new QButtonGroup(m_panel);
        out->addRow("Boolesch", PropertyPanel::choiceRow(opGroup,
            {{opIcon(fw::BooleanOp::Join), "Verbinden"}, {opIcon(fw::BooleanOp::Cut), "Differenz"},
             {opIcon(fw::BooleanOp::Intersect), "Schnittmenge"}}, static_cast<int>(sw->op)));
        auto apply = [this, sw, profile, pathBox, orientGroup, opGroup, sketchAt] {
            if (auto s = sketchAt(profile->currentIndex())) {
                if (s != sw->profile) sw->picks.clear();
                sw->profile = s;
            }
            if (auto s = sketchAt(pathBox->currentIndex())) sw->path = s;
            sw->orientation = static_cast<fw::SweepFeature::Orientation>(orientGroup->checkedId());
            sw->op = static_cast<fw::BooleanOp>(opGroup->checkedId());
            schedulePreview();
        };
        connect(profile, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(pathBox, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(orientGroup, &QButtonGroup::idClicked, m_panel, apply);
        connect(opGroup, &QButtonGroup::idClicked, m_panel, apply);
    } else if (auto lo = std::dynamic_pointer_cast<fw::LoftFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Loft), QString::fromUtf8("Erhebung  ›  %1").arg(QString::fromStdString(lo->name())));
        auto* in = m_panel->addSection("Querschnitte");
        auto* list = new QListWidget;
        list->setMaximumHeight(130);
        list->setDragDropMode(QAbstractItemView::InternalMove);
        list->setToolTip(QString::fromUtf8("Haken = Querschnitt. Reihenfolge per Ziehen ändern."));
        // Gewaehlte zuerst in ihrer Reihenfolge, dann die uebrigen Skizzen
        std::vector<fw::SketchPtr> order = lo->sections;
        for (const auto& s : sk)
            if (std::find(order.begin(), order.end(), s) == order.end()) order.push_back(s);
        for (const auto& s : order) {
            auto* it = new QListWidgetItem(makeIcon(Icon::Sketch), QString::fromStdString(s->name()), list);
            it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
            const bool on = std::find(lo->sections.begin(), lo->sections.end(), s) != lo->sections.end();
            it->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        }
        in->addRow(list);
        auto* beh = m_panel->addSection("Verhalten");
        auto* ruled = new QCheckBox(QString::fromUtf8("Gerade Flächen zwischen den Querschnitten"));
        ruled->setChecked(lo->ruled);
        beh->addRow("", ruled);
        auto* closed = new QCheckBox(QString::fromUtf8("Geschlossener Ring"));
        closed->setToolTip(QString::fromUtf8("Letzter Querschnitt läuft zurück zum ersten (mindestens drei Querschnitte)"));
        closed->setChecked(lo->closed);
        beh->addRow("", closed);
        auto* out = m_panel->addSection("Ausgabe");
        auto* opGroup = new QButtonGroup(m_panel);
        out->addRow("Boolesch", PropertyPanel::choiceRow(opGroup,
            {{opIcon(fw::BooleanOp::Join), "Verbinden"}, {opIcon(fw::BooleanOp::Cut), "Differenz"},
             {opIcon(fw::BooleanOp::Intersect), "Schnittmenge"}}, static_cast<int>(lo->op)));
        auto apply = [this, lo, list, ruled, closed, opGroup] {
            std::vector<fw::SketchPtr> secs;
            for (int i = 0; i < list->count(); ++i) {
                if (list->item(i)->checkState() != Qt::Checked) continue;
                const std::string n = list->item(i)->text().toStdString();
                for (const auto& s : sketches()) if (s->name() == n) secs.push_back(s);
            }
            lo->sections = secs;
            lo->ruled = ruled->isChecked();
            lo->closed = closed->isChecked();
            lo->op = static_cast<fw::BooleanOp>(opGroup->checkedId());
            schedulePreview();
        };
        connect(list, &QListWidget::itemChanged, m_panel, apply);
        connect(list->model(), &QAbstractItemModel::rowsMoved, m_panel, apply);
        connect(ruled, &QCheckBox::toggled, m_panel, apply);
        connect(closed, &QCheckBox::toggled, m_panel, apply);
        connect(opGroup, &QButtonGroup::idClicked, m_panel, apply);
    } else if (auto em = std::dynamic_pointer_cast<fw::EmbossFeature>(f)) {
        m_panel->begin(makeIcon(Icon::Emboss), QString::fromUtf8("Prägen  ›  %1").arg(QString::fromStdString(em->name())));
        auto* in = m_panel->addSection("Eingabegeometrie");
        auto* profile = profileCombo(em->sketch);
        in->addRow("Profil", profile);

        auto* beh = m_panel->addSection("Verhalten");
        auto* modeGroup = new QButtonGroup(m_panel);
        beh->addRow("Art", PropertyPanel::choiceRow(modeGroup,
            {{opIcon(fw::BooleanOp::Join), QString::fromUtf8("Erhaben (von Fläche prägen)")},
             {opIcon(fw::BooleanOp::Cut), QString::fromUtf8("Vertieft (von Fläche gravieren)")},
             {directionIcon(2), QString::fromUtf8("Beides (von Ebene prägen/gravieren)")}}, static_cast<int>(em->mode)));
        auto* depth = new ValueEdit("mm", evaluator());
        fw::ParamRef* depthRef = em->params().front().ref;
        depth->setExpression(QString::fromStdString(depthRef->expr), em->depth);
        beh->addRow("Tiefe", depth);
        auto* flip = new QCheckBox("Richtung umkehren");
        flip->setChecked(em->flip);
        flip->setToolTip(QString::fromUtf8("Normalerweise automatisch: erhaben vom Körper weg, vertieft in den Körper hinein"));
        beh->addRow("", flip);
        m_editDistance = depth;

        auto apply = [this, em, profile, modeGroup, depth, depthRef, flip, sketchAt] {
            if (auto s = sketchAt(profile->currentIndex())) {
                if (s != em->sketch) em->picks.clear();
                em->sketch = s;
            }
            em->mode = static_cast<fw::EmbossFeature::Mode>(modeGroup->checkedId());
            em->depth = depth->value();
            depthRef->expr = depth->expression().toStdString();
            em->flip = flip->isChecked();
            schedulePreview();
        };
        connect(profile, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(modeGroup, &QButtonGroup::idClicked, m_panel, apply);
        connect(depth, &ValueEdit::valueEdited, m_panel, apply);
        connect(flip, &QCheckBox::toggled, m_panel, apply);
    } else {
        buildModifyPanel(f);
    }
    m_panel->finish();
    m_panelDock->show();
    m_panelDock->raise();
    resizeDocks({m_panelDock}, {m_panel->sizeHint().height()}, Qt::Vertical);
    m_panelCancel->setEnabled(true);
    m_panelOk->setEnabled(true);
    if (m_editDistance) {
        m_editDistance->setFocus();
        m_editDistance->selectAll();
    }

    // Ziehpfeil fuer den Extrusionsabstand
    m_view->setDragHandler({
        [this](const Handle(AIS_InteractiveObject)& o) {
            if (m_refPick) return pickRef(o);
            if (pickPoints()) return pickEdge(o);
            if (regionPicks() && pickRegion(o)) return true;
            if (m_arrowAis.IsNull() || o != m_arrowAis || !m_editDistance) return false;
            auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(m_editFeature);
            m_dragStartValue = e ? e->distance() : 0.0;
            return true;
        },
        [this](const QPointF& start, const QPointF& now) { dragArrow(start, now); },
        [this] { previewFeature(); },
    });
    previewFeature();
}

void MainWindow::schedulePreview()
{
    m_previewTimer->start();
}

void MainWindow::previewFeature()
{
    if (!m_editFeature) return;
    const bool ok = m_doc.recompute();
    if (!m_view->context().IsNull()) displayModel();
    auto edgeFeature = std::dynamic_pointer_cast<fw::EdgeFeature>(m_editFeature);
    auto threadFeature = std::dynamic_pointer_cast<fw::ThreadFeature>(m_editFeature);
    const bool isWork = m_editFeature->type() == fw::FeatureType::WorkPlane || m_editFeature->type() == fw::FeatureType::WorkAxis;
    if (threadFeature && threadFeature->faces.empty()) {
        m_panel->setMessage(QString::fromUtf8("Zylindrische Fläche anklicken: Bolzen (Außengewinde) oder Bohrung (Innengewinde)."), false);
    } else if (!ok && !(edgeFeature && edgeFeature->edges.empty() && m_doc.errorFeature() == m_editFeature)) {
        m_panel->setMessage(QString::fromUtf8("Fehler: %1").arg(QString::fromStdString(m_doc.errorMessage())), true);
    } else if (isWork) {
        QString text;
        if (m_refPick && m_refPickAxis) text = QString::fromUtf8("Zylinderfläche, gerade oder runde Kante anklicken – oder eine Achse oben wählen.");
        else if (m_refPick) text = QString::fromUtf8("Ebene Fläche anklicken – oder eine Ebene oben wählen.");
        else text = QString::fromUtf8("Das Arbeitselement ändert den Körper nicht. Skizzen, Spiegeln und runde Muster können es verwenden.");
        m_panel->setMessage(text, false);
    } else if (std::dynamic_pointer_cast<fw::ExtrudeFeature>(m_editFeature)) {
        m_panel->setMessage(QString::fromUtf8("Tipp: Pfeil im Grafikfenster ziehen, um den Abstand zu ändern."), false);
    } else if (std::dynamic_pointer_cast<fw::FlangeFeature>(m_editFeature)) {
        m_panel->setMessage(QString::fromUtf8("Gerade Außenkanten des Blechs anklicken (Ober- oder Unterseite). Erneuter Klick entfernt sie."), false);
    } else if (std::dynamic_pointer_cast<fw::EdgeFeature>(m_editFeature)) {
        m_panel->setMessage(QString::fromUtf8("Kanten im Grafikfenster anklicken, erneuter Klick entfernt sie."), false);
    } else if (auto dr = std::dynamic_pointer_cast<fw::DraftFeature>(m_editFeature)) {
        m_panel->setMessage(dr->faces.empty() ? QString::fromUtf8("Seitenflächen anklicken, die geneigt werden sollen.")
                                              : QString::fromUtf8("Weitere Flächen anklicken, erneuter Klick entfernt sie. "
                                                                  "Zum Drucken: Neigung nach außen verhindert Überhänge."), false);
    } else if (auto fi = std::dynamic_pointer_cast<fw::FitFeature>(m_editFeature)) {
        if (fi->faces.empty()) {
            m_panel->setMessage(QString::fromUtf8("Bohrungen und Bolzen anklicken (zylindrische Flächen), erneuter Klick entfernt sie."), false);
        } else {
            auto mm = [](double v) { return QLocale(QLocale::German).toString(v, 'f', 2); };
            QStringList lines;
            for (const auto& it : fi->info())
                lines << QString::fromUtf8("%1 Ø %2 → %3 mm").arg(it.hole ? "Bohrung" : "Bolzen", mm(it.nominal), mm(it.printed));
            m_panel->setMessage(lines.join("\n"), false);
        }
    } else if (std::dynamic_pointer_cast<fw::ShellFeature>(m_editFeature)) {
        m_panel->setMessage(QString::fromUtf8("Flächen anklicken, die offen bleiben sollen. Ohne Auswahl entsteht ein geschlossener Hohlkörper."), false);
    } else if (threadFeature) {
        const auto& in = threadFeature->info();
        auto mm = [](double v) { return QLocale(QLocale::German).toString(v, 'f', 2); };
        QString text = QString::fromUtf8("%1 %2 · Steigung %3 mm · Länge %4 mm\nGedruckt: Außen-Ø %5, Kern-Ø %6 mm")
                           .arg(in.internal ? "Innengewinde" : QString::fromUtf8("Außengewinde"), QString::fromStdString(in.size.name),
                                mm(in.pitch), mm(in.length), mm(in.major), mm(in.minor));
        if (threadFeature->mode == fw::ThreadFeature::Mode::CoreOnly)
            text = QString::fromUtf8("%1: %2 Ø %3 mm zum Nachschneiden").arg(QString::fromStdString(in.size.name),
                       in.internal ? "Kernloch" : "Bolzen", mm(in.major));
        if (!in.warning.empty()) text += "\n" + QString::fromStdString(in.warning);
        else if (threadFeature->mode != fw::ThreadFeature::Mode::CoreOnly)
            text += QString::fromUtf8("\nTipp: Gewindeachse beim Druck senkrecht stellen.");
        m_panel->setMessage(text, !in.warning.empty());
    } else {
        m_panel->setMessage({}, false);
    }
    updateArrow();
    if (pickPoints()) showEdgeSelection();
    else if (regionPicks()) showRegionSelection();
    else if (isWork) showRefSelection();
    if (!m_edgeBaseAis.IsNull() && regionPicks() && ok)
        m_panel->setMessage(QString::fromUtf8("Profilbereiche im Grafikfenster anklicken (blau = gewählt). Pfeil ziehen ändert den Abstand."), false);
    if (m_panelDock->height() < m_panel->sizeHint().height())
        resizeDocks({m_panelDock}, {m_panel->sizeHint().height()}, Qt::Vertical);
    m_view->redraw();
}

void MainWindow::updateArrow()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    if (!m_arrowAis.IsNull()) ctx->Remove(m_arrowAis, false);
    m_arrowAis.Nullify();
    auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(m_editFeature);
    if (!e || !e->sketch()) return;

    TopoDS_Shape profile;
    try { profile = e->sketch()->profile(e->profilePicks()); } catch (...) { return; }
    if (profile.IsNull()) return;
    GProp_GProps props;
    BRepGProp::SurfaceProperties(profile, props);
    m_arrowDir = e->sketch()->plane().Direction();
    const double d = e->symmetric() ? e->distance() / 2.0 : e->distance();
    m_arrowBase = props.CentreOfMass();
    m_arrowSymmetric = e->symmetric();

    Bnd_Box box;
    BRepBndLib::Add(m_doc.body().IsNull() ? profile : m_doc.body(), box);
    const double diag = box.IsVoid() ? 50.0 : std::sqrt(box.SquareExtent());
    const double len = std::max(6.0, diag * 0.12), rad = len * 0.05;
    const gp_Dir out = d < 0 ? m_arrowDir.Reversed() : m_arrowDir;
    const gp_Pnt tip = m_arrowBase.Translated(gp_Vec(m_arrowDir) * d);
    TopoDS_Shape shaft = BRepPrimAPI_MakeCylinder(gp_Ax2(tip, out), rad, len * 0.7).Shape();
    TopoDS_Shape head = BRepPrimAPI_MakeCone(gp_Ax2(tip.Translated(gp_Vec(out) * (len * 0.7)), out), rad * 3, 0, len * 0.3).Shape();
    TopoDS_Compound c;
    BRep_Builder bb;
    bb.MakeCompound(c);
    bb.Add(c, shaft);
    bb.Add(c, head);
    m_arrowAis = new AIS_Shape(c);
    m_arrowAis->SetColor(Quantity_Color(0.95, 0.55, 0.10, Quantity_TOC_sRGB));
    m_arrowAis->SetZLayer(Graphic3d_ZLayerId_Topmost);
    ctx->Display(m_arrowAis, AIS_Shaded, 0, false);
}

void MainWindow::dragArrow(const QPointF& start, const QPointF& now)
{
    auto e = std::dynamic_pointer_cast<fw::ExtrudeFeature>(m_editFeature);
    if (!e || !m_editDistance) return;
    // Bildschirmrichtung der Extrusionsnormalen: Pixel pro Millimeter
    const QPointF p0 = m_view->project(m_arrowBase);
    const QPointF p1 = m_view->project(m_arrowBase.Translated(gp_Vec(m_arrowDir)));
    const QPointF s = p1 - p0;
    const double len2 = s.x() * s.x() + s.y() * s.y();
    if (len2 < 1e-9) return;
    const QPointF delta = now - start;
    double mm = (delta.x() * s.x() + delta.y() * s.y()) / len2;
    if (m_arrowSymmetric) mm *= 2.0;
    double value = m_dragStartValue + mm;
    value = std::round(value * 2.0) / 2.0; // auf 0,5 mm rasten
    if (std::abs(value) < 0.5) value = m_dragStartValue < 0 ? -0.5 : 0.5;
    // Richtung umschalten, wenn der Pfeil durch die Skizzenebene gezogen wird
    if (!m_arrowSymmetric && m_editDirGroup) {
        const int want = value < 0 ? 1 : 0;
        if (m_editDirGroup->checkedId() != want) m_editDirGroup->button(want)->setChecked(true);
    }
    m_editDistance->setValue(std::abs(value), true); // loest apply + Vorschau aus
}

void MainWindow::endFeatureEdit(bool accept)
{
    if (m_placeMode) { endPlacement(accept); return; }
    if (m_measureMode) { endMeasure(); return; }
    if (m_checkMode) { endPrintCheck(); return; }
    if (!m_editFeature) return;
    if (accept)
        if (auto* ve = qobject_cast<ValueEdit*>(QApplication::focusWidget())) ve->commit();
    m_previewTimer->stop();
    if (accept) {
        // Erst Vorschau aktualisieren, dann pruefen
        const bool ok = m_doc.recompute();
        if (!ok && m_doc.errorFeature() == m_editFeature) {
            m_panel->setMessage(QString::fromUtf8("Fehler: %1").arg(QString::fromStdString(m_doc.errorMessage())), true);
            return;
        }
    }
    m_view->clearDragHandler();
    clearEdgeSelection();
    m_refPick = nullptr;
    m_refSync = {};
    if (!m_arrowAis.IsNull() && !m_view->context().IsNull()) m_view->context()->Remove(m_arrowAis, false);
    m_arrowAis.Nullify();
    m_editFeature.reset();
    m_editDistance = nullptr;
    m_editDirGroup = nullptr;
    m_panelDock->hide();
    m_panelCancel->setEnabled(false);
    m_panelOk->setEnabled(false);
    for (QAction* a : m_modelActions) a->setEnabled(true);
    m_browser->setEnabled(true);
    if (!accept) m_doc.fromText(m_editBackup);
    m_editBackup.clear();
    rebuild();
}

void MainWindow::cmdDeleteFeature(const fw::FeaturePtr& f)
{
    if (!m_doc.removeFeature(f)) {
        QMessageBox::warning(this, QString::fromUtf8("Löschen"),
            QString::fromUtf8("%1 wird noch von einem anderen Feature verwendet (Skizze, Muster oder Spiegeln). "
                              "Bitte zuerst dieses Feature löschen.").arg(QString::fromStdString(f->name())));
        return;
    }
    rebuild();
}

void MainWindow::cmdToggleSuppress(const fw::FeaturePtr& f)
{
    f->setSuppressed(!f->isSuppressed());
    rebuild();
}

void MainWindow::cmdExportStl()
{
    if (m_doc.body().IsNull()) return;
    const QString path = QFileDialog::getSaveFileName(this, "STL exportieren",
        QString::fromStdString(m_doc.name()) + ".stl", "STL-Dateien (*.stl)");
    if (path.isEmpty()) return;
    if (!m_doc.exportStl(path.toStdString()))
        QMessageBox::warning(this, "STL exportieren", "Die Datei konnte nicht geschrieben werden.");
}

void MainWindow::cmdSlice()
{
    startSlice({});
}

void MainWindow::startSlice(std::function<void()> then)
{
    if (m_sliceWatcher->isRunning()) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Slicen", "Es ist noch kein Körper vorhanden.");
        return;
    }
    m_afterSlice = std::move(then);
    m_cancelSlice = false;
    m_sliceProgress = 0.0;
    m_sliceGeneration = m_generation;
    m_progressBar->setValue(0);
    m_progressBar->show();
    m_cancelButton->show();
    m_progressTimer->start(100);

    const TopoDS_Shape raw = printBody();
    if (raw.IsNull()) return;
    const fw::PrintPlacement pl = currentPlacement();
    const TopoDS_Shape body = fw::placeForPrint(raw, pl);
    const fw::PrinterProfile profile = m_profile;
    const std::vector<fw::PrintModifier> modifiers = printModifiers(pl, raw);
    auto* progress = &m_sliceProgress;
    auto* cancel = &m_cancelSlice;
    m_sliceWatcher->setFuture(QtConcurrent::run([body, profile, modifiers, progress, cancel, pl] {
        return fw::slice(body, profile, [progress, cancel](double f) {
            progress->store(f);
            return !cancel->load();
        }, modifiers, pl.x, pl.y);
    }));
}

void MainWindow::sliceFinished()
{
    m_progressTimer->stop();
    m_progressBar->hide();
    m_cancelButton->hide();
    fw::SliceResult result = m_sliceWatcher->result();
    auto then = std::move(m_afterSlice);
    m_afterSlice = {};

    if (result.cancelled) {
        statusBar()->showMessage("Slicen abgebrochen", 4000);
        return;
    }
    if (m_sliceGeneration != m_generation) {
        statusBar()->showMessage(QString::fromUtf8("Modell wurde während des Slicens geändert, bitte erneut slicen"), 6000);
        return;
    }
    m_slice = std::move(result);
    if (!m_slice.ok) {
        QMessageBox::warning(this, "Slicen", QString::fromStdString(m_slice.error));
        return;
    }
    const int minutes = static_cast<int>(m_slice.estimatedSeconds / 60.0 + 0.5);
    int slowed = 0;
    for (const auto& L : m_slice.layers) if (L.slowdown < 0.999) ++slowed;
    statusBar()->showMessage(QString::fromUtf8("Geslict: %1 Schichten · ca. %2 h %3 min · %4 m Filament · %5 g · %6 €%7")
        .arg(m_slice.layers.size())
        .arg(minutes / 60).arg(minutes % 60)
        .arg(m_slice.filamentMm / 1000.0, 0, 'f', 2)
        .arg(m_slice.filamentGrams, 0, 'f', 1)
        .arg(fw::printCost(m_slice, m_profile).total, 0, 'f', 2)
        .arg(slowed > 0 ? QString::fromUtf8(" · %1 Schichten wegen Mindestschichtzeit langsamer").arg(slowed) : QString())
        + [this] {
              if (m_slice.colors.empty()) return QString();
              QStringList parts;
              for (const auto& c : m_slice.colors) parts << QString::fromUtf8("%1 g").arg(c.grams, 0, 'f', 1);
              return QString::fromUtf8(" · Farben: ") + parts.join(" / ");
          }());
    if (!m_slice.warnings.empty()) {
        QStringList w;
        for (const auto& s : m_slice.warnings) w << QString::fromUtf8(s.c_str());
        QMessageBox::information(this, "Slicen", w.join("\n"));
    }
    enterPrintEnvironment();
    if (m_printPreview) setPrintPreview(false);
    setPrintPreview(true);
    if (then) then();
}

QString MainWindow::gcodeBaseName()
{
    QString base = m_filePath.isEmpty() ? QString::fromStdString(m_doc.name()) : QFileInfo(m_filePath).completeBaseName();
    if (m_split.ok && m_activePart >= 0 && m_activePart < static_cast<int>(m_split.parts.size()) && multiPart())
        base += "_" + QString::fromStdString(m_split.parts[static_cast<size_t>(m_activePart)].name).section(' ', 0, 1).replace(' ', '-').toLower();
    else if (plateIndex() >= 0)
        base += ensurePlates().plates.size() > 1 ? QString("_bett%1").arg(plateIndex() + 1) : QString("_alle-teile");
    return base;
}

// --- Direkt drucken: SD-Karte und Drucker im Netzwerk ------------------------------

void MainWindow::cmdSaveToSd()
{
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdSaveToSd(); });
        return;
    }
    const auto drives = removableDrives();
    QString dir;
    if (drives.isEmpty()) {
        QMessageBox::information(this, "Auf SD-Karte speichern",
            QString::fromUtf8("Keine SD-Karte oder kein USB-Stick gefunden. Karte einstecken und erneut versuchen – oder einen Ordner wählen."));
        dir = QFileDialog::getExistingDirectory(this, QString::fromUtf8("Ordner für den G-Code"));
        if (dir.isEmpty()) return;
    } else if (drives.size() == 1) {
        dir = drives.front().path;
    } else {
        QStringList names;
        for (const auto& d : drives) names << d.name;
        bool ok = false;
        const QString pick = QInputDialog::getItem(this, "Auf SD-Karte speichern", QString::fromUtf8("Laufwerk:"), names, 0, false, &ok);
        if (!ok) return;
        dir = drives[static_cast<int>(names.indexOf(pick))].path;
    }
    // Der Ender 3 V2 zeigt lange Namen schlecht an: kurz und ohne Sonderzeichen
    QString name = gcodeBaseName();
    name.replace(QRegularExpression("[^A-Za-z0-9_-]"), "_");
    name = name.left(24) + ".gcode";
    const QString path = QDir(dir).filePath(name);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, "Auf SD-Karte speichern", QString::fromUtf8("%1 konnte nicht geschrieben werden.").arg(path));
        return;
    }
    f.write(QByteArray::fromStdString(m_slice.gcode));
    f.close();
    statusBar()->showMessage(QString::fromUtf8("Auf SD-Karte gespeichert: %1 – Karte sicher auswerfen und in den Drucker stecken").arg(path), 10000);
}

bool MainWindow::cmdPrinterSetup()
{
    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Druckerverbindung"));
    auto* form = new QFormLayout(&dlg);
    const PrinterLink::Config cfg = PrinterLink::load();
    auto* kind = new QComboBox;
    for (auto k : {PrinterLink::Kind::None, PrinterLink::Kind::OctoPrint, PrinterLink::Kind::Moonraker})
        kind->addItem(PrinterLink::kindName(k), static_cast<int>(k));
    kind->setCurrentIndex(std::max(0, kind->findData(static_cast<int>(cfg.kind))));
    auto* url = new QLineEdit(cfg.url);
    url->setPlaceholderText("http://octopi.local");
    auto* key = new QLineEdit(cfg.apiKey);
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText(QString::fromUtf8("OctoPrint: Einstellungen › API"));
    form->addRow("Art", kind);
    form->addRow("Adresse", url);
    form->addRow(QString::fromUtf8("API-Schlüssel"), key);
    auto* cam = new QLineEdit(cfg.cameraUrl);
    cam->setPlaceholderText(QString::fromUtf8("automatisch (z. B. /webcam/?action=snapshot)"));
    cam->setToolTip(QString::fromUtf8("Adresse eines Kamera-Einzelbilds. Leer lassen: FormWerk fragt OctoPrint bzw. Moonraker nach der Kamera."));
    form->addRow("Kamera", cam);
    auto* hint = new QLabel(QString::fromUtf8(
        "Der Ender 3 V2 hat kein WLAN. Mit einem Raspberry Pi und OctoPrint (oder Klipper mit Moonraker) am USB-Anschluss "
        "kann FormWerk den G-Code direkt schicken und den Fortschritt anzeigen. Der Schlüssel bleibt nur auf diesem Rechner."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #5a6270");
    form->addRow(hint);
    auto* result = new QLabel;
    result->setWordWrap(true);
    auto* testBtn = new QPushButton("Verbindung testen");
    form->addRow(testBtn, result);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto current = [=] {
        PrinterLink::Config c;
        c.kind = static_cast<PrinterLink::Kind>(kind->currentData().toInt());
        c.url = url->text();
        c.apiKey = key->text();
        c.cameraUrl = cam->text();
        return c;
    };
    auto* probe = new PrinterLink(&dlg);
    connect(testBtn, &QPushButton::clicked, &dlg, [=] {
        probe->setConfig(current());
        result->setStyleSheet("color: #5a6270");
        result->setText(QString::fromUtf8("Verbinde …"));
        probe->test([result](bool ok, QString info) {
            result->setStyleSheet(ok ? "color: #2e7d32" : "color: #c0392b");
            result->setText(ok ? QString::fromUtf8("Verbunden: %1").arg(info) : info);
        });
    });
    if (dlg.exec() != QDialog::Accepted) return false;
    PrinterLink::save(current());
    m_printer->setConfig(current());
    return true;
}

void MainWindow::cmdSendToPrinter()
{
    if (!m_printer->configured() && !cmdPrinterSetup()) return;
    if (!m_printer->configured()) return;
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdSendToPrinter(); });
        return;
    }
    const int min = static_cast<int>(m_slice.estimatedSeconds / 60.0 + 0.5);
    QMessageBox box(QMessageBox::Question, "An Drucker senden",
        QString::fromUtf8("%1.gcode an %2 (%3) schicken?\n\nca. %4 h %5 min · %6 g Filament")
            .arg(gcodeBaseName(), PrinterLink::kindName(m_printer->config().kind), m_printer->config().url)
            .arg(min / 60).arg(min % 60).arg(m_slice.filamentGrams, 0, 'f', 1),
        QMessageBox::NoButton, this);
    QPushButton* bPrint = box.addButton(QString::fromUtf8("Hochladen und drucken"), QMessageBox::AcceptRole);
    QPushButton* bUpload = box.addButton(QString::fromUtf8("Nur hochladen"), QMessageBox::AcceptRole);
    box.addButton(QString::fromUtf8("Abbrechen"), QMessageBox::RejectRole);
    box.setDefaultButton(bPrint);
    box.exec();
    if (box.clickedButton() != bPrint && box.clickedButton() != bUpload) return;
    const bool start = box.clickedButton() == bPrint;
    statusBar()->showMessage(QString::fromUtf8("Sende G-Code an den Drucker …"));
    m_printer->upload(QByteArray::fromStdString(m_slice.gcode), gcodeBaseName() + ".gcode", start, [this, start](bool ok, QString msg) {
        if (!ok) {
            statusBar()->clearMessage();
            QMessageBox::warning(this, "An Drucker senden", msg);
            return;
        }
        statusBar()->showMessage(msg, 8000);
        if (start) {
            recordPrintStart(gcodeBaseName(), m_slice.estimatedSeconds, m_slice.filamentGrams, fw::printCost(m_slice, m_profile).total);
            m_printPoll->start(5000);
            pollPrinter();
            m_monitorDock->show();
        }
    });
}

void MainWindow::pollPrinter()
{
    m_printer->status([this](PrinterLink::Status s) {
        if (!s.ok) {
            m_printerStatus->setText(QString::fromUtf8("Drucker: nicht erreichbar"));
            m_printerStatus->setToolTip(s.error);
            return;
        }
        QString text = QString::fromUtf8("Drucker: %1").arg(s.state);
        if (s.printing || s.progress > 0) {
            text += QString::fromUtf8(" %1 %").arg(s.progress * 100, 0, 'f', 0);
            if (s.secondsLeft >= 0) text += QString::fromUtf8(" · noch %1:%2 h").arg(s.secondsLeft / 3600).arg((s.secondsLeft / 60) % 60, 2, 10, QChar('0'));
        }
        m_printerStatus->setText(text);
        m_printerStatus->setToolTip(s.file);
        m_printerStatus->show();
        if (m_pollWasPrinting && !s.printing && s.state != QString::fromUtf8("Pausiert") && s.progress > 0.99) recordPrintEnd(false);
        m_pollWasPrinting = s.printing || s.state == QString::fromUtf8("Pausiert");
        if (!s.printing && s.state != QString::fromUtf8("Pausiert")) m_printPoll->stop();
    });
}

void MainWindow::cmdSaveGcode()
{
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdSaveGcode(); });
        return;
    }
    const QString path = QFileDialog::getSaveFileName(this, "G-Code speichern", gcodeBaseName() + ".gcode", "G-Code (*.gcode)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, "G-Code speichern", "Die Datei konnte nicht geschrieben werden.");
        return;
    }
    file.write(QByteArray::fromStdString(m_slice.gcode));
    statusBar()->showMessage(QString("G-Code gespeichert: %1").arg(path), 6000);
}

void MainWindow::cmdPrintSettings()
{
    PrintSettingsDialog dlg(m_profile, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_profile = dlg.profile();
    QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
    m_profileLabel->setText(QString::fromStdString(m_profile.name));
    refreshPartCombo();
    const bool wasPreview = m_printPreview;
    m_slice = fw::SliceResult{};
    if (m_printPreview) setPrintPreview(false);
    if (wasPreview) startSlice({});
}

void MainWindow::setPrintPreview(bool on)
{
    const auto& ctx = m_view->context();
    if (on && !m_slice.ok) {
        m_previewAction->setChecked(false);
        startSlice({});
        return;
    }
    m_printPreview = on;
    m_previewAction->setChecked(on);
    m_layerSlider->setEnabled(on);

    if (on) {
        if (m_bedAis.IsNull()) {
            m_bedAis = new AIS_Shape(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, -1.0), m_profile.bedX, m_profile.bedY, 1.0).Shape());
            m_bedAis->SetColor(Quantity_Color(0.20, 0.22, 0.25, Quantity_TOC_sRGB));
        }
        clearSplitView();
        if (!m_bodyAis.IsNull()) ctx->Erase(m_bodyAis, false);
        for (auto& s : m_sketchAis) ctx->Erase(s, false);
        ctx->Display(m_bedAis, AIS_Shaded, -1, false);
        {
            const TopoDS_Shape raw = printBody();
            const fw::PrintPlacement pl = currentPlacement();
            const std::vector<fw::PrintModifier> mods = printModifiers(pl, raw);
            displayModifiers(fw::bedPlacement(fw::placeForPrint(raw, pl), m_profile, pl.x, pl.y), &mods);
        }
        m_layerSlider->blockSignals(true);
        m_layerSlider->setRange(1, static_cast<int>(m_slice.layers.size()));
        m_layerSlider->setValue(static_cast<int>(m_slice.layers.size()));
        m_layerSlider->blockSignals(false);
        updatePreview();
        m_view->fitAll();
    } else {
        if (!m_previewAis.IsNull()) ctx->Remove(m_previewAis, false);
        m_previewAis.Nullify();
        if (!m_bedAis.IsNull()) ctx->Erase(m_bedAis, false);
        displayModifiers(gp_Vec());
        if (!m_bodyAis.IsNull()) ctx->Display(m_bodyAis, m_visualStyle == 2 ? AIS_WireFrame : AIS_Shaded, 0, false);
        for (auto& s : m_sketchAis) ctx->Display(s, AIS_WireFrame, -1, false);
        m_layerLabel->setText("Schicht: –");
        showSplitView();
        m_view->fitAll();
    }
}

void MainWindow::cmdAddEventAtLayer()
{
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdAddEventAtLayer(); });
        return;
    }
    if (!m_printPreview) setPrintPreview(true);
    const int layer = m_layerSlider->value();
    const auto& L = m_slice.layers[static_cast<size_t>(layer - 1)];
    HeightEventDialog dlg(L.z - L.height, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_profile.events.push_back(dlg.event());
    QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
    startSlice([this, layer] { m_layerSlider->setValue(layer); });
}

void MainWindow::cmdColorChange()
{
    if (!m_slice.ok) {
        startSlice([this] { if (m_slice.ok) cmdColorChange(); });
        return;
    }
    if (!m_printPreview) setPrintPreview(true);
    const int layer = m_layerSlider->value();
    const auto& L = m_slice.layers[static_cast<size_t>(layer - 1)];
    const double z = L.z - L.height;
    if (layer <= 1) {
        QMessageBox::information(this, "Farbwechsel", QString::fromUtf8("Bitte im Schieberegler die erste Schicht in der neuen Farbe wählen."));
        return;
    }
    // Farbe bis hierher: Startfarbe oder letzter Wechsel darunter
    QColor before(QString::fromStdString(m_profile.startColor));
    bool first = true;
    for (const auto& e : m_profile.events)
        if (e.type == fw::HeightEventType::FilamentChange && e.z < z - 1e-6) {
            first = false;
            if (QColor(QString::fromStdString(e.color)).isValid()) before = QColor(QString::fromStdString(e.color));
        }
    if (!before.isValid()) before = QColor(232, 232, 232);
    QColor after = before.lightness() > 128 ? QColor(214, 60, 48) : QColor(240, 240, 240);

    QDialog dlg(this);
    dlg.setWindowTitle("Farbwechsel");
    auto* form = new QFormLayout;
    form->addRow("Ab Schicht:", new QLabel(QString::fromUtf8("%1  (Z = %2 mm)").arg(layer).arg(z, 0, 'f', 2)));
    auto colorButton = [&dlg](QColor* c) {
        auto* b = new QPushButton;
        b->setMinimumSize(120, 26);
        auto paint = [b, c] {
            b->setText(c->name());
            b->setStyleSheet(QString("background: %1; color: %2; border: 1px solid #8a93a0; border-radius: 3px;")
                                 .arg(c->name(), c->lightness() > 140 ? "#202020" : "#ffffff"));
        };
        paint();
        QObject::connect(b, &QPushButton::clicked, &dlg, [b, c, paint] {
            const QColor n = QColorDialog::getColor(*c, b, "Filamentfarbe");
            if (n.isValid()) { *c = n; paint(); }
        });
        return b;
    };
    auto* beforeButton = colorButton(&before);
    beforeButton->setEnabled(first); // spaetere Farben ergeben sich aus den vorigen Wechseln
    form->addRow("Farbe bisher:", beforeButton);
    form->addRow("Neue Farbe:", colorButton(&after));
    auto* hint = new QLabel(QString::fromUtf8(
        "Der Drucker hält vor dieser Schicht an (M600), hebt die Düse an und fährt zur Seite. "
        "Am Display wechselst du das Filament und setzt den Druck fort.\n"
        "Kennt die Firmware kein M600, stattdessen über \"Ereignis\" eine Pause einfügen."));
    hint->setWordWrap(true);
    hint->setMaximumWidth(360);
    hint->setStyleSheet("color: #5a6270;");
    form->addRow(hint);
    auto* lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    auto* bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted) return;

    if (first) m_profile.startColor = before.name().toStdString();
    fw::HeightEvent e;
    e.z = z;
    e.type = fw::HeightEventType::FilamentChange;
    e.color = after.name().toStdString();
    m_profile.events.push_back(e);
    QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
    m_colorViewBox->setChecked(true);
    startSlice([this, layer] { m_layerSlider->setValue(layer); });
}

void MainWindow::updatePreview()
{
    if (!m_printPreview || !m_slice.ok) return;
    const auto& ctx = m_view->context();
    const int layer = m_layerSlider->value();
    if (!m_previewAis.IsNull()) ctx->Remove(m_previewAis, false);
    m_previewAis = new ToolpathPreview(m_slice, layer - 1);
    if (m_colorViewBox && m_colorViewBox->isChecked()) {
        // Farbe je Schicht aus den Filamentwechseln
        std::vector<Quantity_Color> colors;
        QColor current(QString::fromStdString(m_profile.startColor));
        if (!current.isValid()) current = QColor(232, 232, 232);
        for (const auto& L : m_slice.layers) {
            for (const auto& e : L.events)
                if (e.type == fw::HeightEventType::FilamentChange && QColor(QString::fromStdString(e.color)).isValid())
                    current = QColor(QString::fromStdString(e.color));
            colors.emplace_back(current.redF(), current.greenF(), current.blueF(), Quantity_TOC_sRGB);
        }
        m_previewAis->setFilamentColors(std::move(colors));
    }
    ctx->Display(m_previewAis, 0, -1, false);
    const auto& L = m_slice.layers[static_cast<size_t>(layer - 1)];
    QString text = QString::fromUtf8("%1/%2 · Z %3 · h %4 mm").arg(layer).arg(m_slice.layers.size()).arg(L.z, 0, 'f', 2).arg(L.height, 0, 'f', 2);
    QStringList evNames;
    for (const auto& e : L.events) {
        QString n = QString::fromUtf8(fw::heightEventName(e.type));
        if (e.type == fw::HeightEventType::FilamentChange && !e.color.empty())
            n += " → " + QString::fromStdString(e.color);
        evNames << n;
    }
    if (!evNames.isEmpty()) text += QString::fromUtf8(" ⚑");
    m_layerLabel->setText(text);
    m_layerLabel->setToolTip(evNames.isEmpty() ? QString() : QString::fromUtf8("Vor dieser Schicht: ") + evNames.join(", "));
    m_view->redraw();
}

// --- Datei ---------------------------------------------------------------------

void MainWindow::resetHistory()
{
    m_undo.clear();
    m_redo.clear();
    m_lastText = m_doc.toText();
    m_modified = false;
    updateTitle();
}

void MainWindow::updateTitle()
{
    const QString name = m_filePath.isEmpty() ? QString::fromStdString(m_doc.name()) : QFileInfo(m_filePath).fileName();
    if (!m_docOpen) {
        setWindowTitle("FormWerk");
        if (m_titleLabel) m_titleLabel->setText(QString());
    } else {
        setWindowTitle(QString("%1%2 – FormWerk").arg(name, m_modified ? "*" : ""));
        if (m_titleLabel) m_titleLabel->setText(QString("%1%2").arg(name, m_modified ? "*" : ""));
    }
    if (m_docTabs && m_docTabs->count() > 1)
        m_docTabs->setTabText(1, QString::fromStdString(m_doc.name()) + (m_modified ? "*" : ""));
    if (m_undoAction) m_undoAction->setEnabled(!m_undo.empty() && !m_editSketch);
    if (m_historyDlg && m_historyDlg->isVisible()) refreshHistoryList();
    if (m_redoAction) m_redoAction->setEnabled(!m_redo.empty() && !m_editSketch);
}

void MainWindow::cmdUndo()
{
    if (m_undo.empty()) return;
    m_redo.push_back(m_lastText);
    const std::string text = m_undo.back();
    m_undo.pop_back();
    restoreText(text);
}

void MainWindow::cmdRedo()
{
    if (m_redo.empty()) return;
    m_undo.push_back(m_lastText);
    const std::string text = m_redo.back();
    m_redo.pop_back();
    restoreText(text);
}

std::vector<std::string> MainWindow::historyTimeline(int* current) const
{
    std::vector<std::string> t(m_undo.begin(), m_undo.end());
    if (current) *current = static_cast<int>(t.size());
    t.push_back(m_lastText);
    for (auto it = m_redo.rbegin(); it != m_redo.rend(); ++it) t.push_back(*it);
    return t;
}

namespace {
// Zerlegt den Dateitext in Eintraege je Feature (Name -> alle zugehoerigen Zeilen)
std::vector<std::pair<std::string, std::string>> featureEntries(const std::string& text)
{
    static const std::set<std::string> keys = {"sketch", "extrude", "revolve", "hole", "fillet", "chamfer", "pattern",
                                               "mirror", "shell", "import", "thread", "workplane", "workaxis", "emboss",
                                               "sweep", "loft", "rib", "draft", "fit", "flange"};
    std::vector<std::pair<std::string, std::string>> out;
    out.emplace_back("", "");
    std::istringstream in(text);
    std::string line;
    std::string end;
    while (std::getline(in, line)) {
        const auto eq = line.find(" = ");
        if (line.rfind("endofpart", 0) == 0) {
            end = line;
        } else if (eq != std::string::npos && keys.count(line.substr(0, eq))) {
            std::string name = line.substr(eq + 3);
            name = name.substr(0, name.find(';'));
            out.emplace_back(name, line);
        } else {
            out.back().second += "\n" + line;
        }
    }
    out.emplace_back("\x01", end);
    return out;
}
} // namespace

QString MainWindow::historyLabel(const std::string& before, const std::string& after) const
{
    if (before.empty()) return QString::fromUtf8("Neues Bauteil");
    const auto a = featureEntries(before), b = featureEntries(after);
    std::map<std::string, std::string> ma(a.begin(), a.end()), mb(b.begin(), b.end());
    QStringList parts;
    auto suppressed = [](const std::string& t) { return t.find(";suppressed=1") != std::string::npos; };
    auto unsuppress = [](std::string t) {
        for (size_t p; (p = t.find(";suppressed=1")) != std::string::npos;) t.replace(p, 13, ";suppressed=0");
        return t;
    };
    for (const auto& [name, body] : b) {
        if (name.empty()) continue;
        if (name == "\x01") {
            if (ma[name] != body) parts << QString::fromUtf8("Bauteilende verschoben");
            continue;
        }
        const QString n = QString::fromStdString(name);
        auto it = ma.find(name);
        if (it == ma.end()) parts << QString::fromUtf8("%1 erstellt").arg(n);
        else if (it->second != body) {
            if (unsuppress(it->second) == unsuppress(body) && suppressed(body) != suppressed(it->second))
                parts << (suppressed(body) ? QString::fromUtf8("%1 unterdrückt") : QString::fromUtf8("%1 aktiviert")).arg(n);
            else parts << QString::fromUtf8("%1 geändert").arg(n);
        }
    }
    for (const auto& [name, body] : a)
        if (!name.empty() && name != "\x01" && !mb.count(name)) parts << QString::fromUtf8("%1 gelöscht").arg(QString::fromStdString(name));
    if (parts.isEmpty()) {
        if (ma[""] != mb[""]) return QString::fromUtf8("Einstellungen geändert");
        return QString::fromUtf8("Reihenfolge geändert");
    }
    if (parts.size() > 3 && parts.size() + 1 >= static_cast<int>(b.size()) - 1) return QString::fromUtf8("Bauteil aktualisiert");
    if (parts.size() > 2) return parts[0] + QString::fromUtf8(", %1 und %2 weitere").arg(parts[1]).arg(parts.size() - 2);
    return parts.join(", ");
}

void MainWindow::jumpToHistory(int index)
{
    if (m_editFeature || m_editSketch) return;
    int cur = 0;
    const auto t = historyTimeline(&cur);
    if (index < 0 || index >= static_cast<int>(t.size()) || index == cur) return;
    m_undo.assign(t.begin(), t.begin() + index);
    m_redo.clear();
    for (int i = static_cast<int>(t.size()) - 1; i > index; --i) m_redo.push_back(t[static_cast<size_t>(i)]);
    restoreText(t[static_cast<size_t>(index)]);
}

void MainWindow::fillHistoryMenu(QMenu* menu)
{
    menu->clear();
    int cur = 0;
    const auto t = historyTimeline(&cur);
    const int first = std::max(1, cur - 20);
    for (int i = cur; i >= first; --i) {
        QAction* a = menu->addAction(historyLabel(t[static_cast<size_t>(i - 1)], t[static_cast<size_t>(i)]));
        if (i == cur) {
            QFont f = a->font();
            f.setBold(true);
            a->setFont(f);
        }
        // Klick auf einen Schritt: diesen Schritt und alle danach rueckgaengig machen
        connect(a, &QAction::triggered, this, [this, i] { jumpToHistory(i - 1); });
    }
    if (cur == 0) menu->addAction(QString::fromUtf8("Nichts rückgängig zu machen"))->setEnabled(false);
    menu->addSeparator();
    menu->addAction(QString::fromUtf8("Verlauf anzeigen …"), this, [this] { showHistory(); });
}

void MainWindow::refreshHistoryList()
{
    if (!m_historyList) return;
    int cur = 0;
    const auto t = historyTimeline(&cur);
    m_historyList->clear();
    for (int i = 0; i < static_cast<int>(t.size()); ++i) {
        const QString label = i == 0 ? QString::fromUtf8("Ausgangszustand")
                                     : historyLabel(t[static_cast<size_t>(i - 1)], t[static_cast<size_t>(i)]);
        auto* item = new QListWidgetItem(QString("%1  %2").arg(i, 3).arg(label), m_historyList);
        if (i == cur) {
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
            item->setIcon(makeIcon(Icon::EndOfPart));
        } else if (i > cur) {
            item->setForeground(QColor(150, 150, 150));
        }
    }
    m_historyList->setCurrentRow(cur);
    m_historyList->scrollToItem(m_historyList->item(cur));
}

void MainWindow::showHistory()
{
    if (!m_historyDlg) {
        m_historyDlg = new QDialog(this, Qt::Tool);
        m_historyDlg->setWindowTitle("Verlauf");
        m_historyDlg->resize(340, 420);
        auto* lay = new QVBoxLayout(m_historyDlg);
        auto* hint = new QLabel(QString::fromUtf8("Doppelklick springt zu diesem Stand. Grau = rückgängig gemacht, "
                                                  "mit Strg+Y oder Doppelklick wiederherstellbar."));
        hint->setWordWrap(true);
        lay->addWidget(hint);
        m_historyList = new QListWidget;
        lay->addWidget(m_historyList, 1);
        connect(m_historyList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* it) {
            jumpToHistory(m_historyList->row(it));
            refreshHistoryList();
        });
    }
    refreshHistoryList();
    m_historyDlg->show();
    m_historyDlg->raise();
}

void MainWindow::restoreText(const std::string& text)
{
    m_doc.fromText(text);
    m_restoring = true;
    rebuild();
    m_restoring = false;
}

bool MainWindow::maybeSave()
{
    if (!m_docOpen || !m_modified) return true;
    const auto answer = QMessageBox::question(this, "FormWerk",
        QString::fromUtf8("Änderungen an \"%1\" speichern?").arg(QString::fromStdString(m_doc.name())),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (answer == QMessageBox::Cancel) return false;
    if (answer == QMessageBox::Save) return cmdSave();
    clearAutoSave(); // Aenderungen bewusst verworfen
    return true;
}

void MainWindow::cmdNew()
{
    if (!maybeSave()) return;
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.clear("Bauteil1");
    m_filePath.clear();
    m_slice = fw::SliceResult{};
    resetHistory();
    m_docOpen = true;
    m_modified = false;
    showModel();
    QTimer::singleShot(0, this, [this] { rebuild(true); m_modified = false; updateTitle(); });
}

void MainWindow::cmdCloseDoc()
{
    if (!m_docOpen || !maybeSave()) return;
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.clear("Bauteil1");
    m_filePath.clear();
    m_slice = fw::SliceResult{};
    resetHistory();
    m_docOpen = false;
    m_modified = false;
    rebuild();
    m_modified = false;
    updateTitle();
    showHome();
}

void MainWindow::cmdOpen()
{
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("Öffnen"),
        QSettings().value("letzterOrdner").toString(),
        QString::fromUtf8("Alle unterstützten (*.fwpart *.fwasm *.step *.stp *.stl *.3mf);;FormWerk-Bauteil (*.fwpart);;"
                          "FormWerk-Baugruppe (*.fwasm);;STEP (*.step *.stp);;STL (*.stl);;3MF (*.3mf)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(".fwasm", Qt::CaseInsensitive) && !maybeSave()) return;
    openFile(path);
}

void MainWindow::openAssembly(const QString& path)
{
    auto* w = new AssemblyWindow(this);
    w->openPart = [this](const QString& p) {
        if (!maybeSave()) return;
        openFile(p);
        raise();
        activateWindow();
    };
    w->fileSaved = [this](const QString& p) { addRecent(p); };
    w->printParts = [this](const QString& name, const std::vector<std::pair<std::string, TopoDS_Shape>>& parts) {
        printParts(name, parts);
        raise();
        activateWindow();
    };
    if (!path.isEmpty() && !w->openFile(path)) {
        w->deleteLater();
        return;
    }
    w->show();
}

// Liest STEP/STL mit Wartecursor; leerer Koerper bei Fehler (Meldung wurde gezeigt)
TopoDS_Shape MainWindow::readModelFile(const QString& path)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage(QString::fromUtf8("Lese %1 …").arg(QFileInfo(path).fileName()));
    QApplication::processEvents();
    TopoDS_Shape s;
    QString error;
    try {
        s = fw::importShape(QFile::encodeName(path).toStdString());
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
    } catch (...) {
        error = QString::fromUtf8("Geometriefehler beim Einlesen");
    }
    QApplication::restoreOverrideCursor();
    statusBar()->clearMessage();
    if (s.IsNull())
        QMessageBox::warning(this, "Importieren", QString::fromUtf8("%1 konnte nicht importiert werden.\n%2")
                                                      .arg(QFileInfo(path).fileName(), error));
    return s;
}

void MainWindow::cmdImport()
{
    if (m_editFeature || m_pickingPlane) return;
    const QString path = QFileDialog::getOpenFileName(this, "Importieren", QSettings().value("letzterOrdner").toString(),
        "3D-Modelle (*.step *.stp *.stl *.3mf);;STEP (*.step *.stp);;STL (*.stl);;3MF (*.3mf)");
    if (path.isEmpty()) return;
    if (!m_docOpen) { openFile(path); return; }
    if (QFileInfo(path).suffix().compare("3mf", Qt::CaseInsensitive) == 0) { open3mf(path, false); return; }
    const TopoDS_Shape s = readModelFile(path);
    if (s.IsNull()) return;
    m_doc.addFeature(std::make_shared<fw::ImportFeature>(m_doc.nextName("Import"), s, QFileInfo(path).fileName().toStdString()));
    rebuild(true);
}

bool MainWindow::open3mf(const QString& path, bool newDoc)
{
    QApplication::setOverrideCursor(Qt::WaitCursor);
    statusBar()->showMessage(QString::fromUtf8("Lese %1 …").arg(QFileInfo(path).fileName()));
    QApplication::processEvents();
    fw::ThreeMFFile file;
    QString error;
    try {
        file = fw::read3mf(QFile::encodeName(path).toStdString());
    } catch (const std::exception& e) {
        error = QString::fromUtf8(e.what());
    } catch (...) {
        error = QString::fromUtf8("Geometriefehler beim Einlesen");
    }
    QApplication::restoreOverrideCursor();
    statusBar()->clearMessage();
    if (!error.isEmpty()) {
        QMessageBox::warning(this, "3MF importieren", QString::fromUtf8("%1 konnte nicht gelesen werden.\n%2").arg(QFileInfo(path).fileName(), error));
        return false;
    }
    if (newDoc) {
        endFeatureEdit(false);
        if (m_editSketch) finishSketch(false);
        exitPrintEnvironment();
        m_doc.clear(QFileInfo(path).completeBaseName().toStdString());
        m_filePath.clear();
        m_slice = fw::SliceResult{};
        resetHistory();
        m_docOpen = true;
        showModel();
    }
    const std::string source = QFileInfo(path).fileName().toStdString();
    for (const auto& o : file.objects) {
        // Objektname als Elementname (ohne Zeichen, die das Dateiformat trennen)
        std::string base;
        for (const char c : o.name)
            if (c != ';' && c != '=' && c != ',' && c != '/' && c != '\n' && c != '\r') base += c;
        while (!base.empty() && std::isdigit(static_cast<unsigned char>(base.back()))) base.pop_back();
        while (!base.empty() && (base.back() == ' ' || base.back() == '.' || base.back() == '_' || base.back() == '-')) base.pop_back();
        if (base.empty() || base.size() > 40) base = "Import";
        auto f = std::make_shared<fw::ImportFeature>(m_doc.nextName(base), o.shape, source);
        f->color = o.color;
        m_doc.addFeature(f);
    }
    // Druckeinstellungen aus der Datei anbieten
    fw::PrinterProfile fromFile = m_profile;
    const auto applied = fw::applyProjectSettings(file.files, fromFile);
    auto finish = [this, newDoc, n = file.objects.size(), applied] {
        rebuild(true);
        if (newDoc) m_modified = true;
        updateTitle();
        statusBar()->showMessage(QString::fromUtf8("3MF: %1 Objekt(e) importiert%2").arg(n)
                                     .arg(n > 1 ? QString::fromUtf8(" – im 3D-Druck sind sie einzelne Druckteile") : QString()), 8000);
    };
    if (newDoc) QTimer::singleShot(0, this, finish);
    else finish();
    if (!applied.empty()) {
        QStringList lines;
        for (const auto& l : applied) lines << QString::fromUtf8(l.c_str());
        QMessageBox box(QMessageBox::Question, "3MF importieren",
                        QString::fromUtf8("Die Datei enthält Druckeinstellungen. In das aktuelle Druckprofil übernehmen?"),
                        QMessageBox::Yes | QMessageBox::No, this);
        box.setInformativeText(lines.join("\n"));
        box.setDefaultButton(QMessageBox::Yes);
        if (box.exec() == QMessageBox::Yes) {
            m_profile = fromFile;
            QSettings().setValue("druckprofil", QByteArray::fromStdString(fw::serializeProfile(m_profile)));
            m_profileLabel->setText(QString::fromStdString(m_profile.name));
            m_slice = fw::SliceResult{};
        }
    }
    return true;
}

void MainWindow::cmdExport3mf()
{
    if (m_doc.body().IsNull()) return;
    const QString start = QDir(QSettings().value("letzterOrdner").toString()).filePath(QString::fromStdString(m_doc.name()) + ".3mf");
    QString path = QFileDialog::getSaveFileName(this, "3MF exportieren", start, "3MF-Dateien (*.3mf)");
    if (path.isEmpty()) return;
    if (!path.endsWith(".3mf", Qt::CaseInsensitive)) path += ".3mf";
    QApplication::setOverrideCursor(Qt::WaitCursor);
    fw::ThreeMFFile file;
    file.title = m_doc.name();
    static const char* palette[] = {"#739ed9", "#eba859", "#80c78c", "#d98599", "#b399e0", "#d9cc66"};
    if (multiPart() && ensureSplit()) {
        // Jedes Druckteil als eigenes Objekt, so wie es auf den Betten liegt (weitere Betten rechts daneben)
        const auto& plates = ensurePlates();
        for (size_t pi = 0; pi < plates.plates.size(); ++pi) {
            const fw::BedPlate& plate = plates.plates[pi];
            const fw::PrintPlacement pl = m_doc.placement(1000 + static_cast<int>(pi));
            gp_Trsf shift;
            shift.SetTranslation(fw::bedPlacement(fw::placeForPrint(plate.shape, pl), m_profile, pl.x, pl.y)
                                 + gp_Vec((m_profile.bedX + 20) * static_cast<double>(pi), 0, 0));
            const gp_Trsf rot = fw::placementRotation(pl, plate.shape);
            for (size_t k = 0; k < plate.parts.size(); ++k) {
                const int i = plate.parts[k];
                const auto& part = m_split.parts[static_cast<size_t>(i)];
                const TopoDS_Shape placed = fw::placeForPrint(part.shape, m_doc.placement(i));
                file.objects.push_back({part.name, BRepBuilderAPI_Transform(placed, shift * rot * plate.moves[k], true).Shape(),
                                        part.color.empty() ? std::string(palette[static_cast<size_t>(i) % 6]) : part.color, 0});
            }
        }
        for (const int i : plates.tooBig) {
            const auto& part = m_split.parts[static_cast<size_t>(i)];
            file.objects.push_back({part.name, fw::placeForPrint(part.shape, m_doc.placement(i)), part.color, 0});
        }
    } else {
        const fw::PrintPlacement pl = currentPlacement();
        const TopoDS_Shape placed = fw::placeForPrint(m_doc.body(), pl);
        gp_Trsf t;
        t.SetTranslation(fw::bedPlacement(placed, m_profile, pl.x, pl.y));
        file.objects.push_back({m_doc.name(), BRepBuilderAPI_Transform(placed, t, true).Shape(), m_profile.startColor, 0});
    }
    file.files[fw::projectSettingsFile()] = fw::serializeProfile(m_profile);
    const bool ok = fw::write3mf(QFile::encodeName(path).toStdString(), file);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        QMessageBox::warning(this, "3MF exportieren", "Die Datei konnte nicht geschrieben werden.");
        return;
    }
    QSettings().setValue("letzterOrdner", QFileInfo(path).absolutePath());
    statusBar()->showMessage(QString::fromUtf8("3MF gespeichert: %1 (%2 Objekt(e), mit Druckprofil)").arg(QFileInfo(path).fileName()).arg(file.objects.size()), 8000);
}

void MainWindow::cmdExportStep()
{
    if (m_doc.body().IsNull()) return;
    const QString path = QFileDialog::getSaveFileName(this, "STEP exportieren",
        QString::fromStdString(m_doc.name()) + ".step", "STEP-Dateien (*.step *.stp)");
    if (path.isEmpty()) return;
    if (!m_doc.exportStep(QFile::encodeName(path).toStdString()))
        QMessageBox::warning(this, "STEP exportieren", "Die Datei konnte nicht geschrieben werden.");
}

bool MainWindow::openFile(const QString& path)
{
    const QString ext = QFileInfo(path).suffix().toLower();
    if (ext == "fwasm") {
        openAssembly(path);
        return true;
    }
    if (ext == "3mf") {
        if (!maybeSave()) return false;
        return open3mf(path, true);
    }
    if (ext == "step" || ext == "stp" || ext == "stl") {
        // Fremdes Modell: neues Bauteil mit dem importierten Koerper
        if (!maybeSave()) return false;
        const TopoDS_Shape s = readModelFile(path);
        if (s.IsNull()) return false;
        endFeatureEdit(false);
        if (m_editSketch) finishSketch(false);
        exitPrintEnvironment();
        m_doc.clear(QFileInfo(path).completeBaseName().toStdString());
        m_doc.addFeature(std::make_shared<fw::ImportFeature>("Import1", s, QFileInfo(path).fileName().toStdString()));
        m_filePath.clear();
        m_slice = fw::SliceResult{};
        resetHistory();
        m_docOpen = true;
        showModel();
        QTimer::singleShot(0, this, [this] { rebuild(true); m_modified = true; updateTitle(); });
        return true;
    }
    QFile f(path);
    std::string err;
    fw::PartDocument tmp;
    if (!f.open(QIODevice::ReadOnly) || !tmp.fromText(f.readAll().toStdString(), &err)) {
        QMessageBox::warning(this, QString::fromUtf8("Bauteil öffnen"),
            QString::fromUtf8("Die Datei konnte nicht gelesen werden.\n%1").arg(QString::fromStdString(err)));
        return false;
    }
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.fromText(tmp.toText());
    m_filePath = path;
    m_slice = fw::SliceResult{};
    resetHistory();
    m_docOpen = true;
    showModel();
    QTimer::singleShot(0, this, [this] { rebuild(true); });
    m_modified = false;
    updateTitle();
    addRecent(path);
    return true;
}

bool MainWindow::cmdSave()
{
    if (m_filePath.isEmpty()) return cmdSaveAs();
    return writeFile(m_filePath);
}

bool MainWindow::cmdSaveAs()
{
    const QString start = m_filePath.isEmpty()
        ? QSettings().value("letzterOrdner").toString() + "/" + QString::fromStdString(m_doc.name()) + ".fwpart"
        : m_filePath;
    QString path = QFileDialog::getSaveFileName(this, "Bauteil speichern unter", start, "FormWerk-Bauteil (*.fwpart)");
    if (path.isEmpty()) return false;
    if (!path.endsWith(".fwpart", Qt::CaseInsensitive)) path += ".fwpart";
    m_doc.setName(QFileInfo(path).completeBaseName().toStdString());
    if (!writeFile(path)) return false;
    m_filePath = path;
    m_lastText = m_doc.toText(); // Namensaenderung ist keine rueckgaengig machbare Aenderung
    refreshBrowser();
    updateTitle();
    return true;
}

bool MainWindow::writeFile(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(this, "Speichern", "Die Datei konnte nicht geschrieben werden.");
        return false;
    }
    // Vorschaubild fuer Startseite und Explorer (in der Druckumgebung zeigt die Ansicht das Druckbett)
    QByteArray png;
    if (!m_inPrintEnv && m_view->isVisible()) png = m_view->thumbnailPng();
    const std::vector<unsigned char> bytes(png.begin(), png.end());
    f.write(QByteArray::fromStdString(fw::withThumbnail(m_doc.toText(true), bytes)));
    m_modified = false;
    clearAutoSave();
    updateTitle();
    for (QObject* o : children())
        if (auto* w = dynamic_cast<AssemblyWindow*>(o)) w->reloadParts();
    addRecent(path);
    statusBar()->showMessage(QString("Gespeichert: %1").arg(path), 4000);
    return true;
}

void MainWindow::addRecent(const QString& path)
{
    QSettings s;
    QStringList list = s.value("zuletztGeoeffnet").toStringList();
    list.removeAll(path);
    list.prepend(path);
    while (list.size() > 8) list.removeLast();
    s.setValue("zuletztGeoeffnet", list);
    s.setValue("letzterOrdner", QFileInfo(path).absolutePath());
    updateRecentMenu();
    if (m_recentList) refreshHomePage();
}

void MainWindow::updateRecentMenu()
{
    m_recentMenu->clear();
    const QStringList list = QSettings().value("zuletztGeoeffnet").toStringList();
    for (const QString& path : list) {
        m_recentMenu->addAction(QFileInfo(path).fileName(), this, [this, path] {
            if (path.endsWith(".fwasm", Qt::CaseInsensitive) || maybeSave()) openFile(path);
        })->setToolTip(path);
    }
    m_recentMenu->setEnabled(!list.isEmpty());
}

void MainWindow::closeEvent(QCloseEvent* e)
{
    if (m_sliceWatcher->isRunning()) {
        m_cancelSlice = true;
        m_sliceWatcher->waitForFinished();
    }
    if (maybeSave()) {
        clearAutoSave();
        if (m_sessionLock) m_sessionLock->unlock();
        e->accept();
    } else {
        e->ignore();
    }
}

// --- Automatisch sichern + Wiederherstellen -------------------------------------------

QString MainWindow::recoveryDir() const
{
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Wiederherstellung";
}

void MainWindow::setupAutoSave()
{
    QDir().mkpath(recoveryDir());
    m_sessionId = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + "-"
        + QString::number(QCoreApplication::applicationPid());
    // Die Sperrdatei zeigt anderen laufenden FormWerk-Fenstern, dass diese Sicherung lebt
    m_sessionLock = new QLockFile(recoveryDir() + "/" + m_sessionId + ".lock");
    m_sessionLock->setStaleLockTime(0);
    m_sessionLock->tryLock(0);
    m_autoSaveTimer = new QTimer(this);
    connect(m_autoSaveTimer, &QTimer::timeout, this, [this] { autoSaveNow(); });
    const int minutes = QSettings().value("sichern/minuten", 5).toInt();
    if (minutes > 0) m_autoSaveTimer->start(minutes * 60 * 1000);
    if (qEnvironmentVariableIsSet("FORMWERK_AUTOSAVE_TEST")) m_autoSaveTimer->start(3000);
}

void MainWindow::autoSaveNow()
{
    if (!m_docOpen || !m_modified) {
        clearAutoSave();
        return;
    }
    const bool ok = fw::writeRecovery(recoveryDir().toStdString(), m_sessionId.toStdString(), m_doc.toText(true),
        m_filePath.toStdString(), m_doc.name(), QDateTime::currentSecsSinceEpoch());
    if (ok) {
        m_hasAutoSave = true;
        statusBar()->showMessage(QString::fromUtf8("Automatisch gesichert um %1")
            .arg(QTime::currentTime().toString("HH:mm")), 4000);
    }
}

void MainWindow::clearAutoSave()
{
    if (!m_hasAutoSave || m_sessionId.isEmpty()) return;
    fw::removeRecovery(recoveryDir().toStdString(), m_sessionId.toStdString());
    m_hasAutoSave = false;
}

void MainWindow::checkRecovery(bool explicitRequest)
{
    const QString dir = recoveryDir();
    std::vector<fw::RecoveryEntry> entries;
    for (const auto& e : fw::listRecovery(dir.toStdString())) {
        const QString id = QString::fromStdString(e.id);
        if (id == m_sessionId) continue;
        // Gehoert die Sicherung einem noch laufenden FormWerk, bleibt sie unangetastet
        QLockFile other(dir + "/" + id + ".lock");
        other.setStaleLockTime(0); // nur tote Prozesse gelten als verwaist
        if (!other.tryLock(0)) continue;
        other.unlock();
        entries.push_back(e);
    }
    if (entries.empty()) {
        if (explicitRequest)
            QMessageBox::information(this, "Wiederherstellen", "Es sind keine automatischen Sicherungen vorhanden.");
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8("Dokumente wiederherstellen"));
    dlg.resize(560, 320);
    auto* lay = new QVBoxLayout(&dlg);
    auto* info = new QLabel(QString::fromUtf8(
        "FormWerk wurde nicht ordnungsgemäß beendet. Für folgende Bauteile gibt es automatische "
        "Sicherungen mit nicht gespeicherten Änderungen:"));
    info->setWordWrap(true);
    lay->addWidget(info);
    auto* list = new QListWidget;
    list->setIconSize(QSize(32, 32));
    for (const auto& e : entries) {
        const QString when = QDateTime::fromSecsSinceEpoch(e.time).toString("dd.MM.yyyy HH:mm");
        const QString where = e.originalPath.empty() ? QString::fromUtf8("noch nie gespeichert")
                                                     : QString::fromStdString(e.originalPath);
        auto* it = new QListWidgetItem(makeIcon(Icon::Disk),
            QString("%1   (%2)\n%3").arg(QString::fromStdString(e.name), when, where));
        list->addItem(it);
    }
    list->setCurrentRow(0);
    lay->addWidget(list, 1);
    auto* box = new QDialogButtonBox;
    auto* bRestore = box->addButton("Wiederherstellen", QDialogButtonBox::AcceptRole);
    auto* bDiscard = box->addButton("Verwerfen", QDialogButtonBox::DestructiveRole);
    box->addButton(QString::fromUtf8("Später"), QDialogButtonBox::RejectRole);
    lay->addWidget(box);
    int action = 0; // 0 spaeter, 1 wiederherstellen, 2 verwerfen
    connect(bRestore, &QPushButton::clicked, &dlg, [&] { action = 1; dlg.accept(); });
    connect(bDiscard, &QPushButton::clicked, &dlg, [&] {
        if (QMessageBox::question(&dlg, "Verwerfen",
                QString::fromUtf8("Die gewählte Sicherung endgültig löschen?")) != QMessageBox::Yes)
            return;
        action = 2;
        dlg.accept();
    });
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(list, &QListWidget::itemDoubleClicked, &dlg, [&] { action = 1; dlg.accept(); });
    dlg.exec();
    const int row = list->currentRow();
    if (action == 0 || row < 0 || row >= static_cast<int>(entries.size())) return;
    const fw::RecoveryEntry e = entries[static_cast<size_t>(row)];
    if (action == 2) {
        fw::removeRecovery(dir.toStdString(), e.id);
        QFile::remove(dir + "/" + QString::fromStdString(e.id) + ".lock");
        if (entries.size() > 1) QTimer::singleShot(0, this, [this] { checkRecovery(false); });
        return;
    }
    if (!maybeSave()) return;
    fw::PartDocument tmp;
    std::string err;
    if (!tmp.fromText(fw::readRecoveryText(e), &err)) {
        QMessageBox::warning(this, "Wiederherstellen",
            QString::fromUtf8("Die Sicherung konnte nicht gelesen werden.\n%1").arg(QString::fromStdString(err)));
        return;
    }
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.fromText(tmp.toText());
    const QString orig = QString::fromStdString(e.originalPath);
    m_filePath = (!orig.isEmpty() && QFileInfo(orig).absoluteDir().exists()) ? orig : QString();
    m_slice = fw::SliceResult{};
    resetHistory();
    m_docOpen = true;
    showModel();
    QTimer::singleShot(0, this, [this] { rebuild(true); m_modified = true; updateTitle(); autoSaveNow(); });
    // Die Sicherung gehoert ab jetzt zu dieser Sitzung
    fw::removeRecovery(dir.toStdString(), e.id);
    QFile::remove(dir + "/" + QString::fromStdString(e.id) + ".lock");
    statusBar()->showMessage(QString::fromUtf8("Wiederhergestellt: %1 – bitte speichern").arg(QString::fromStdString(e.name)), 8000);
}

void MainWindow::cmdAutoSaveSettings()
{
    QDialog dlg(this);
    dlg.setWindowTitle("Automatisch sichern");
    auto* lay = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout;
    auto* minutes = new QSpinBox;
    minutes->setRange(0, 60);
    minutes->setSuffix(" min");
    minutes->setSpecialValueText("aus");
    minutes->setValue(QSettings().value("sichern/minuten", 5).toInt());
    form->addRow("Sichern alle", minutes);
    lay->addLayout(form);
    auto* hint = new QLabel(QString::fromUtf8(
        "Nicht gespeicherte Änderungen werden regelmäßig in einen Wiederherstellungsordner "
        "gesichert. Stürzt FormWerk ab oder fällt der Strom aus, bietet FormWerk beim nächsten "
        "Start an, sie wiederherzustellen. Ihre eigentliche Datei wird dabei nie überschrieben."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #555;");
    lay->addWidget(hint);
    auto* row = new QHBoxLayout;
    auto* bFolder = new QPushButton("Ordner öffnen");
    auto* bNow = new QPushButton("Jetzt wiederherstellen …");
    row->addWidget(bFolder);
    row->addWidget(bNow);
    row->addStretch();
    lay->addLayout(row);
    connect(bFolder, &QPushButton::clicked, &dlg, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(recoveryDir()));
    });
    connect(bNow, &QPushButton::clicked, &dlg, [this, &dlg] { dlg.accept(); checkRecovery(true); });
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &dlg, [this, &dlg, minutes] {
        QSettings().setValue("sichern/minuten", minutes->value());
        if (minutes->value() > 0) m_autoSaveTimer->start(minutes->value() * 60 * 1000);
        else m_autoSaveTimer->stop();
        dlg.accept();
    });
    connect(box, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(box);
    dlg.exec();
}

// --- Druck-Modifikatoren ------------------------------------------------------------

void MainWindow::displayModifiers(const gp_Vec& shift, const std::vector<fw::PrintModifier>* mods)
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (auto& a : m_modifierAis) ctx->Remove(a, false);
    m_modifierAis.clear();
    for (const auto& m : mods ? *mods : m_doc.modifiers()) {
        TopoDS_Shape s;
        const gp_Pnt c(m.cx + shift.X(), m.cy + shift.Y(), m.cz + shift.Z());
        if (m.shape == fw::PrintModifier::Shape::Box)
            s = BRepPrimAPI_MakeBox(gp_Pnt(c.X() - m.sx / 2, c.Y() - m.sy / 2, c.Z() - m.sz / 2), m.sx, m.sy, m.sz).Shape();
        else
            s = BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(c.X(), c.Y(), c.Z() - m.sz / 2), gp::DZ()), m.sx / 2, m.sz).Shape();
        Handle(AIS_Shape) a = new AIS_Shape(s);
        const Quantity_Color col = m.role == fw::PrintModifier::Role::InfillZone ? Quantity_Color(0.25, 0.65, 0.35, Quantity_TOC_sRGB)
            : m.role == fw::PrintModifier::Role::SupportEnforcer ? Quantity_Color(0.15, 0.65, 0.80, Quantity_TOC_sRGB)
                                                                  : Quantity_Color(0.85, 0.30, 0.25, Quantity_TOC_sRGB);
        a->SetColor(col);
        a->SetTransparency(0.75);
        ctx->Display(a, AIS_Shaded, -1, false);
        if (m_placeMode) ctx->Deactivate(a); // Klicks gehen an das Teil
        m_modifierAis.push_back(a);
    }
    m_view->redraw();
}

void MainWindow::cmdAddModifier(fw::PrintModifier::Role role)
{
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Modifikator", "Bitte zuerst einen Körper modellieren.");
        return;
    }
    Bnd_Box box;
    BRepBndLib::Add(m_doc.body(), box);
    double x0, y0, z0, x1, y1, z1;
    box.Get(x0, y0, z0, x1, y1, z1);
    fw::PrintModifier m;
    m.role = role;
    for (int i = 1;; ++i) {
        const std::string n = "Modifikator" + std::to_string(i);
        if (std::none_of(m_doc.modifiers().begin(), m_doc.modifiers().end(), [&](const fw::PrintModifier& o) { return o.name == n; })) {
            m.name = n;
            break;
        }
    }
    m.cx = (x0 + x1) / 2; m.cy = (y0 + y1) / 2; m.cz = (z0 + z1) / 2;
    m.sx = std::max(1.0, (x1 - x0) / 3); m.sy = std::max(1.0, (y1 - y0) / 3); m.sz = std::max(1.0, z1 - z0 + 2);
    ModifierDialog dlg(m, this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_doc.modifiers().push_back(dlg.modifier());
    rebuild();
}

void MainWindow::cmdEditModifier(int index)
{
    if (index < 0 || index >= static_cast<int>(m_doc.modifiers().size())) return;
    ModifierDialog dlg(m_doc.modifiers()[static_cast<size_t>(index)], this);
    if (dlg.exec() != QDialog::Accepted) return;
    m_doc.modifiers()[static_cast<size_t>(index)] = dlg.modifier();
    rebuild();
}

// --- Teilen fuer den Druck -------------------------------------------------------

bool MainWindow::importJob() const
{
    int n = 0;
    for (const auto& f : m_doc.features()) {
        if (f->isSuppressed()) continue;
        if (f->type() != fw::FeatureType::Import) return false;
        ++n;
    }
    return n >= 2;
}

void MainWindow::printParts(const QString& name, const std::vector<std::pair<std::string, TopoDS_Shape>>& parts)
{
    if (parts.empty()) return;
    if (!maybeSave()) return;
    endFeatureEdit(false);
    if (m_editSketch) finishSketch(false);
    exitPrintEnvironment();
    m_doc.clear(name.toStdString());
    m_filePath.clear();
    // Teile nebeneinander, damit sie sich im Modell nicht ueberschneiden
    double x = 0;
    int idx = 0;
    std::map<std::string, int> count;
    for (const auto& [pname, shape] : parts) {
        Bnd_Box b;
        BRepBndLib::Add(shape, b);
        if (b.IsVoid()) continue;
        double x0, y0, z0, x1, y1, z1;
        b.Get(x0, y0, z0, x1, y1, z1);
        gp_Trsf t;
        t.SetTranslation(gp_Vec(x - x0, -y0, -z0));
        x += x1 - x0 + 10;
        std::string n = pname;
        if (++count[pname] > 1) n += " (" + std::to_string(count[pname]) + ")";
        auto f = std::make_shared<fw::ImportFeature>(n, shape.Moved(TopLoc_Location(t)), "Baugruppe");
        m_doc.addFeature(f);
        m_doc.setPlacement(idx++, fw::autoOrient(f->shape()));
    }
    m_slice = fw::SliceResult{};
    resetHistory();
    m_docOpen = true;
    showModel();
    rebuild(true);
    m_modified = true;
    updateTitle();
    enterPrintEnvironment();
    if (ensureSplit()) {
        m_activePart = static_cast<int>(m_split.parts.size()); // erstes Bett
        refreshPartCombo();
        showSplitView();
        m_view->fitAll();
    }
    statusBar()->showMessage(QString::fromUtf8("%1 Teile automatisch druckgerecht gelegt und auf %2 Bett(en) verteilt. "
                                               "Einzelteil im Auswahlfeld wählen, um die Lage zu ändern.")
                                 .arg(m_split.parts.size()).arg(ensurePlates().plates.size()), 10000);
}

bool MainWindow::ensureSplit()
{
    if (m_doc.splitPlan().empty() && importJob() && !m_doc.body().IsNull()) {
        // Mehrere importierte Koerper: jeder ist ein Druckteil
        const std::string key = "job|" + std::to_string(m_generation);
        if (key != m_splitKey) {
            m_split = fw::SplitResult{};
            for (const auto& f : m_doc.features()) {
                auto im = std::dynamic_pointer_cast<fw::ImportFeature>(f);
                if (!im || f->isSuppressed()) continue;
                fw::SplitPart p;
                p.name = f->name();
                p.shape = im->shape();
                p.color = im->color;
                m_split.parts.push_back(p);
            }
            m_split.ok = true;
            m_splitKey = key;
            refreshPartCombo();
        }
        return true;
    }
    const fw::SplitPlan& plan = m_doc.splitPlan();
    if (plan.empty() || m_doc.body().IsNull()) {
        if (!m_splitKey.empty()) {
            m_split = fw::SplitResult{};
            m_splitKey.clear();
            m_activePart = 0;
            refreshPartCombo();
        }
        return false;
    }
    const std::string key = std::to_string(m_generation) + "|" + fw::splitToText(plan);
    if (key != m_splitKey) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        statusBar()->showMessage("Teile werden berechnet ...");
        QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        m_split = fw::splitBody(m_doc.body(), plan);
        QApplication::restoreOverrideCursor();
        m_splitKey = key;
        if (m_activePart >= static_cast<int>(m_split.parts.size())) m_activePart = 0;
        refreshPartCombo();
        if (!m_split.ok) {
            statusBar()->showMessage(QString::fromUtf8("Teilen fehlgeschlagen: %1").arg(QString::fromStdString(m_split.error)), 8000);
        } else {
            QString msg = QString::fromUtf8("%1 Teile, %2 Verbinder (%3)").arg(m_split.parts.size()).arg(m_split.connectors)
                              .arg(QString::fromUtf8(fw::connectorName(plan.connector)));
            for (const auto& w : m_split.warnings) msg += " · " + QString::fromStdString(w);
            statusBar()->showMessage(msg, 8000);
        }
    }
    return m_split.ok;
}

void MainWindow::showSectionDialog(bool on)
{
    if (!on) {
        if (m_sectionDlg) m_sectionDlg->hide();
        m_view->setSection(false);
        return;
    }
    if (!m_sectionDlg) {
        auto* dlg = m_sectionDlg = new QDialog(this, Qt::Tool);
        dlg->setWindowTitle("Schnittansicht");
        auto* form = new QFormLayout(dlg);
        auto* axis = new QComboBox(dlg);
        axis->addItems({QString::fromUtf8("Seite (YZ, quer zu X)"), QString::fromUtf8("Vorne (XZ, quer zu Y)"),
                        QString::fromUtf8("Oben (XY, quer zu Z)")});
        axis->setCurrentIndex(1);
        auto* slider = new QSlider(Qt::Horizontal, dlg);
        slider->setRange(0, 1000);
        slider->setValue(500);
        auto* pos = new QDoubleSpinBox(dlg);
        pos->setRange(-10000, 10000);
        pos->setDecimals(2);
        pos->setSuffix(" mm");
        auto* flip = new QCheckBox(QString::fromUtf8("Andere Seite zeigen"), dlg);
        auto* cap = new QCheckBox(QString::fromUtf8("Schnittfläche füllen"), dlg);
        cap->setChecked(true);
        auto* close = new QPushButton(QString::fromUtf8("Schließen"), dlg);
        form->addRow("Ebene", axis);
        form->addRow("Lage", slider);
        form->addRow("Position", pos);
        form->addRow(flip);
        form->addRow(cap);
        form->addRow(close);
        auto range = [this, axis](double& lo, double& hi) {
            Bnd_Box b = m_view->sceneBounds();
            if (b.IsVoid()) { lo = -50; hi = 50; return; }
            double v[6];
            b.Get(v[0], v[1], v[2], v[3], v[4], v[5]);
            const int a = axis->currentIndex();
            lo = v[a];
            hi = v[a + 3];
            if (hi - lo < 1e-6) { lo -= 1; hi += 1; }
        };
        auto apply = [this, axis, pos, flip, cap] {
            m_view->setSection(true, axis->currentIndex(), pos->value(), flip->isChecked(), cap->isChecked());
        };
        auto fromSlider = [range, slider, pos] {
            double lo, hi;
            range(lo, hi);
            const QSignalBlocker blk(pos);
            pos->setValue(lo + (hi - lo) * slider->value() / 1000.0);
        };
        connect(slider, &QSlider::valueChanged, dlg, [fromSlider, apply] { fromSlider(); apply(); });
        connect(pos, &QDoubleSpinBox::valueChanged, dlg, [range, slider, pos, apply] {
            double lo, hi;
            range(lo, hi);
            const QSignalBlocker blk(slider);
            slider->setValue(static_cast<int>(std::lround((pos->value() - lo) / (hi - lo) * 1000)));
            apply();
        });
        connect(axis, &QComboBox::currentIndexChanged, dlg, [fromSlider, apply] { fromSlider(); apply(); });
        connect(flip, &QCheckBox::toggled, dlg, apply);
        connect(cap, &QCheckBox::toggled, dlg, apply);
        connect(close, &QPushButton::clicked, dlg, [this] { m_actSection->setChecked(false); });
        connect(dlg, &QDialog::rejected, dlg, [this] { m_actSection->setChecked(false); });
        fromSlider();
        m_sectionApply = apply;
        dlg->adjustSize();
        const QPoint br = m_view->mapToGlobal(QPoint(m_view->width(), m_view->height()));
        dlg->move(br - QPoint(dlg->width() + 60, dlg->height() + 30));
    }
    m_sectionDlg->show();
    m_sectionDlg->raise();
    if (m_sectionApply) m_sectionApply();
}

TopoDS_Shape MainWindow::printBody()
{
    if (ensureSplit() && plateIndex() >= 0) {
        const auto& plates = ensurePlates();
        const int idx = plateIndex();
        if (idx < static_cast<int>(plates.plates.size())) return plates.plates[static_cast<size_t>(idx)].shape;
        m_activePart = 0;
    }
    if (ensureSplit() && m_activePart >= 0 && m_activePart < static_cast<int>(m_split.parts.size()))
        return m_split.parts[static_cast<size_t>(m_activePart)].shape;
    if (multiPart()) {
        QMessageBox::warning(this, "Teilen", QString::fromUtf8("Das Bauteil konnte nicht geteilt werden: %1")
                                                 .arg(QString::fromStdString(m_split.error)));
        return {};
    }
    return m_doc.body();
}

void MainWindow::refreshPartCombo()
{
    if (!m_partCombo) return;
    m_partCombo->blockSignals(true);
    m_partCombo->clear();
    if (m_split.ok && multiPart()) {
        for (const auto& p : m_split.parts) {
            Bnd_Box b;
            BRepBndLib::Add(p.shape, b);
            double x0, y0, z0, x1, y1, z1;
            b.Get(x0, y0, z0, x1, y1, z1);
            const bool fits = x1 - x0 <= m_profile.bedX && y1 - y0 <= m_profile.bedY && z1 - z0 <= m_profile.maxZ;
            m_partCombo->addItem(QString::fromUtf8("%1  (%2 × %3 × %4)%5").arg(QString::fromStdString(p.name))
                                     .arg(x1 - x0, 0, 'f', 0).arg(y1 - y0, 0, 'f', 0).arg(z1 - z0, 0, 'f', 0)
                                     .arg(fits ? "" : QString::fromUtf8("  ⚠ zu groß")));
        }
        const auto& plates = ensurePlates();
        for (size_t k = 0; k < plates.plates.size(); ++k)
            m_partCombo->addItem(plateName(static_cast<int>(k)));
        if (m_activePart >= m_partCombo->count()) m_activePart = 0;
        m_partCombo->setCurrentIndex(m_activePart);
        m_partCombo->setEnabled(true);
    } else {
        m_partCombo->addItem("Ganzes Bauteil");
        m_partCombo->setEnabled(false);
    }
    m_partCombo->blockSignals(false);
}

void MainWindow::clearSplitView()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (auto& a : m_splitAis) ctx->Remove(a, false);
    m_splitAis.clear();
}

void MainWindow::showSplitView()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    clearSplitView();
    if (!m_inPrintEnv || m_printPreview) return;
    if (!ensureSplit()) {
        if (!m_bodyAis.IsNull() && !ctx->IsDisplayed(m_bodyAis))
            ctx->Display(m_bodyAis, m_visualStyle == 2 ? AIS_WireFrame : AIS_Shaded, 0, false);
        m_view->redraw();
        return;
    }
    if (!m_bodyAis.IsNull()) ctx->Erase(m_bodyAis, false);
    for (auto& s : m_sketchAis) ctx->Erase(s, false);
    static const Quantity_Color colors[] = {
        Quantity_Color(0.45, 0.62, 0.85, Quantity_TOC_sRGB), Quantity_Color(0.92, 0.66, 0.35, Quantity_TOC_sRGB),
        Quantity_Color(0.50, 0.78, 0.55, Quantity_TOC_sRGB), Quantity_Color(0.85, 0.52, 0.60, Quantity_TOC_sRGB),
        Quantity_Color(0.70, 0.60, 0.88, Quantity_TOC_sRGB), Quantity_Color(0.85, 0.80, 0.40, Quantity_TOC_sRGB)};
    // Eigene Farbe (z. B. aus einer 3MF), sonst Farbe aus der Palette
    auto partColor = [this](size_t i) {
        const std::string& c = m_split.parts[i].color;
        if (c.size() == 7) {
            const QColor q(QString::fromStdString(c));
            if (q.isValid()) return Quantity_Color(q.redF(), q.greenF(), q.blueF(), Quantity_TOC_sRGB);
        }
        return colors[i % 6];
    };
    auto showPart = [&](const TopoDS_Shape& shape, const Quantity_Color& color, double transparency) {
        Handle(AIS_Shape) a = new AIS_Shape(shape);
        a->SetColor(color);
        a->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
        // Netze (STL/3MF) bestehen aus Dreiecksflaechen: deren Kanten nicht zeichnen
        a->Attributes()->SetFaceBoundaryDraw(!isTriangleMesh(shape));
        a->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(Quantity_NOC_GRAY20, Aspect_TOL_SOLID, 1.0));
        if (transparency > 0) a->SetTransparency(transparency);
        ctx->Display(a, AIS_Shaded, -1, false);
        ctx->Deactivate(a);
        m_splitAis.push_back(a);
    };

    // Alle Teile angeordnet auf dem Druckbett
    if (const int idx = plateIndex(); idx >= 0 && idx < static_cast<int>(ensurePlates().plates.size())) {
        const fw::BedPlate& plate = m_plates.plates[static_cast<size_t>(idx)];
        const fw::PrintPlacement pl = currentPlacement();
        gp_Trsf shift;
        shift.SetTranslation(fw::bedPlacement(fw::placeForPrint(plate.shape, pl), m_profile, pl.x, pl.y));
        const gp_Trsf rot = fw::placementRotation(pl, plate.shape);
        showPart(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, -1.0), m_profile.bedX, m_profile.bedY, 1.0).Shape(),
                 Quantity_Color(0.20, 0.22, 0.25, Quantity_TOC_sRGB), 0);
        for (size_t k = 0; k < plate.parts.size(); ++k) {
            const int i = plate.parts[k];
            const auto& part = m_split.parts[static_cast<size_t>(i)];
            const TopoDS_Shape placed = fw::placeForPrint(part.shape, m_doc.placement(i));
            showPart(BRepBuilderAPI_Transform(placed, shift * rot * plate.moves[k], true).Shape(),
                     part.pins ? Quantity_Color(0.55, 0.55, 0.58, Quantity_TOC_sRGB) : partColor(static_cast<size_t>(i)), 0);
        }
        std::vector<fw::PrintModifier> none;
        displayModifiers(gp_Vec(), &none);
        m_view->redraw();
        return;
    }

    // Explosionsansicht: Teile entlang der Schnittachsen auseinandergezogen
    Bnd_Box box;
    BRepBndLib::Add(m_doc.body(), box);
    const double gap = box.IsVoid() ? 20.0 : 10.0 + 0.12 * std::sqrt(box.SquareExtent());
    for (size_t i = 0; i < m_split.parts.size(); ++i) {
        const auto& part = m_split.parts[i];
        gp_Trsf t;
        t.SetTranslation(part.explode * gap);
        showPart(BRepBuilderAPI_Transform(part.shape, t, true).Shape(),
                 part.pins ? Quantity_Color(0.55, 0.55, 0.58, Quantity_TOC_sRGB) : partColor(i),
                 static_cast<int>(i) != m_activePart ? 0.55 : 0.0);
    }
    m_view->redraw();
}

void MainWindow::cmdSplit()
{
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Teilen", QString::fromUtf8("Bitte zuerst einen Körper modellieren."));
        return;
    }
    enterPrintEnvironment();
    if (m_printPreview) setPrintPreview(false);
    Bnd_Box b;
    BRepBndLib::Add(m_doc.body(), b);
    double lo[3], hi[3];
    b.Get(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    const double size[3] = {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]};
    const double bed[3] = {m_profile.bedX, m_profile.bedY, m_profile.maxZ};
    fw::SplitPlan plan = m_doc.splitPlan();
    if (plan.empty()) plan.cuts = fw::autoCuts(m_doc.body(), bed[0], bed[1], bed[2], plan);
    const fw::SplitPlan before = m_doc.splitPlan();
    const TopoDS_Shape body = m_doc.body();
    SplitDialog dlg(plan, size, lo, bed, [body, bed](const fw::SplitPlan& p) { return fw::autoCuts(body, bed[0], bed[1], bed[2], p); }, this);
    connect(&dlg, &SplitDialog::applyRequested, this, [this](const fw::SplitPlan& p) {
        m_doc.splitPlan() = p;
        m_activePart = 0;
        showSplitView();
        m_view->fitAll();
    });
    const bool ok = dlg.exec() == QDialog::Accepted;
    m_doc.splitPlan() = before; // Vorschau zuruecknehmen, Uebernahme laeuft ueber rebuild (Rueckgaengig)
    if (ok) {
        m_doc.splitPlan() = dlg.removeRequested() ? fw::SplitPlan{} : dlg.plan();
        if (dlg.removeRequested()) m_doc.splitPlan().cuts.clear();
        if (fw::splitToText(m_doc.splitPlan()) != fw::splitToText(before)) m_doc.clearPartPlacements(); // Teile haben sich geaendert
        m_activePart = 0;
        rebuild(true);
    } else {
        showSplitView();
    }
}

void MainWindow::cmdSaveAllGcode()
{
    if (!ensureSplit()) {
        QMessageBox::information(this, "Alle Teile speichern",
            QString::fromUtf8("Das Bauteil ist nicht geteilt. Über \"Teilen\" Schnitte festlegen oder \"G-Code speichern\" verwenden."));
        return;
    }
    const auto& plates = ensurePlates();
    const int n = static_cast<int>(m_split.parts.size());
    bool onBed = false;
    {
        QMessageBox ask(QMessageBox::Question, "Alle Teile speichern",
                        QString::fromUtf8("%1 Teile lassen sich %2 anordnen.%3\n\n"
                                          "Auf einem Bett werden alle Teile in einem Druck gefertigt. "
                                          "Einzeln entsteht für jedes Teil eine eigene Datei.")
                            .arg(n)
                            .arg(plates.plates.size() == 1 ? QString::fromUtf8("auf einem Druckbett")
                                                           : QString::fromUtf8("auf %1 Druckbetten").arg(plates.plates.size()))
                            .arg(plates.tooBig.empty() ? QString()
                                                       : QString::fromUtf8(" %1 Teil(e) passen nicht auf das Bett.").arg(plates.tooBig.size())),
                        QMessageBox::Cancel, this);
        auto* bed = ask.addButton(plates.plates.size() == 1 ? QString::fromUtf8("Alle auf einem Bett")
                                                            : QString::fromUtf8("Auf %1 Betten").arg(plates.plates.size()),
                                  QMessageBox::AcceptRole);
        auto* single = ask.addButton(QString::fromUtf8("Jedes Teil einzeln"), QMessageBox::AcceptRole);
        ask.setDefaultButton(bed);
        if (plates.plates.empty()) bed->setEnabled(false);
        ask.exec();
        if (ask.clickedButton() != bed && ask.clickedButton() != single) return;
        onBed = ask.clickedButton() == bed;
    }
    const QString dir = QFileDialog::getExistingDirectory(this, QString::fromUtf8("Ordner für die G-Code-Dateien"),
        m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath());
    if (dir.isEmpty()) return;
    const QString base = m_filePath.isEmpty() ? QString::fromStdString(m_doc.name()) : QFileInfo(m_filePath).completeBaseName();

    struct Job { QString label, file; TopoDS_Shape shape; fw::PrintPlacement pl; std::vector<fw::PrintModifier> mods; };
    std::vector<Job> jobs;
    QStringList failed;
    if (onBed) {
        for (size_t k = 0; k < plates.plates.size(); ++k) {
            const int key = 1000 + static_cast<int>(k);
            jobs.push_back({plateName(static_cast<int>(k)).section("  (", 0, 0),
                            plates.plates.size() == 1 ? QString("%1_alle-teile.gcode").arg(base) : QString("%1_bett%2.gcode").arg(base).arg(k + 1),
                            plates.plates[k].shape, m_doc.placement(key), {}});
        }
        for (int i : plates.tooBig)
            failed << QString::fromUtf8("%1: passt nicht auf das Bett").arg(QString::fromStdString(m_split.parts[static_cast<size_t>(i)].name));
    } else {
        for (int i = 0; i < n; ++i) {
            const auto& part = m_split.parts[static_cast<size_t>(i)];
            const fw::PrintPlacement pl = m_doc.placement(i);
            jobs.push_back({QString::fromStdString(part.name),
                            QString("%1_%2.gcode").arg(base, part.pins ? QString("passstifte") : QString("teil%1").arg(i + 1)),
                            part.shape, pl, fw::placeModifiers(m_doc.modifiers(), pl, part.shape)});
        }
    }
    const int count = static_cast<int>(jobs.size());
    QProgressDialog progress(QString::fromUtf8("Wird geslict ..."), "Abbrechen", 0, count * 100, this);
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    QStringList done;
    double seconds = 0, grams = 0;
    for (int i = 0; i < count && !progress.wasCanceled(); ++i) {
        const Job& job = jobs[static_cast<size_t>(i)];
        progress.setLabelText(QString::fromUtf8("%1 von %2: %3").arg(i + 1).arg(count).arg(job.label));
        const auto r = fw::slice(fw::placeForPrint(job.shape, job.pl), m_profile, [&](double f) {
            progress.setValue(i * 100 + static_cast<int>(f * 99));
            QApplication::processEvents();
            return !progress.wasCanceled();
        }, job.mods, job.pl.x, job.pl.y);
        if (r.cancelled) break;
        if (!r.ok) { failed << QString("%1: %2").arg(job.label, QString::fromStdString(r.error)); continue; }
        QFile f(QDir(dir).filePath(job.file));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) { failed << job.file; continue; }
        f.write(QByteArray::fromStdString(r.gcode));
        const int minutes = static_cast<int>(r.estimatedSeconds / 60 + 0.5);
        done << QString::fromUtf8("%1  (%2 h %3 min, %4 g)").arg(job.file).arg(minutes / 60).arg(minutes % 60).arg(r.filamentGrams, 0, 'f', 0);
        seconds += r.estimatedSeconds;
        grams += r.filamentGrams;
    }
    progress.setValue(count * 100);
    const int minutes = static_cast<int>(seconds / 60 + 0.5);
    QString text = QString::fromUtf8("%1 Datei(en) gespeichert in %2\n\n%3\n\nGesamt ca. %4 h %5 min, %6 g Filament")
                       .arg(done.size()).arg(dir, done.join("\n")).arg(minutes / 60).arg(minutes % 60).arg(grams, 0, 'f', 0);
    if (!failed.isEmpty()) text += QString::fromUtf8("\n\nNicht gespeichert:\n") + failed.join("\n");
    QMessageBox::information(this, "Alle Teile speichern", text);
}

// --- Mehrere Teile auf einem Bett ------------------------------------------------

static double printMargin(const fw::PrinterProfile& pp)
{
    return pp.brimWidth + (pp.skirtLoops > 0 ? pp.skirtDistance + pp.skirtLoops * pp.lineWidth : 0.0);
}

int MainWindow::plateIndex() const
{
    if (!multiPart() || !m_split.ok) return -1;
    const int n = static_cast<int>(m_split.parts.size());
    return m_activePart >= n ? m_activePart - n : -1;
}

const fw::ArrangeResult& MainWindow::ensurePlates()
{
    if (!ensureSplit()) {
        m_plates = fw::ArrangeResult{};
        m_platesKey.clear();
        return m_plates;
    }
    const double margin = printMargin(m_profile);
    const double spacing = std::max(6.0, 2 * m_profile.brimWidth + 4.0);
    std::ostringstream key;
    key << m_splitKey << '|' << m_profile.bedX << ',' << m_profile.bedY << ',' << m_profile.maxZ << ',' << margin << ',' << spacing;
    for (size_t i = 0; i < m_split.parts.size(); ++i) key << '|' << fw::placementToText(static_cast<int>(i), m_doc.placement(static_cast<int>(i)));
    if (key.str() == m_platesKey) return m_plates;
    std::vector<TopoDS_Shape> placed;
    for (size_t i = 0; i < m_split.parts.size(); ++i)
        placed.push_back(fw::placeForPrint(m_split.parts[i].shape, m_doc.placement(static_cast<int>(i))));
    m_plates = fw::arrangeOnBed(placed, m_profile.bedX - 2 * margin, m_profile.bedY - 2 * margin, m_profile.maxZ, spacing);
    m_platesKey = key.str();
    return m_plates;
}

QString MainWindow::plateName(int index)
{
    const auto& plates = ensurePlates();
    if (index < 0 || index >= static_cast<int>(plates.plates.size())) return {};
    const auto& p = plates.plates[static_cast<size_t>(index)];
    const QString count = QString::fromUtf8("%1 %2, %3 × %4 mm").arg(p.parts.size()).arg(p.parts.size() == 1 ? "Teil" : "Teile")
                              .arg(p.sizeX, 0, 'f', 0).arg(p.sizeY, 0, 'f', 0);
    if (plates.plates.size() == 1)
        return QString::fromUtf8("Alle auf einem Bett  (%1)").arg(count);
    return QString::fromUtf8("Bett %1 von %2  (%3)").arg(index + 1).arg(plates.plates.size()).arg(count);
}

std::vector<fw::PrintModifier> MainWindow::printModifiers(const fw::PrintPlacement& pl, const TopoDS_Shape& raw)
{
    // Modifikatoren beziehen sich auf das ganze Bauteil; auf einem Bett mit mehreren Teilen gelten sie nicht
    if (plateIndex() >= 0) return {};
    return fw::placeModifiers(m_doc.modifiers(), pl, raw);
}

// --- Lage auf dem Druckbett ------------------------------------------------------

int MainWindow::placementKey() const
{
    if (!multiPart() || !m_split.ok) return -1;
    const int idx = plateIndex();
    return idx >= 0 ? 1000 + idx : m_activePart;
}

TopoDS_Shape MainWindow::placedPrintBody()
{
    const TopoDS_Shape raw = printBody();
    return raw.IsNull() ? raw : fw::placeForPrint(raw, currentPlacement());
}

std::vector<fw::PrintModifier> MainWindow::placedModifiers(const TopoDS_Shape& raw)
{
    return printModifiers(currentPlacement(), raw);
}

void MainWindow::recordChange()
{
    // Wie rebuild(), aber ohne Neuberechnung des Modells (nur Druckeinstellungen geaendert)
    const std::string text = m_doc.toText();
    if (text == m_lastText) return;
    if (!m_restoring) {
        m_undo.push_back(m_lastText);
        if (m_undo.size() > 200) m_undo.erase(m_undo.begin());
        m_redo.clear();
    }
    m_lastText = text;
    m_modified = true;
    updateTitle();
}


void MainWindow::cmdPlacement(bool pickFace)
{
    if (m_placeMode) {
        m_layFlatPick = pickFace;
        if (m_layFlatButton) m_layFlatButton->setChecked(pickFace);
        return;
    }
    if (m_editFeature) return;
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Lage", QString::fromUtf8("Bitte zuerst einen Körper modellieren."));
        return;
    }
    enterPrintEnvironment();
    if (m_printPreview) setPrintPreview(false);
    if (printBody().IsNull()) return;
    m_placeMode = true;
    m_layFlatPick = pickFace;
    m_placeBackup = m_doc.placements();

    const int key = placementKey();
    const QString partName = key >= 1000 ? plateName(key - 1000).section("  (", 0, 0)
                           : key >= 0 ? QString::fromStdString(m_split.parts[static_cast<size_t>(key)].name) : QString("Bauteil");
    m_panel->begin(makeIcon(Icon::Place), QString::fromUtf8("Lage  ›  %1").arg(partName));

    m_placeEdits.clear();
    auto* rot = m_panel->addSection("Drehen");
    static const char* axes[] = {"X", "Y", "Z"};
    for (int a = 0; a < 3; ++a) {
        auto* e = new ValueEdit(QString::fromUtf8("°"), evaluator());
        auto* minus = new QToolButton;
        minus->setText(QString::fromUtf8("−90°"));
        minus->setToolTip(QString::fromUtf8("Um 90° um die %1-Achse des Druckbetts zurückdrehen").arg(axes[a]));
        auto* plus = new QToolButton;
        plus->setText(QString::fromUtf8("+90°"));
        plus->setToolTip(QString::fromUtf8("Um 90° um die %1-Achse des Druckbetts drehen").arg(axes[a]));
        auto* w = new QWidget;
        auto* h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(e, 1);
        h->addWidget(minus);
        h->addWidget(plus);
        rot->addRow(QString("Um %1").arg(axes[a]), w);
        m_placeEdits.push_back(e);
        connect(minus, &QToolButton::clicked, m_panel, [this, a] { setCurrentPlacement(fw::rotateBy(currentPlacement(), a, -90)); });
        connect(plus, &QToolButton::clicked, m_panel, [this, a] { setCurrentPlacement(fw::rotateBy(currentPlacement(), a, 90)); });
        connect(e, &ValueEdit::valueEdited, m_panel, [this, a, e] {
            fw::PrintPlacement p = currentPlacement();
            (a == 0 ? p.rx : a == 1 ? p.ry : p.rz) = e->value();
            setCurrentPlacement(p);
        });
    }

    auto* mv = m_panel->addSection("Verschieben");
    for (int a = 0; a < 2; ++a) {
        auto* e = new ValueEdit("mm", evaluator());
        e->setToolTip(QString::fromUtf8("Abstand der Teilmitte von der Bettmitte"));
        mv->addRow(a == 0 ? "X" : "Y", e);
        m_placeEdits.push_back(e);
        connect(e, &ValueEdit::valueEdited, m_panel, [this, a, e] {
            fw::PrintPlacement p = currentPlacement();
            (a == 0 ? p.x : p.y) = e->value();
            setCurrentPlacement(p);
        });
    }
    auto* centre = new QPushButton(QString::fromUtf8("In die Bettmitte"));
    mv->addRow("", centre);
    connect(centre, &QPushButton::clicked, m_panel, [this] {
        fw::PrintPlacement p = currentPlacement();
        p.x = p.y = 0;
        setCurrentPlacement(p);
    });

    auto* al = m_panel->addSection("Ausrichten");
    m_layFlatButton = new QPushButton(makeIcon(Icon::LayFlat), QString::fromUtf8("Fläche aufs Bett legen"));
    m_layFlatButton->setCheckable(true);
    m_layFlatButton->setChecked(pickFace);
    m_layFlatButton->setToolTip(QString::fromUtf8("Danach eine Fläche des Teils anklicken: sie wird zur Unterseite"));
    connect(m_layFlatButton, &QPushButton::toggled, m_panel, [this](bool on) {
        m_layFlatPick = on;
        updatePlacementPanel();
    });
    auto* autoFlat = new QPushButton(QString::fromUtf8("Größte Fläche nach unten"));
    autoFlat->setToolTip(QString::fromUtf8("Legt das Teil automatisch auf seine größte ebene Fläche"));
    connect(autoFlat, &QPushButton::clicked, m_panel, [this] {
        double best = 0;
        gp_Dir down;
        for (TopExp_Explorer ex(m_placeShape, TopAbs_FACE); ex.More(); ex.Next()) {
            const TopoDS_Face f = TopoDS::Face(ex.Current());
            BRepAdaptor_Surface s(f);
            if (s.GetType() != GeomAbs_Plane) continue;
            GProp_GProps g;
            BRepGProp::SurfaceProperties(f, g);
            if (g.Mass() <= best) continue;
            gp_Dir n = s.Plane().Axis().Direction();
            if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
            best = g.Mass();
            down = n;
        }
        if (best > 0) setCurrentPlacement(fw::layFlat(currentPlacement(), down));
    });
    auto* reset = new QPushButton(QString::fromUtf8("Zurücksetzen"));
    reset->setToolTip(QString::fromUtf8("Ursprüngliche Lage wie im Modell, mittig auf dem Bett"));
    connect(reset, &QPushButton::clicked, m_panel, [this] { setCurrentPlacement(fw::PrintPlacement{}); });
    al->addRow(m_layFlatButton);
    al->addRow(autoFlat);
    al->addRow(reset);
    m_panel->finish();

    m_printPage->setEnabled(false);
    m_browser->setEnabled(false);
    for (QAction* a : m_modelActions) a->setEnabled(false);
    m_undoAction->setEnabled(false);
    m_redoAction->setEnabled(false);
    m_panelDock->show();
    m_panelDock->raise();
    resizeDocks({m_panelDock}, {m_panel->sizeHint().height()}, Qt::Vertical);
    m_panelCancel->setEnabled(true);
    m_panelOk->setEnabled(true);

    m_view->setDragHandler({
        [this](const Handle(AIS_InteractiveObject)& o) {
            if (m_placeAis.IsNull() || o != m_placeAis) return false;
            if (m_layFlatPick) {
                const TopoDS_Shape picked = m_view->context()->DetectedShape();
                if (picked.IsNull() || picked.ShapeType() != TopAbs_FACE) return true;
                const TopoDS_Face f = TopoDS::Face(picked);
                // Normale in der Flaechenmitte (Lage ohne Verschiebung: Flaechen kommen aus m_placeShape)
                BRepAdaptor_Surface s(f);
                const double u = (s.FirstUParameter() + s.LastUParameter()) / 2, v = (s.FirstVParameter() + s.LastVParameter()) / 2;
                gp_Pnt pt;
                gp_Vec du, dv;
                s.D1(u, v, pt, du, dv);
                gp_Vec n = du.Crossed(dv);
                if (n.Magnitude() < 1e-12) return true;
                if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
                // Flaeche liegt ggf. verschoben im Fenster: Location der Flaeche beruecksichtigen
                if (!f.Location().IsIdentity()) n.Transform(f.Location().Transformation());
                m_layFlatPick = false;
                if (m_layFlatButton) { QSignalBlocker b(m_layFlatButton); m_layFlatButton->setChecked(false); }
                setCurrentPlacement(fw::layFlat(currentPlacement(), gp_Dir(n)));
                return true;
            }
            m_dragStartPlacement = currentPlacement();
            QApplication::setOverrideCursor(Qt::SizeAllCursor);
            return true;
        },
        [this](const QPointF& start, const QPointF& now) { dragPlacement(start, now); },
        [this] {
            if (QApplication::overrideCursor()) QApplication::restoreOverrideCursor();
            m_view->context()->ClearDetected(false);
            updatePlacementPanel();
        },
    });
    showPlacementView();
    updatePlacementPanel();
    m_view->fitAll();
}

void MainWindow::dragPlacement(const QPointF& start, const QPointF& now)
{
    if (m_layFlatPick || m_placeShape.IsNull()) return;
    // Mausweg in Bettkoordinaten: Bild der X- und Y-Richtung am Teil, 2x2-System loesen
    Bnd_Box b;
    BRepBndLib::Add(m_placeShape, b);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    gp_Pnt c((x0 + x1) / 2, (y0 + y1) / 2, z0);
    c.Translate(m_placeShift);
    const QPointF p0 = m_view->project(c);
    const QPointF ex = m_view->project(c.Translated(gp_Vec(1, 0, 0))) - p0;
    const QPointF ey = m_view->project(c.Translated(gp_Vec(0, 1, 0))) - p0;
    const double det = ex.x() * ey.y() - ex.y() * ey.x();
    if (std::abs(det) < 1e-9) return; // Blick genau von der Seite
    const QPointF d = now - start;
    const double dx = (d.x() * ey.y() - d.y() * ey.x()) / det;
    const double dy = (ex.x() * d.y() - ex.y() * d.x()) / det;
    fw::PrintPlacement p = m_dragStartPlacement;
    p.x = std::round((m_dragStartPlacement.x + dx) * 2) / 2; // 0,5-mm-Raster
    p.y = std::round((m_dragStartPlacement.y + dy) * 2) / 2;
    // Auf dem Bett halten (sofern das Teil ueberhaupt passt)
    const double m = printMargin(m_profile);
    const double hx = (m_profile.bedX - (x1 - x0)) / 2 - m, hy = (m_profile.bedY - (y1 - y0)) / 2 - m;
    if (hx >= 0) p.x = std::clamp(p.x, -hx, hx);
    if (hy >= 0) p.y = std::clamp(p.y, -hy, hy);
    setCurrentPlacement(p, false);
    statusBar()->showMessage(QString::fromUtf8("X %1 mm · Y %2 mm").arg(p.x, 0, 'f', 1).arg(p.y, 0, 'f', 1));
}

void MainWindow::setCurrentPlacement(const fw::PrintPlacement& pIn, bool updatePanel)
{
    const fw::PrintPlacement old = currentPlacement();
    fw::PrintPlacement p = pIn;
    if (old.rx != p.rx || old.ry != p.ry || old.rz != p.rz) {
        // Nach dem Drehen auf dem Bett halten (sofern das Teil passt)
        Bnd_Box b;
        BRepBndLib::Add(fw::placeForPrint(printBody(), p), b);
        if (!b.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            b.Get(x0, y0, z0, x1, y1, z1);
            const double m = printMargin(m_profile);
            const double hx = (m_profile.bedX - (x1 - x0)) / 2 - m, hy = (m_profile.bedY - (y1 - y0)) / 2 - m;
            if (hx >= 0) p.x = std::clamp(p.x, -hx, hx);
            if (hy >= 0) p.y = std::clamp(p.y, -hy, hy);
        }
    }
    m_doc.setPlacement(placementKey(), p);
    m_slice = fw::SliceResult{};
    const auto& ctx = m_view->context();
    if (old.rx != p.rx || old.ry != p.ry || old.rz != p.rz || m_placeAis.IsNull() || ctx.IsNull()) {
        showPlacementView();
    } else {
        m_placeShift = fw::bedPlacement(m_placeShape, m_profile, p.x, p.y);
        gp_Trsf t;
        t.SetTranslation(m_placeShift);
        ctx->SetLocation(m_placeAis, TopLoc_Location(t));
        std::vector<fw::PrintModifier> mods = placedModifiers(printBody());
        displayModifiers(m_placeShift, &mods);
    }
    if (updatePanel) updatePlacementPanel();
    m_view->redraw();
}

void MainWindow::showPlacementView()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    clearSplitView();
    if (!m_bodyAis.IsNull()) ctx->Erase(m_bodyAis, false);
    for (auto& s : m_sketchAis) ctx->Erase(s, false);
    if (m_bedAis.IsNull()) {
        m_bedAis = new AIS_Shape(BRepPrimAPI_MakeBox(gp_Pnt(0, 0, -1.0), m_profile.bedX, m_profile.bedY, 1.0).Shape());
        m_bedAis->SetColor(Quantity_Color(0.20, 0.22, 0.25, Quantity_TOC_sRGB));
    }
    ctx->Display(m_bedAis, AIS_Shaded, -1, false);
    ctx->Deactivate(m_bedAis);

    // Rand, den Skirt/Brim brauchen: Teil muss innerhalb bleiben
    if (!m_placeBedAis.IsNull()) ctx->Remove(m_placeBedAis, false);
    const double m = printMargin(m_profile);
    BRepBuilderAPI_MakePolygon poly(gp_Pnt(m, m, 0.05), gp_Pnt(m_profile.bedX - m, m, 0.05),
                                    gp_Pnt(m_profile.bedX - m, m_profile.bedY - m, 0.05), gp_Pnt(m, m_profile.bedY - m, 0.05), true);
    m_placeBedAis = new AIS_Shape(poly.Shape());
    m_placeBedAis->SetColor(Quantity_Color(0.55, 0.58, 0.62, Quantity_TOC_sRGB));
    m_placeBedAis->Attributes()->SetWireAspect(new Prs3d_LineAspect(Quantity_Color(0.55, 0.58, 0.62, Quantity_TOC_sRGB), Aspect_TOL_DASH, 1.0));
    ctx->Display(m_placeBedAis, AIS_WireFrame, -1, false);
    ctx->Deactivate(m_placeBedAis);

    const TopoDS_Shape raw = printBody();
    const fw::PrintPlacement pl = currentPlacement();
    m_placeShape = fw::placeForPrint(raw, pl);
    m_placeShift = fw::bedPlacement(m_placeShape, m_profile, pl.x, pl.y);
    if (!m_placeAis.IsNull()) ctx->Remove(m_placeAis, false);
    m_placeAis = new AIS_Shape(m_placeShape);
    m_placeAis->SetColor(Quantity_Color(0.45, 0.62, 0.85, Quantity_TOC_sRGB));
    m_placeAis->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
    m_placeAis->Attributes()->SetFaceBoundaryDraw(true);
    m_placeAis->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(Quantity_NOC_GRAY20, Aspect_TOL_SOLID, 1.0));
    gp_Trsf t;
    t.SetTranslation(m_placeShift);
    m_placeAis->SetLocalTransformation(t);
    ctx->Display(m_placeAis, AIS_Shaded, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    std::vector<fw::PrintModifier> mods = printModifiers(pl, raw);
    displayModifiers(m_placeShift, &mods);
    for (auto& a : m_modifierAis) ctx->Deactivate(a);
}

void MainWindow::clearPlacementView()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (auto* a : {&m_placeAis, &m_placeBedAis}) {
        if (!a->IsNull()) ctx->Remove(*a, false);
        a->Nullify();
    }
    if (!m_bedAis.IsNull()) ctx->Erase(m_bedAis, false);
    m_placeShape.Nullify();
}

void MainWindow::updatePlacementPanel()
{
    if (!m_placeMode) return;
    const fw::PrintPlacement p = currentPlacement();
    const double v[5] = {p.rx, p.ry, p.rz, p.x, p.y};
    for (size_t i = 0; i < m_placeEdits.size() && i < 5; ++i) {
        QSignalBlocker b(m_placeEdits[i]);
        m_placeEdits[i]->setValue(v[i]);
    }
    if (m_placeShape.IsNull()) return;
    Bnd_Box b;
    BRepBndLib::Add(m_placeShape, b);
    double x0, y0, z0, x1, y1, z1;
    b.Get(x0, y0, z0, x1, y1, z1);
    const double sx = x1 - x0, sy = y1 - y0, sz = z1 - z0;
    const double m = printMargin(m_profile);
    const double cx = m_profile.bedX / 2 + p.x, cy = m_profile.bedY / 2 + p.y;
    const bool tooBig = sx + 2 * m > m_profile.bedX || sy + 2 * m > m_profile.bedY || sz > m_profile.maxZ;
    const bool off = cx - sx / 2 < m - 1e-6 || cx + sx / 2 > m_profile.bedX - m + 1e-6
                     || cy - sy / 2 < m - 1e-6 || cy + sy / 2 > m_profile.bedY - m + 1e-6;
    const QString size = QString::fromUtf8("Größe %1 × %2 × %3 mm").arg(sx, 0, 'f', 1).arg(sy, 0, 'f', 1).arg(sz, 0, 'f', 1);
    if (tooBig)
        m_panel->setMessage(size + QString::fromUtf8(": passt so nicht in den Bauraum. Anders drehen oder teilen."), true);
    else if (off)
        m_panel->setMessage(size + QString::fromUtf8(": ragt über den Rand (gestrichelt). Verschieben oder \"In die Bettmitte\"."), true);
    else if (m_layFlatPick)
        m_panel->setMessage(size + QString::fromUtf8(". Jetzt die Fläche anklicken, die unten liegen soll."), false);
    else
        m_panel->setMessage(size + QString::fromUtf8(". Teil im Grafikfenster ziehen, um es zu verschieben."), false);
}

void MainWindow::endPlacement(bool accept)
{
    if (!m_placeMode) return;
    if (accept)
        if (auto* ve = qobject_cast<ValueEdit*>(QApplication::focusWidget())) ve->commit();
    if (QApplication::overrideCursor()) QApplication::restoreOverrideCursor();
    m_view->clearDragHandler();
    m_placeMode = false;
    m_layFlatPick = false;
    m_placeEdits.clear();
    m_layFlatButton = nullptr;
    clearPlacementView();
    m_panelDock->hide();
    m_panelCancel->setEnabled(false);
    m_panelOk->setEnabled(false);
    m_printPage->setEnabled(true);
    m_browser->setEnabled(true);
    for (QAction* a : m_modelActions) a->setEnabled(true);
    if (!accept) m_doc.setPlacements(m_placeBackup); // ohne Neuberechnung des Modells
    m_placeBackup.clear();
    m_slice = fw::SliceResult{};
    recordChange();
    refreshPartCombo(); // Anordnung auf dem Bett haengt von der Lage der Teile ab
    displayModifiers(gp_Vec());
    showSplitView();
    statusBar()->clearMessage();
    m_view->fitAll();
}

// --- Arbeitselemente -----------------------------------------------------------------

std::vector<fw::FeaturePtr> MainWindow::workFeaturesBefore(const fw::FeaturePtr& f, fw::FeatureType t) const
{
    std::vector<fw::FeaturePtr> out;
    for (const auto& o : m_doc.features()) {
        if (o == f) break;
        if (o->type() == t) out.push_back(o);
    }
    return out;
}

void MainWindow::cmdWorkPlane(int kind)
{
    if (m_editFeature || m_pickingPlane) return;
    const std::string backup = m_doc.toText();
    auto wp = std::make_shared<fw::WorkPlaneFeature>(m_doc.nextName("Arbeitsebene"), static_cast<fw::WorkPlaneFeature::Kind>(kind));
    if (wp->kind == fw::WorkPlaneFeature::Kind::Midplane) {
        wp->plane = fw::GeomRef::originRef(2);
        wp->plane2 = fw::GeomRef::originRef(2);
    }
    m_doc.addFeature(wp);
    m_refPick = m_doc.body().IsNull() ? nullptr : &wp->plane;
    m_refPickAxis = false;
    beginFeatureEdit(wp, true, backup);
}

void MainWindow::cmdWorkAxis(int kind)
{
    if (m_editFeature || m_pickingPlane) return;
    const std::string backup = m_doc.toText();
    auto wa = std::make_shared<fw::WorkAxisFeature>(m_doc.nextName("Arbeitsachse"), static_cast<fw::WorkAxisFeature::Kind>(kind));
    if (wa->kind == fw::WorkAxisFeature::Kind::TwoPlanes) {
        wa->ref = fw::GeomRef::originRef(1);
        wa->plane2 = fw::GeomRef::originRef(2);
    }
    m_doc.addFeature(wa);
    m_refPick = m_doc.body().IsNull() ? nullptr : &wa->ref;
    m_refPickAxis = wa->kind == fw::WorkAxisFeature::Kind::Reference;
    beginFeatureEdit(wa, true, backup);
}

bool MainWindow::buildWorkPanel(const fw::FeaturePtr& f)
{
    auto wp = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(f);
    auto wa = std::dynamic_pointer_cast<fw::WorkAxisFeature>(f);
    if (!wp && !wa) return false;
    const QString name = QString::fromStdString(f->name());
    const auto planes = workFeaturesBefore(f, fw::FeatureType::WorkPlane);
    const auto axes = workFeaturesBefore(f, fw::FeatureType::WorkAxis);
    auto syncs = std::make_shared<std::vector<std::function<void()>>>();

    // Auswahl eines Bezugs: Ursprung, fruehere Arbeitselemente oder Geometrie im Grafikfenster
    auto refCombo = [this, planes, axes, syncs](fw::GeomRef* slot, bool axis) {
        auto* c = new QComboBox;
        auto entries = std::make_shared<std::vector<fw::GeomRef>>();
        for (int i = 0; i < 3; ++i) entries->push_back(fw::GeomRef::originRef(i));
        for (const auto& w : axis ? axes : planes) entries->push_back(fw::GeomRef::workRef(w));
        auto fill = [this, c, entries, slot, axis] {
            QSignalBlocker b(c);
            c->clear();
            for (const auto& e : *entries) {
                if (e.kind == fw::GeomRef::Kind::Origin)
                    c->addItem(makeIcon(axis ? Icon::WorkAxis : Icon::WorkPlane),
                               QString::fromUtf8(axis ? fw::originAxisName(e.origin) : fw::originPlaneName(e.origin)));
                else
                    c->addItem(makeIcon(axis ? Icon::WorkAxis : Icon::WorkPlane), QString::fromStdString(e.work->name()));
            }
            const bool geo = slot->kind == fw::GeomRef::Kind::Face || slot->kind == fw::GeomRef::Kind::Edge;
            const QString pickText = axis ? QString::fromUtf8("Kante oder Zylinder im Grafikfenster") : QString::fromUtf8("Fläche im Grafikfenster");
            c->addItem(makeIcon(Icon::Select), geo ? pickText + QString::fromUtf8(" (gewählt)") : pickText + QString::fromUtf8(" …"));
            int idx = c->count() - 1;
            if (!geo)
                for (size_t i = 0; i < entries->size(); ++i) {
                    const auto& e = (*entries)[i];
                    if (e.kind == slot->kind && (e.kind == fw::GeomRef::Kind::Origin ? e.origin == slot->origin : e.work == slot->work))
                        idx = static_cast<int>(i);
                }
            c->setCurrentIndex(idx);
            QFont font = c->font();
            font.setBold(m_refPick == slot);
            c->setFont(font);
        };
        fill();
        syncs->push_back(fill);
        connect(c, &QComboBox::activated, m_panel, [this, c, entries, slot, axis, syncs](int i) {
            if (i >= 0 && i < static_cast<int>(entries->size())) {
                *slot = (*entries)[static_cast<size_t>(i)];
                if (m_refPick == slot) m_refPick = nullptr;
            } else {
                m_refPick = slot;
                m_refPickAxis = axis;
            }
            for (auto& s : *syncs) s();
            schedulePreview();
        });
        return c;
    };

    if (wp) {
        m_panel->begin(makeIcon(Icon::WorkPlane), QString::fromUtf8("Arbeitsebene  ›  %1").arg(name));
        auto* sec = m_panel->addSection("Art");
        auto* kind = new QComboBox;
        kind->addItem(makeIcon(Icon::WorkPlane), QString::fromUtf8("Versatz von Ebene"));
        kind->addItem(makeIcon(Icon::WorkPlane), QString::fromUtf8("Winkel zur Ebene (um Achse)"));
        kind->addItem(makeIcon(Icon::WorkPlane), QString::fromUtf8("Mittelebene zwischen zwei Ebenen"));
        kind->setCurrentIndex(static_cast<int>(wp->kind));
        sec->addRow(kind);
        auto* in = m_panel->addSection("Bezug");
        auto* p1 = refCombo(&wp->plane, false);
        in->addRow("Ebene", p1);
        auto* p2 = refCombo(&wp->plane2, false);
        in->addRow("Zweite Ebene", p2);
        auto* ax = refCombo(&wp->axis, true);
        in->addRow("Drehachse", ax);
        auto* beh = m_panel->addSection("Verhalten");
        auto* dist = paramEdit(f, "d", wp->distance, "mm", evaluator());
        beh->addRow("Abstand", dist);
        auto* ang = paramEdit(f, "a", wp->angle, QString::fromUtf8("°"), evaluator());
        beh->addRow("Winkel", ang);
        auto* flip = new QCheckBox("Normale umkehren");
        flip->setChecked(wp->flip);
        beh->addRow("", flip);
        auto enable = [wp, p2, ax, dist, ang] {
            using K = fw::WorkPlaneFeature::Kind;
            p2->setEnabled(wp->kind == K::Midplane);
            ax->setEnabled(wp->kind == K::Angle);
            dist->setEnabled(wp->kind == K::Offset);
            ang->setEnabled(wp->kind == K::Angle);
        };
        enable();
        auto apply = [this, wp, f, kind, dist, ang, flip, enable] {
            wp->kind = static_cast<fw::WorkPlaneFeature::Kind>(kind->currentIndex());
            wp->distance = dist->value();
            wp->angle = ang->value();
            wp->flip = flip->isChecked();
            storeExpr(f, "d", dist);
            storeExpr(f, "a", ang);
            enable();
            schedulePreview();
        };
        connect(kind, &QComboBox::currentIndexChanged, m_panel, [this, wp, apply] {
            // Klicks im Grafikfenster gehen an den ersten Bezug der neuen Art
            if (m_refPick && m_refPick != &wp->plane) m_refPick = &wp->plane, m_refPickAxis = false;
            apply();
            if (m_refSync) m_refSync();
        });
        connect(flip, &QCheckBox::toggled, m_panel, apply);
        for (ValueEdit* e : {dist, ang}) connect(e, &ValueEdit::valueEdited, m_panel, apply);
        m_editDistance = wp->kind == fw::WorkPlaneFeature::Kind::Offset ? dist : nullptr;
    } else {
        m_panel->begin(makeIcon(Icon::WorkAxis), QString::fromUtf8("Arbeitsachse  ›  %1").arg(name));
        auto* sec = m_panel->addSection("Art");
        auto* kind = new QComboBox;
        kind->addItem(makeIcon(Icon::WorkAxis), QString::fromUtf8("Durch Zylinder, Kante oder Achse"));
        kind->addItem(makeIcon(Icon::WorkAxis), QString::fromUtf8("Schnittlinie zweier Ebenen"));
        kind->setCurrentIndex(static_cast<int>(wa->kind));
        sec->addRow(kind);
        auto* in = m_panel->addSection("Bezug");
        auto* stack = new QStackedWidget;
        auto* axisRef = refCombo(&wa->ref, true);
        auto* planeRef = refCombo(&wa->ref, false);
        stack->addWidget(axisRef);
        stack->addWidget(planeRef);
        stack->setCurrentIndex(static_cast<int>(wa->kind));
        stack->setFixedHeight(axisRef->sizeHint().height());
        in->addRow("Bezug", stack);
        auto* p2 = refCombo(&wa->plane2, false);
        p2->setEnabled(wa->kind == fw::WorkAxisFeature::Kind::TwoPlanes);
        in->addRow("Zweite Ebene", p2);
        auto* beh = m_panel->addSection("Verhalten");
        auto* flip = new QCheckBox("Richtung umkehren");
        flip->setChecked(wa->flip);
        beh->addRow("", flip);
        auto apply = [this, wa, kind, flip, stack, p2] {
            const auto k = static_cast<fw::WorkAxisFeature::Kind>(kind->currentIndex());
            if (k != wa->kind) {
                // Bezug passend zur Art zuruecksetzen
                wa->ref = k == fw::WorkAxisFeature::Kind::TwoPlanes ? fw::GeomRef::originRef(1) : fw::GeomRef::originRef(2);
                m_refPick = m_doc.bodyBefore(wa).IsNull() ? nullptr : &wa->ref;
                m_refPickAxis = k == fw::WorkAxisFeature::Kind::Reference;
            }
            wa->kind = k;
            wa->flip = flip->isChecked();
            stack->setCurrentIndex(static_cast<int>(k));
            p2->setEnabled(k == fw::WorkAxisFeature::Kind::TwoPlanes);
            if (m_refSync) m_refSync();
            schedulePreview();
        };
        connect(kind, &QComboBox::currentIndexChanged, m_panel, apply);
        connect(flip, &QCheckBox::toggled, m_panel, apply);
        m_editDistance = nullptr;
    }
    m_refSync = [syncs] { for (auto& s : *syncs) s(); };
    return true;
}

void MainWindow::showRefSelection()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull() || !m_editFeature) return;
    clearEdgeSelection();
    const TopoDS_Shape base = m_doc.bodyBefore(m_editFeature);
    if (base.IsNull()) return;
    if (!m_bodyAis.IsNull()) ctx->Deactivate(m_bodyAis);
    m_edgeBaseAis = new AIS_Shape(base);
    m_edgeBaseAis->SetColor(Quantity_NOC_GRAY30);
    m_edgeBaseAis->SetWidth(1.5);
    ctx->Display(m_edgeBaseAis, AIS_WireFrame, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    if (m_refPick && m_refPickAxis) ctx->Activate(m_edgeBaseAis, AIS_Shape::SelectionMode(TopAbs_EDGE));
    if (!m_refPick) ctx->Deactivate(m_edgeBaseAis);

    // Gewaehlte Bezugsflaechen und -kanten hervorheben
    std::vector<const fw::GeomRef*> refs;
    if (auto wp = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(m_editFeature)) {
        refs.push_back(&wp->plane);
        if (wp->kind == fw::WorkPlaneFeature::Kind::Midplane) refs.push_back(&wp->plane2);
        if (wp->kind == fw::WorkPlaneFeature::Kind::Angle) refs.push_back(&wp->axis);
    } else if (auto wa = std::dynamic_pointer_cast<fw::WorkAxisFeature>(m_editFeature)) {
        refs.push_back(&wa->ref);
        if (wa->kind == fw::WorkAxisFeature::Kind::TwoPlanes) refs.push_back(&wa->plane2);
    }
    TopoDS_Compound faces, edges;
    BRep_Builder bb;
    bb.MakeCompound(faces);
    bb.MakeCompound(edges);
    int nf = 0, ne = 0;
    for (const fw::GeomRef* r : refs) {
        if (r->kind == fw::GeomRef::Kind::Face) {
            const TopoDS_Shape fc = fw::faceAt(base, r->point, 0.5);
            if (!fc.IsNull()) { bb.Add(faces, fc); ++nf; }
        } else if (r->kind == fw::GeomRef::Kind::Edge) {
            const TopoDS_Shape v = BRepBuilderAPI_MakeVertex(r->point).Shape();
            for (TopExp_Explorer ex(base, TopAbs_EDGE); ex.More(); ex.Next()) {
                BRepExtrema_DistShapeShape d(v, ex.Current());
                if (d.IsDone() && d.Value() < 0.5) { bb.Add(edges, ex.Current()); ++ne; break; }
            }
        }
    }
    if (nf) bb.Add(edges, faces);
    if (nf || ne) {
        m_edgeSelAis = new AIS_Shape(edges);
        m_edgeSelAis->SetColor(Quantity_Color(0.10, 0.45, 0.95, Quantity_TOC_sRGB));
        m_edgeSelAis->SetTransparency(0.45);
        m_edgeSelAis->SetWidth(4.0);
        ctx->Display(m_edgeSelAis, AIS_Shaded, -1, false);
    }
}

bool MainWindow::pickRef(const Handle(AIS_InteractiveObject)& picked)
{
    const auto& ctx = m_view->context();
    if (!m_refPick || m_edgeBaseAis.IsNull() || picked != m_edgeBaseAis || !ctx->HasDetectedShape()) return false;
    const TopoDS_Shape s = ctx->DetectedShape();
    fw::GeomRef r;
    if (s.ShapeType() == TopAbs_FACE) {
        const TopoDS_Face face = TopoDS::Face(s);
        const GeomAbs_SurfaceType t = BRepAdaptor_Surface(face).GetType();
        if (!m_refPickAxis && t != GeomAbs_Plane) {
            statusBar()->showMessage(QString::fromUtf8("Bitte eine ebene Fläche wählen."), 4000);
            return true;
        }
        if (m_refPickAxis && t != GeomAbs_Cylinder && t != GeomAbs_Cone && t != GeomAbs_Plane) {
            statusBar()->showMessage(QString::fromUtf8("Bitte eine Zylinderfläche, eine gerade oder runde Kante wählen."), 4000);
            return true;
        }
        r = fw::GeomRef::faceRef(fw::facePoint(face));
    } else if (s.ShapeType() == TopAbs_EDGE && m_refPickAxis) {
        const TopoDS_Edge e = TopoDS::Edge(s);
        const GeomAbs_CurveType t = BRepAdaptor_Curve(e).GetType();
        if (t != GeomAbs_Line && t != GeomAbs_Circle) {
            statusBar()->showMessage(QString::fromUtf8("Bitte eine gerade oder kreisförmige Kante wählen."), 4000);
            return true;
        }
        r = fw::GeomRef::edgeRef(fw::edgeMidpoint(e));
    } else {
        return false;
    }
    *m_refPick = r;
    // Naechster Bezug der Art bekommt die folgenden Klicks
    if (auto wp = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(m_editFeature)) {
        if (m_refPick == &wp->plane && wp->kind == fw::WorkPlaneFeature::Kind::Midplane) m_refPick = &wp->plane2;
        else if (m_refPick == &wp->plane && wp->kind == fw::WorkPlaneFeature::Kind::Angle) m_refPick = &wp->axis, m_refPickAxis = true;
    } else if (auto wa = std::dynamic_pointer_cast<fw::WorkAxisFeature>(m_editFeature)) {
        if (m_refPick == &wa->ref && wa->kind == fw::WorkAxisFeature::Kind::TwoPlanes) m_refPick = &wa->plane2;
    }
    if (m_refSync) m_refSync();
    return true; // Vorschau folgt beim Loslassen
}

void MainWindow::displayWorkFeatures()
{
    const auto& ctx = m_view->context();
    if (ctx.IsNull()) return;
    for (auto& a : m_workAis) ctx->Remove(a, false);
    m_workAis.clear();

    gp_Pnt center(0, 0, 0);
    double half = 20.0;
    if (!m_doc.body().IsNull()) {
        Bnd_Box box;
        BRepBndLib::Add(m_doc.body(), box);
        if (!box.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            box.Get(x0, y0, z0, x1, y1, z1);
            center = gp_Pnt((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2);
            half = std::max(15.0, 0.6 * std::max({x1 - x0, y1 - y0, z1 - z0}));
        }
    }
    const Quantity_Color amber(0.96, 0.62, 0.15, Quantity_TOC_sRGB);
    for (const auto& f : m_doc.features()) {
        if (m_doc.isAfterEndOfPart(f)) continue;
        const bool editing = f == m_editFeature;
        if (auto wp = std::dynamic_pointer_cast<fw::WorkPlaneFeature>(f)) {
            if ((!wp->visible && !editing) || !wp->isValid()) continue;
            const gp_Ax3& fr = wp->frame();
            const gp_Vec n(fr.Direction());
            const gp_Pnt c = center.Translated(n * -gp_Vec(fr.Location(), center).Dot(n));
            const gp_Pln pln(gp_Ax3(c, fr.Direction(), fr.XDirection()));
            Handle(AIS_Shape) a = new AIS_Shape(BRepBuilderAPI_MakeFace(pln, -half, half, -half, half).Face());
            a->SetColor(amber);
            a->SetTransparency(editing ? 0.55 : 0.75);
            a->Attributes()->SetFaceBoundaryDraw(true);
            a->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(Quantity_Color(0.70, 0.38, 0.0, Quantity_TOC_sRGB), Aspect_TOL_SOLID, 1.5));
            ctx->Display(a, AIS_Shaded, -1, false);
            m_workAis.push_back(a);
        } else if (auto wa = std::dynamic_pointer_cast<fw::WorkAxisFeature>(f)) {
            if ((!wa->visible && !editing) || !wa->isValid()) continue;
            const gp_Ax1& ax = wa->axis();
            const gp_Vec d(ax.Direction());
            gp_Pnt c = ax.Location();
            double len = half * 2;
            if (wa->displayLength() > 0) len = std::max(10.0, wa->displayLength() * 1.4);
            else c = ax.Location().Translated(d * gp_Vec(ax.Location(), center).Dot(d));
            const TopoDS_Edge e = BRepBuilderAPI_MakeEdge(c.Translated(d * (-len / 2)), c.Translated(d * (len / 2))).Edge();
            Handle(AIS_Shape) a = new AIS_Shape(e);
            a->SetColor(amber);
            a->SetWidth(editing ? 3.0 : 2.0);
            a->Attributes()->WireAspect()->SetTypeOfLine(Aspect_TOL_DOTDASH);
            a->SetZLayer(Graphic3d_ZLayerId_Topmost);
            ctx->Display(a, AIS_WireFrame, -1, false);
            m_workAis.push_back(a);
        }
    }
}

// --- Fotorealistisches Rendern -------------------------------------------------------

void MainWindow::cmdRender()
{
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Rendern", QString::fromUtf8("Es gibt noch keinen Körper zum Rendern."));
        return;
    }
    QSettings s;
    const QColor color(s.value("rendern/farbe", "#e8772e").toString());
    RenderDialog dlg(m_doc.body(), color, m_view->view()->Camera(), this);
    dlg.exec();
}

// --- Festigkeitsanalyse ----------------------------------------------------------------

void MainWindow::cmdFem()
{
    if (m_doc.body().IsNull()) {
        QMessageBox::information(this, "Belastungsanalyse", QString::fromUtf8("Es gibt noch keinen Körper zum Berechnen."));
        return;
    }
    FemDialog dlg(m_doc.body(), QString::fromStdString(m_doc.material()), this);
    dlg.exec();
}
