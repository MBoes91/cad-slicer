#include "app/OcctView.h"
#include "app/SpaceMouse.h"

#include <Aspect_DisplayConnection.hxx>
#include <Graphic3d_Camera.hxx>
#include <Graphic3d_SequenceOfHClipPlane.hxx>
#include <AIS_ListOfInteractive.hxx>
#include <Graphic3d_Vec2.hxx>
#include <AIS_MouseGesture.hxx>

#include <algorithm>
#include <cmath>
#include <Graphic3d_TransformPers.hxx>
#include <OpenGl_GraphicDriver.hxx>
#include <Prs3d_DatumAspect.hxx>

#ifdef _WIN32
#include <WNT_Window.hxx>
#elif defined(__APPLE__)
#include <Cocoa_Window.hxx>
#else
#include <Xw_Window.hxx>
#endif

#include <Image_AlienPixMap.hxx>
#include <V3d_ImageDumpOptions.hxx>
#include <QApplication>
#include <QBuffer>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>
#include <QWheelEvent>

namespace {

Aspect_VKeyMouse toVKeyMouse(Qt::MouseButtons b)
{
    Aspect_VKeyMouse m = Aspect_VKeyMouse_NONE;
    if (b & Qt::LeftButton) m |= Aspect_VKeyMouse_LeftButton;
    if (b & Qt::MiddleButton) m |= Aspect_VKeyMouse_MiddleButton;
    if (b & Qt::RightButton) m |= Aspect_VKeyMouse_RightButton;
    return m;
}

Aspect_VKeyFlags toVKeyFlags(Qt::KeyboardModifiers mod)
{
    Aspect_VKeyFlags f = Aspect_VKeyFlags_NONE;
    if (mod & Qt::ShiftModifier) f |= Aspect_VKeyFlags_SHIFT;
    if (mod & Qt::ControlModifier) f |= Aspect_VKeyFlags_CTRL;
    if (mod & Qt::AltModifier) f |= Aspect_VKeyFlags_ALT;
    return f;
}

Graphic3d_Vec2i posOf(const QPointF& p, qreal dpr)
{
    return Graphic3d_Vec2i(static_cast<int>(p.x() * dpr), static_cast<int>(p.y() * dpr));
}

} // namespace

OcctView::OcctView(QWidget* parent) : QWidget(parent)
{
    setAttribute(Qt::WA_PaintOnScreen);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_NativeWindow);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(400, 300);

    // Mausbelegung
    auto& g = ChangeMouseGestureMap(); // Typname unterscheidet sich zwischen OCCT 7 und 8
    g.Clear();
    g.Bind(Aspect_VKeyMouse_MiddleButton, AIS_MouseGesture_Pan);
    g.Bind(Aspect_VKeyMouse_MiddleButton | Aspect_VKeyFlags_SHIFT, AIS_MouseGesture_RotateOrbit);
    // Zoom per Ziehen (F3) wird intern auf diese Kombination umgelegt
    g.Bind(Aspect_VKeyMouse_RightButton | Aspect_VKeyFlags_CTRL | Aspect_VKeyFlags_ALT, AIS_MouseGesture_Zoom);
    g.Bind(Aspect_VKeyMouse_LeftButton | Aspect_VKeyFlags_SHIFT, AIS_MouseGesture_SelectRectangle);
    SetAllowRotation(true);

    // SpaceMouse: nur die Ansicht im aktiven Fenster folgt
    auto* sm = SpaceMouse::instance();
    connect(sm, &SpaceMouse::motion, this, [this](double tx, double ty, double tz, double rx, double ry, double rz, double dt) {
        if (isVisible() && (window()->isActiveWindow() || SpaceMouse::instance()->testMode())) spaceNavigate(tx, ty, tz, rx, ry, rz, dt);
    });
    connect(sm, &SpaceMouse::buttonPressed, this, [this](int bit) {
        if (!isVisible() || !window()->isActiveWindow()) return;
        // Tasten wie bei 3Dconnexion: links Startansicht, rechts Einpassen; Pro: T/R/F
        if (bit == 0) homeView();
        else if (bit == 1) fitAll();
        else if (bit == 2) setStandardView(V3d_TypeOfOrientation_Zup_Top);
        else if (bit == 4) setStandardView(V3d_TypeOfOrientation_Zup_Right);
        else if (bit == 5) setStandardView(V3d_TypeOfOrientation_Zup_Front);
    });
}

