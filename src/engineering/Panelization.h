#pragma once
#include "core/Document.h"
#include <QPainterPath>
#include <algorithm>
#include <functional>

namespace cad::engineering::panel {
// Shared search safety slack: keeps floating-point round-off out of the
// requested physical gap without widening the gap itself.
inline double gapSlack(double tolerance){return std::max(1e-6,tolerance*0.05);}
// Single "does it fit" boundary rule shared by fit-count, manual arrays and
// independent placements: a value fits when it stays within limit + tolerance.
inline bool fitsWithin(double value,double limit,double tolerance){return value<=limit+tolerance;}
struct Bridge { QPointF a,b; double width=1; bool operator==(const Bridge&) const = default; };
// Offset is the lower-left/model bounding-box origin of the rotated PCS,
// in SET millimetres. group=0 is an individual filler, positive groups are pairs.
struct PcsPlacement { QPointF offset; int rotation=0,group=0; bool operator==(const PcsPlacement&) const = default; };
// Panel-level auxiliary geometry (tooling holes, fiducials and mark squares).
// size is the radius for holes and the side length for squares; position is the
// centre in SET millimetres. Features are validated against every PCS outline.
struct AuxFeature {
    enum class Kind { ToolingHole, Fiducial, MarkSquare };
    Kind kind=Kind::ToolingHole;
    QPointF position; double size=1;
    bool operator==(const AuxFeature&) const = default;
};
struct Options {
    int rows=2,columns=2,rotation=0;
    bool alternateRows=false,alternateColumns=false,fixedPanel=false,fitCount=false,explicitPitch=false;
    double gapX=2,gapY=2,pitchX=70,pitchY=25,rowOffset=0,minimumGap=0.2;
    double panelWidth=200,panelHeight=150;
    double frameRadius=0;
    double left=5,right=5,bottom=5,top=5,railWidth=3,railClearance=2;
    bool rails=true,automaticBridges=true;
    // Many FPC SETs carry material rails on two opposite sides only, with the
    // PCS edges forming the other two sides. Sides without a rail must not be
    // required to hold railWidth + railClearance.
    bool railLeft=true,railRight=true,railTop=true,railBottom=true;
    // Mirroring the confirmed outline. Off by default: a mirrored PCS reverses
    // the manufacturing direction, so it is only used when the target panel was
    // built that way and the user has approved it.
    bool mirrorX=false,mirrorY=false;
    double bridgeWidth=1,tolerance=0.001;
    // Supplier tabs are often hourglass-shaped: the two long sides curve
    // inward so the milled outline leaves a flexible waist instead of a full
    // rectangular bar. Off by default keeps the existing rectangular bridges.
    bool bridgeWaist=false;
    int precision=3;
    QVector<Bridge> bridges; // Must keep minimumGap from internal slots and aux.
    QVector<AuxFeature> aux;
    // Move a conflicting tooling hole / fiducial / mark to the nearest position
    // that still keeps the required clearance. Off means such a layout fails.
    bool auxAutoAvoid=false;
    // Additional closed contours belonging to the same PCS (internal slots /
    // windows). Each must be strictly inside the PCS and disjoint from other
    // slots. They repeat with every placement and become holes in the fused
    // boundary; they never drive PCS-to-PCS spacing on their own.
    QVector<Entity> innerContours;
    // Remaining geometry of the confirmed PCS (circuit, pads, components,
    // stiffener hatching). Unlike innerContours this is never validated as
    // material: it repeats with every placement on PANEL_ARTWORK as a
    // non-manufacturing reference so an arrayed supplier drawing stays readable.
    QVector<Entity> sourceArtwork;
    bool independent=false;
    QVector<PcsPlacement> placements;
    bool operator==(const Options&) const = default;
};
struct Result {
    Entity source;
    QPointF sourceOrigin; // Original model origin removed from source, in mm.
    // Internal contours in the same normalised frame as `source`, including the
    // mirror transform. Snapshots reuse these instead of re-deriving a transform
    // that is no longer a pure translation.
    QVector<Entity> inner;
    QVector<Entity> pcs,rails,bridges,fused;
    QVector<Bridge> bridgeDefinitions; // parallel to bridges; exact editable centre lines, including waisted tabs
    QVector<Entity> artwork; // every placed copy of options.sourceArtwork
    Entity frame; // rounded / square SET outline, used when rails are off
    QVector<Entity> aux; // validated panel-level tooling holes, fiducials and marks
    // Features relocated by the automatic avoidance search; index is 1-based.
    struct AuxMove { int index=0; QPointF from,to; };
    QVector<AuxMove> auxMoved;
    QVector<QVector<Entity>> inners; // parallel to pcs
    QVector<QPainterPath> regions;
    QRectF pcsBounds,arrayBounds,panelBounds;
    int rows=0,columns=0;
    double minimumGap=0,utilization=0,auxMinimumGap=0;
    QStringList warnings;
};
Result generate(const Entity& source,const Options& options,bool manufacturing=true);
// True when every side that actually carries a rail has enough edge allowance
// for railWidth + railClearance. `slack` is the tolerance used for rounding.
bool railMarginsFit(const Options& options,double slack);
// Finite candidate search within an explicitly fixed SET; each published
// candidate passes the same implemented geometry checks as Generate; these do
// not establish fabrication/assembly approval.
struct OptimizeResult {
    Options options;
    int pieces=0,considered=0,rejected=0;
    bool truncated=false,cancelled=false;
    QString message;
    int pairs=0,fillers=0;
    // Occupied array area of the published layout. Sub-strategies already
    // validate with generate(true); callers rank verified results with this
    // instead of re-running the manufacturing validator.
    double occupiedArea=0;
    QString firstRejection; // first candidate failure reason, for diagnostics
};
OptimizeResult optimize(const Entity& source,const Options& fixedOptions,
                        const std::function<bool()>& cancelled={},int maxCandidates=1500,int maxMilliseconds=20000);
struct NestSettings {
    bool quarterTurn=true,fillSingles=true;
    // For the explicit alternating-row mode, prefer larger longitudinal
    // staggering when the same number of verified pieces fit in the SET.
    bool preferLongitudinalStagger=false;
    // Require a verified pair seed before filling; prevents a simple grid from
    // being published as a pair-combination strategy.
    bool pairSeedOnly=false;
    // Additionally interlock neighbouring pairs using their real outlines.
    bool denseLattice=true;
    // Interlocking concave outlines need far more contact-point trials than
    // rectangular grids; the wall-clock cap remains the real guard.
    int maxPieces=400,maxChecks=200000,maxMilliseconds=20000;
};
OptimizeResult nest(const Entity& source,const Options& fixedOptions,const NestSettings& settings={},
                    const std::function<bool()>& cancelled={});
// Two-axis contact search for an opposite-rotation pair, followed by repetition
// of the verified pair cells. Unlike alternatingRows, the pair may shift in Y.
OptimizeResult offsetPairs(const Entity& source,const Options& fixedOptions,const NestSettings& settings={},
                           const std::function<bool()>& cancelled={});
// Repeating rows of alternating 180-degree PCS, with every second row reversed.
// The two horizontal pitches are derived from the actual outlines, not boxes.
OptimizeResult alternatingRows(const Entity& source,const Options& fixedOptions,
                                const NestSettings& settings={},const std::function<bool()>& cancelled={});
// Bounded, reference-free portfolio: independently validates a regular
// fallback, alternating rows, and irregular nesting before ranking candidates.
OptimizeResult autoPanelize(const Entity& source,const Options& fixedOptions,
                            const NestSettings& settings={},const std::function<bool()>& cancelled={});
// Count-first, fixed-boundary lattice search. Derives pitches from the work
// envelope and real outline contacts; never consumes manual pitches/gapX/gapY.
OptimizeResult contactLattice(const Entity& source,const Options& fixedOptions,
                              const NestSettings& settings={},const std::function<bool()>& cancelled={});
// A reference-free, two-piece 180-degree pair. Its surrounding frame is
// derived for display/output only; it does not supply manufacturing rails.
OptimizeResult autoPairPanel(const Entity& source,const Options& options,
                             const NestSettings& settings={},const std::function<bool()>& cancelled={});
// Import positions and simple panel-level features from an exploded DXF block
// reference. Each PCS must match the selected source under a right-angle rotation.
// Optional bounded shape deviation is an explicit user choice, not a guarantee
// that the reference and source represent the same manufacturing revision.
Options referenceLayout(const Entity& source,const Options& current,const Document& reference,double maxShapeDeviation=0);
// Reverse-engineer a regular rows x cols grid from a supplier panel whose INSERT
// blocks may each contain SEVERAL PCS (a row / sub-array). Matches every cell
// congruent to the source under right-angle rotation, clusters centres into
// rows/columns, derives pitches and edge margins from the enclosing SET frame,
// and returns a validated regular-array Options reproducing the reference size.
Options panelGridFromReference(const Entity& source,const Document& reference,QString* message=nullptr);
// Per-group dimension line offset overrides (mm). 0 = automatic placement.
// Used by the interactive preview to let the user drag the PCS / ARRAY / SET
// dimension lines without changing the measured geometry.
struct DimensionOffsets { double pcs=0,array=0,set=0; };
// Fresh, millimetre document: source DXF annotations/unsupported records are never copied.
// Optional outer offset is a visual reference only, never a manufacturing path.
Document drawing(const Result& result,const Options& options,bool fused=false,bool dimensions=true,bool reference=false,double visualOffset=0,bool artwork=false,const DimensionOffsets& dimOffsets={});
}
