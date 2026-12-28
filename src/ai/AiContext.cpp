#include "AiContext.h"
#include <QMap>

namespace cad::ai {
QString summarize(const Document& doc,int maxEntities){
    QMap<QString,int> byKind;
    for(const auto& e:doc.entities)++byKind[e.typeName()];
    QStringList kinds;for(auto it=byKind.cbegin();it!=byKind.cend();++it)kinds<<QString("%1×%2").arg(it.key()).arg(it.value());
    auto b=doc.bounds();
    QString s=QString("图纸「%1」 单位=%2 对象数=%3 包围盒=%4×%5 mm。类型:%6。图层:")
        .arg(doc.title).arg(doc.unitName()).arg(doc.entities.size())
        .arg(QString::number(b.width()*doc.mmPerUnit(),'f',2)).arg(QString::number(b.height()*doc.mmPerUnit(),'f',2))
        .arg(kinds.join(", "));
    QStringList layers;for(auto it=doc.layers.cbegin();it!=doc.layers.cend();++it)layers<<it.key();
    s+=layers.join(", ")+"。";
    int n=0;
    for(const auto& e:doc.entities){if(n++>=maxEntities)break;
        auto eb=e.bounds();
        s+=QString("\n#%1 %2 层=%3 范围(%4,%5)-(%6,%7)").arg(e.id).arg(e.typeName()).arg(e.layer)
            .arg(eb.left(),0,'f',2).arg(eb.top(),0,'f',2).arg(eb.right(),0,'f',2).arg(eb.bottom(),0,'f',2);
    }
    return s;
}
}