void OcctView::spaceNavigate(double tx, double ty, double tz, double rx, double ry, double rz, double dt)
{
    if (m_view.IsNull()) return;
    const Handle(Graphic3d_Camera)& cam = m_view->Camera();
    gp_Pnt eye = cam->Eye(), center = cam->Center();
    gp_Dir up = cam->Up();
    const gp_Dir dir = cam->Direction();
    const gp_Dir right = dir.Crossed(up);
    // Verschieben: bei voller Auslenkung etwa eine Ansichtsbreite je Sekunde
    Standard_Real w = 0, h = 0;
    m_view->Size(w, h);
    const gp_Vec pan = gp_Vec(right) * (-tx * w * 0.8 * dt) + gp_Vec(up) * (-ty * h * 0.8 * dt);
    eye.Translate(pan);
    center.Translate(pan);
    // Drehen um den Mittelpunkt der Ansicht: bei voller Auslenkung etwa 180 Grad je Sekunde
    const double k = M_PI * dt;
    gp_Trsf t;
    if (rx != 0) { gp_Trsf r; r.SetRotation(gp_Ax1(center, right), -rx * k); t = r * t; }
    if (ry != 0) {
        // Mit gehaltenem Horizont um die senkrechte Weltachse (wie ein Drehteller), sonst um die Bildschirm-Hochachse
        const bool horizon = SpaceMouse::instance()->options().horizon;
        gp_Trsf r;
        r.SetRotation(gp_Ax1(center, horizon ? gp_Dir(0, 0, 1) : up), -ry * k);
        t = r * t;
    }
    if (rz != 0) { gp_Trsf r; r.SetRotation(gp_Ax1(center, dir), rz * k); t = r * t; }
    eye.Transform(t);
    up.Transform(t);
    cam->SetEyeAndCenter(eye, center);
    cam->SetUp(up);
    cam->OrthogonalizeUp();
    // Zoomen: bei voller Auslenkung etwa Faktor 3 je Sekunde
    if (tz != 0) {
        const double f = std::exp(-tz * 1.1 * dt);
        if (cam->IsOrthographic()) cam->SetScale(cam->Scale() * f);
        else cam->SetDistance(std::max(1e-3, cam->Distance() * f));
    }
    m_view->AutoZFit();
    redraw();
}

OcctView::~OcctView() = default;

