#pragma once
#include "Entity.h"
#include <QVector>

namespace cad::edit {
// Professional 2D editing extensions (refactor: kept separate from basic Editing so
// the kernel stays small and each operation is independently testable).
enum class BoolOp { Union, Difference, Intersection };
// Region boolean of two closed outlines; result is closed polyline(s). Arcs are
// tessellated on input (approximation), matching contour::boundaries semantics.
QVector<Entity> booleanOp(const Entity& a,const Entity& b,BoolOp op,double tolerance=0.001);
// Split a line / open polyline at the nearest point to `at`, returning two pieces.
QVector<Entity> breakAt(const Entity& e,QPointF at,double tolerance=1e-6);
// Extend/shorten a line by delta at the chosen endpoint (0=start,1=end).
Entity lengthen(const Entity& e,double delta,int endpoint);
// Move a single vertex of a polyline/line (grip stretch).
Entity stretchVertex(const Entity& e,int index,QPointF delta);
// Align: map source segment (s1->s2) onto destination (d1->d2) with translate+rotate+uniform scale.
QVector<Entity> align(const QVector<Entity>& in,QPointF s1,QPointF s2,QPointF d1,QPointF d2);
// STRETCH: move only the vertices inside `window` by delta; other vertices stay.
QVector<Entity> stretchWindow(const QVector<Entity>& in,const QRectF& window,QPointF delta);
// MATCHPROP: copy visual properties (layer/color/linetype/lineweight) from source to targets.
QVector<Entity> matchProperties(const Entity& source,const QVector<Entity>& targets);
}