#include "PanelSizeEstimate.h"
#include "core/ContourOperations.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
void fail(QString message){throw std::runtime_error(message.toUtf8().constData());}
}
SelectionSize measureSelection(const QVector<Entity>& selection,double scale) {
    if(!std::isfinite(scale)||scale<=0)fail("请先确认图纸单位，不能从截图或未确认单位推算毫米尺寸。");
    if(selection.isEmpty())fail("请先在原图框选单 PCS 外形线；尺寸估算不会自动改用整张图。");
    if(selection.size()>10000)fail("选区超过 10000 个对象，请缩小到单 PCS 外形。");
    SelectionSize result;
    double minX=std::numeric_limits<double>::infinity(),minY=minX,maxX=-minX,maxY=-minX;
    qsizetype vertices=0;
    for(const auto& e:selection) {
        if(e.readOnly||!(e.kind==Kind::Line||e.kind==Kind::Arc||e.kind==Kind::Circle||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)){
            ++result.ignored;continue;
        }
        if((vertices+=e.points.size())>200000)fail("选区超过 200000 个顶点，请缩小测量范围。");
        if(e.points.isEmpty()||((e.kind==Kind::Line||e.kind==Kind::Polyline||e.kind==Kind::Rectangle)&&e.points.size()<2))fail("选区含缺少端点的几何对象。");
        for(auto p:e.points)if(!geo::finite(p))fail("选区含无效坐标，不能估算尺寸。");
        for(double b:e.bulges)if(!std::isfinite(b))fail("选区含无效圆弧 bulge。");
        if((e.kind==Kind::Circle||e.kind==Kind::Arc)&&(!std::isfinite(e.radius)||e.radius<=0))fail("选区含无效圆半径。");
        if(e.kind==Kind::Arc&&(!std::isfinite(e.start)||!std::isfinite(e.sweep)||std::abs(e.sweep)>360))fail("选区含无效圆弧角度。");
        const auto b=contour::bounds(e);
        // QRectF::united treats horizontal/vertical line bounds as empty. Use
        // extrema explicitly so an open contour of LINEs measures correctly.
        minX=std::min(minX,b.left());maxX=std::max(maxX,b.right());
        minY=std::min(minY,b.top());maxY=std::max(maxY,b.bottom());++result.measured;
    }
    if(!result.measured)fail("选区没有可测量的直线、圆弧、圆或多段线；文字、标注、填充和只读预览不计入尺寸。");
    result.bounds=QRectF(QPointF(minX*scale,minY*scale),QPointF(maxX*scale,maxY*scale));
    for(double v:{result.bounds.left(),result.bounds.top(),result.bounds.right(),result.bounds.bottom(),result.bounds.width(),result.bounds.height()})
        if(!std::isfinite(v))fail("选区尺寸换算溢出，请检查单位和坐标。");
    if(result.bounds.width()<=0||result.bounds.height()<=0)fail("选区的 X 或 Y 尺寸为零，请框选完整单 PCS 外形。");
    return result;
}
SizeEstimate estimateSize(QSizeF pcs,const SizeEstimateOptions& o) {
    if(o.rows<1||o.columns<1||o.rows>400||o.columns>400||qint64(o.rows)*o.columns>400)fail("尺寸估算需 1–400 PCS，请调整行列数。");
    if(o.rotation%90)fail("尺寸估算仅支持 0/90/180/270° 旋转。");
    for(double v:{pcs.width(),pcs.height(),o.gapX,o.gapY,o.expandX,o.expandY,o.left,o.right,o.bottom,o.top})
        if(!std::isfinite(v)||v<0||v>1e6)fail("尺寸、间距、单边外扩及四边预留需为 0–1000000 mm 内的有限数值。");
    if(pcs.width()<=0||pcs.height()<=0)fail("PCS 外包长宽必须大于零。");
    SizeEstimate r;r.pcs=pcs;r.pieces=o.rows*o.columns;
    if((o.rotation/90)%2)r.pcs.transpose();
    r.expanded={r.pcs.width()+2*o.expandX,r.pcs.height()+2*o.expandY};
    r.array={o.columns*r.expanded.width()+(o.columns-1)*o.gapX,o.rows*r.expanded.height()+(o.rows-1)*o.gapY};
    r.set={r.array.width()+o.left+o.right,r.array.height()+o.bottom+o.top};
    if(r.set.width()>1e6||r.set.height()>1e6)fail("估算 SET 超过 1000000 mm，请检查行列、单位与外扩参数。");
    return r;
}
} // namespace cad::engineering::panel