void OcctView::initViewer()
{
    Handle(Aspect_DisplayConnection) disp = new Aspect_DisplayConnection();
    Handle(OpenGl_GraphicDriver) driver = new OpenGl_GraphicDriver(disp, false);
    m_viewer = new V3d_Viewer(driver);
    m_viewer->SetDefaultLights();
    m_viewer->SetLightOn();
    m_viewer->SetDefaultTypeOfView(V3d_ORTHOGRAPHIC);

    m_view = m_viewer->CreateView();
    const auto wid = winId();
#ifdef _WIN32
    Handle(WNT_Window) win = new WNT_Window(reinterpret_cast<Aspect_Handle>(wid));
#elif defined(__APPLE__)
    Handle(Cocoa_Window) win = new Cocoa_Window(reinterpret_cast<NSView*>(wid));
#else
    Handle(Xw_Window) win = new Xw_Window(disp, static_cast<Aspect_Drawable>(wid));
#endif
    m_view->SetWindow(win);
    if (!win->IsMapped()) win->Map();

    // Heller Verlaufshintergrund, wie man ihn aus CAD-Programmen kennt
    m_view->SetBgGradientColors(Quantity_Color(0.62, 0.70, 0.80, Quantity_TOC_sRGB),
                                Quantity_Color(0.96, 0.97, 0.99, Quantity_TOC_sRGB),
                                Aspect_GradientFillMethod_Vertical);
    m_view->TriedronDisplay(Aspect_TOTP_LEFT_LOWER, Quantity_NOC_GRAY20, 0.08, V3d_ZBUFFER);
    m_view->ChangeRenderingParams().IsAntialiasingEnabled = true;
    m_view->ChangeRenderingParams().NbMsaaSamples = 4;

    m_ctx = new AIS_InteractiveContext(m_viewer);
    m_ctx->SetDisplayMode(AIS_Shaded, false);
    m_ctx->SetPixelTolerance(4);

    // ViewCube mit deutschen Beschriftungen
    m_cube = new AIS_ViewCube();
    m_cube->SetBoxSideLabel(V3d_Xpos, "RECHTS");
    m_cube->SetBoxSideLabel(V3d_Xneg, "LINKS");
    m_cube->SetBoxSideLabel(V3d_Ypos, "HINTEN");
    m_cube->SetBoxSideLabel(V3d_Yneg, "VORNE");
    m_cube->SetBoxSideLabel(V3d_Zpos, "OBEN");
    m_cube->SetBoxSideLabel(V3d_Zneg, "UNTEN");
    m_cube->SetSize(55);
    m_cube->SetFontHeight(11);
    m_cube->SetBoxColor(Quantity_Color(0.88, 0.90, 0.93, Quantity_TOC_sRGB));
    m_cube->SetFixedAnimationLoop(false);
    m_cube->SetAutoStartAnimation(true);
    m_cube->SetViewAnimation(myViewAnimation);
    m_cube->SetTransformPersistence(new Graphic3d_TransformPers(
        Graphic3d_TMF_TriedronPers, Aspect_TOTP_RIGHT_UPPER, Graphic3d_Vec2i(90, 90)));
    m_ctx->Display(m_cube, false);

    homeView();
    if (onInitialized) onInitialized();
}

void OcctView::setViewCubeVisible(bool on)
{
    if (m_ctx.IsNull() || m_cube.IsNull()) return;
    if (on) {
        m_ctx->Display(m_cube, false);
        m_view->TriedronDisplay(Aspect_TOTP_LEFT_LOWER, Quantity_NOC_GRAY20, 0.08, V3d_ZBUFFER);
    } else {
        m_ctx->Erase(m_cube, false);
        m_view->TriedronErase();
    }
    redraw();
}

void OcctView::setContinuousRedraw(bool on)
{
    m_continuous = on;
    if (on) update();
}

void OcctView::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (m_view.IsNull()) initViewer();
}

void OcctView::paintEvent(QPaintEvent*)
{
    if (m_view.IsNull()) return;
    // Natives Fenster kann seine Groesse nach dem ersten Anzeigen noch aendern
    const QSize px = size() * devicePixelRatioF();
    if (px != m_viewSize) {
        m_viewSize = px;
        m_view->MustBeResized();
    }
    if (m_fitPending) {
        m_fitPending = false;
        if (m_fitBox.IsVoid()) m_view->FitAll(0.15, false);
        else m_view->FitAll(m_fitBox, 0.15, false);
        m_fitBox.SetVoid();
        m_view->Invalidate();
    }
    if (m_continuous) m_view->Invalidate(); // Pfadverfolgung: jedes Bild bringt weitere Samples
    FlushViewEvents(m_ctx, m_view, true);
}

void OcctView::resizeEvent(QResizeEvent*)
{
    if (!m_view.IsNull()) {
        m_view->MustBeResized();
        update();
    }
}

void OcctView::handleViewRedraw(const Handle(AIS_InteractiveContext)& ctx, const Handle(V3d_View)& view)
{
    AIS_ViewController::handleViewRedraw(ctx, view);
    if (toAskNextFrame() || m_continuous) update(); // Animation (z. B. ViewCube) bzw. Pfadverfolgung weiterlaufen lassen
}

void OcctView::redraw()
{
    if (!m_view.IsNull()) {
        m_view->Invalidate();
        update();
    }
}

void OcctView::fitAll()
{
    // Erst beim naechsten Zeichnen ausfuehren, wenn die Fenstergroesse sicher stimmt
    if (!m_view.IsNull()) rememberCurrent();
    m_fitBox.SetVoid();
    m_fitPending = true;
    update();
}

