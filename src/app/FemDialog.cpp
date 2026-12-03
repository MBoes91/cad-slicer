#include "app/FemDialog.h"

#include "app/OcctView.h"

#include <AIS_InteractiveContext.hxx>
#include <AIS_Shape.hxx>
#include <AIS_TextLabel.hxx>
#include <Graphic3d_ArrayOfTriangles.hxx>
#include <Graphic3d_AspectFillArea3d.hxx>
#include <Graphic3d_Group.hxx>
#include <Prs3d_Presentation.hxx>
#include <SelectMgr_Selection.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepGProp.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepTools.hxx>
#include <BRep_Builder.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Graphic3d_MaterialAspect.hxx>
#include <Poly_Triangulation.hxx>
#include <Prs3d_Drawer.hxx>
#include <Prs3d_LineAspect.hxx>
#include <TColStd_HArray1OfInteger.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <cmath>

namespace {

// Farbskala blau -> tuerkis -> gruen -> gelb -> rot
QColor stressColor(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    static const double stops[5][3] = {{0.10, 0.25, 0.85}, {0.10, 0.75, 0.90}, {0.20, 0.80, 0.25}, {0.98, 0.85, 0.10}, {0.90, 0.12, 0.10}};
    const double f = t * 4;
    const int i = std::min(3, static_cast<int>(f));
    const double u = f - i;
    auto mix = [&](int c) { return stops[i][c] + (stops[i + 1][c] - stops[i][c]) * u; };
    return QColor::fromRgbF(static_cast<float>(mix(0)), static_cast<float>(mix(1)), static_cast<float>(mix(2)));
}

Quantity_Color qc(const QColor& c)
{
    return Quantity_Color(c.redF(), c.greenF(), c.blueF(), Quantity_TOC_sRGB);
}

gp_Dir faceNormal(const TopoDS_Face& f, gp_Pnt* centre)
{
    GProp_GProps g;
    BRepGProp::SurfaceProperties(f, g);
    *centre = g.CentreOfMass();
    BRepAdaptor_Surface s(f);
    const double u = 0.5 * (s.FirstUParameter() + s.LastUParameter()), v = 0.5 * (s.FirstVParameter() + s.LastVParameter());
    BRepLProp_SLProps p(s, u, v, 1, 1e-6);
    gp_Dir n = p.IsNormalDefined() ? p.Normal() : gp_Dir(0, 0, 1);
    if (f.Orientation() == TopAbs_REVERSED) n.Reverse();
    return n;
}

// Farbiges Dreiecksnetz ohne Beleuchtungsmodell; die Helligkeit wird vorab je Dreieck eingerechnet,
// damit die Farben der Skala unverfaelscht bleiben
class ColoredMesh : public AIS_InteractiveObject {
public:
    ColoredMesh(std::vector<gp_Pnt> pts, std::vector<int> tri, std::vector<QColor> colors)
        : m_pts(std::move(pts)), m_tri(std::move(tri)), m_colors(std::move(colors)) {}

protected:
    void Compute(const Handle(PrsMgr_PresentationManager)&, const Handle(Prs3d_Presentation)& prs, const Standard_Integer mode) override
    {
        if (mode != 0) return;
        const int nt = static_cast<int>(m_tri.size() / 3);
        Handle(Graphic3d_ArrayOfTriangles) arr = new Graphic3d_ArrayOfTriangles(nt * 3, 0, Graphic3d_ArrayFlags_VertexColor);
        const gp_Dir light(0.35, -0.55, 0.76);
        for (int t = 0; t < nt; ++t) {
            const gp_Pnt& a = m_pts[m_tri[3 * t]];
            const gp_Pnt& b = m_pts[m_tri[3 * t + 1]];
            const gp_Pnt& c = m_pts[m_tri[3 * t + 2]];
            gp_Vec n = gp_Vec(a, b).Crossed(gp_Vec(a, c));
            const double shade = n.Magnitude() > 1e-20 ? 0.62 + 0.38 * std::abs(n.Normalized().Dot(gp_Vec(light))) : 0.8;
            for (int k = 0; k < 3; ++k) {
                const QColor& q = m_colors[m_tri[3 * t + k]];
                arr->AddVertex(m_pts[m_tri[3 * t + k]], Quantity_Color(q.redF() * shade, q.greenF() * shade, q.blueF() * shade, Quantity_TOC_sRGB));
            }
        }
        Handle(Graphic3d_Group) g = prs->NewGroup();
        Handle(Graphic3d_AspectFillArea3d) asp = new Graphic3d_AspectFillArea3d();
        asp->SetInteriorStyle(Aspect_IS_SOLID);
        asp->SetShadingModel(Graphic3d_TypeOfShadingModel_Unlit);
        asp->SetDistinguishOff();
        g->SetGroupPrimitivesAspect(asp);
        g->AddPrimitiveArray(arr);
    }
    void ComputeSelection(const Handle(SelectMgr_Selection)&, const Standard_Integer) override {}

private:
    std::vector<gp_Pnt> m_pts;
    std::vector<int> m_tri;
    std::vector<QColor> m_colors;
};

} // namespace

