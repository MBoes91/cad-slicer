#include "app/RenderDialog.h"

#include "app/OcctView.h"

#include <AIS_InteractiveContext.hxx>
#include <BRepBndLib.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <Bnd_Box.hxx>
#include <Graphic3d_BSDF.hxx>
#include <Graphic3d_Fresnel.hxx>
#include <Graphic3d_Vec3.hxx>
#include <Graphic3d_Vec4.hxx>
#include <Graphic3d_MaterialAspect.hxx>
#include <Graphic3d_RenderingParams.hxx>
#include <Image_AlienPixMap.hxx>
#include <Prs3d_Drawer.hxx>
#include <V3d_AmbientLight.hxx>
#include <V3d_DirectionalLight.hxx>
#include <V3d_ImageDumpOptions.hxx>
#include <V3d_View.hxx>
#include <V3d_Viewer.hxx>

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>
#include <cstring>

namespace {

enum Material { PlaMatt, PlaGloss, Petg, Silk, Aluminium, Steel, Brass, Gold };

Graphic3d_Vec3 lin(const QColor& c)
{
    // sRGB -> linear, so wie es die Pfadverfolgung erwartet
    auto f = [](double v) { return static_cast<float>(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4)); };
    return Graphic3d_Vec3(f(c.redF()), f(c.greenF()), f(c.blueF()));
}

Graphic3d_MaterialAspect makeMaterial(int kind, const QColor& color)
{
    Graphic3d_MaterialAspect m(Graphic3d_NameOfMaterial_Plastified);
    m.SetColor(Quantity_Color(color.redF(), color.greenF(), color.blueF(), Quantity_TOC_sRGB));
    const Graphic3d_Vec3 c = lin(color);
    Graphic3d_BSDF b;
    auto plastic = [&](float coat, float rough) {
        b = Graphic3d_BSDF::CreateDiffuse(c * 0.92f);
        b.Kc = Graphic3d_Vec4(coat, coat, coat, rough);
        b.FresnelCoat = Graphic3d_Fresnel::CreateDielectric(1.5f);
    };
    switch (kind) {
    case PlaMatt: plastic(0.35f, 0.45f); break;
    case PlaGloss: plastic(0.8f, 0.12f); break;
    case Petg: plastic(1.0f, 0.04f); break;
    case Silk: // Seidenglanz-PLA: leicht metallisch
        b = Graphic3d_BSDF::CreateDiffuse(c * 0.55f);
        b.Ks = Graphic3d_Vec4(c * 0.5f, 0.18f);
        b.FresnelBase = Graphic3d_Fresnel::CreateSchlick(c);
        b.Kc = Graphic3d_Vec4(0.5f, 0.5f, 0.5f, 0.1f);
        b.FresnelCoat = Graphic3d_Fresnel::CreateDielectric(1.5f);
        break;
    case Aluminium:
        b = Graphic3d_BSDF::CreateMetallic(Graphic3d_Vec3(0.91f, 0.92f, 0.92f),
                                           Graphic3d_Fresnel::CreateConductor(Graphic3d_Vec3(1.50f, 0.98f, 0.62f),
                                                                              Graphic3d_Vec3(7.6f, 6.6f, 5.4f)), 0.22f);
        break;
    case Steel:
        b = Graphic3d_BSDF::CreateMetallic(Graphic3d_Vec3(0.75f, 0.75f, 0.76f),
                                           Graphic3d_Fresnel::CreateConductor(Graphic3d_Vec3(2.9f, 2.9f, 2.6f),
                                                                              Graphic3d_Vec3(3.1f, 2.9f, 2.7f)), 0.12f);
        break;
    case Brass:
        b = Graphic3d_BSDF::CreateMetallic(Graphic3d_Vec3(0.95f, 0.85f, 0.55f), Graphic3d_Fresnel::CreateSchlick(Graphic3d_Vec3(0.91f, 0.78f, 0.42f)), 0.15f);
        break;
    case Gold:
        b = Graphic3d_BSDF::CreateMetallic(Graphic3d_Vec3(1.0f, 0.86f, 0.57f), Graphic3d_Fresnel::CreateSchlick(Graphic3d_Vec3(1.0f, 0.77f, 0.34f)), 0.08f);
        break;
    }
    b.Normalize();
    m.SetBSDF(b);
    return m;
}

} // namespace