void OcctView::fitTo(const Bnd_Box& box)
{
    if (!m_view.IsNull()) rememberCurrent();
    m_fitBox = box;
    m_fitPending = true;
    update();
}

void OcctView::homeView()
{
    // Isometrische Ausgangsansicht (von vorne-rechts-oben)
    setStandardView(V3d_TypeOfOrientation_Zup_AxoRight);
}

void OcctView::setStandardView(V3d_TypeOfOrientation o)
{
    if (m_view.IsNull()) return;
    rememberCurrent();
    m_view->SetProj(o);
    fitAll();
}

void OcctView::setPerspective(bool on)
{
    if (m_view.IsNull()) return;
    m_view->Camera()->SetProjectionType(on ? Graphic3d_Camera::Projection_Perspective
                                           : Graphic3d_Camera::Projection_Orthographic);
    redraw();
}

// --- Schnittansicht ---------------------------------------------------------------

void OcctView::setSection(bool on, int axis, double pos, bool flip, bool capping)
{
    if (m_view.IsNull()) return;
    if (m_section.IsNull()) {
        m_section = new Graphic3d_ClipPlane();
        m_section->SetCappingColor(Quantity_Color(0.86, 0.36, 0.24, Quantity_TOC_RGB));
        m_section->SetCappingHatch(Aspect_HS_DIAGONAL_45);
        m_view->AddClipPlane(m_section);
        // ViewCube und andere bildschirmfeste Objekte nicht abschneiden
        if (!m_cube.IsNull()) {
            Handle(Graphic3d_SequenceOfHClipPlane) none = new Graphic3d_SequenceOfHClipPlane();
            none->SetOverrideGlobal(true);
            m_cube->SetClipPlanes(none);
        }
    }
    gp_Dir n = axis == 0 ? gp::DX() : axis == 1 ? gp::DY() : gp::DZ();
    if (flip) n.Reverse(); // Standard: Teil hinter der Ebene bleibt, Schnittflaeche zeigt zum Betrachter
    gp_Pnt o(axis == 0 ? pos : 0, axis == 1 ? pos : 0, axis == 2 ? pos : 0);
    m_section->SetEquation(gp_Pln(o, n));
    m_section->SetCapping(capping);
    m_section->SetCappingHatchOn();
    m_section->SetOn(on);
    m_view->Invalidate();
    redraw();
}

Bnd_Box OcctView::sceneBounds() const
{
    Bnd_Box box;
    if (m_ctx.IsNull()) return box;
    AIS_ListOfInteractive objs;
    m_ctx->DisplayedObjects(objs);
    for (const Handle(AIS_InteractiveObject)& o : objs) {
        if (o == m_cube || o->TransformPersistence()) continue;
        Bnd_Box b;
        o->BoundingBox(b);
        if (!b.IsVoid()) box.Add(b);
    }
    return box;
}

// --- Kamera-Verlauf (F5) -----------------------------------------------------------

namespace {
bool sameCamera(const Handle(Graphic3d_Camera)& a, const Handle(Graphic3d_Camera)& b)
{
    if (a.IsNull() || b.IsNull()) return false;
    const double tol = 1e-6 * std::max(1.0, a->Distance());
    return a->Eye().Distance(b->Eye()) < tol && a->Center().Distance(b->Center()) < tol
        && a->Up().IsEqual(b->Up(), 1e-9) && std::abs(a->Scale() - b->Scale()) <= 1e-9 * std::abs(a->Scale())
        && a->ProjectionType() == b->ProjectionType();
}
} // namespace

Handle(Graphic3d_Camera) OcctView::snapshot() const
{
    Handle(Graphic3d_Camera) c = new Graphic3d_Camera();
    c->Copy(m_view->Camera());
    return c;
}