// Farbskala mit Beschriftung neben der Ansicht
class StressLegend : public QWidget {
public:
    StressLegend() { setMinimumHeight(70); }
    void setRange(double maxValue, const QString& unit)
    {
        m_max = maxValue;
        m_unit = unit;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (m_max <= 0) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF bar(4, 18, width() - 8, 16);
        QLinearGradient g(bar.topLeft(), bar.topRight());
        for (int i = 0; i <= 10; ++i) g.setColorAt(i / 10.0, stressColor(i / 10.0));
        p.fillRect(bar, g);
        p.setPen(QColor(90, 96, 110));
        p.drawRect(bar);
        p.drawText(QRectF(0, 0, width(), 16), Qt::AlignLeft | Qt::AlignVCenter, QString::fromUtf8("Vergleichsspannung (von Mises)"));
        for (int i = 0; i <= 4; ++i) {
            const double x = bar.left() + bar.width() * i / 4.0;
            p.drawLine(QPointF(x, bar.bottom()), QPointF(x, bar.bottom() + 4));
            const QString t = QString::number(m_max * i / 4.0, 'f', m_max < 10 ? 2 : 1);
            const QRectF r(x - 40, bar.bottom() + 5, 80, 16);
            p.drawText(r, (i == 0 ? Qt::AlignLeft : i == 4 ? Qt::AlignRight : Qt::AlignHCenter) | Qt::AlignTop,
                       i == 4 ? t + " " + m_unit : t);
        }
    }

private:
    double m_max = 0;
    QString m_unit;
};

