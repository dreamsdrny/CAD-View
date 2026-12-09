#pragma once

class QCheckBox;
class QFormLayout;
class QTabWidget;

namespace cad::ui {
// Presentation-only regrouping. The original controls/object names and signal
// connections remain intact; no geometry or search decisions belong here.
QTabWidget* organizePanelParameters(QFormLayout* form,QCheckBox* advanced);
}
