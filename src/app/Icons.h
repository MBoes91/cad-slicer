#pragma once

#include "core/Feature.h"

#include <QColor>
#include <QIcon>
#include <QString>

// Selbst gezeichnete Symbole (keine fremden Grafiken). Einheitlicher Stil:
// Koerper isometrisch mit drei schattierten Seiten, Skizzengeometrie blau mit
// weissen Endpunkten, Aktionen (Pfeile, betroffene Flaechen) bernsteinfarben.
// Gezeichnet wird auf einem 64er-Raster, ausgegeben in mehreren Groessen.
enum class Icon {
    Line, Arc, Dim, Finish, Cancel, Construction, Select, Pause, Sketch, Extrude, Revolve, Hole, Export, Home, Fit,
    Top, Front, Right, Slice, Save, Settings, Preview, Rect, Circle,
    Pan, Zoom, Orbit, PrevView, NewDoc, OpenDoc, Disk, Measure, Update, PrintEnv, Shaded, Edges, Wire, Persp, Section, SheetFace, Flange, FlatPattern, History, Explode, Drive, Cost, Monitor, SpaceMouse, Lithophane, Gear, Spring, Bolt, Queue, Stats, Render, Fem, EndOfPart, Close,
    Fillet, Chamfer, RectPattern, CircPattern, Mirror, Point, Shell, Polygon, Slot, SketchFillet,
    Rect3, RectCenter, Rect3Center, CircleTangent, Arc3, ArcTangent, PolygonOut, Split, SaveAll, Place, LayFlat,
    // Abhaengigkeiten
    Coincident, Horizontal, Vertical, Parallel, Perpendicular, Tangent, Equal, Fix, Midpoint, ShowConstraints,
    Params, Undo, Redo, Thread, WorkPlane, WorkAxis,
    Spline, Ellipse, Trim, Extend, Offset, SketchMirror, SketchRectPattern, SketchCircPattern, Text, Emboss, Sweep, Loft, Rib, Draft, Properties, ColorChange, PrintCheck, Calibrate, SdCard, PrintSend, Clearance, Variants, Drawing, Assembly, PlaceComp, Mate, Ground, Library, Bom
};

QIcon makeIcon(Icon kind);
QIcon modifierIcon(const QColor& c);
QIcon textIcon(const QString& text);
QIcon opIcon(fw::BooleanOp op);
QIcon directionIcon(int kind);  // 0 Standard, 1 umgekehrt, 2 symmetrisch
QIcon holeTypeIcon(int kind);   // 0 einfach, 1 Senkung zylindrisch, 2 Senkung kegelig