FemDialog::FemDialog(const TopoDS_Shape& body, const QString& materialName, QWidget* parent) : QDialog(parent), m_body(body)
{
    setWindowTitle(QString::fromUtf8("Belastungsanalyse (FEM)"));
    resize(1240, 760);
    TopExp::MapShapes(m_body, TopAbs_FACE, m_faces);

    auto* h = new QHBoxLayout(this);
    m_view = new OcctView;
    m_view->setMinimumSize(620, 420);
    h->addWidget(m_view, 1);

    auto* side = new QVBoxLayout;
    // 1. Material
    auto* matBox = new QGroupBox("Material");
    auto* mf = new QFormLayout(matBox);
    m_material = new QComboBox;
    int matIndex = 0;
    for (size_t i = 0; i < fw::femMaterials().size(); ++i) {
        const auto& m = fw::femMaterials()[i];
        m_material->addItem(QString::fromStdString(m.name));
        if (materialName.compare(QString::fromStdString(m.name), Qt::CaseInsensitive) == 0) matIndex = static_cast<int>(i);
    }
    m_material->setCurrentIndex(matIndex);
    mf->addRow(m_material);
    m_materialInfo = new QLabel;
    m_materialInfo->setStyleSheet("color: #6b7380;");
    mf->addRow(m_materialInfo);
    side->addWidget(matBox);

    // 2. Randbedingungen
    auto* bcBox = new QGroupBox(QString::fromUtf8("Lagerung und Last"));
    auto* bf = new QVBoxLayout(bcBox);
    auto* pickHint = new QLabel(QString::fromUtf8("Modus wählen, dann Flächen im Modell anklicken (nochmals klicken entfernt):"));
    pickHint->setWordWrap(true);
    bf->addWidget(pickHint);
    m_mode = new QButtonGroup(this);
    auto* rbFix = new QRadioButton(QString::fromUtf8("Festhalten (blau)"));
    auto* rbLoad = new QRadioButton(QString::fromUtf8("Kraft aufbringen (rot)"));
    rbFix->setChecked(true);
    m_mode->addButton(rbFix, 0);
    m_mode->addButton(rbLoad, 1);
    bf->addWidget(rbFix);
    bf->addWidget(rbLoad);
    auto* lf = new QFormLayout;
    m_force = new QDoubleSpinBox;
    m_force->setRange(0.01, 1e6);
    m_force->setDecimals(1);
    m_force->setSuffix(" N");
    m_force->setValue(QSettings().value("fem/kraft", 50.0).toDouble());
    m_force->setToolTip(QString::fromUtf8("Gesamtkraft, gleichmäßig auf die roten Flächen verteilt (10 N ≈ 1 kg Gewicht)"));
    lf->addRow("Kraft:", m_force);
    m_direction = new QComboBox;
    m_direction->addItems({QString::fromUtf8("−Z (nach unten)"), "+Z (nach oben)", QString::fromUtf8("−X"), "+X", QString::fromUtf8("−Y"), "+Y",
                           QString::fromUtf8("senkrecht auf die Fläche (Druck)")});
    lf->addRow("Richtung:", m_direction);
    bf->addLayout(lf);
    m_selection = new QLabel;
    bf->addWidget(m_selection);
    auto* clearBtn = new QPushButton("Auswahl leeren");
    bf->addWidget(clearBtn);
    side->addWidget(bcBox);

    // 3. Rechnen
    auto* runBox = new QGroupBox("Berechnung");
    auto* rf = new QFormLayout(runBox);
    m_resolution = new QComboBox;
    m_resolution->addItems({"Grob (schnell)", "Mittel", "Fein (genauer, langsamer)"});
    m_resolution->setCurrentIndex(1);
    rf->addRow(QString::fromUtf8("Netz:"), m_resolution);
    m_solveBtn = new QPushButton("Berechnen");
    m_solveBtn->setDefault(true);
    rf->addRow(m_solveBtn);
    m_progress = new QProgressBar;
    m_progress->setRange(0, 100);
    m_progress->setVisible(false);
    rf->addRow(m_progress);
    side->addWidget(runBox);

    // 4. Ergebnis
    auto* resBox = new QGroupBox("Ergebnis");
    auto* resL = new QVBoxLayout(resBox);
    m_result = new QLabel(QString::fromUtf8("Noch nicht berechnet."));
    m_result->setWordWrap(true);
    m_result->setTextFormat(Qt::RichText);
    resL->addWidget(m_result);
    m_legend = new StressLegend;
    resL->addWidget(m_legend);
    m_showResult = new QCheckBox("Spannungen anzeigen");
    m_showResult->setChecked(true);
    m_showResult->setEnabled(false);
    resL->addWidget(m_showResult);
    m_deform = new QCheckBox(QString::fromUtf8("Verformung überhöht zeigen"));
    m_deform->setChecked(true);
    m_deform->setEnabled(false);
    resL->addWidget(m_deform);
    side->addWidget(resBox);
    auto* note = new QLabel(QString::fromUtf8("Vereinfachte Rechnung: Teil voll ausgefüllt, Material gleichmäßig. "
                                              "Gedruckte Teile sind quer zu den Schichten etwa halb so fest – "
                                              "dort einen Sicherheitsfaktor von mindestens 2 bis 3 anstreben."));
    note->setWordWrap(true);
    note->setStyleSheet("color: #6b7380; font-size: 11px;");
    side->addWidget(note);
    side->addStretch(1);
    auto* close = new QPushButton(QString::fromUtf8("Schließen"));
    side->addWidget(close);
    auto* sideW = new QWidget;
    sideW->setLayout(side);
    sideW->setFixedWidth(340);
    h->addWidget(sideW);

    auto updateMat = [this] {
        const auto& m = fw::femMaterials()[static_cast<size_t>(m_material->currentIndex())];
        m_materialInfo->setText(QString::fromUtf8("E-Modul %1 MPa · Festigkeit %2 MPa").arg(m.E, 0, 'f', 0).arg(m.strength, 0, 'f', 0));
    };
    updateMat();
    connect(m_material, &QComboBox::currentIndexChanged, this, [this, updateMat] { updateMat(); clearResult(); });
    connect(m_force, &QDoubleSpinBox::valueChanged, this, [this] { QSettings().setValue("fem/kraft", m_force->value()); clearResult(); });
    connect(m_direction, &QComboBox::currentIndexChanged, this, [this] { updateLoadArrows(); clearResult(); });
    connect(m_resolution, &QComboBox::currentIndexChanged, this, [this] { clearResult(); });
    connect(clearBtn, &QPushButton::clicked, this, [this] {
        m_fixed.clear();
        m_load.clear();
        refreshFaces();
        clearResult();
    });
    connect(m_solveBtn, &QPushButton::clicked, this, [this] { solve(); });
    connect(m_showResult, &QCheckBox::toggled, this, [this] { showResult(); });
    connect(m_deform, &QCheckBox::toggled, this, [this] { showResult(); });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);

    m_view->onInitialized = [this] { setupScene(); };
    refreshFaces();
}