QByteArray OcctView::thumbnailPng(int px)
{
    if (m_view.IsNull() || m_ctx.IsNull()) return {};
    const Handle(Graphic3d_Camera) saved = snapshot();
    const bool cube = !m_cube.IsNull() && m_ctx->IsDisplayed(m_cube);
    if (cube) m_ctx->Erase(m_cube, false);
    m_view->TriedronErase();

    m_view->SetProj(V3d_TypeOfOrientation_Zup_AxoRight);
    m_view->Camera()->SetProjectionType(Graphic3d_Camera::Projection_Orthographic);
    m_view->Camera()->SetAspect(1.0); // Einpassen fuer das quadratische Bild, nicht fuer das Fenster
    Bnd_Box box = sceneBounds();
    if (!box.IsVoid()) m_view->FitAll(box, 0.06, false);

    Image_AlienPixMap pm;
    V3d_ImageDumpOptions opt;
    opt.Width = px;
    opt.Height = px;
    opt.BufferType = Graphic3d_BT_RGB;
    const bool ok = m_view->ToPixMap(pm, opt);

    m_view->Camera()->Copy(saved);
    m_view->TriedronDisplay(Aspect_TOTP_LEFT_LOWER, Quantity_NOC_GRAY20, 0.08, V3d_ZBUFFER);
    if (cube) m_ctx->Display(m_cube, false);
    m_view->MustBeResized(); // Seitenverhaeltnis wieder vom Fenster
    redraw();
    if (!ok || pm.IsEmpty()) return {};

    const bool bgr = pm.Format() == Image_Format_BGR;
    if (!bgr && pm.Format() != Image_Format_RGB) return {};
    QImage img(static_cast<int>(pm.Width()), static_cast<int>(pm.Height()), bgr ? QImage::Format_BGR888 : QImage::Format_RGB888);
    for (int y = 0; y < img.height(); ++y) // Row() beruecksichtigt die Zeilenreihenfolge bereits
        memcpy(img.scanLine(y), pm.Row(static_cast<Standard_Size>(y)), static_cast<size_t>(img.width()) * 3);
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return png;
}

QImage OcctView::renderAccumulated(int width, int height, int frames, const std::function<bool(int)>& progress)
{
    if (m_view.IsNull() || width <= 0 || height <= 0) return {};
    // Wie V3d_View::ToPixMap, aber mit einem Framebuffer fuer alle Durchgaenge: nur so
    // summiert die Pfadverfolgung die Samples (ToPixMap faengt jedes Mal von vorn an).
    const Handle(Graphic3d_CView)& cv = m_view->View();
    Handle(Standard_Transient) prevFbo = cv->FBO();
    Handle(Standard_Transient) fbo = cv->FBOCreate(width, height);
    if (fbo.IsNull()) return {};
    const Handle(Graphic3d_Camera) saved = snapshot();
    const bool continuous = m_continuous;
    m_continuous = false;
    m_view->Camera()->SetAspect(static_cast<double>(width) / height);
    cv->SetFBO(fbo);
    for (int i = 0; i < frames; ++i) {
        m_view->Redraw();
        if (progress && !progress(i + 1)) break;
    }
    Image_AlienPixMap pm;
    const bool ok = pm.InitZero(Image_Format_RGB, width, height) && cv->BufferDump(pm, Graphic3d_BT_RGB);
    cv->SetFBO(prevFbo);
    cv->FBORelease(fbo);
    m_view->Camera()->Copy(saved);
    m_view->MustBeResized();
    m_continuous = continuous;
    redraw();
    if (!ok) return {};
    const bool bgr = pm.Format() == Image_Format_BGR;
    QImage img(width, height, bgr ? QImage::Format_BGR888 : QImage::Format_RGB888);
    for (int y = 0; y < height; ++y)
        memcpy(img.scanLine(y), pm.Row(static_cast<Standard_Size>(y)), static_cast<size_t>(width) * 3);
    return img;
}

void OcctView::remember(const Handle(Graphic3d_Camera)& cam)
{
    if (cam.IsNull()) return;
    if (!m_history.empty() && sameCamera(m_history.back(), cam)) return;
    m_history.push_back(cam);
    if (m_history.size() > 50) m_history.erase(m_history.begin());
}

void OcctView::rememberCurrent()
{
    if (!m_view.IsNull()) remember(snapshot());
}

bool OcctView::hasPreviousView() const
{
    return !m_history.empty();
}

