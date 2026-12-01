#pragma once

#include "core/Assembly.h"
#include "core/StandardParts.h"

#include <QDialog>

#include <vector>

class QComboBox;
class QFormLayout;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;
class QTreeWidget;
class QTreeWidgetItem;

// Inhaltscenter: Normteile nach ISO/DIN (im Programm erzeugt, keine Dateien noetig)
// und eigene Teile aus einem frei waehlbaren Ordner.
class PartLibraryDialog : public QDialog {
public:
    explicit PartLibraryDialog(QWidget* parent = nullptr);
    // Zu platzierende Bauteile (Name ohne ":n", noch nicht geladen)
    std::vector<fw::Component> result() const;

private:
    void fillTree();
    void updateForm();
    bool currentSpec(fw::StdPartSpec& spec) const;
    QString currentFile() const;

    QTreeWidget* m_tree;
    QFormLayout* m_form;
    QComboBox* m_size;
    QComboBox* m_length;
    QDoubleSpinBox* m_magD;
    QDoubleSpinBox* m_magH;
    QSpinBox* m_count;
    QLabel* m_info;
    QLabel* m_folder;
};
