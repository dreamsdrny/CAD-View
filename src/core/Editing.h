#pragma once
#include "Entity.h"

namespace cad::edit {
Entity clone(const Entity& e);
Entity scale(const Entity& e,QPointF center,double factor);
Entity offset(const Entity& e,double distance);
QVector<Entity> explode(const Entity& e);
Entity join(const QVector<Entity>& lines,double tolerance=1e-5);
// Trim/extend a line against a line, circle or arc. endpoint selects which end
// of the target moves (0 = start, 1 = end).
Entity trimExtend(const Entity& target,const Entity& boundary,int endpoint,bool extend);
struct FilletResult {Entity first,second,arc;};
struct ChamferResult {Entity first,second,connector;};
// Two non-parallel line segments. The result trims both segments back to the
// tangent points and adds the connecting arc / chamfer line.
FilletResult fillet(const Entity& first,const Entity& second,double radius);
ChamferResult chamfer(const Entity& first,const Entity& second,double firstDistance,double secondDistance);
}
