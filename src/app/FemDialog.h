#pragma once

#include "core/Fem.h"

#include <QDialog>
#include <QFutureWatcher>

#include <AIS_ColoredShape.hxx>
#include <AIS_InteractiveObject.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <atomic>
#include <memory>
#include <set>

class OcctView;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QProgressBar;
class StressLegend;

// Festigkeitsanalyse: Flaechen festhalten und belasten, rechnen, Vergleichsspannung (von Mises)
// farbig und die Verformung ueberhoeht anzeigen; Sicherheitsfaktor gegen die Materialfestigkeit.
class FemDialog : public QDialog {
    Q_OBJECT
public:
    FemDialog(const TopoDS_Shape& body, const QString& materialName, QWidget* parent = nullptr);
    ~FemDialog() override;

    // Fuer Tests/Screenshots: Flaechen nach Index (1-basiert wie TopExp::MapShapes) zuordnen und rechnen
    void presetAndSolve(const std::vector<int>& fixedFaces, const std::vector<int>& loadFaces);

private:
    void setupScene();
    void pickFace(const TopoDS_Shape& face);
    void refreshFaces();
    void updateLoadArrows();
    void solve();
    void showResult();
    void clearResult();
    fw::FemSetup buildSetup() const;

    TopoDS_Shape m_body;
    TopTools_IndexedMapOfShape m_faces;
    std::set<int> m_fixed, m_load;
    OcctView* m_view = nullptr;
    Handle(AIS_ColoredShape) m_bodyAis;
    std::vector<Handle(AIS_InteractiveObject)> m_arrows, m_resultAis;
    QButtonGroup* m_mode = nullptr;
    QComboBox* m_material = nullptr;
    QLabel* m_materialInfo = nullptr;
    QDoubleSpinBox* m_force = nullptr;
    QComboBox* m_direction = nullptr;
    QComboBox* m_resolution = nullptr;
    QLabel* m_selection = nullptr;
    QPushButton* m_solveBtn = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_result = nullptr;
    QCheckBox* m_deform = nullptr;
    QCheckBox* m_showResult = nullptr;
    StressLegend* m_legend = nullptr;
    std::shared_ptr<fw::FemResult> m_res;
    QFutureWatcher<fw::FemResult>* m_watcher = nullptr;
    std::shared_ptr<std::atomic<bool>> m_cancel;
    std::shared_ptr<std::atomic<int>> m_progressValue;
    bool m_ready = false;
    QString m_resultText;
};
