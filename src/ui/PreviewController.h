#pragma once
#include "core/Document.h"
#include <QWidget>
#include <QColor>

namespace cad::ui {
// Refactor item 4: preview display (mask visibility + per-group colour) separated
// from geometry generation / output. drawing() stays a pure function; this controller
// only adjusts how the preview document's layers are shown, never the manufacturing
// output.
class PreviewController {
public:
    // Apply the 屏蔽/颜色 controls (found by objectName under scope) to the preview
    // document's layers. Groups: PCS / rail+frame / inner slots / bridges.
    static void applyDisplay(Document& doc,QWidget* scope);
};
}