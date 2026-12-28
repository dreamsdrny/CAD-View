#pragma once
#include "core/Document.h"
#include <QString>

namespace cad::ai {
// Bounded, privacy-conscious drawing summary for LLM context. Never sends raw DXF;
// only aggregate geometry metadata unless the user opts in.
QString summarize(const Document& doc,int maxEntities=40);
}