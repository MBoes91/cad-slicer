#pragma once

#include <AIS_InteractiveContext.hxx>
#include <AIS_ViewController.hxx>
#include <AIS_ViewCube.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>
#include <Graphic3d_ClipPlane.hxx>
#include <Bnd_Box.hxx>

#include <QElapsedTimer>
#include <QByteArray>
#include <QImage>
#include <QWidget>

#include <functional>
#include <vector>

#include <gp_Pnt.hxx>

// 3D-Ansicht auf Basis von OpenCascade in einem nativen Qt-Fenster.
// Maussteuerung wie in Inventor:
//   Mausrad drehen            -> Zoom (um Mauszeiger)
//   Mittlere Taste ziehen     -> Verschieben
//   Umschalt + Mittlere       -> Orbit
//   Doppelklick Mitte         -> Alles zoomen
//   F2 / F3 / F4 halten + linke Taste -> Verschieben / Zoom / Orbit
//   F5                        -> vorherige Ansicht
//   Rechte Taste              -> Kontextmenue (Signal contextMenuAt)
class OcctView : public QWidget, protected AIS_ViewController {
    Q_OBJECT
public:
    explicit OcctView(QWidget* parent = nullptr);
    ~OcctView() override;

    const Handle(AIS_InteractiveContext)& context() const { return m_ctx; }
    const Handle(V3d_View)& view() const { return m_view; }

    void fitAll();
    // Wie fitAll, aber nur auf diesen Bereich (z. B. ohne Boden)
    void fitTo(const Bnd_Box& box);
    void homeView();
    void setStandardView(V3d_TypeOfOrientation o);
    void redraw();

    enum class NavMode { None, Pan, Zoom, Orbit };
    // sticky = true: bleibt aktiv bis Esc/Rechtsklick (wie die Werkzeuge der Navigationsleiste)
    void setNavMode(NavMode mode, bool sticky);
    NavMode navMode() const { return m_navMode; }
    void previousView();
    bool hasPreviousView() const;
    void setPerspective(bool on);
    // 3D-Maus: Ansicht um die Werte je Sekunde mal dt bewegen (Objekt folgt der Kappe)
    void spaceNavigate(double tx, double ty, double tz, double rx, double ry, double rz, double dt);

    // Schnittansicht: Ebene senkrecht zur Achse (0 = X, 1 = Y, 2 = Z) an Position pos;
    // flip zeigt die andere Seite. Schnittflaechen werden schraffiert gefuellt.
    void setSection(bool on, int axis = 2, double pos = 0, bool flip = false, bool capping = true);
    bool sectionActive() const { return !m_section.IsNull() && m_section->IsOn(); }
    // Umgebungsbox aller angezeigten Objekte (ohne ViewCube)
    Bnd_Box sceneBounds() const;
    // Wird einmal aufgerufen, sobald Viewer und Kontext angelegt sind (beim ersten Anzeigen)
    std::function<void()> onInitialized;
    void setViewCubeVisible(bool on);
    // Laufend neu zeichnen (Pfadverfolgung sammelt so Bild fuer Bild weitere Samples)
    void setContinuousRedraw(bool on);
    // Isometrisches Vorschaubild (quadratisch, ohne ViewCube) als PNG; leer, wenn die Ansicht fehlt
    QByteArray thumbnailPng(int px = 256);
    // Bild in eigener Groesse rechnen und dabei frames Durchgaenge sammeln (Pfadverfolgung).
    // progress(i) == false bricht ab; das bis dahin gesammelte Bild wird geliefert.
    QImage renderAccumulated(int width, int height, int frames, const std::function<bool(int)>& progress = {});

    // Ziehgriffe (z. B. Pfeil der Extrusion): begin entscheidet, ob das gepickte
    // Objekt ein Griff ist; move bekommt Start- und aktuelle Position in Pixeln.
    struct DragHandler {
        std::function<bool(const Handle(AIS_InteractiveObject)&)> begin;
        std::function<void(const QPointF& start, const QPointF& now)> move;
        std::function<void()> end;
    };
    void setDragHandler(DragHandler h) { m_drag = std::move(h); m_dragActive = false; }
    void clearDragHandler() { m_drag = {}; m_dragActive = false; }
    // 3D-Punkt -> Fensterpixel (gleiches System wie DragHandler)
    QPointF project(const gp_Pnt& p) const;

signals:
    void hint(const QString& text);
    void contextMenuAt(const QPoint& globalPos);

public:

    QPaintEngine* paintEngine() const override { return nullptr; }

protected:
    void showEvent(QShowEvent*) override;
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void keyReleaseEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;

    void handleViewRedraw(const Handle(AIS_InteractiveContext)& ctx,
                          const Handle(V3d_View)& view) override;

private:
    void initViewer();
    Aspect_VKeyMouse mapButtons(Qt::MouseButtons b) const;
    Aspect_VKeyFlags mapFlags(Qt::MouseButtons b, Qt::KeyboardModifiers m) const;
    Handle(Graphic3d_Camera) snapshot() const;
    bool m_continuous = false;
    Bnd_Box m_fitBox;
    void remember(const Handle(Graphic3d_Camera)& cam);
    void rememberCurrent();

    Handle(V3d_Viewer) m_viewer;
    Handle(V3d_View) m_view;
    Handle(AIS_InteractiveContext) m_ctx;
    Handle(AIS_ViewCube) m_cube;
    QSize m_viewSize;
    bool m_fitPending = false;
    NavMode m_navMode = NavMode::None;
    bool m_navSticky = false;
    Qt::MouseButtons m_lastButtons = Qt::NoButton;
    Handle(Graphic3d_Camera) m_pressCamera;
    std::vector<Handle(Graphic3d_Camera)> m_history;
    QElapsedTimer m_wheelTimer;
    DragHandler m_drag;
    bool m_dragActive = false;
    QPointF m_dragStart;
    Handle(Graphic3d_ClipPlane) m_section;
};
