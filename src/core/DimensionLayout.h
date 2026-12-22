#pragma once
#include "Entity.h"

namespace cad::dimension {
// Measured value in drawing units. Angular dimensions return degrees.
double measurement(const Entity& entity);
QString label(const Entity& entity,int units);
QVector<Entity> graphics(const Entity& entity,int units);
}
