#pragma once
#include "PanelSizeEstimate.h"
#include "core/Document.h"

namespace cad::engineering::panel {
// Recognise an already panelised / arrayed drawing (for example a supplier's
// suggested SET) from geometry only. The repeated equal closed PCS loops give
// the PCS count and grid; long frame/rail lines and the PCS group give the
// outer Array footprint. Dimension labels already present in the drawing are
// used only to snap the displayed size when they agree with the measured size.
struct ExistingArrayInfo {
    bool found=false;
    QSizeF arraySize;      // millimetres, snapped to a nearby dimension label when close
    QSizeF measuredSize;   // millimetres, measured from geometry
    int pcsCount=0,rows=0,columns=0;
    QString message;
};
ExistingArrayInfo detectExistingArray(const Document& document,double mmPerUnit=1.0);

struct FixedArrayFit {
    PanelSize panel;
    QSizeF effective;
    qint64 arrays=0,rows=0,columns=0; // Array placement grid on the Panel
    int arrayRotation=0;              // Array orientation on the Panel, degrees
    qint64 totalPcs=0;
    // Single metric, same as the rest of the estimator:
    // Array count * Array area / Panel effective area, percent.
    double arrayUtilization=0;
};
// Fit one fixed Array (with its already-known PCS/Array count) into every
// candidate Panel. Unlike autoArrayPanelFits the Array size/count does not vary
// between Panel rows, so different Panels are compared for the same Array.
QVector<FixedArrayFit> fixedArrayPanelFits(QSizeF array,int pcsPerArray,
                                           const QVector<PanelSize>& panels,
                                           const AutoArrayOptions& options);
} // namespace cad::engineering::panel
