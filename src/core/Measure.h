#pragma once
#include "Entity.h"
#include <optional>

namespace cad::measure {
// Object-to-object distance measurement used by annotation measuring.
//   centerDistance : line centerline-to-centerline distance, or the distance
//                    between arc centers; negative when not applicable.
//   edgeDistance   : edge-to-edge distance (arc outlines, or width-aware
//                    edges for traces). For arcs/circles this is exact; for
//                    width-carrying traces it is a conservative lower bound
//                    (centerline distance minus half widths, any direction).
//   a, b           : marker points; ellipse distances use a 0.005 drawing-unit
//                    outline tolerance with sagitta compensation and may be
//                    unavailable above budget.
struct Gap {
    double centerDistance=-1;
    double edgeDistance=0;
    QPointF a{}, b{};
    bool edgeFromCenter=false;   // edge derived from centerlines minus half widths
};
bool measurable(const Entity& entity);
std::optional<Gap> gap(const Entity& first, const Entity& second);
// Point-to-object distance: a is the query point, b the closest point on the
// object. Width-carrying traces use the same conservative half-width lower
// bound as gap(); curve fallbacks carry sagitta compensation.
std::optional<Gap> pointGap(QPointF point, const Entity& entity);
}