FemDialog::~FemDialog()
{
    if (m_cancel) *m_cancel = true;
    if (m_watcher) m_watcher->waitForFinished();
}

void FemDialog::setupScene()
{
    const auto& ctx = m_view->context();
    m_bodyAis = new AIS_ColoredShape(m_body);
    m_bodyAis->SetColor(Quantity_Color(0.78, 0.80, 0.84, Quantity_TOC_sRGB));
    m_bodyAis->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
    m_bodyAis->Attributes()->SetFaceBoundaryDraw(true);
    m_bodyAis->Attributes()->SetFaceBoundaryAspect(new Prs3d_LineAspect(Quantity_NOC_GRAY25, Aspect_TOL_SOLID, 1.0));
    ctx->Display(m_bodyAis, AIS_Shaded, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    m_view->setDragHandler({
        [this](const Handle(AIS_InteractiveObject)& o) {
            const auto& c = m_view->context();
            if (o != m_bodyAis || !c->HasDetectedShape()) return false;
            pickFace(c->DetectedShape());
            return true;
        },
        [](const QPointF&, const QPointF&) {},
        [] {},
    });
    m_ready = true;
    refreshFaces();
    m_view->fitAll();
    // Testhilfe: FORMWERK_FEM_TEST="1,2;5" haelt Flaechen 1 und 2 fest und belastet Flaeche 5
    const QString test = qEnvironmentVariable("FORMWERK_FEM_TEST");
    if (!test.isEmpty()) {
        const QStringList parts = test.split(';');
        auto ids = [](const QString& t) {
            std::vector<int> v;
            for (const QString& x : t.split(',', Qt::SkipEmptyParts)) v.push_back(x.toInt());
            return v;
        };
        if (parts.size() == 2) QTimer::singleShot(300, this, [this, a = ids(parts[0]), b = ids(parts[1])] { presetAndSolve(a, b); });
    }
}

void FemDialog::pickFace(const TopoDS_Shape& face)
{
    const int idx = m_faces.FindIndex(face);
    if (idx <= 0) return;
    auto& mine = m_mode->checkedId() == 0 ? m_fixed : m_load;
    auto& other = m_mode->checkedId() == 0 ? m_load : m_fixed;
    if (mine.count(idx)) mine.erase(idx);
    else {
        mine.insert(idx);
        other.erase(idx);
    }
    clearResult();
    refreshFaces();
}

void FemDialog::refreshFaces()
{
    m_selection->setText(QString::fromUtf8("%1 Fläche(n) fest, %2 Fläche(n) belastet").arg(m_fixed.size()).arg(m_load.size()));
    m_solveBtn->setEnabled(!m_fixed.empty() && !m_load.empty());
    if (!m_ready) return;
    m_bodyAis->ClearCustomAspects();
    for (int i : m_fixed) m_bodyAis->SetCustomColor(m_faces(i), Quantity_Color(0.20, 0.45, 0.90, Quantity_TOC_sRGB));
    for (int i : m_load) m_bodyAis->SetCustomColor(m_faces(i), Quantity_Color(0.90, 0.25, 0.20, Quantity_TOC_sRGB));
    m_view->context()->Redisplay(m_bodyAis, false);
    updateLoadArrows();
}

void FemDialog::updateLoadArrows()
{
    if (!m_ready) return;
    const auto& ctx = m_view->context();
    for (auto& a : m_arrows) ctx->Remove(a, false);
    m_arrows.clear();
    Bnd_Box bb;
    BRepBndLib::Add(m_body, bb);
    const double ext = bb.IsVoid() ? 10 : std::sqrt(bb.SquareExtent());
    const double len = 0.14 * ext, r = 0.012 * ext;
    for (int i : m_load) {
        const TopoDS_Face f = TopoDS::Face(m_faces(i));
        gp_Pnt c;
        const gp_Dir n = faceNormal(f, &c);
        static const gp_Dir dirs[6] = {gp_Dir(0, 0, -1), gp_Dir(0, 0, 1), gp_Dir(-1, 0, 0), gp_Dir(1, 0, 0), gp_Dir(0, -1, 0), gp_Dir(0, 1, 0)};
        const int d = m_direction->currentIndex();
        const gp_Dir dir = d < 6 ? dirs[d] : n.Reversed();
        // Pfeil zeigt in Kraftrichtung, Spitze auf der Flaeche
        const gp_Pnt tail = c.Translated(gp_Vec(dir) * -len);
        const double coneLen = 0.35 * len;
        BRep_Builder bld;
        TopoDS_Compound comp;
        bld.MakeCompound(comp);
        bld.Add(comp, BRepPrimAPI_MakeCylinder(gp_Ax2(tail, dir), r, len - coneLen).Shape());
        bld.Add(comp, BRepPrimAPI_MakeCone(gp_Ax2(tail.Translated(gp_Vec(dir) * (len - coneLen)), dir), 2.6 * r, 0, coneLen).Shape());
        Handle(AIS_Shape) a = new AIS_Shape(comp);
        a->SetColor(Quantity_Color(0.85, 0.15, 0.10, Quantity_TOC_sRGB));
        a->SetMaterial(Graphic3d_NameOfMaterial_Plastified);
        ctx->Display(a, AIS_Shaded, -1, false);
        ctx->Deactivate(a);
        m_arrows.push_back(a);
    }
    m_view->redraw();
}

fw::FemSetup FemDialog::buildSetup() const
{
    fw::FemSetup s;
    s.material = fw::femMaterials()[static_cast<size_t>(m_material->currentIndex())];
    static const int res[] = {30, 45, 65};
    s.resolution = res[m_resolution->currentIndex()];
    static const gp_Vec dirs[6] = {gp_Vec(0, 0, -1), gp_Vec(0, 0, 1), gp_Vec(-1, 0, 0), gp_Vec(1, 0, 0), gp_Vec(0, -1, 0), gp_Vec(0, 1, 0)};
    // Rechnen auf einer Kopie: die Vernetzung im Hintergrund darf die Anzeige nicht stoeren
    BRepBuilderAPI_Copy copy(m_body);
    s.body = copy.Shape();
    for (int i : m_fixed) s.fixed.push_back(TopoDS::Face(copy.ModifiedShape(m_faces(i))));
    fw::FemLoad load;
    for (int i : m_load) load.faces.push_back(TopoDS::Face(copy.ModifiedShape(m_faces(i))));
    const int d = m_direction->currentIndex();
    load.normal = d == 6;
    load.force = (d < 6 ? dirs[d] : gp_Vec(0, 0, 1)) * m_force->value();
    s.loads.push_back(load);
    return s;
}

void FemDialog::solve()
{
    if (m_watcher && m_watcher->isRunning()) {
        *m_cancel = true;
        return;
    }
    clearResult();
    const fw::FemSetup setup = buildSetup();
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_progressValue = std::make_shared<std::atomic<int>>(0);
    m_progress->setValue(0);
    m_progress->setVisible(true);
    m_solveBtn->setText("Abbrechen");
    m_result->setText("Rechne …");
    if (!m_watcher) {
        m_watcher = new QFutureWatcher<fw::FemResult>(this);
        connect(m_watcher, &QFutureWatcher<fw::FemResult>::finished, this, [this] {
            m_progress->setVisible(false);
            m_solveBtn->setText("Berechnen");
            auto r = std::make_shared<fw::FemResult>(m_watcher->result());
            if (!r->ok) {
                m_result->setText(QString::fromUtf8("<span style='color:#b03020'>%1</span>").arg(QString::fromStdString(r->error)));
                return;
            }
            m_res = r;
            const double sf = r->safety;
            const QString sfColor = sf < 1 ? "#c0302a" : sf < 2 ? "#d07a10" : "#2a8a3a";
            const QString verdict = sf < 1 ? QString::fromUtf8("bricht voraussichtlich") : sf < 2 ? QString::fromUtf8("knapp") : QString::fromUtf8("hält");
            m_resultText = QString::fromUtf8(
                "Max. Spannung: <b>%1 MPa</b><br>Max. Verschiebung: <b>%2 mm</b><br>"
                "Sicherheitsfaktor: <b style='color:%3'>%4</b> (%5)<br>"
                "<span style='color:#6b7380'>%6 Elemente, Masse %7 g</span>")
                .arg(r->maxStress, 0, 'f', r->maxStress < 10 ? 2 : 1)
                .arg(r->maxDisplacement, 0, 'f', r->maxDisplacement < 1 ? 3 : 2)
                .arg(sfColor)
                .arg(sf > 99 ? QString("> 99") : QString::number(sf, 'f', 1))
                .arg(verdict)
                .arg(r->elements)
                .arg(r->mass, 0, 'f', 1);
            m_result->setText(m_resultText);
            m_legend->setRange(r->maxStress, "MPa");
            m_showResult->setEnabled(true);
            m_deform->setEnabled(true);
            showResult();
        });
    }
    auto cancel = m_cancel;
    auto prog = m_progressValue;
    m_watcher->setFuture(QtConcurrent::run([setup, cancel, prog] {
        return fw::solveFem(setup, [cancel, prog](double f, const std::string&) {
            *prog = static_cast<int>(f * 100);
            return !*cancel;
        });
    }));
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer, prog] {
        m_progress->setValue(*prog);
        if (!m_watcher->isRunning()) timer->deleteLater();
    });
    timer->start(150);
}

