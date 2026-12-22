#include "Styles.h"
#include "Document.h"
#include <QPen>
#include <algorithm>

namespace cad::style {
QString normalizedLineType(const QString& lineType) {
    QString name=lineType.trimmed().toUpper();
    if(name.isEmpty())return "BYLAYER";
    // DXF pattern suffixes: DASHED2, DASHEDX2, ... mean a scaled copy of the
    // base pattern, not a different shape. Strip them before matching.
    for(const auto& suffix:QStringList{"X2","_2","2"})if(name.endsWith(suffix)&&name.size()>suffix.size()+3)name.chop(suffix.size());
    return name;
}
QStringList lineTypeNames() {
    return {"BYLAYER","CONTINUOUS","DASHED","DOT","DASHDOT","CENTER","HIDDEN","PHANTOM","DIVIDE"};
}
Qt::PenStyle penStyle(const QString& lineType) {
    const auto name=normalizedLineType(lineType);
    if(name.startsWith("ACAD_ISO")) {
        if(name.contains("ISO02")||name.contains("ISO03"))return Qt::DashLine;
        if(name.contains("ISO04")||name.contains("ISO05")||name.contains("ISO06"))return Qt::DashDotLine;
        if(name.contains("ISO07")||name.contains("ISO08"))return Qt::DotLine;
        return Qt::SolidLine;
    }
    if(name=="DOT")return Qt::DotLine;
    if(name=="DASHDOT")return Qt::DashDotLine;
    if(name=="DIVIDE")return Qt::DashDotDotLine;
    if(name=="CENTER"||name=="DASHED"||name=="HIDDEN"||name=="PHANTOM"||name=="BORDER")return Qt::DashLine;
    return Qt::SolidLine;
}
double effectiveLineWeight(const Entity& entity,const Layer& layer) {
    double value=entity.lineWeight>=0?entity.lineWeight:layer.lineweight;
    if(!std::isfinite(value)||value<0)return 0.25;
    return std::clamp(value,0.05,5.0);
}
QPen pen(const Entity& entity,const Layer& layer,bool selected,bool monochrome,
         bool cosmetic,double pixelsPerMm,QColor selectionColor) {
    QColor color=selected?selectionColor:(entity.color.isValid()?entity.color:layer.color);
    if(monochrome)color=QColor("#000000");
    const double mm=effectiveLineWeight(entity,layer);
    double width=cosmetic?std::clamp(mm*4.,1.,3.):std::max(mm*std::max(pixelsPerMm,1e-6),0.25);
    QPen result(color,width,penStyle(entity.lineType.isEmpty()?layer.lineType:entity.lineType));
    result.setCosmetic(cosmetic);
    result.setCapStyle(Qt::RoundCap);
    result.setJoinStyle(Qt::RoundJoin);
    return result;
}
}