RenderDialog::RenderDialog(const TopoDS_Shape& body, const QColor& color, const Handle(Graphic3d_Camera)& camera, QWidget* parent)
    : QDialog(parent), m_body(body), m_color(color), m_camera(camera)
{
    setWindowTitle("Rendern");
    resize(1180, 720);
    auto* h = new QHBoxLayout(this);
    m_view = new OcctView;
    m_view->setMinimumSize(640, 420);
    h->addWidget(m_view, 1);

    auto* side = new QVBoxLayout;
    auto* form = new QFormLayout;
    m_material = new QComboBox;
    m_material->addItems({"PLA matt", QString::fromUtf8("PLA glänzend"), "PETG", "Seiden-PLA", "Aluminium", "Stahl", "Messing", "Gold"});
    form->addRow("Material:", m_material);
    m_colorBtn = new QPushButton;
    form->addRow("Farbe:", m_colorBtn);
    m_env = new QComboBox;
    m_env->addItems({"Studio hell", "Studio dunkel", "Werkbank"});
    form->addRow("Umgebung:", m_env);
    m_ground = new QCheckBox("Boden mit Schatten");
    m_ground->setChecked(true);
    form->addRow(QString(), m_ground);
    m_light = new QSlider(Qt::Horizontal);
    m_light->setRange(0, 360);
    m_light->setValue(160);
    form->addRow("Licht von:", m_light);
    m_size = new QComboBox;
    m_size->addItems({"1280 × 720", "1920 × 1080", "2560 × 1440", "1024 × 1024", "2048 × 2048"});
    m_size->setCurrentIndex(1);
    form->addRow(QString::fromUtf8("Auflösung:"), m_size);
    m_quality = new QComboBox;
    m_quality->addItems({"Entwurf (32 Durchgänge)", "Gut (128 Durchgänge)", "Sehr gut (512 Durchgänge)"});
    m_quality->setCurrentIndex(1);
    form->addRow(QString::fromUtf8("Qualität:"), m_quality);
    side->addLayout(form);
    auto* hint = new QLabel(QString::fromUtf8("Die Vorschau wird laufend feiner. Drehen und Zoomen wie im Modell "
                                              "(Mitte/Rad, Umschalt+Mitte = Drehen)."));
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #6b7380;");
    side->addWidget(hint);
    auto* fit = new QPushButton("Einpassen");
    side->addWidget(fit);
    side->addStretch(1);
    auto* save = new QPushButton("Bild speichern …");
    save->setDefault(true);
    side->addWidget(save);
    auto* close = new QPushButton(QString::fromUtf8("Schließen"));
    side->addWidget(close);
    auto* sideW = new QWidget;
    sideW->setLayout(side);
    sideW->setFixedWidth(300);
    h->addWidget(sideW);

    auto setBtnColor = [this] {
        m_colorBtn->setText(m_color.name());
        m_colorBtn->setStyleSheet(QString("background: %1; color: %2;").arg(m_color.name(), m_color.lightness() > 140 ? "black" : "white"));
    };
    setBtnColor();
    connect(m_colorBtn, &QPushButton::clicked, this, [this, setBtnColor] {
        const QColor c = QColorDialog::getColor(m_color, this, "Farbe");
        if (!c.isValid()) return;
        m_color = c;
        QSettings().setValue("rendern/farbe", c.name());
        setBtnColor();
        applyMaterial();
    });
    connect(m_material, &QComboBox::currentIndexChanged, this, [this] {
        m_colorBtn->setEnabled(m_material->currentIndex() <= Silk);
        applyMaterial();
    });
    connect(m_env, &QComboBox::currentIndexChanged, this, [this] { applyEnvironment(); });
    connect(m_ground, &QCheckBox::toggled, this, [this] { applyEnvironment(); });
    connect(m_light, &QSlider::valueChanged, this, [this] { applyEnvironment(); });
    connect(fit, &QPushButton::clicked, this, [this] { fitBody(); });
    connect(save, &QPushButton::clicked, this, [this] { saveImage(); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);

    m_view->onInitialized = [this] { setupScene(); };
}

RenderDialog::~RenderDialog()
{
    if (m_view) m_view->setContinuousRedraw(false);
}

void RenderDialog::setupScene()
{
    const Handle(V3d_View)& v = m_view->view();
    const Handle(AIS_InteractiveContext)& ctx = m_view->context();
    m_view->setViewCubeVisible(false);
    if (!m_camera.IsNull()) {
        v->Camera()->Copy(m_camera);
        v->Camera()->SetProjectionType(Graphic3d_Camera::Projection_Perspective);
    }

    Graphic3d_RenderingParams& p = v->ChangeRenderingParams();
    p.Method = Graphic3d_RM_RAYTRACING;
    p.IsGlobalIlluminationEnabled = true;
    p.RaytracingDepth = 6;
    p.IsShadowEnabled = true;
    p.IsReflectionEnabled = true;
    p.IsAntialiasingEnabled = true;
    p.IsTransparentShadowEnabled = true;
    p.CoherentPathTracingMode = false;
    p.AdaptiveScreenSampling = false;
    p.RadianceClampingValue = 12.0f;
    p.ToneMappingMethod = Graphic3d_ToneMappingMethod_Filmic;
    p.Exposure = 0.2f;
    p.WhitePoint = 4.0f;
    p.NbMsaaSamples = 0;

    m_bodyAis = new AIS_Shape(m_body);
    m_bodyAis->Attributes()->SetDeviationCoefficient(0.0004); // fein vernetzen, sonst sieht man Facetten
    m_bodyAis->Attributes()->SetDeviationAngle(2.0 * M_PI / 180.0);
    m_bodyAis->Attributes()->SetFaceBoundaryDraw(false);
    ctx->Display(m_bodyAis, AIS_Shaded, -1, false);
    ctx->Deactivate(m_bodyAis);
    m_ready = true;
    applyMaterial();
    applyEnvironment();
    fitBody();
    m_view->setContinuousRedraw(true);
    const QString test = qEnvironmentVariable("FORMWERK_RENDER_TEST"); // Testhilfe: Bild rechnen und speichern
    if (!test.isEmpty())
        QTimer::singleShot(1500, this, [this, test] {
            const int frames = qEnvironmentVariableIntValue("FORMWERK_RENDER_FRAMES");
            m_material->setCurrentIndex(qEnvironmentVariableIntValue("FORMWERK_RENDER_MAT"));
            m_env->setCurrentIndex(qEnvironmentVariableIntValue("FORMWERK_RENDER_ENV"));
            render(960, 600, frames > 0 ? frames : 32).save(test);
        });
}

void RenderDialog::fitBody()
{
    // Nur auf das Teil einpassen, nicht auf den grossen Boden
    Bnd_Box bb;
    BRepBndLib::Add(m_body, bb);
    if (bb.IsVoid()) return;
    m_view->fitTo(bb);
}

void RenderDialog::applyMaterial()
{
    if (!m_ready) return;
    m_bodyAis->SetMaterial(makeMaterial(m_material->currentIndex(), m_color));
    m_view->context()->Redisplay(m_bodyAis, false);
    m_view->redraw();
}

void RenderDialog::applyEnvironment()
{
    if (!m_ready) return;
    const Handle(V3d_View)& v = m_view->view();
    const Handle(AIS_InteractiveContext)& ctx = m_view->context();
    const int env = m_env->currentIndex();

    // Hintergrund: bei der Pfadverfolgung zugleich das Umgebungslicht
    if (env == 0)
        v->SetBgGradientColors(Quantity_Color(0.93, 0.94, 0.96, Quantity_TOC_sRGB), Quantity_Color(0.70, 0.73, 0.78, Quantity_TOC_sRGB),
                               Aspect_GradientFillMethod_Vertical);
    else if (env == 1)
        v->SetBgGradientColors(Quantity_Color(0.20, 0.21, 0.24, Quantity_TOC_sRGB), Quantity_Color(0.04, 0.04, 0.05, Quantity_TOC_sRGB),
                               Aspect_GradientFillMethod_Vertical);
    else
        v->SetBgGradientColors(Quantity_Color(0.86, 0.82, 0.74, Quantity_TOC_sRGB), Quantity_Color(0.55, 0.50, 0.44, Quantity_TOC_sRGB),
                               Aspect_GradientFillMethod_Vertical);

    // Licht: Hauptlicht mit weichem Schatten aus der gewaehlten Richtung, dazu schwaches Fuelllicht
    const Handle(V3d_Viewer)& viewer = v->Viewer();
    V3d_ListOfLight old;
    for (V3d_ListOfLightIterator it(viewer->DefinedLightIterator()); it.More(); it.Next()) old.Append(it.Value());
    for (V3d_ListOfLight::Iterator it(old); it.More(); it.Next()) {
        viewer->SetLightOff(it.Value());
        viewer->DelLight(it.Value());
    }
    // Bei der Pfadverfolgung wirkt das Umgebungslicht wie ein gleichmaessig leuchtender Himmel.
    // Ein weiches Richtungslicht ist eine leuchtende Scheibe: Leuchtdichte so skalieren,
    // dass die Beleuchtungsstaerke unabhaengig vom Winkel gleich bleibt.
    const double a = m_light->value() * M_PI / 180.0;
    const float cone = static_cast<float>(4.0 * M_PI / 180.0);
    const float solid = static_cast<float>(2.0 * M_PI * (1.0 - std::cos(cone)));
    const float sun = env == 1 ? 2.6f : 2.3f;
    Handle(V3d_DirectionalLight) key = new V3d_DirectionalLight(gp_Dir(-std::cos(a), -std::sin(a), -1.4));
    key->SetIntensity(sun / solid);
    key->SetSmoothAngle(cone);
    key->SetCastShadows(true);
    Handle(V3d_AmbientLight) amb = new V3d_AmbientLight(Quantity_NOC_WHITE);
    amb->SetIntensity(env == 1 ? 0.10f : 0.38f);
    for (const Handle(V3d_Light)& l : {Handle(V3d_Light)(key), Handle(V3d_Light)(amb)}) {
        viewer->AddLight(l);
        viewer->SetLightOn(l);
    }

    // Boden knapp unter dem Teil
    if (!m_groundAis.IsNull()) ctx->Remove(m_groundAis, false);
    m_groundAis.Nullify();
    if (m_ground->isChecked()) {
        Bnd_Box bb;
        BRepBndLib::Add(m_body, bb);
        if (!bb.IsVoid()) {
            double x0, y0, z0, x1, y1, z1;
            bb.Get(x0, y0, z0, x1, y1, z1);
            const double size = std::max({x1 - x0, y1 - y0, z1 - z0}) * 200 + 2000;
            const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
            const TopoDS_Shape box = BRepPrimAPI_MakeBox(gp_Pnt(cx - size / 2, cy - size / 2, z0 - 1.0 - 0.02), size, size, 1.0).Shape();
            m_groundAis = new AIS_Shape(box);
            QColor g = env == 0 ? QColor(236, 238, 242) : env == 1 ? QColor(40, 41, 45) : QColor(150, 118, 84);
            Graphic3d_MaterialAspect m(Graphic3d_NameOfMaterial_Plastified);
            m.SetColor(Quantity_Color(g.redF(), g.greenF(), g.blueF(), Quantity_TOC_sRGB));
            Graphic3d_BSDF b = Graphic3d_BSDF::CreateDiffuse(lin(g) * 0.9f);
            const float coat = env == 1 ? 0.5f : 0.08f; // dunkles Studio: spiegelnder Boden
            b.Kc = Graphic3d_Vec4(coat, coat, coat, env == 1 ? 0.06f : 0.5f);
            b.FresnelCoat = Graphic3d_Fresnel::CreateDielectric(1.5f);
            b.Normalize();
            m.SetBSDF(b);
            m_groundAis->SetMaterial(m);
            ctx->Display(m_groundAis, AIS_Shaded, -1, false);
            ctx->Deactivate(m_groundAis);
        }
    }
    v->Invalidate();
    m_view->redraw();
}

QImage RenderDialog::render(int width, int height, int frames, const std::function<bool(int)>& progress)
{
    if (!m_ready) return {};
    return m_view->renderAccumulated(width, height, frames, progress);
}

void RenderDialog::saveImage()
{
    static const int sizes[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {1024, 1024}, {2048, 2048}};
    static const int frames[] = {32, 128, 512};
    const int w = sizes[m_size->currentIndex()][0], h = sizes[m_size->currentIndex()][1];
    const int n = frames[m_quality->currentIndex()];
    QSettings s;
    const QString path = QFileDialog::getSaveFileName(this, "Bild speichern",
        s.value("letzterOrdner").toString() + "/Rendering.png", "PNG-Bild (*.png);;JPEG-Bild (*.jpg)");
    if (path.isEmpty()) return;
    QProgressDialog prog(QString::fromUtf8("Rendere %1 × %2 …").arg(w).arg(h), "Abbrechen", 0, n, this);
    prog.setWindowModality(Qt::WindowModal);
    prog.setMinimumDuration(0);
    bool cancelled = false;
    const QImage img = render(w, h, n, [&](int i) {
        prog.setValue(i);
        QApplication::processEvents();
        cancelled = prog.wasCanceled();
        return !cancelled;
    });
    prog.close();
    if (img.isNull()) {
        QMessageBox::warning(this, "Rendern", QString::fromUtf8("Das Bild konnte nicht berechnet werden. Die Grafikkarte unterstützt "
                                                                 "eventuell kein Raytracing (OpenGL 4)."));
        return;
    }
    if (!img.save(path, nullptr, 95)) {
        QMessageBox::warning(this, "Rendern", "Das Bild konnte nicht gespeichert werden.");
        return;
    }
    if (cancelled)
        QMessageBox::information(this, "Rendern", QString::fromUtf8("Abgebrochen – das bisher berechnete Bild wurde gespeichert."));
}
