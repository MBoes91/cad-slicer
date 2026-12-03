#pragma once

#include "core/PartDocument.h"
#include "core/WorkFeatures.h"
#include "core/PrintCheck.h"
#include "slicer/Slicer.h"
#include "slicer/Arrange.h"
#include "app/SketchCanvas.h"
#include "app/PropertyPanel.h"

#include <AIS_Shape.hxx>

#include <QFutureWatcher>
#include <QMainWindow>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include <map>

class OcctView;
class QDoubleSpinBox;
class QTreeWidget;
class QTreeWidgetItem;
class QSlider;
class QLabel;
class QTabWidget;
class QAction;
class ToolpathPreview;
class QProgressBar;
class QPushButton;
class QMenu;
class QTimer;
class QStackedWidget;
class QTabBar;
class QToolBar;
class QListWidget;
class QDockWidget;
class PropertyPanel;
class QButtonGroup;

class Updater;
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    bool openFromCommandLine(const QString& path) { return openFile(path); }

private:
    // Aufbau
    void buildRibbon();
    void buildBrowser();
    void buildFileMenu();
    void loadDemoPart();
    QWidget* buildHomePage();
    void refreshHomePage();
    void cmdRender();
    void cmdFem();
    static QIcon fileThumbnail(const QString& path);
    void showHome();
    void showModel();
    void syncDocTabs(bool home);
    void setPageShown(QWidget* page, bool on);
    void enterPrintEnvironment();
    void exitPrintEnvironment();
    void setVisualStyle(int style);
    void applyBodyStyle();
    void showViewContextMenu(const QPoint& globalPos);
    void showSketchContextMenu(const QPoint& globalPos);
    void cmdMeasure();
    void cmdParameters();
    ValueEdit::Evaluator evaluator();
    void cmdCloseDoc();
    void displayModel();
    fw::SketchPtr defaultProfileSketch() const;
    void beginFeatureEdit(const fw::FeaturePtr& f, bool isNew, const std::string& backup);
    void endFeatureEdit(bool accept);
    void schedulePreview();
    void previewFeature();
    void updateArrow();
    void dragArrow(const QPointF& start, const QPointF& now);
    bool pickSketchPlane(const Handle(AIS_InteractiveObject)& picked);
    void endPlanePick();
    std::vector<SketchCanvas::RefLine> referenceFor(const fw::Sketch& sk) const;

    // Modell
    void rebuild(bool fit = false);
    void refreshBrowser();
    std::vector<fw::SketchPtr> sketches() const;
    fw::FeaturePtr featureOf(QTreeWidgetItem* item) const;

    // Befehle
    void cmdNewSketch();
    void enterSketch(const fw::SketchPtr& sketch, bool isNew);
    void finishSketch(bool accept);
    void cmdExtrude();
    void cmdRevolve();
    void cmdHole();
    void cmdEdgeFeature(bool fillet);
    void cmdPattern(bool circular);
    void cmdMirror();
    void cmdShell();
    void cmdThread();
    void cmdFit();
    void cmdVariants();
    void cmdDrawing();
    void activateVariant(int row);
    void exportVariants();
    void cmdEmboss();
    void cmdSweep();
    void cmdRib();
    void cmdDraft();
    void cmdLoft();
    // Arbeitselemente
    void cmdWorkPlane(int kind);
    void cmdWorkAxis(int kind);
    bool buildWorkPanel(const fw::FeaturePtr& f);
    void showRefSelection();
    bool pickRef(const Handle(AIS_InteractiveObject)& picked);
    void displayWorkFeatures();
    // Arbeitselemente vor f (ohne f), nur Ebenen bzw. nur Achsen
    std::vector<fw::FeaturePtr> workFeaturesBefore(const fw::FeaturePtr& f, fw::FeatureType t) const;
    void cmdImport();
    void cmdExportStep();
    void cmdExport3mf();
    bool open3mf(const QString& path, bool newDoc);
    TopoDS_Shape readModelFile(const QString& path);
    std::vector<gp_Pnt>* pickPoints() const;
    std::vector<gp_Pnt>* regionPicks() const;
    void showRegionSelection();
    bool pickRegion(const Handle(AIS_InteractiveObject)& picked);
    // Palette der Aenderungs-Features (Bohrung, Rundung/Fase, Muster, Spiegeln)
    bool buildModifyPanel(const fw::FeaturePtr& f);
    void showEdgeSelection();
    void clearEdgeSelection();
    bool pickEdge(const Handle(AIS_InteractiveObject)& picked);
    // Features vor f, die vervielfaeltigt werden koennen
    std::vector<fw::FeaturePtr> patternCandidates(const fw::FeaturePtr& f) const;
    void cmdEditFeature(const fw::FeaturePtr& f);
    void cmdDeleteFeature(const fw::FeaturePtr& f);
    void cmdToggleSuppress(const fw::FeaturePtr& f);
    void cmdExportStl();
    void cmdSlice();
    void cmdSaveGcode();
    void cmdPrintSettings();
    void cmdAddEventAtLayer();
    void cmdColorChange();
    void cmdAddModifier(fw::PrintModifier::Role role);
    void cmdEditModifier(int index);
    void displayModifiers(const gp_Vec& shift, const std::vector<fw::PrintModifier>* mods = nullptr);
    // Teilen fuer den Druck
    void cmdSplit();
    void cmdSaveAllGcode();
    bool ensureSplit();
    void showSplitView();
    void clearSplitView();
    void refreshPartCombo();
    TopoDS_Shape printBody();
    // Mehrere Teile auf einem Bett (Eintraege nach den Einzelteilen in der Teileauswahl)
    const fw::ArrangeResult& ensurePlates();
    int plateIndex() const;
    QString plateName(int index);
    std::vector<fw::PrintModifier> printModifiers(const fw::PrintPlacement& pl, const TopoDS_Shape& raw);
    // Lage auf dem Druckbett (je Druckteil, -1 = ganzes Bauteil)
    int placementKey() const;
    fw::PrintPlacement currentPlacement() const { return m_doc.placement(placementKey()); }
    TopoDS_Shape placedPrintBody();
    std::vector<fw::PrintModifier> placedModifiers(const TopoDS_Shape& raw);
    void cmdPlacement(bool pickFace = false);
    void endPlacement(bool accept);
    void setCurrentPlacement(const fw::PrintPlacement& p, bool updatePanel = true);
    void showPlacementView();
    void clearPlacementView();
    void updatePlacementPanel();
    void dragPlacement(const QPointF& start, const QPointF& now);
    void recordChange();
    void setPrintPreview(bool on);
    void startSlice(std::function<void()> then);
    void sliceFinished();

    // Datei und Verlauf
    void cmdNew();
    void cmdOpen();
    bool openFile(const QString& path);
    void openAssembly(const QString& path);
    bool cmdSave();
    bool cmdSaveAs();
    bool writeFile(const QString& path);
    bool maybeSave();
    // Automatisch sichern + Wiederherstellen
    QString recoveryDir() const;
    void setupAutoSave();
    void autoSaveNow();
    void clearAutoSave();
    void checkRecovery(bool explicitRequest);
    void cmdAutoSaveSettings();
    void addRecent(const QString& path);
    void updateRecentMenu();
    void updateTitle();
    void resetHistory();
    void cmdUndo();
    void cmdRedo();
    // Rueckgaengig-Verlauf: alle Zustaende der Reihe nach, Index des aktuellen Zustands
    std::vector<std::string> historyTimeline(int* current) const;
    QString historyLabel(const std::string& before, const std::string& after) const;
    void jumpToHistory(int index);
    void showHistory();
    void fillHistoryMenu(QMenu* menu);
    QListWidget* m_historyList = nullptr;
    QDialog* m_historyDlg = nullptr;
    void refreshHistoryList();
    void restoreText(const std::string& text);

