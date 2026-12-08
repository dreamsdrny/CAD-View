#pragma once
#include "Entity.h"
#include <QPainterPath>
#include <QStringList>

namespace cad::contour {
// Geometric bounds, excluding stroke width, text, and display padding.
QRectF bounds(const Entity& entity);
// Report of what a contour repair had to change. A stitched gap is a straight
// segment the drawing did not contain, so the caller must surface every entry
// and require confirmation before the outline may drive manufacturing.
struct Repair {
    QVector<QPair<QPointF,QPointF>> stitches; // bridged open ends, drawing units
    int degenerate=0;                         // edges shorter than the join tolerance
    int branches=0;                           // vertices where detail lines met the contour
    QRectF extent;                            // bbox of all measurable input geometry
    int rejected=0;                           // candidates dropped by validation/budget in detect()
    QStringList rejectionReasons;             // first distinct failure messages, for diagnosis
};
// Join ONLY explicitly selected line/arc/polyline edges. Ambiguous junctions fail.
// stitchLength>0 additionally bridges open ends up to that length (drawing units).
QVector<Entity> assemble(const QVector<Entity>& edges, double joinTolerance=0.001,
                         double stitchLength=0, Repair* repair=nullptr);
// Discover closed faces in a drawing/selection; ignore annotations, holes-only
// circles, dangling edges and duplicate projections. Returns candidates, not
// an approval of an ambiguous manufacturing revision.
QVector<Entity> detect(const QVector<Entity>& entities,double joinTolerance=0.001,
                       double stitchLength=0, Repair* repair=nullptr);
void validate(const Entity& loop, double tolerance=0.001);
QPainterPath region(const Entity& loop, double tolerance=0.001);
// Explicit preview geometry only. Offset is tessellated and may fail for
// collapsed, split, self-intersecting or overly complex profiles.
QVector<Entity> previewOuterOffset(const Entity& loop,double distance,double tolerance=0.001);
// Non-manufacturing display guides: pairs of normal markers from sufficiently
// long straight edges to an approximate outer offset. No slots or PCB layers
// are consulted; marker position and count require engineering review.
QVector<Entity> previewOffsetMarkers(const Entity& loop,const Entity& offset,double distance,double tolerance=0.001);
// Polygon boolean output is an approximation; input templates retain their arcs.
QVector<Entity> boundaries(const QPainterPath& region, double tolerance=0.001);
// Dilate a filled region by distance (round join), used to keep visual offset
// reference lines clear of neighbouring PCS material plus required clearance.
QPainterPath dilateRegion(const QPainterPath& region,double distance);
// Clip visual offset reference contours so they never enter the exclusion
// (neighbouring PCS material dilated by the required clearance) nor any PCS
// material itself. Point-level clipping: Qt path booleans on self-intersecting
// concave stroke rings can dip into the part's own material, and boolean
// rounding can leave boundary points outside the united exclusion. Intruding
// points are dropped and runs split into open reference polylines (visual only).
QVector<Entity> clipOffsetByExclusion(const QVector<Entity>& offsets,const QPainterPath& exclusion,const QVector<QPainterPath>& materials,double tolerance=0.001);
}
