#pragma once

#include <QColor>
#include <QDialog>

#include <AIS_Shape.hxx>
#include <Graphic3d_Camera.hxx>
#include <TopoDS_Shape.hxx>

class OcctView;
class QComboBox;
class QCheckBox;
class QLabel;
class QPushButton;
class QSlider;

// Fotorealistisches Rendern mit Pfadverfolgung (OpenCascade-Raytracing):
// Material, Umgebung und Boden mit Schatten; die Vorschau verfeinert sich laufend,
// "Bild speichern" rechnet in der gewaehlten Aufloesung mit festen Samples.
class RenderDialog : public QDialog {
    Q_OBJECT
public:
    RenderDialog(const TopoDS_Shape& body, const QColor& color, const Handle(Graphic3d_Camera)& camera, QWidget* parent = nullptr);
    ~RenderDialog() override;

    // Fuer Tests und Screenshots: Bild mit frames Durchgaengen rechnen
    QImage render(int width, int height, int frames, const std::function<bool(int)>& progress = {});

private:
    void setupScene();
    void applyMaterial();
    void applyEnvironment();
    void saveImage();
    void fitBody();

    TopoDS_Shape m_body;
    QColor m_color;
    Handle(Graphic3d_Camera) m_camera;
    OcctView* m_view = nullptr;
    Handle(AIS_Shape) m_bodyAis, m_groundAis;
    QComboBox* m_material = nullptr;
    QComboBox* m_env = nullptr;
    QComboBox* m_size = nullptr;
    QComboBox* m_quality = nullptr;
    QCheckBox* m_ground = nullptr;
    QPushButton* m_colorBtn = nullptr;
    QSlider* m_light = nullptr;
    bool m_ready = false;
};
