#include "Panelization.h"
#include "core/ContourOperations.h"
#include "io/DxfAdapter.h"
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
Options panelGridFromReference(const Entity& source,const Document& reference,QString* message) {
    auto note=[&](const QString& s){if(message)*message=s;};
    contour::validate(source,0.001);
    const double scale=reference.mmPerUnit();
    if(!std::isfinite(scale)||scale<=0){note("参考图单位无效，请先确认参考 DXF 单位。");throw std::runtime_error("参考图单位无效");}
    struct Tpl{int angle;double w,h,area;};QVector<Tpl> tpls;
    for(int a:{0,90,180,270}){auto e=source;e.rotate({},a);auto b=contour::bounds(e);tpls.append({a,b.width(),b.height(),e.area()});}
    struct Cell{QRectF box;int angle;};QVector<Cell> cells;
    const double tol=0.1;
    // Primary: INSERT block hierarchy (robust for Genesis nested-block panels whose
    // per-PCS artwork defeats contour stitching). Falls back to contour grouping.
    auto tree=io::DxfAdapter::insertTree(reference);
    if(tree.valid){
        QHash<QString,QRectF> eff;QSet<QString> visiting;
        auto boxOfCorners=[](const QVector<QPointF>& corners){
            double minX=1e300,minY=1e300,maxX=-1e300,maxY=-1e300;
            for(auto p:corners){minX=std::min(minX,p.x());minY=std::min(minY,p.y());maxX=std::max(maxX,p.x());maxY=std::max(maxY,p.y());}
            return QRectF(QPointF(minX,minY),QPointF(maxX,maxY));
        };
        auto transformBox=[&](const QRectF& box,const io::DxfAdapter::InsertRef& ins,const QPointF& base){
            double r=ins.rotation*geo::pi/180,c=std::cos(r),s=std::sin(r);
            QVector<QPointF> corners{box.topLeft(),box.topRight(),box.bottomRight(),box.bottomLeft()},out;
            for(auto p:corners){
                p-=base;p={p.x()*ins.scale.x(),p.y()*ins.scale.y()};
                out.append(QPointF(ins.position.x()+c*p.x()-s*p.y(),ins.position.y()+s*p.x()+c*p.y()));
            }
            return boxOfCorners(out);
        };
        std::function<QRectF(const QString&)> effBox=[&](const QString& name)->QRectF{
            if(eff.contains(name))return eff[name];
            if(visiting.contains(name)||!tree.blocks.contains(name))return {};
            visiting.insert(name);
            const auto& b=tree.blocks[name];QRectF box=b.bounds;
            for(const auto& ins:b.inserts){auto sub=effBox(ins.block);if(!sub.isNull())box=box.isNull()?transformBox(sub,ins,b.base):box.united(transformBox(sub,ins,b.base));}
            visiting.remove(name);eff.insert(name,box);return box;
        };
        // candidate PCS blocks: effective bbox congruent to a rotated source template
        QSet<QString> candidates;
        for(auto it=tree.blocks.cbegin();it!=tree.blocks.cend();++it){
            if(it.value().geometryCount<8)continue;
            auto box=effBox(it.key());if(box.isNull())continue;
            double w=box.width()*scale,h=box.height()*scale;
            for(const auto& t:tpls)if(std::abs(w-t.w)<=tol&&std::abs(h-t.h)<=tol){candidates.insert(it.key());break;}
        }
        std::function<void(const QString&,double,double,double,double,double,double)> walk=
            [&](const QString& name,double a,double b,double c,double d,double tx,double ty){
            // world = M*local + t ; M=[a b;c d]
            if(!tree.blocks.contains(name))return;
            const auto& blk=tree.blocks[name];
            if(candidates.contains(name)){
                auto local=effBox(name);
                QVector<QPointF> corners{local.topLeft(),local.topRight(),local.bottomRight(),local.bottomLeft()},world;
                for(auto p:corners)world.append(QPointF(a*p.x()+b*p.y()+tx,c*p.x()+d*p.y()+ty));
                auto wb=boxOfCorners(world);
                wb=QRectF(wb.topLeft()*scale,wb.bottomRight()*scale);
                for(const auto& t:tpls)if(std::abs(wb.width()-t.w)<=tol&&std::abs(wb.height()-t.h)<=tol){cells.append({wb,t.angle});break;}
                return; // do not descend into PCS artwork
            }
            for(const auto& ins:blk.inserts){
                double r=ins.rotation*geo::pi/180,cs=std::cos(r),sn=std::sin(r);
                double sx=ins.scale.x(),sy=ins.scale.y();
                // child M = R*S*M ; child t = pos + R*S*(t - base)
                double na=cs*sx*a-sn*sy*c,nb=cs*sx*b-sn*sy*d,nc=sn*sx*a+cs*sy*c,nd=sn*sx*b+cs*sy*d;
                double dx=tx-blk.base.x(),dy=ty-blk.base.y();
                double ntx=ins.position.x()+cs*sx*dx-sn*sy*dy,nty=ins.position.y()+sn*sx*dx+cs*sy*dy;
                walk(ins.block,na,nb,nc,nd,ntx,nty);
            }
        };
        for(const auto& ins:tree.top){
            double r=ins.rotation*geo::pi/180,cs=std::cos(r),sn=std::sin(r),sx=ins.scale.x(),sy=ins.scale.y();
            const auto& blk=tree.blocks[ins.block];
            double dx=-blk.base.x(),dy=-blk.base.y();
            walk(ins.block,cs*sx,-sn*sy,sn*sx,cs*sy,ins.position.x()+cs*sx*dx-sn*sy*dy,ins.position.y()+sn*sx*dx+cs*sy*dy);
        }
    }
    if(cells.size()<2){
        // Fallback: contour grouping of expanded INSERT entities (simple references).
        QMap<QString,QVector<Entity>> groups;
        for(const auto& e:reference.entities) {
            auto copy=e;copy.readOnly=false;
            if(copy.kind==Kind::SplinePreview){copy.kind=Kind::Polyline;copy.closed=false;copy.bulges.clear();}
            if(!(copy.kind==Kind::Line||copy.kind==Kind::Arc||copy.kind==Kind::Circle||copy.kind==Kind::Polyline||copy.kind==Kind::Rectangle))continue;
            for(auto& p:copy.points)p*=scale;copy.radius*=scale;copy.constantWidth=0;copy.widths.clear();
            if(copy.sourceKey.contains('/'))groups[copy.sourceKey.section('/',0,0)].append(copy);
        }
        for(auto it=groups.cbegin();it!=groups.cend();++it) {
            if(it.value().size()>20000)continue;
            QVector<Entity> loops;
            try{loops=contour::detect(it.value(),0.001,0,nullptr);}catch(const std::exception&){continue;}
            for(const auto& loop:loops) {
                auto b=contour::bounds(loop);
                for(const auto& t:tpls) {
                    if(std::abs(b.width()-t.w)<=tol&&std::abs(b.height()-t.h)<=tol
                       &&std::abs(loop.area()-t.area)<=std::max(0.5,t.area*0.02)){cells.append({b,t.angle});break;}
                }
            }
        }
    }
    if(cells.size()<2){note("参考图中未找到与当前单板全等的重复单元；请确认单板与参考版本一致。");throw std::runtime_error("参考图中未找到与当前单板全等的重复单元");}
    QVector<double> xs,ys;for(const auto& c:cells){xs.append(c.box.center().x());ys.append(c.box.center().y());}
    auto pitchOf=[](QVector<double> v){std::sort(v.begin(),v.end());double best=1e100;
        for(qsizetype i=1;i<v.size();++i){double d=v[i]-v[i-1];if(d>0.05&&d<best)best=d;}return best;};
    auto clusters=[](QVector<double> v,double ctol){std::sort(v.begin(),v.end());QVector<double> out;
        for(double x:v){if(out.isEmpty()||x-out.last()>ctol)out.append(x);}return out;};
    const double px=pitchOf(xs),py=pitchOf(ys);
    const auto cx=clusters(xs,px>0&&px<1e99?px*0.3:tol);
    const auto cy=clusters(ys,py>0&&py<1e99?py*0.3:tol);
    const int cols=int(cx.size()),rows=int(cy.size());
    if(rows<1||cols<1||qint64(rows)*cols>400){note("参考网格行列超出支持范围（1–400 PCS）。");throw std::runtime_error("参考网格行列超出支持范围");}
    const int angle=cells.first().angle;
    double cellW=0,cellH=0;for(const auto& t:tpls)if(t.angle==angle){cellW=t.w;cellH=t.h;break;}
    const double pitchX=(cols>1&&px>0&&px<1e99)?px:cellW;
    const double pitchY=(rows>1&&py>0&&py<1e99)?py:cellH;
    QRectF uni=cells.first().box;for(const auto& c:cells)uni=uni.united(c.box);
    // Enclosing SET frame: smallest top-level closed loop containing every cell.
    QVector<Entity> top;
    for(const auto& e:reference.entities){
        auto copy=e;copy.readOnly=false;
        if(copy.kind==Kind::SplinePreview){copy.kind=Kind::Polyline;copy.closed=false;copy.bulges.clear();}
        if(!(copy.kind==Kind::Line||copy.kind==Kind::Arc||copy.kind==Kind::Circle||copy.kind==Kind::Polyline||copy.kind==Kind::Rectangle))continue;
        if(copy.sourceKey.contains('/'))continue;
        for(auto& p:copy.points)p*=scale;copy.radius*=scale;copy.constantWidth=0;copy.widths.clear();
        top.append(copy);
    }
    QRectF frame;double frameArea=1e100;bool hasFrame=false;
    QVector<Entity> topLoops;
    for(double stitch:{0.0,0.5,2.0,5.0}){
        try{topLoops=contour::detect(top,0.001,stitch,nullptr);}catch(const std::exception&){continue;}
        for(const auto& e:topLoops){
            auto b=contour::bounds(e);
            if(!b.adjusted(-tol,-tol,tol,tol).contains(uni))continue;
            double a=b.width()*b.height();
            if(a<frameArea){frameArea=a;frame=b;hasFrame=true;}
        }
        if(hasFrame)break;
    }
    double ml=0,mr=0,mb=0,mt=0;
    if(hasFrame){ml=std::max(0.,uni.left()-frame.left());mr=std::max(0.,frame.right()-uni.right());
        mb=std::max(0.,uni.top()-frame.top());mt=std::max(0.,frame.bottom()-uni.bottom());}
    else{
        // Row-level frames (Genesis rails each row, often concentric inner/outer).
        // Keep the outermost (largest) frame per row and derive the SET margins.
        struct RowFrame{QRectF box;QRectF cells;double area;};QVector<RowFrame> rfs;
        for(const auto& e:topLoops){
            auto b=contour::bounds(e);if(b.width()<cellW||b.height()<cellH)continue;
            QRectF in;bool any=false;
            for(const auto& c:cells)if(b.adjusted(-tol,-tol,tol,tol).contains(c.box.center())){in=any?in.united(c.box):c.box;any=true;}
            if(!any)continue;
            rfs.append({b,in,b.width()*b.height()});
        }
        std::sort(rfs.begin(),rfs.end(),[&](const RowFrame& a,const RowFrame& b){
            if(std::abs(a.cells.center().y()-b.cells.center().y())>cellH*0.5)return a.cells.center().y()<b.cells.center().y();
            return a.area>b.area;});
        QVector<RowFrame> kept;double lastY=1e300;
        for(const auto& rf:rfs){if(kept.isEmpty()||std::abs(rf.cells.center().y()-lastY)>cellH*0.5){kept.append(rf);lastY=rf.cells.center().y();}}
        if(!kept.isEmpty()){
            double lm=1e100,rm=1e100,tm=1e100,bm=1e100;
            for(const auto& rf:kept){
                lm=std::min(lm,rf.cells.left()-rf.box.left());rm=std::min(rm,rf.box.right()-rf.cells.right());
                tm=std::min(tm,rf.cells.top()-rf.box.top());bm=std::min(bm,rf.box.bottom()-rf.cells.bottom());
            }
            ml=std::max(0.,lm);mr=std::max(0.,rm);mb=std::max(0.,bm);mt=std::max(0.,tm);
        }
    }
    Options o;
    o.fixedPanel=true;o.independent=false;o.fitCount=false;o.explicitPitch=true;
    o.rows=rows;o.columns=cols;o.rotation=angle;
    o.pitchX=pitchX;o.pitchY=pitchY;
    o.gapX=std::max(0.,pitchX-cellW);o.gapY=std::max(0.,pitchY-cellH);
    o.left=ml;o.right=mr;o.bottom=mb;o.top=mt;
    // Concrete process rails + bridges: margins must cover rail width + clearance.
    o.rails=true;o.railWidth=5;o.railClearance=2;o.automaticBridges=true;o.tolerance=0.001;
    o.bridgeWidth=2; // default process bridge width (matches supplier 2.0 mm tabs)
    const double need=o.railWidth+o.railClearance;
    o.left=std::max(o.left,need);o.right=std::max(o.right,need);o.bottom=std::max(o.bottom,need);o.top=std::max(o.top,need);
    o.panelWidth=uni.width()+o.left+o.right;o.panelHeight=uni.height()+o.bottom+o.top;
    o.minimumGap=std::max(0.,std::min(o.gapX,o.gapY));
    auto checked=generate(source,o,true);
    note(QString("按参考拼版反推：%1 行 × %2 列 = %3 PCS，步距 %4 × %5 mm，Array(SET) %6 × %7 mm，最小净距 %8 mm。")
        .arg(rows).arg(cols).arg(checked.pcs.size()).arg(value(pitchX,3),value(pitchY,3))
        .arg(value(o.panelWidth,3),value(o.panelHeight,3)).arg(value(checked.minimumGap,3)));
    return o;
}
}
