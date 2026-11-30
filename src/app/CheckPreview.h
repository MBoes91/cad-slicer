#pragma once

#include "core/PrintCheck.h"

#include <AIS_ColoredShape.hxx>
#include <Quantity_Color.hxx>

// Farbige Darstellung der Druckpruefung: jedes Dreieck in der Farbe seiner Klasse
namespace CheckPreview {
Quantity_Color colorOf(fw::CheckClass c);
Handle(AIS_ColoredShape) build(const fw::PrintCheckResult& result, const TopoDS_Shape& body);
}
