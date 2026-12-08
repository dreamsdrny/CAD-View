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
// Dimension-driven auto planning: from a PCS bounding size, search rows/columns
// (and optional 90° orientation) so the resulting Array (SET envelope) packs
// best into each candidate Panel size. The single utilization metric is:
//   utilization = SET(Array) count * SET(Array) area / Panel area * 100
// PCS area is deliberately not part of it.
// Envelope estimate only — no outline, clearance, bridge or manufacturing
// validation (same boundary as estimateSize; never a cutting drawing).
struct AutoArrayOptions {
    double gapX=2,gapY=2;             // PCS spacing inside the Array
    double expandX=0,expandY=0;       // per-side PCS envelope expansion
    double left=5,right=5,bottom=5,top=5; // Array edge allowances
    bool allowRotate=true;            // also try the 90° PCS orientation
    int maxRows=20,maxColumns=20;     // search budget, rows*columns <= 400
    double panelGapX=2,panelGapY=2;   // spacing between Arrays in the Panel
    double panelLeft=10,panelRight=10,panelBottom=10,panelTop=10;
    // Vendor-gifted allowance per axis: nominal Panel includes it; packing and
    // utilization use nominal - gift. 0 = nominal already effective.
    double giftPerAxis=0;
};
struct PanelSize { QString name; double width=0,height=0; };
struct AutoArrayFit {
    PanelSize panel;
    QSizeF array;                     // Array (SET) envelope incl. allowances
    int rows=0,columns=0,rotation=0;  // PCS layout inside one Array
    int arrays=0,arrayRotation=0,totalPcs=0;
    // SET(Array) count * SET(Array) area / Panel area, percent. No PCS term.
    double arrayUtilization=0;
};
struct AutoArrayResult {
    QVector<AutoArrayFit> fits;       // one per panel, sorted by PCS utilization
    int considered=0;
};
AutoArrayResult autoArrayPanelFits(QSizeF pcs,const AutoArrayOptions& options,const QVector<PanelSize>& panels);
} // namespace cad::engineering::panel
