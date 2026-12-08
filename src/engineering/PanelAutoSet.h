#pragma once
#include "Panelization.h"
#include <functional>

namespace cad::engineering::panel {
// Panel-driven auto SET (Array) sizing. Two layers:
//  1) envelope candidates: rows/columns grid from the PCS bounding box, ranked
//     by how many whole SETs fit the fixed Panel (same rule as the estimate page);
//  2) real-geometry refinement: autoPanelize inside each candidate SET (optional
//     mirror interlock), then shrink the SET to the verified array bounds and
//     re-count SETs per Panel. The best total PCS wins; the envelope result is
//     always kept as a verified fallback.
// Manufacturing semantics are unchanged: every published layout passed
// generate(true) inside autoPanelize; mirror results reverse manufacturing
// direction and require engineering confirmation.
struct AutoSetOptions {
    QSizeF panel;                       // nominal Panel (rigid / flex board), mm
    // Vendor-gifted allowance per axis (e.g. 0.42 in = 10.668 mm): the nominal
    // size includes it, but packing and utilization use the effective size
    // (nominal - gift). 0 = nominal is already effective.
    double giftPerAxis=0;
    double panelMargin=10,panelGap=2;   // Panel edge allowance / SET spacing
    double minimumGap=0.2,tolerance=0.001;
    // Connection-rib / channel width added between neighbouring PCS. The SET
    // envelope is computed from the ORIGINAL PCS size plus this width, and the
    // real-geometry search enforces at least this clearance, so PCS never sit
    // flush against each other. 0 = fall back to minimumGap only.
    double ribWidth=0;
    double left=5,right=5,bottom=5,top=5; // SET edge allowances
    bool allowMirror=true,allowRotate=true;
    int maxCandidates=3;                // envelope SET candidates refined
    int maxChecks=200000,maxMilliseconds=60000;
};
struct AutoSetResult {
    Options options;                    // applicable SET options (regular or independent)
    QSizeF setSize;
    int pcsPerSet=0,setsPerPanel=0,totalPcs=0;
    // The only utilization metric: SET count * SET area / Panel area, percent.
    // PCS area is deliberately not part of it.
    double setUtilization=0;
    bool mirrored=false,fromEnvelope=false;
    QString message;
    bool cancelled=false,truncated=false;
};
AutoSetResult autoSetFromPanel(const Entity& source,const AutoSetOptions& options,
                               const std::function<bool()>& cancelled={},
                               const std::function<void(int,int)>& progress={});
}