void OcctView::previousView()
{
    if (m_view.IsNull()) return;
    const Handle(Graphic3d_Camera) now = snapshot();
    while (!m_history.empty() && sameCamera(m_history.back(), now)) m_history.pop_back();
    if (m_history.empty()) {
        emit hint(QString::fromUtf8("Keine vorherige Ansicht vorhanden"));
        return;
    }
    m_view->Camera()->Copy(m_history.back());
    m_history.pop_back();
    m_view->Invalidate();
    update();
}

// --- Navigationsmodi (F2/F3/F4) ------------------------------------------------------

void OcctView::setNavMode(NavMode mode, bool sticky)
{
    m_navMode = mode;
    m_navSticky = sticky && mode != NavMode::None;
    switch (mode) {
    case NavMode::Pan:
        setCursor(Qt::OpenHandCursor);
        emit hint(QString::fromUtf8("Verschieben: mit gedrückter linker Maustaste ziehen") + (m_navSticky ? QString::fromUtf8(" · Esc beendet") : QString()));
        break;
    case NavMode::Zoom:
        setCursor(Qt::SizeVerCursor);
        emit hint(QString::fromUtf8("Zoom: mit gedrückter linker Maustaste nach oben/unten ziehen") + (m_navSticky ? QString::fromUtf8(" · Esc beendet") : QString()));
        break;
    case NavMode::Orbit:
        setCursor(Qt::SizeAllCursor);
        emit hint(QString::fromUtf8("Orbit: mit gedrückter linker Maustaste ziehen") + (m_navSticky ? QString::fromUtf8(" · Esc beendet") : QString()));
        break;
    case NavMode::None:
        unsetCursor();
        emit hint(QString());
        break;
    }
}

Aspect_VKeyMouse OcctView::mapButtons(Qt::MouseButtons b) const
{
    Qt::MouseButtons rest = b;
    Aspect_VKeyMouse m = Aspect_VKeyMouse_NONE;
    if (m_navMode != NavMode::None && (b & Qt::LeftButton)) {
        rest &= ~Qt::LeftButton;
        m |= (m_navMode == NavMode::Zoom) ? Aspect_VKeyMouse_RightButton : Aspect_VKeyMouse_MiddleButton;
    }
    // Die rechte Taste bewegt die Ansicht nicht (sie oeffnet das Kontextmenue)
    rest &= ~Qt::RightButton;
    return m | toVKeyMouse(rest);
}

Aspect_VKeyFlags OcctView::mapFlags(Qt::MouseButtons b, Qt::KeyboardModifiers mod) const
{
    if (m_navMode != NavMode::None && (b & Qt::LeftButton)) {
        if (m_navMode == NavMode::Orbit) return Aspect_VKeyFlags_SHIFT;
        if (m_navMode == NavMode::Zoom) return Aspect_VKeyFlags_CTRL | Aspect_VKeyFlags_ALT;
        return Aspect_VKeyFlags_NONE;
    }
    return toVKeyFlags(mod);
}

QPointF OcctView::project(const gp_Pnt& p) const
{
    if (m_view.IsNull()) return {};
    const gp_Pnt ndc = m_view->Camera()->Project(p);
    Standard_Integer w = 0, h = 0;
    m_view->Window()->Size(w, h);
    return QPointF((ndc.X() + 1.0) * 0.5 * w, (1.0 - ndc.Y()) * 0.5 * h);
}

void OcctView::mousePressEvent(QMouseEvent* e)
{
    if (m_view.IsNull()) return;
    if (e->button() == Qt::LeftButton && m_navMode == NavMode::None && m_drag.begin) {
        const Graphic3d_Vec2i p = posOf(e->position(), devicePixelRatioF());
        m_ctx->MoveTo(p.x(), p.y(), m_view, false);
        if (m_ctx->HasDetected() && m_drag.begin(m_ctx->DetectedInteractive())) {
            m_dragActive = true;
            m_dragStart = QPointF(p.x(), p.y());
            return;
        }
    }
    if (m_lastButtons == Qt::NoButton) m_pressCamera = snapshot();
    m_lastButtons = e->buttons();
    if (e->button() == Qt::RightButton) {
        if (m_navSticky) { setNavMode(NavMode::None, false); return; }
        emit contextMenuAt(e->globalPosition().toPoint());
        return;
    }
    if (m_navMode == NavMode::Pan && e->button() == Qt::LeftButton) setCursor(Qt::ClosedHandCursor);
    if (UpdateMouseButtons(posOf(e->position(), devicePixelRatioF()), mapButtons(e->buttons()),
                           mapFlags(e->buttons(), e->modifiers()), false))
        update();
}

