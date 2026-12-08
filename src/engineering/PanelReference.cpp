#include "Panelization.h"
#include "core/ContourOperations.h"
#include <QMap>
#include <QPainterPathStroker>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}
double pathArea(const QPainterPath& path){
    double area=0;for(const auto& polygon:path.toFillPolygons())area+=std::abs(geo::signedArea(polygon));return area;
}
bool closeContours(const Entity& first,const QPainterPath& a,const Entity& second,const QPainterPath& b,double deviation,double tolerance){
    if(deviation<=0)return false;
    auto line=[&](const Entity& e){geo::TessellationStatus status;auto points=e.outline(tolerance,&status,20001);if(status.budgetExceeded||points.size()<3)fail("参考轮廓比较超过精度预算。");QPainterPath path;path.moveTo(points.first());for(int i=1;i<points.size();++i)path.lineTo(points[i]);path.closeSubpath();return path;};
    QPainterPathStroker stroker;stroker.setWidth(2*deviation);stroker.setJoinStyle(Qt::RoundJoin);stroker.setCapStyle(Qt::RoundCap);
    auto expandedA=a.united(stroker.createStroke(line(first)));auto expandedB=b.united(stroker.createStroke(line(second)));
    double slack=std::max(1e-8,tolerance*tolerance*4);
    return pathArea(a.subtracted(expandedB))<=slack&&pathArea(b.subtracted(expandedA))<=slack;
}
}
Options referenceLayout(const Entity& source,const Options& current,const Document& reference,double maxShapeDeviation){
    contour::validate(source,current.tolerance);
    // Templates match the unmirrored outline while generate() would apply the
    // mirror flags: importing with mirroring on always failed with a misleading
    // "轮廓版本不符" message. Reject explicitly instead.
    if(current.mirrorX||current.mirrorY)fail("参考排布导入暂不支持镜像：模板按未镜像外形匹配。请先关闭左右 / 上下镜像后重试。");
    if(!std::isfinite(maxShapeDeviation)||maxShapeDeviation<0||maxShapeDeviation>0.05)fail("参考轮廓允许偏差需为 0–0.05 mm。");
    if(!current.bridges.isEmpty())fail("导入参考排布前请清空手动连接筋；导入后须重新复核。");
    double scale=reference.mmPerUnit();if(!std::isfinite(scale)||scale<=0)fail("参考图单位无效，请先确认参考 DXF 单位。");
    QMap<QString,QVector<Entity>> groups;QVector<Entity> top;
    for(auto e:reference.entities){
        if(e.readOnly)continue;
        for(auto& p:e.points)p*=scale;
        e.radius*=scale;e.constantWidth=0;e.widths.clear();
        if(e.sourceKey.contains('/')){auto root=e.sourceKey.section('/',0,0);if(!reference.importedKeys.contains(root))continue;groups[root].append(e);}else top.append(e);
    }
    if(groups.isEmpty()||groups.size()>400)fail("参考 DXF 需要 1–400 个可展开的 PCS 块；请勿选择普通单板图。\n无法识别的图形不会套用。");
    struct Template {Entity entity;QPainterPath region;QRectF box;int angle;};QVector<Template> templates;
    for(int a:{0,90,180,270}){auto e=source;e.rotate({},a);e.translate(-contour::bounds(e).topLeft());templates.append({e,contour::region(e,current.tolerance),contour::bounds(e),a});}
    struct Found {PcsPlacement p;QRectF box;};QVector<Found> found;int unmatchedGroups=0;
    for(auto it=groups.cbegin();it!=groups.cend();++it){
        if(it.value().size()>5000)fail("参考块图形过多，请简化 DXF 后重试。");
        QVector<Entity> loops;try{loops=contour::detect(it.value(),current.tolerance);}catch(const std::exception&){++unmatchedGroups;continue;}
        double best=std::numeric_limits<double>::infinity();Found match;
        for(auto loop:loops){
            double areaTolerance=std::max(0.01,source.length()*std::max(current.tolerance*4,maxShapeDeviation*2));
            if(std::abs(loop.area()-source.area())>areaTolerance)continue;
            auto box=contour::bounds(loop);loop.translate(-box.topLeft());auto path=contour::region(loop,current.tolerance);
            for(const auto& shape:templates){
                double sizeTolerance=std::max(current.tolerance*4,maxShapeDeviation*2);
                if(std::abs(box.width()-shape.box.width())>sizeTolerance||std::abs(box.height()-shape.box.height())>sizeTolerance)continue;
                double difference=pathArea(path.subtracted(shape.region))+pathArea(shape.region.subtracted(path));
                bool exact=difference<=std::max(0.01,source.length()*current.tolerance*4);
                if(!exact&&!closeContours(loop,path,shape.entity,shape.region,maxShapeDeviation,current.tolerance))continue;
                if(difference<best){best=difference;match={{box.topLeft(),shape.angle,0},box};}
            }
        }
        if(std::isfinite(best))found.append(match);else ++unmatchedGroups;
    }
    if(found.isEmpty())fail("参考图中没有找到与当前单 PCS 外形一致的块；请确认所选轮廓和图纸版本。不会按尺寸强行套用。");
    if(unmatchedGroups)fail(QString("参考图中有 %1 个展开块未匹配；为避免只导入部分拼版，已拒绝应用。请检查参考图及轮廓版本。").arg(unmatchedGroups));
    // A single enclosing frame is required. Ignore text/dimensions and small
    // rectangles; do not mistake an unrelated drawing border for the SET.
    Entity frame;QRectF frameBox;double frameArea=std::numeric_limits<double>::infinity();
    for(const auto& e:top){
        if(e.kind!=Kind::Polyline||!e.closed||(e.points.size()!=4&&e.points.size()!=8))continue;
        auto b=contour::bounds(e);bool contains=true;for(const auto& p:found)if(!b.adjusted(-current.tolerance,-current.tolerance,current.tolerance,current.tolerance).contains(p.box)){contains=false;break;}
        if(contains&&b.width()*b.height()<frameArea){frame=e;frameBox=b;frameArea=b.width()*b.height();}
    }
    if(frame.points.isEmpty())fail("参考 DXF 中未找到包住所有 PCS 的闭合四角 / 圆角 SET 外框。");
    if(std::abs(frame.area()-frameBox.width()*frameBox.height())>0.1*frameBox.width()*frameBox.height())fail("参考 SET 外框不是标准矩形或圆角矩形。");
    double radius=0;int arcs=0;
    for(qsizetype i=0;i<frame.points.size();++i)if(auto arc=geo::bulgeArc(frame.points[i],frame.points[(i+1)%frame.points.size()],frame.bulges.value(i))){
        if(std::abs(std::abs(arc->sweep)-90)>0.01)fail("参考 SET 外框不是标准圆角矩形。");
        double r=std::abs(arc->radius);if(arcs&&std::abs(r-radius)>current.tolerance*4)fail("参考 SET 四角半径不一致，无法用标准外框表示。");radius=r;++arcs;
    }
    if((frame.points.size()==8&&arcs!=4)||(frame.points.size()==4&&arcs))fail("参考 SET 外框不是标准矩形或圆角矩形。");
    Options o=current;o.fixedPanel=true;o.fitCount=false;o.independent=true;o.placements.clear();o.panelWidth=frameBox.width();o.panelHeight=frameBox.height();o.frameRadius=radius;o.rails=false;o.automaticBridges=false;o.auxAutoAvoid=false;o.aux.clear();
    QRectF all=found.first().box;
    for(auto f:found){f.p.offset-=frameBox.topLeft();o.placements.append(f.p);all=all.united(f.box);}
    // UI coordinates are editable to six decimal places; retain a tiny inward
    // rounding allowance so a valid imported edge does not become out of bounds.
    constexpr double roundingAllowance=0.000002;
    o.left=std::max(0.,all.left()-frameBox.left()-roundingAllowance);o.right=std::max(0.,frameBox.right()-all.right()-roundingAllowance);
    o.bottom=std::max(0.,all.top()-frameBox.top()-roundingAllowance);o.top=std::max(0.,frameBox.bottom()-all.bottom()-roundingAllowance);
    // Import only unambiguous panel-level circles and square polylines. Their
    // geometric meaning is not encoded in a DXF: classification is indicative.
    for(const auto& e:top){
        if(e.kind==Kind::Circle&&e.points.size()==1&&frameBox.contains(contour::bounds(e)))o.aux.append({e.radius>0.75?AuxFeature::Kind::ToolingHole:AuxFeature::Kind::Fiducial,e.points.first()-frameBox.topLeft(),e.radius});
        else if(e.kind==Kind::Polyline&&e.closed&&e.points.size()==4&&std::all_of(e.bulges.cbegin(),e.bulges.cend(),[](double b){return std::abs(b)<1e-12;})){
            auto b=contour::bounds(e);if(b.width()>0&&std::abs(b.width()-b.height())<current.tolerance*4&&frameBox.contains(b)&&std::abs(e.area()-b.width()*b.height())<current.tolerance*e.length()*4)o.aux.append({AuxFeature::Kind::MarkSquare,b.center()-frameBox.topLeft(),b.width()});
        }
    }
    // Do not silently accept changed minimum gap, misplaced auxiliary features,
    // or an incomplete transform. The same validation gates normal generation.
    generate(source,o,true);
    return o;
}
}
