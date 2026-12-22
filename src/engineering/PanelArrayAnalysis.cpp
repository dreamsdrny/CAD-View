#include "PanelArrayAnalysis.h"
#include "PanelAutoSet.h"
#include "core/ContourOperations.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
void fail(QString message){throw std::runtime_error(message.toUtf8().constData());}
bool supportedGeometry(const Entity& e){
    return !e.readOnly&&(e.kind==Kind::Line||e.kind==Kind::Polyline||e.kind==Kind::Rectangle||
                         e.kind==Kind::Circle||e.kind==Kind::Arc||e.kind==Kind::Ellipse);
}
bool nearValue(double a,double b,double relative=0.004,double absolute=0.03){
    return std::abs(a-b)<=std::max(absolute,relative*std::max(std::abs(a),std::abs(b)));
}
int distinctClusters(QVector<double> values,double tolerance){
    if(values.isEmpty())return 0;
    std::sort(values.begin(),values.end());
    int count=1;double last=values.first();
    for(qsizetype i=1;i<values.size();++i){
        if(values[i]-last>tolerance){++count;last=values[i];}
    }
    return count;
}
}
ExistingArrayInfo detectExistingArray(const Document& document,double mmPerUnit){
    ExistingArrayInfo info;
    if(!std::isfinite(mmPerUnit)||mmPerUnit<=0){info.message="图纸单位无效，不能识别已有拼版 Array。";return info;}
    QVector<Entity> geometry;
    for(const auto& e:document.entities)if(supportedGeometry(e))geometry.append(e);
    if(geometry.size()<2){info.message="当前图缺少可测量的二维几何，不能识别阵列。";return info;}
    double tolUnits=std::clamp(0.002/mmPerUnit,1e-7,0.05);
    contour::Repair repair;
    QVector<Entity> candidates;
    try{candidates=contour::detect(geometry,tolUnits,0,&repair);}
    catch(const std::exception& e){info.message=QString("无法识别闭合轮廓：%1").arg(QString::fromUtf8(e.what()));return info;}
    struct PieceGroup {double w=0,h=0,area=0;QVector<QRectF> boxes;};
    QVector<PieceGroup> groups;
    for(const auto& c:candidates){
        const double area=std::abs(c.area())*mmPerUnit*mmPerUnit;
        if(!std::isfinite(area)||area<=0)continue;
        const auto b=contour::bounds(c);
        double w=b.width()*mmPerUnit,h=b.height()*mmPerUnit;
        if(!std::isfinite(w)||!std::isfinite(h)||w<=0||h<=0)continue;
        const double small=std::min(w,h),large=std::max(w,h);
        int match=-1;
        for(int i=0;i<groups.size();++i){
            if(nearValue(small,std::min(groups[i].w,groups[i].h))&&
               nearValue(large,std::max(groups[i].w,groups[i].h))&&
               nearValue(area,groups[i].area,0.005,0.05)){match=i;break;}
        }
        if(match<0){PieceGroup g;g.w=w;g.h=h;g.area=area;groups.append(g);match=groups.size()-1;}
        groups[match].boxes.append(QRectF(b.left()*mmPerUnit,b.top()*mmPerUnit,
                                          b.width()*mmPerUnit,b.height()*mmPerUnit));
    }
    int best=-1;double bestFootprint=0;
    for(int i=0;i<groups.size();++i){
        if(groups[i].boxes.size()<2)continue;
        const double footprint=std::max(groups[i].w,groups[i].h)*std::max(groups[i].w,groups[i].h);
        if(best<0||footprint>bestFootprint+1e-9){best=i;bestFootprint=footprint;}
    }
    if(best<0){info.message="未发现重复的 PCS 闭合轮廓；这更像单 PCS 图纸，不是已有拼版 Array。";return info;}
    const auto& group=groups[best];
    info.pcsCount=group.boxes.size();
    // Count rows/columns from PCS bbox centres. Staggered/alternating rows keep
    // one centre per row; a checkerboard with shifted centres falls back to “—”.
    QVector<double> xs,ys;
    for(const auto& b:group.boxes){xs.append(b.center().x());ys.append(b.center().y());}
    const double clusterTol=std::clamp(std::min(group.w,group.h)*0.1,0.1,2.0);
    const int nx=distinctClusters(xs,clusterTol),ny=distinctClusters(ys,clusterTol);
    if(nx>1&&ny>1&&qint64(nx)*ny==info.pcsCount){info.columns=nx;info.rows=ny;}
    // Measured outer Array footprint: the repeated PCS union plus frame / rail
    // geometry that spans a substantial share of the drawing. Short dimension
    // extension ticks and pad details are deliberately excluded.
    double rawMinX=std::numeric_limits<double>::infinity(),rawMinY=rawMinX,rawMaxX=-rawMinX,rawMaxY=-rawMinX;
    struct Box {QRectF b;double span=0;};
    QVector<Box> boxes;boxes.reserve(geometry.size());
    for(const auto& e:geometry){
        QRectF b;
        try{b=contour::bounds(e);}catch(const std::exception&){continue;}
        b=QRectF(b.left()*mmPerUnit,b.top()*mmPerUnit,b.width()*mmPerUnit,b.height()*mmPerUnit);
        if(!std::isfinite(b.left())||!std::isfinite(b.top())||!std::isfinite(b.width())||!std::isfinite(b.height()))continue;
        boxes.append({b,std::max(b.width(),b.height())});
        rawMinX=std::min(rawMinX,b.left());rawMaxX=std::max(rawMaxX,b.right());
        rawMinY=std::min(rawMinY,b.top());rawMaxY=std::max(rawMaxY,b.bottom());
    }
    const double rawExtent=std::max(rawMaxX-rawMinX,rawMaxY-rawMinY);
    if(!std::isfinite(rawExtent)||rawExtent<=0){info.message="无法测量已有拼版的外框尺寸。";return info;}
    double minX=std::numeric_limits<double>::infinity(),minY=minX,maxX=-minX,maxY=-minX;
    for(const auto& b:group.boxes){minX=std::min(minX,b.left());maxX=std::max(maxX,b.right());minY=std::min(minY,b.top());maxY=std::max(maxY,b.bottom());}
    for(const auto& box:boxes)if(box.span>=rawExtent*0.2){
        minX=std::min(minX,box.b.left());maxX=std::max(maxX,box.b.right());
        minY=std::min(minY,box.b.top());maxY=std::max(maxY,box.b.bottom());
    }
    info.measuredSize=QSizeF(maxX-minX,maxY-minY);
    info.arraySize=info.measuredSize;
    // Dimension labels already in the drawing are display references only; snap
    // to them only when they are very close to the measured geometry.
    QVector<double> labels;
    for(const auto& e:document.entities){
        if(e.kind!=Kind::Text&&e.kind!=Kind::Dimension)continue;
        if(e.layer.compare("DIM",Qt::CaseInsensitive)!=0&&e.dimensionType==0&&!e.readOnly)continue;
        bool ok=false;double v=e.text.trimmed().toDouble(&ok);
        if(ok&&std::isfinite(v)&&v>0)labels.append(v);
    }
    auto snap=[&](double measured){
        double bestValue=measured,bestDiff=std::max(0.05,0.003*measured);
        bool changed=false;
        for(double v:labels)if(std::abs(v-measured)<bestDiff){bestDiff=std::abs(v-measured);bestValue=v;changed=true;}
        return changed?bestValue:measured;
    };
    double snappedW=snap(info.measuredSize.width()),snappedH=snap(info.measuredSize.height());
    if(std::abs(snappedW-snappedH)<1e-6&&std::abs(info.measuredSize.width()-info.measuredSize.height())>1e-3){
        const double keep=snappedW;
        if(std::abs(info.measuredSize.width()-keep)<std::abs(info.measuredSize.height()-keep))
            snappedH=info.measuredSize.height();
        else snappedW=info.measuredSize.width();
    }
    info.arraySize=QSizeF(snappedW,snappedH);
    info.found=true;
    QString grid=info.rows>0&&info.columns>0?QString("%1 行 × %2 列").arg(info.rows).arg(info.columns):QString("行列未识别");
    info.message=QString("识别到已有拼版 Array：%1 × %2 mm，%3 PCS（%4）；几何实测 %5 × %6 mm。%7")
        .arg(value(info.arraySize.width(),2),value(info.arraySize.height(),2))
        .arg(info.pcsCount).arg(grid)
        .arg(value(info.measuredSize.width(),3),value(info.measuredSize.height(),3))
        .arg((std::abs(info.arraySize.width()-info.measuredSize.width())>1e-6||
              std::abs(info.arraySize.height()-info.measuredSize.height())>1e-6)?"（尺寸按图面标注与实测接近值校准）":"");
    return info;
}
QVector<FixedArrayFit> fixedArrayPanelFits(QSizeF array,int pcsPerArray,const QVector<PanelSize>& panels,
                                           const AutoArrayOptions& o){
    if(!std::isfinite(array.width())||!std::isfinite(array.height())||array.width()<=0||array.height()<=0||
       array.width()>1e6||array.height()>1e6)fail("Array 长宽必须为正数且不超过 1000000 mm。");
    if(pcsPerArray<1||pcsPerArray>1000000)fail("每 Array 的 PCS 数需为 1–1000000 的整数。");
    if(panels.isEmpty())fail("请至少提供一个 Panel 尺寸。");
    if(panels.size()>100)fail("Panel 尺寸候选最多 100 个。");
    for(double v:{o.panelGapX,o.panelGapY,o.panelLeft,o.panelRight,o.panelBottom,o.panelTop})
        if(!std::isfinite(v)||v<0||v>1e6)fail("Panel 间距与预留需为 0–1000000 mm 内的有限数值。");
    QVector<FixedArrayFit> fits;
    for(const auto& panel:panels){
        if(!std::isfinite(panel.width)||!std::isfinite(panel.height)||panel.width<=0||panel.height<=0||
           std::max(panel.width,panel.height)>1e6)fail("Panel 尺寸需为正数且不超过 1000000 mm。");
        if(!std::isfinite(o.giftPerAxis)||o.giftPerAxis<0||o.giftPerAxis>=std::min(panel.width,panel.height))
            fail("厂商赠送边需为非负数且小于 Panel 短边。");
        FixedArrayFit fit;fit.panel=panel;
        fit.effective=QSizeF(panel.width-o.giftPerAxis,panel.height-o.giftPerAxis);
        const QSizeF work(fit.effective.width()-o.panelLeft-o.panelRight,
                          fit.effective.height()-o.panelBottom-o.panelTop);
        const auto grid=fitSetGrid(work,array,o.panelGapX,o.panelGapY);
        fit.arrays=grid.count;fit.rows=grid.rows;fit.columns=grid.columns;fit.arrayRotation=grid.rotation;
        fit.totalPcs=grid.count*pcsPerArray;
        if(grid.count>0)fit.arrayUtilization=100.*grid.count*array.width()*array.height()/
            (fit.effective.width()*fit.effective.height());
        fits.append(fit);
    }
    std::stable_sort(fits.begin(),fits.end(),[](const FixedArrayFit& a,const FixedArrayFit& b){
        if(std::abs(a.arrayUtilization-b.arrayUtilization)>1e-9)return a.arrayUtilization>b.arrayUtilization;
        if(a.totalPcs!=b.totalPcs)return a.totalPcs>b.totalPcs;
        return a.panel.name<b.panel.name;
    });
    return fits;
}
} // namespace cad::engineering::panel