void FemDialog::clearResult()
{
    if (!m_ready) return;
    const auto& ctx = m_view->context();
    for (auto& a : m_resultAis) ctx->Remove(a, false);
    m_resultAis.clear();
    if (m_res) {
        m_res.reset();
        m_result->setText(QString::fromUtf8("Geändert – bitte neu berechnen."));
        m_legend->setRange(0, {});
        m_showResult->setEnabled(false);
        m_deform->setEnabled(false);
    }
    if (!ctx->IsDisplayed(m_bodyAis)) ctx->Display(m_bodyAis, AIS_Shaded, AIS_Shape::SelectionMode(TopAbs_FACE), false);
    for (auto& a : m_arrows) ctx->Display(a, AIS_Shaded, -1, false);
    m_view->redraw();
}

void FemDialog::showResult()
{
    if (!m_ready || !m_res) return;
    const auto& ctx = m_view->context();
    for (auto& a : m_resultAis) ctx->Remove(a, false);
    m_resultAis.clear();
    if (!m_showResult->isChecked()) {
        ctx->Display(m_bodyAis, AIS_Shaded, AIS_Shape::SelectionMode(TopAbs_FACE), false);
        for (auto& a : m_arrows) ctx->Display(a, AIS_Shaded, -1, false);
        m_view->redraw();
        return;
    }
    ctx->Erase(m_bodyAis, false);
    for (auto& a : m_arrows) ctx->Erase(a, false);
    const fw::FemResult& r = *m_res;

    Bnd_Box bb;
    BRepBndLib::Add(m_body, bb);
    const double ext = bb.IsVoid() ? 10 : std::sqrt(bb.SquareExtent());
    // Verformung so ueberhoehen, dass die groesste Verschiebung etwa 6 % der Teilgroesse ist
    double scale = 0;
    if (m_deform->isChecked() && r.maxDisplacement > 0) scale = std::max(1.0, 0.06 * ext / r.maxDisplacement);
    if (scale > 1) {
        const double nice[] = {1, 2, 5};
        double p = std::pow(10.0, std::floor(std::log10(scale)));
        double best = p;
        for (double n : nice)
            if (n * p <= scale) best = n * p;
        scale = best;
    }

    BRepMesh_IncrementalMesh(m_body, std::max(0.02, ext / 400), false, 0.25, false);
    std::vector<gp_Pnt> pts;
    std::vector<int> tri;
    for (TopExp_Explorer ex(m_body, TopAbs_FACE); ex.More(); ex.Next()) {
        const TopoDS_Face f = TopoDS::Face(ex.Current());
        TopLoc_Location loc;
        Handle(Poly_Triangulation) t = BRep_Tool::Triangulation(f, loc);
        if (t.IsNull()) continue;
        const gp_Trsf tr = loc.Transformation();
        const int base = static_cast<int>(pts.size());
        for (int i = 1; i <= t->NbNodes(); ++i) pts.push_back(t->Node(i).Transformed(tr));
        const bool rev = f.Orientation() == TopAbs_REVERSED;
        for (int i = 1; i <= t->NbTriangles(); ++i) {
            int a, b, c;
            t->Triangle(i).Get(a, b, c);
            if (rev) std::swap(b, c);
            tri.insert(tri.end(), {base + a - 1, base + b - 1, base + c - 1}); // Knoten sind 1-basiert
        }
    }
    if (pts.empty()) return;
    std::vector<gp_Pnt> moved(pts.size());
    std::vector<QColor> cols(pts.size());
    for (size_t i = 0; i < pts.size(); ++i) {
        const gp_Pnt p = pts[i];
        moved[i] = scale > 0 ? p.Translated(r.displacementAt(p) * scale) : p;
        cols[i] = stressColor(r.maxStress > 0 ? r.stressAt(p) / r.maxStress : 0);
    }
    Handle(ColoredMesh) ais = new ColoredMesh(std::move(moved), std::move(tri), std::move(cols));
    ctx->Display(ais, 0, -1, false);
    ctx->Deactivate(ais);
    m_resultAis.push_back(ais);

    // Umriss des unverformten Teils
    if (scale > 0) {
        Handle(AIS_Shape) ghost = new AIS_Shape(m_body);
        ghost->SetColor(Quantity_Color(0.45, 0.48, 0.55, Quantity_TOC_sRGB));
        ghost->SetWidth(1.0);
        ctx->Display(ghost, AIS_WireFrame, -1, false);
        ctx->Deactivate(ghost);
        m_resultAis.push_back(ghost);
    }
    // Ort der groessten Spannung
    {
        const gp_Pnt p = r.maxStressAt.Translated(scale > 0 ? r.displacementAt(r.maxStressAt) * scale : gp_Vec());
        Handle(AIS_TextLabel) lbl = new AIS_TextLabel();
        lbl->SetText(TCollection_ExtendedString(QString("max %1 MPa").arg(r.maxStress, 0, 'f', 1).toUtf8().constData(), true));
        lbl->SetPosition(p);
        lbl->SetColor(Quantity_NOC_BLACK);
        lbl->SetHeight(14);
        lbl->SetZLayer(Graphic3d_ZLayerId_Topmost); // immer sichtbar, auch im Inneren
        ctx->Display(lbl, false);
        ctx->Deactivate(lbl);
        m_resultAis.push_back(lbl);
    }
    m_deform->setText(scale > 1 ? QString::fromUtf8("Verformung überhöht zeigen (×%1)").arg(scale, 0, 'g', 6)
                                : QString::fromUtf8("Verformung überhöht zeigen"));
    m_view->redraw();
}

void FemDialog::presetAndSolve(const std::vector<int>& fixedFaces, const std::vector<int>& loadFaces)
{
    m_fixed = std::set<int>(fixedFaces.begin(), fixedFaces.end());
    m_load = std::set<int>(loadFaces.begin(), loadFaces.end());
    refreshFaces();
    solve();
}
