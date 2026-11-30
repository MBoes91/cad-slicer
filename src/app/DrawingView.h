#pragma once

#include "core/Drawing.h"

#include <QDialog>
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
        QString label;          // nur bei abweichendem Massstab
        bool dimWidth = false, dimHeight = false;
        bool dimPositions = false; // Lage der Kreismitten ab linker bzw. unterer Kante
    };
    double width = 297, height = 210;
    QString format = "A4";
    QString title, number, author, material, scaleText, date, mass;
    bool dims = true;
    std::vector<View> views;
};

// Ansichten berechnen und auf dem Blatt anordnen. scale <= 0: automatisch.
DrawingSheet layoutDrawing(const TopoDS_Shape& body, bool a3, double scale, bool hidden, bool iso, bool dims);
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
                  QWidget* parent = nullptr);
private:
    void rebuild();
    void savePdf();

    TopoDS_Shape m_body;
    double m_mass;
    DrawingSheet m_sheet;
    DrawingPreview* m_preview;
    QComboBox* m_format;
    QComboBox* m_scale;
    QCheckBox* m_hidden;
    QCheckBox* m_iso;
    QCheckBox* m_dims;
    QLineEdit* m_title;
    QLineEdit* m_number;
    QLineEdit* m_author;
    QLineEdit* m_material;
    QLabel* m_info;
};
