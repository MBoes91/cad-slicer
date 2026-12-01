#pragma once

#include "core/Drawing.h"

#include <QDialog>
#include <QPointF>
#include <QString>
#include <QWidget>

#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPainter;

// Technische Zeichnung: Normblatt mit Ansichten in Erstwinkelprojektion (DIN/ISO),
// Bemassung, Schriftfeld; Vorschau und PDF-Ausgabe.
struct DrawingSheet {
    struct View {
        fw::ProjectedView v;
        double scale = 1;
        double ox = 0, oy = 0;  // Blattposition (mm) der linken unteren Ecke der Ansicht
        QString label;          // nur bei abweichendem Massstab bzw. Schnittname "A–A"
        bool dimWidth = false, dimHeight = false;
        bool dimPositions = false; // Lage der Kreismitten ab linker bzw. unterer Kante
        bool chain = false;        // Kettenmasse aller Absaetze (vollstaendige Bemassung)
        bool cutLine = false;      // Schnittverlauf (senkrecht) bei x = cutX (Ansichtskoordinaten)
        double cutX = 0;
    };
    struct BomRow { int pos = 0, count = 0; QString name, source; };
    struct Balloon { int pos = 0; QPointF anchor, at; };
    double width = 297, height = 210;
    QString format = "A4";
    QString title, number, author, material, scaleText, date, mass;
    bool dims = true;
    std::vector<View> views;
    std::vector<BomRow> bom;          // Stueckliste ueber dem Schriftfeld
    std::vector<Balloon> balloons;    // Positionsnummern (Blattkoordinaten)
};

// Ein Bauteil einer Baugruppe fuer Stueckliste und Positionsnummer
struct DrawingItem {
    int count = 1;
    QString name, source;
    TopoDS_Shape shape;   // erste Instanz, an ihrem Platz in der Zeichnung
};

struct DrawingOptions {
    bool a3 = false;
    double scale = 0;      // <= 0: automatisch
    bool hidden = true;
    bool iso = true;
    int dims = 1;          // 0 keine, 1 Hauptmasse, 2 vollstaendig (mit Kettenmassen)
    bool section = false;  // Seitenansicht als Schnitt A-A
    bool balloons = false; // Positionsnummern und Stueckliste (nur mit items)
};

// Ansichten berechnen und auf dem Blatt anordnen.
DrawingSheet layoutDrawing(const TopoDS_Shape& body, const DrawingOptions& o, const std::vector<DrawingItem>& items = {});
void paintDrawing(QPainter& p, const DrawingSheet& s);
bool writeDrawingPdf(const DrawingSheet& s, const QString& path);

class DrawingPreview : public QWidget {
public:
    explicit DrawingPreview(QWidget* parent = nullptr) : QWidget(parent) {}
    void setSheet(const DrawingSheet& s) { m_sheet = s; update(); }
protected:
    void paintEvent(QPaintEvent*) override;
private:
    DrawingSheet m_sheet;
};

class DrawingDialog : public QDialog {
public:
    DrawingDialog(const TopoDS_Shape& body, const QString& partName, const QString& material, double massGrams,
                  QWidget* parent = nullptr, std::vector<DrawingItem> items = {});
private:
    void rebuild();
    void savePdf();

    TopoDS_Shape m_body;
    std::vector<DrawingItem> m_items;
    double m_mass;
    DrawingSheet m_sheet;
    DrawingPreview* m_preview;
    QComboBox* m_format;
    QComboBox* m_scale;
    QCheckBox* m_hidden;
    QCheckBox* m_iso;
    QComboBox* m_dims;
    QCheckBox* m_section;
    QCheckBox* m_balloons;
    QLineEdit* m_title;
    QLineEdit* m_number;
    QLineEdit* m_author;
    QLineEdit* m_material;
    QLabel* m_info;
};