protected:
    void closeEvent(QCloseEvent* e) override;
    bool eventFilter(QObject* obj, QEvent* ev) override;

private:
    void updatePreview();

    fw::PartDocument m_doc;
    fw::PrinterProfile m_profile;
    fw::SliceResult m_slice;

    OcctView* m_view = nullptr;
    SketchCanvas* m_canvas = nullptr;
    QStackedWidget* m_stack = nullptr;
    fw::SketchPtr m_editSketch;
    bool m_editSketchIsNew = false;
    std::vector<QAction*> m_modelActions;
    std::vector<QAction*> m_sketchToolActions;
    std::vector<QAction*> m_docActions; // nur mit offenem Dokument
    QWidget* m_modelPage = nullptr;
    QWidget* m_homePage = nullptr;
    Updater* m_updater = nullptr;
    QListWidget* m_recentList = nullptr;
    QTabBar* m_docTabs = nullptr;
    bool m_syncingTabs = false;
    QToolBar* m_navBar = nullptr;
    QDockWidget* m_browserDock = nullptr;
    QWidget* m_sketchPage = nullptr;
    QWidget* m_printPage = nullptr;
    QWidget* m_modelTabPage = nullptr;
    QLabel* m_titleLabel = nullptr;
    bool m_docOpen = false;

    // Feature-Bearbeitung in der Eigenschaften-Palette
    PropertyPanel* m_panel = nullptr;
    QDockWidget* m_panelDock = nullptr;
    QTimer* m_previewTimer = nullptr;
    QAction* m_panelCancel = nullptr;
    QAction* m_panelOk = nullptr;
    fw::FeaturePtr m_editFeature;
    bool m_editIsNew = false;
    std::string m_editBackup;
    ValueEdit* m_editDistance = nullptr;
    QButtonGroup* m_editDirGroup = nullptr;
    Handle(AIS_Shape) m_arrowAis;
    gp_Pnt m_arrowBase;
    gp_Dir m_arrowDir;
    bool m_arrowSymmetric = false;
    double m_dragStartValue = 0.0;
    bool m_pickingPlane = false;
    bool m_draggingEnd = false;
    std::vector<Handle(AIS_Shape)> m_planeAis;
    std::vector<fw::WorkPlanePtr> m_planeWork;   // zu m_planeAis: Arbeitsebene oder leer (Ursprung)
    std::vector<Handle(AIS_Shape)> m_workAis;
    // Bezugsauswahl im Grafikfenster fuer Arbeitselemente
    fw::GeomRef* m_refPick = nullptr;
    bool m_refPickAxis = false;
    std::function<void()> m_refSync;
    // Kantenauswahl fuer Rundung/Fase
    Handle(AIS_Shape) m_edgeBaseAis;
    Handle(AIS_Shape) m_edgeSelAis;
    QLabel* m_edgeCount = nullptr;
    QAction *m_actHole = nullptr, *m_actFillet = nullptr, *m_actChamfer = nullptr;
    bool m_inPrintEnv = false;
    int m_visualStyle = 1; // 0 schattiert, 1 mit Kanten, 2 Drahtkoerper
    QAction* m_styleShaded = nullptr;
    QAction* m_styleEdges = nullptr;
    QAction* m_styleWire = nullptr;
    QAction* m_actSection = nullptr;
    QDialog* m_sectionDlg = nullptr;
    void showSectionDialog(bool on);
    void cmdSheetFace();
    // Mehrere Teile drucken (z. B. aus einer Baugruppe): jedes Teil wird ein eigenes Druckteil
