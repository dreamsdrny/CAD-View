#include "Panelization.h"
#include "core/ContourOperations.h"
#include "core/Measure.h"
#include <QElapsedTimer>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}
struct Shape {Entity entity;QPainterPath path;QRectF box;};
Shape shifted(const Shape& s,QPointF delta){auto r=s;r.entity.translate(delta);r.box.translate(delta);QTransform t;t.translate(delta.x(),delta.y());r.path=t.map(s.path);return r;}
struct Pair {QPointF delta;QRectF box;int angle=0;};
}
OptimizeResult offsetPairs(const Entity& source,const Options& base,const NestSettings& settings,const std::function<bool()>& cancelled){
    if(!base.fixedPanel||!std::isfinite(base.panelWidth)||!std::isfinite(base.panelHeight)||base.panelWidth<=0||base.panelHeight<=0||base.panelWidth>1e6||base.panelHeight>1e6)fail("二维错位对拼需要有效固定 SET 尺寸。");
    if(!base.bridges.isEmpty())fail("二维错位对拼前请先清空手动连接筋。");
    if(base.rotation%90||!std::isfinite(base.tolerance)||base.tolerance<1e-6||base.tolerance>0.1)fail("旋转角度或几何公差无效。");
    if(settings.maxPieces<1||settings.maxPieces>400||settings.maxChecks<1||settings.maxChecks>200000||settings.maxMilliseconds<1||settings.maxMilliseconds>120000)fail("二维错位对拼搜索预算无效。");
    for(double n:{base.left,base.right,base.bottom,base.top,base.minimumGap})if(!std::isfinite(n)||n<0||n>1e6)fail("四边预留和净距无效。");
    if(base.rails){if(!std::isfinite(base.railWidth)||!std::isfinite(base.railClearance)||base.railWidth<=2*base.tolerance||base.railClearance<0)fail("工艺边宽度或净距无效。");if(!railMarginsFit(base,base.tolerance))fail("带工艺边那一边的预留必须覆盖工艺边宽度 + PCS 到工艺边净距。");}
    contour::validate(source,base.tolerance);
    QRectF work(base.left,base.bottom,base.panelWidth-base.left-base.right,base.panelHeight-base.bottom-base.top);
    if(work.width()<=0||work.height()<=0)fail("四边预留占满 SET 工作区。");
    OptimizeResult out;QElapsedTimer timer;timer.start();
    auto stop=[&]{if(cancelled&&cancelled()){out.cancelled=true;return true;}if(out.considered>=settings.maxChecks||timer.elapsed()>=settings.maxMilliseconds){out.truncated=true;return true;}return false;};
    const double gap=base.minimumGap+gapSlack(base.tolerance);
    auto shape=[&](int angle){auto e=source;e.id=0;e.sourceKey.clear();e.sourceAttributes.clear();e.widths.clear();e.constantWidth=0;
        if(base.mirrorX)e.mirror({0,0},{0,1});
        if(base.mirrorY)e.mirror({0,0},{1,0});
        e.rotate({},angle);e.translate(-contour::bounds(e).topLeft());return Shape{e,contour::region(e,base.tolerance),contour::bounds(e)};};
    auto clear=[&](const Shape& a,const Shape& b){
        if(stop())return false;
        ++out.considered;
        if(geo::boxGap(a.box,b.box)>=gap)return true;
        if(a.path.intersects(b.path)){++out.rejected;return false;}
        if(qint64(a.entity.points.size())*b.entity.points.size()>1000000){out.truncated=true;++out.rejected;return false;}
        auto distance=measure::gap(a.entity,b.entity);if(!distance||distance->edgeDistance<gap){++out.rejected;return false;}return true;
    };
    auto capacity=[&](const Pair& p){return std::min(settings.maxPieces/2,int(std::clamp(std::floor((work.width()+gap)/(p.box.width()+gap))*std::floor((work.height()+gap)/(p.box.height()+gap)),0.,200.)));};
    auto better=[&](const Pair& a,const Pair& b){int x=capacity(a),y=capacity(b);if(x!=y)return x>y;return a.box.width()*a.box.height()<b.box.width()*b.box.height();};
    QVector<int> angles{int(geo::normalizeAngle(base.rotation))};if(settings.quarterTurn)angles.append((angles.first()+90)%360);
    QVector<Pair> pairs;double bestArea=std::numeric_limits<double>::infinity();
    auto publish=[&](const Pair& p){
        if(cancelled&&cancelled()){out.cancelled=true;return;}
        int cols=int(std::clamp(std::floor((work.width()+gap)/(p.box.width()+gap)),0.,200.)),rows=int(std::clamp(std::floor((work.height()+gap)/(p.box.height()+gap)),0.,200.));
        if(cols<1||rows<1||settings.maxPieces<2)return;
        int cells=std::min(settings.maxPieces/2,cols*rows);if(cells*2<out.pieces)return;
        // Edge and centre phases avoid dropping the entire solution for a fixed
        // tooling hole. Any conflicting full layout is rejected.
        for(double phase:base.aux.isEmpty()?QVector<double>{0.5}:QVector<double>{0.5,0.,1.}){
            if(cancelled&&cancelled()){out.cancelled=true;return;}
            if(timer.elapsed()>=settings.maxMilliseconds){out.truncated=true;return;}
            Options o=base;o.independent=true;o.fitCount=false;o.placements.clear();o.bridges.clear();
            int usedRows=(cells+cols-1)/cols,usedCols=std::min(cells,cols);
            double width=usedCols*p.box.width()+(usedCols-1)*gap,height=usedRows*p.box.height()+(usedRows-1)*gap;
            if(cells*2==out.pieces&&width*height>=bestArea-1e-8)continue;
            QPointF origin=work.topLeft()+QPointF((work.width()-width)*phase,(work.height()-height)*phase);
            for(int cell=0;cell<cells;++cell){QPointF offset=origin+QPointF((cell%cols)*(p.box.width()+gap),(cell/cols)*(p.box.height()+gap))-p.box.topLeft();
                o.placements.append({offset,p.angle,cell+1});o.placements.append({offset+p.delta,(p.angle+180)%360,cell+1});}
            try{auto r=generate(source,o,true);if(cancelled&&cancelled()){out.cancelled=true;return;}out.options=o;out.pieces=r.pcs.size();out.pairs=cells;bestArea=width*height;out.occupiedArea=width*height;}
            catch(const std::exception&){++out.rejected;}
        }
    };
    // Reserve part of the budget for refining contacts and publishing layouts.
    // Each orientation gets its own slice; early 0-degree trials cannot starve 90.
    const int seedBudget=std::max(1,settings.maxChecks*2/3);
    for(int ai=0;ai<angles.size()&&!stop();++ai){
        int angle=angles[ai];auto a=shape(angle),b=shape(angle+180);double w=a.box.width(),h=a.box.height();
        if(w>work.width()||h>work.height())continue;
        QVector<Pair> local;
        auto admit=[&](QPointF delta){
            auto box=a.box.united(b.box.translated(delta));if(box.width()>work.width()+1e-8||box.height()>work.height()+1e-8)return;
            Pair candidate{delta,box,angle};
            if(local.size()>=24&&!better(candidate,local.last()))return;
            if(!clear(a,shifted(b,delta)))return;
            for(const auto& p:local)if(geo::length(p.delta,delta)<0.02)return;
            local.append(candidate);std::stable_sort(local.begin(),local.end(),better);if(local.size()>24)local.removeLast();
        };
        // Safe separated seeds also support convex PCS and very large gaps.
        for(auto delta:QVector<QPointF>{{w+gap,0},{0,h+gap},{-w-gap,0},{0,-h-gap}})admit(delta);
        const int limit=(ai+1)*seedBudget/angles.size();
        const qint64 deadline=(ai+1)*qint64(settings.maxMilliseconds)*2/(3*angles.size());
        auto seedStop=[&]{if(stop())return true;if(out.considered>=limit||timer.elapsed()>=deadline){out.truncated=true;return true;}return false;};
        // A genuinely two-dimensional raster reaches deep S/Z concavities even
        // when the feasible interval on either axis is disconnected.
        for(int iy=-16;iy<=16&&!seedStop();++iy)for(int ix=-16;ix<=16&&!seedStop();++ix)admit({ix*(w+gap)/16,iy*(h+gap)/16});
        // Vertex/edge-normal contacts retain narrow feasible channels missed by
        // the raster. Original bulges remain untouched in every output PCS.
        int strideA=std::max(1,int((a.entity.points.size()+31)/32)),strideB=std::max(1,int((b.entity.points.size()+31)/32));
        for(int i=0;i<a.entity.points.size()&&!seedStop();i+=strideA)for(int j=0;j<b.entity.points.size()&&!seedStop();j+=strideB){
            auto delta=a.entity.points[i]-b.entity.points[j];
            for(auto n:QVector<QPointF>{{1,0},{-1,0},{0,1},{0,-1}}){if(seedStop())break;admit(delta+n*gap);}
            auto edge=a.entity.points[(i+1)%a.entity.points.size()]-a.entity.points[i];double length=std::hypot(edge.x(),edge.y());
            if(length>base.tolerance){QPointF normal(-edge.y()/length,edge.x()/length);admit(delta+normal*gap);admit(delta-normal*gap);}
        }
        // Keep a verified candidate before spending the remaining budget on
        // refinement, so a timeout never discards an already found solution.
        for(const auto& p:local){if(stop())break;publish(p);}
        pairs+=local;
    }
    std::stable_sort(pairs.begin(),pairs.end(),better);
    // Refine several distinct basins, not just the first feasible contact. This
    // is local refinement, never a claim that concave feasibility is monotone.
    const int refineCount=std::min(12,int(pairs.size()));
    for(int i=0;i<refineCount&&!stop();++i){
        auto p=pairs[i];auto a=shape(p.angle),b=shape(p.angle+180);double step=std::max(a.box.width(),a.box.height())/16;
        const int limit=out.considered+std::max(1,(settings.maxChecks-out.considered)/(refineCount-i));
        for(int level=0;level<13&&!stop()&&out.considered<limit;++level){
            bool improved=true;int moves=0;
            while(improved&&++moves<=8&&!stop()&&out.considered<limit){improved=false;
                for(auto direction:QVector<QPointF>{{1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1}}){
                    if(stop()||out.considered>=limit)break;
                    QPointF delta=p.delta+direction*step;Pair trial{delta,a.box.united(b.box.translated(delta)),p.angle};
                    if(trial.box.width()>work.width()+1e-8||trial.box.height()>work.height()+1e-8||!better(trial,p))continue;
                    if(clear(a,shifted(b,delta))){p=trial;improved=true;}
                }
            }
            step/=2;
        }
        if(out.considered>=limit)out.truncated=true;
        pairs[i]=p;
        publish(p);
    }
    std::stable_sort(pairs.begin(),pairs.end(),better);
    // Validate complete layouts, including internal slots, rails and auxiliary
    // features, through exactly the same generator as manual placement.
    for(const auto& p:pairs){
        if(stop())break;
        publish(p);
    }
    if(out.cancelled){out.pieces=0;out.options.placements.clear();out.message="二维错位对拼已取消，未应用。";}
    else if(out.pieces)out.message=QString("二维错位对拼：%1 PCS（%2 组）；180° 旋转 + X/Y 双向错位，真实轮廓净距已校验。%3有限搜索，工艺及连接筋需复核。").arg(out.pieces).arg(out.pairs).arg(out.truncated?"已达预算，未穷举。":"");
    else out.message="未找到满足 SET、预留、净距和辅助图形的二维错位配对；有限搜索不代表无解。";
    return out;
}
}
