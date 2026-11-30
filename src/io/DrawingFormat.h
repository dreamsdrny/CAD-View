#pragma once
#include <QString>

namespace cad::io {
enum class DrawingFormat { AsciiDxf, BinaryDxf, Dwg, Step };
struct FormatInfo {
    DrawingFormat format;
    QString extension; // Lowercase suffix, without dot.
    QString description;
};
// Detect using both the extension and a bounded file prefix. Mismatches are
// rejected; identifying a header does not imply a complete or valid drawing.
FormatInfo detectDrawingFormat(const QString& path);
}