void OcctView::mouseReleaseEvent(QMouseEvent* e)
{
    if (m_view.IsNull()) return;
    if (m_dragActive) {
        m_dragActive = false;
        if (m_drag.end) m_drag.end();
        update();
        return;
    }
    m_lastButtons = e->buttons();
    if (m_navMode == NavMode::Pan && e->button() == Qt::LeftButton) setCursor(Qt::OpenHandCursor);
    if (UpdateMouseButtons(posOf(e->position(), devicePixelRatioF()), mapButtons(e->buttons()),
                           mapFlags(e->buttons(), e->modifiers()), false))
        update();
    if (e->buttons() == Qt::NoButton && !m_pressCamera.IsNull()) {
        // Nach Ende der Bewegung (auch ViewCube-Animation) die Ansicht davor merken
        Handle(Graphic3d_Camera) before = m_pressCamera;
        m_pressCamera.Nullify();
        QTimer::singleShot(700, this, [this, before] {
            if (!m_view.IsNull() && !sameCamera(before, m_view->Camera())) remember(before);
        });
    }
}

void OcctView::mouseMoveEvent(QMouseEvent* e)
{
    if (m_view.IsNull()) return;
    if (m_dragActive) {
        const Graphic3d_Vec2i p = posOf(e->position(), devicePixelRatioF());
        if (m_drag.move) m_drag.move(m_dragStart, QPointF(p.x(), p.y()));
        update();
        return;
    }
    if (UpdateMousePosition(posOf(e->position(), devicePixelRatioF()), mapButtons(e->buttons()),
                            mapFlags(e->buttons(), e->modifiers()), false))
        update();
}

void OcctView::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (e->button() == Qt::MiddleButton) {
        fitAll();
        return;
    }
    mousePressEvent(e);
}

void OcctView::wheelEvent(QWheelEvent* e)
{
    if (m_view.IsNull()) return;
    // Eine zusammenhaengende Zoom-Bewegung zaehlt als ein Schritt im Verlauf
    if (!m_wheelTimer.isValid() || m_wheelTimer.elapsed() > 800) rememberCurrent();
    m_wheelTimer.restart();
    const Graphic3d_Vec2i pos = posOf(e->position(), devicePixelRatioF());
    if (UpdateZoom(Aspect_ScrollDelta(pos, e->angleDelta().y() / 8.0)))
        update();
}

void OcctView::keyPressEvent(QKeyEvent* e)
{
    if (e->isAutoRepeat()) { e->accept(); return; }
    switch (e->key()) {
    case Qt::Key_F2: setNavMode(NavMode::Pan, false); break;
    case Qt::Key_F3: setNavMode(NavMode::Zoom, false); break;
    case Qt::Key_F4: setNavMode(NavMode::Orbit, false); break;
    case Qt::Key_Escape:
        if (m_navMode != NavMode::None) { setNavMode(NavMode::None, false); break; }
        QWidget::keyPressEvent(e);
        return;
    default:
        QWidget::keyPressEvent(e);
        return;
    }
    e->accept();
}

void OcctView::keyReleaseEvent(QKeyEvent* e)
{
    if (e->isAutoRepeat()) { e->accept(); return; }
    const int k = e->key();
    if ((k == Qt::Key_F2 || k == Qt::Key_F3 || k == Qt::Key_F4) && !m_navSticky) {
        setNavMode(NavMode::None, false);
        e->accept();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void OcctView::enterEvent(QEnterEvent* e)
{
    // Wie in Inventor: F-Tasten wirken, sobald die Maus ueber dem Grafikfenster ist
    if (window()->isActiveWindow() && !QApplication::activePopupWidget()) setFocus(Qt::MouseFocusReason);
    QWidget::enterEvent(e);
}
