#include "PreviewController.h"
#include <QCheckBox>
#include <QPushButton>
#include <QVector>
#include <QPair>

namespace cad::ui {
void PreviewController::applyDisplay(Document& doc,QWidget* scope){
    if(!scope)return;
    const QVector<QPair<QString,QStringList>> groups={
        {"panelMaskPcs",{"PANEL_PCS","PANEL_FUSED"}},
        {"panelMaskRail",{"PANEL_RAIL","PANEL_FRAME"}},
        {"panelMaskSlot",{"PANEL_SLOT"}},
        {"panelMaskBridge",{"PANEL_BRIDGE"}}};
    for(const auto& g:groups){
        auto* box=scope->findChild<QCheckBox*>(g.first);
        QString colorName=g.first;colorName.replace("Mask","Color");
        auto* btn=scope->findChild<QPushButton*>(colorName);
        bool show=!box||box->isChecked();
        QColor c=btn?btn->property("color").value<QColor>():QColor();
        for(const auto& layer:g.second)if(doc.layers.contains(layer)){
            auto& l=doc.layers[layer];l.visible=show;if(c.isValid())l.color=c;
        }
    }
}
}