public:
    void printParts(const QString& name, const std::vector<std::pair<std::string, TopoDS_Shape>>& parts);
private:
    bool importJob() const;   // Bauteil besteht nur aus mehreren importierten Koerpern
    bool multiPart() const { return !m_doc.splitPlan().empty() || importJob(); }
    void cmdFlange();
    void cmdFlatPattern();
    std::function<void()> m_sectionApply;
    // fuer die Markierungsmenues
    QAction* m_lastCommand = nullptr;
    QAction* m_actParams = nullptr;
    QAction *m_actSketch = nullptr, *m_actExtrude = nullptr, *m_actRevolve = nullptr, *m_actHome = nullptr;
    QAction *m_actPrev = nullptr, *m_actFit = nullptr, *m_actPrintEnv = nullptr, *m_actExitPrint = nullptr;
    QAction *m_actMeasure = nullptr, *m_actUpdate = nullptr, *m_actSlice = nullptr, *m_actSaveGcode = nullptr;
    QAction *m_sketchFinish = nullptr, *m_sketchCancel = nullptr, *m_sketchConstr = nullptr;
    QAction *m_sketchFit = nullptr, *m_sketchDelete = nullptr;
    QTabWidget* m_ribbon = nullptr;
    QTreeWidget* m_browser = nullptr;
    QSlider* m_layerSlider = nullptr;
    QLabel* m_layerLabel = nullptr;
    QLabel* m_profileLabel = nullptr;
    QAction* m_previewAction = nullptr;

    Handle(AIS_Shape) m_bodyAis;
    std::vector<Handle(AIS_Shape)> m_sketchAis;
    Handle(AIS_Shape) m_bedAis;
    bool m_placeMode = false;
    // Messen (Pruefen › Messen)
    bool m_measureMode = false;
    std::vector<TopoDS_Shape> m_measurePicks;
    Handle(AIS_Shape) m_measureSelAis, m_measureLineAis;
    QLabel* m_measureResult = nullptr;
    void cmdMeasureTool();
    void endMeasure();
    void updateMeasure();
    // Druckgerecht pruefen (Pruefen › Druckgerecht)
    bool m_checkMode = false;
    fw::PrintCheckResult m_check;
    Handle(AIS_InteractiveObject) m_checkAis;
    QLabel* m_checkResult = nullptr;
    QDoubleSpinBox* m_checkAngle = nullptr;
    QDoubleSpinBox* m_checkWall = nullptr;
    QDoubleSpinBox* m_checkHole = nullptr;
    void cmdPrintCheck();
    void cmdCalibrate();
    void cmdCost();
    void cmdSpaceMouse();
    void cmdLithophane();
    void cmdGenerator(int startTab);
    void cmdBoltConnection();
    void cmdAddToQueue();
    void cmdPrintQueue();
    void cmdPrintStats();
    void recordPrintStart(const QString& name, double seconds, double grams, double cost);
    void recordPrintEnd(bool cancelled);
    void insertGeneratedBody(const TopoDS_Shape& shape, const std::string& base, const std::string& source);
    QString gcodeBaseName();
    void cmdSaveToSd();
    bool cmdPrinterSetup();
    void cmdSendToPrinter();
    void pollPrinter();
    class PrinterLink* m_printer = nullptr;
    class PrinterMonitor* m_monitor = nullptr;
    QDockWidget* m_monitorDock = nullptr;
    QTimer* m_printPoll = nullptr;
    QLabel* m_printerStatus = nullptr;
    void runPrintCheck();
    void endPrintCheck();
    bool m_layFlatPick = false;
    std::map<int, fw::PrintPlacement> m_placeBackup;
    fw::PrintPlacement m_dragStartPlacement;
    Handle(AIS_Shape) m_placeAis;
    Handle(AIS_Shape) m_placeBedAis;
    TopoDS_Shape m_placeShape;   // gedrehtes Teil (Koerperkoordinaten)
    gp_Vec m_placeShift;         // Verschiebung aufs Bett
    std::vector<class ValueEdit*> m_placeEdits; // rx, ry, rz, x, y
    class QLabel* m_placeInfo = nullptr;
    class QPushButton* m_layFlatButton = nullptr;
    std::vector<Handle(AIS_Shape)> m_modifierAis;
    fw::SplitResult m_split;
    std::string m_splitKey;
    int m_activePart = 0;
    fw::ArrangeResult m_plates;
    std::string m_platesKey;
    std::vector<Handle(AIS_Shape)> m_splitAis;
    class QComboBox* m_partCombo = nullptr;
    Handle(ToolpathPreview) m_previewAis;
    bool m_printPreview = false;
    class QCheckBox* m_colorViewBox = nullptr; // Vorschau in Filamentfarben
    std::map<QTreeWidgetItem*, fw::FeaturePtr> m_itemFeature;

    // Datei / Verlauf
    QString m_filePath;
    bool m_modified = false;
    bool m_restoring = false;
    std::string m_lastText;
    std::vector<std::string> m_undo, m_redo;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QMenu* m_recentMenu = nullptr;
    unsigned m_generation = 0;

    // Slicen im Hintergrund
    QFutureWatcher<fw::SliceResult>* m_sliceWatcher = nullptr;
    std::atomic<double> m_sliceProgress{0.0};
    std::atomic<bool> m_cancelSlice{false};
    unsigned m_sliceGeneration = 0;
    std::function<void()> m_afterSlice;
    QProgressBar* m_progressBar = nullptr;
    QPushButton* m_cancelButton = nullptr;
    QTimer* m_progressTimer = nullptr;
    QTimer* m_autoSaveTimer = nullptr;
    QString m_sessionId;
    class QLockFile* m_sessionLock = nullptr;
    bool m_hasAutoSave = false;
    bool m_pollWasPrinting = false;
};
