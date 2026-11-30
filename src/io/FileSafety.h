#pragma once
#include "core/Document.h"

namespace cad::io {
// Compares existing files by filesystem identity where supported, as well as
// canonical paths (including a canonical parent for a new destination).
bool sameFile(const QString& first,const QString& second);
void protectSources(const Document& document,const QString& destination);
}
