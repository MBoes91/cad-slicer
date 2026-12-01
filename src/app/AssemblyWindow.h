#pragma once

#include "core/Assembly.h"

#include <AIS_Shape.hxx>
#include <QMainWindow>

#include <functional>
#include <vector>

class OcctView;
class QCheckBox;
class QDockWidget;
class QDoubleSpinBox;
class QButtonGroup;
class QLabel;
class QSlider;
class QAction;
class QTreeWidget;
class QTreeWidgetItem;

// Baugruppe (wie Inventor .iam): Bauteile platzieren, mit Abhaengigkeiten verbinden,
// fixieren, verschieben, auf Kollision pruefen und als STEP/STL ausgeben.
class AssemblyWindow : public QMainWindow {
public:
    explicit AssemblyWindow(QWidget* parent = nullptr);
    bool openFile(const QString& path);
    // Bauteildateien neu laden (z. B. nachdem ein Bauteil gespeichert wurde)
    void reloadParts() { cmdReload(); }
    // Wird aufgerufen, wenn ein Bauteil zum Bearbeiten geoeffnet werden soll
    std::function<void(const QString&)> openPart;
    // Fuer "Zuletzt verwendet"
    std::function<void(const QString&)> fileSaved;
    // Teile an die 3D-Druck-Umgebung uebergeben
    std::function<void(const QString&, const std::vector<std::pair<std::string, TopoDS_Shape>>&)> printParts;

protected:
    void closeEvent(QCloseEvent* e) override;

private:
    void buildUi();
    QString baseDir() const;
    void updateTitle();
    void setModified();
    void refresh(bool fit = false);   // Anzeige und Browser neu
    void refreshBrowser();
    void displayComponents();
    void selectComponent(int idx);
    bool save(bool askPath);
    bool maybeSave();

    void cmdPlace();
    void cmdLibrary();
    void cmdBom();
    void placeComponents(std::vector<fw::Component> comps);
    void cmdConstraint();
    void cmdMove(int idx);
    void cmdToggleGround(int idx);
    void cmdDelete(int idx);
    void cmdReload();
    void cmdInterference();
    void cmdExport();
    void cmdEditOffset(int ci);
    void setExplode(bool on);
    void cmdExplodeDrawing();
    void cmdDrive(int mi);
    void cmdPrint();
    int selectedConstraint() const;

    // Abhaengigkeit anlegen
    void beginMate();
    void endMate(bool accept);
    void updateMatePanel();
    void previewMate();
    bool onPick(const Handle(AIS_InteractiveObject)& o);
    void onDrag(const QPointF& start, const QPointF& now);
    void onDragEnd();
    void setPickModes();
    void showTreeMenu(const QPoint& pos);

    fw::Assembly m_asm;
    QString m_path;
    bool m_modified = false;
    OcctView* m_view = nullptr;
    QTreeWidget* m_tree = nullptr;
    std::vector<Handle(AIS_Shape)> m_ais;
    int m_selected = -1;
    std::vector<int> m_clashes;   // Bauteile mit Ueberschneidung (rot)
    int m_dragIdx = -1;           // frei verschieben mit der Maus
    gp_Trsf m_dragTrsf;
    bool m_dragMoved = false;

    // Abhaengigkeit in Arbeit
    bool m_mating = false;
    fw::AssemblyConstraint m_draft;
    int m_pickStep = 0;
    std::vector<gp_Trsf> m_beforeMate;
    QDockWidget* m_mateDock = nullptr;
    QButtonGroup* m_mateType = nullptr;
    QDoubleSpinBox* m_mateOffset = nullptr;
    QCheckBox* m_mateFlip = nullptr;
    QLabel* m_mateInfo = nullptr;

    // Explosionsansicht
    bool m_explode = false;
    double m_explodeT = 1.0;
    QAction* m_explodeAct = nullptr;
    QDockWidget* m_explodeDock = nullptr;
    QSlider* m_explodeSlider = nullptr;
    gp_Vec m_dragExplode;
};
