#pragma once
#include "core/Entity.h"

namespace cad::engineering::panel {
// Measurement only: open edges are allowed. No area, closure or manufacturing
// contour is inferred from the selection's bounding rectangle.
struct SelectionSize {
    QRectF bounds; // millimetres, including analytic arc/bulge extrema
    int measured=0,ignored=0;
};
SelectionSize measureSelection(const QVector<Entity>& selection,double mmPerUnit);
struct SizeEstimateOptions {
    int rows=2,columns=2,rotation=0;
    double gapX=2,gapY=2; // space between expanded PCS envelopes, not bridge width
    double expandX=0,expandY=0; // per side of each oriented PCS envelope
    double left=5,right=5,bottom=5,top=5; // total edge allowances, including rails
};
struct SizeEstimate {
    QSizeF pcs,expanded,array,set;
    int pieces=0;
};
SizeEstimate estimateSize(QSizeF pcs,const SizeEstimateOptions& options);
} // namespace cad::engineering::panel
