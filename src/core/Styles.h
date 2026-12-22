#pragma once
#include "Entity.h"
#include <QStringList>
#include <QPen>

namespace cad {
struct Layer;
namespace style {
// DXF linetype names are case-insensitive and may carry an x2 suffix or a
// vendor prefix (ACAD_ISO...). These helpers map the supported names to a
// stable Qt dash style; unknown names fall back to a continuous line so an
// unsupported linetype never hides geometry.
QString normalizedLineType(const QString& lineType);
Qt::PenStyle penStyle(const QString& lineType);
// Common values offered by the UI. "BYLAYER" and "BYBLOCK" are sentinels, not
// real patterns.
QStringList lineTypeNames();
// Effective line weight in mm. A negative entity value means BYLAYER.
double effectiveLineWeight(const Entity& entity,const Layer& layer);
// Screen uses a cosmetic pen (constant pixel width); PDF passes
// pixelsPerMm and cosmetic=false to draw the real mm line weight.
QPen pen(const Entity& entity,const Layer& layer,bool selected,bool monochrome,
         bool cosmetic,double pixelsPerMm,QColor selectionColor=QColor("#f4c66c"));
}
}
