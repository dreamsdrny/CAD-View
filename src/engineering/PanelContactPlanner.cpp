#include "Panelization.h"
#include "core/ContourOperations.h"
#include "core/Measure.h"
#include <QElapsedTimer>
#include <QTransform>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cad::engineering::panel {
OptimizeResult contactLattice(const Entity& source,const Options& base,const NestSettings& settings,const std::function<bool()>& cancelled) {
    if(!base.fixedPanel||base.rotation%90||!std::isfinite(base.tolerance)||base.tolerance<1e-6||base.tolerance>0.1||settings.maxChecks<1||settings.maxChecks>200000||settings.maxMilliseconds<1||settings.maxMilliseconds>120000||settings.maxPieces<1||settings.maxPieces>400)
        throw std::runtime_error("自动接触排版需要固定 SET 和有效搜索预算。");
    if(!base.bridges.isEmpty())throw std::runtime_error("重新自动排版前请清空手动连接筋。");
    for(double n:{base.panelWidth,base.panelHeight,base.left,base.right,base.bottom,base.top,base.minimumGap})
        if(!std::isfinite(n)||n<0||n>1e6)throw std::runtime_error("SET 尺寸、预留与净距必须是有效非负数。");
    // Fail fast on impossible rails instead of burning the whole search budget
    // on candidates generate(true) must reject (same pre-check as alternatingRows).
    if(base.rails){if(!std::isfinite(base.railWidth)||!std::isfinite(base.railClearance)||base.railWidth<=2*base.tolerance||base.railClearance<0)throw std::runtime_error("工艺边宽度或净距无效。");if(!railMarginsFit(base,base.tolerance))throw std::runtime_error("带工艺边那一边的预留必须覆盖工艺边宽度 + PCS 到工艺边净距；请调整参数或关闭工艺框架。");}
    contour::validate(source,base.tolerance);
    const double W=base.panelWidth-base.left-base.right,H=base.panelHeight-base.bottom-base.top;
    if(!std::isfinite(W)||!std::isfinite(H)||W<=0||H<=0||!std::isfinite(base.minimumGap)||base.minimumGap<0)
        throw std::runtime_error("SET 工作区或最小净距无效。");
    const double gap=base.minimumGap+gapSlack(base.tolerance);
    OptimizeResult out;QElapsedTimer timer;timer.start();double bestArea=1e100;
    auto stop=[&]{if(cancelled&&cancelled()){out.cancelled=true;return true;}
        if(out.considered>=settings.maxChecks||timer.elapsed()>=settings.maxMilliseconds){out.truncated=true;return true;}return false;};
    struct Shape {Entity e;QPainterPath path;QRectF box;};
    QVector<int> angles{int(geo::normalizeAngle(base.rotation)),int(geo::normalizeAngle(base.rotation+180))};
    if(settings.quarterTurn)angles+={int(geo::normalizeAngle(base.rotation+90)),int(geo::normalizeAngle(base.rotation+270))};
    struct Proposal {int angle,rows,cols,mode;double w,h,dx,dy;};QVector<Proposal> proposals;
    const int areaLimit=int(std::clamp(std::floor(W*H/std::max(source.area(),1e-12)+1e-8),0.,double(settings.maxPieces)));
    for(int angle:angles) {
        if(stop())break;
        auto e=source;e.rotate({},angle);auto box=contour::bounds(e);double w=box.width(),h=box.height();
        if(w>W+base.tolerance||h>H+base.tolerance)continue;
        // Counts first: derive pitches from fixed boundaries, never user input.
        for(int rows=1;rows<=areaLimit;++rows)for(int cols=1;cols*rows<=areaLimit;++cols) {
            double dx=cols>1?(W-w)/(cols-1):w+base.minimumGap,dy=rows>1?(H-h)/(rows-1):h+base.minimumGap;
            if(dx<=base.tolerance||dy<=base.tolerance)continue;
            for(int mode=0;mode<4;++mode)proposals.append({angle,rows,cols,mode,w,h,dx,dy});
        }
    }
    std::stable_sort(proposals.begin(),proposals.end(),[](const Proposal& a,const Proposal& b){return a.rows*a.cols>b.rows*b.cols;});
    QVector<Shape> shapes;
    for(int angle:{0,90,180,270}) {auto e=source;if(base.mirrorX)e.mirror({0,0},{0,1});if(base.mirrorY)e.mirror({0,0},{1,0});
        e.rotate({},angle);e.translate(-contour::bounds(e).topLeft());shapes.append({e,contour::region(e,base.tolerance),contour::bounds(e)});}
    auto clear=[&](int ai,int bi,QPointF delta) {
        if(stop())return false;
        ++out.considered;const auto& a=shapes[ai];const auto& b=shapes[bi];
        if(geo::boxGap(a.box,b.box.translated(delta))>=gap)return true;
        QTransform t;t.translate(delta.x(),delta.y());if(a.path.intersects(t.map(b.path)))return false;
        if(qint64(a.e.points.size())*b.e.points.size()>1000000)return false;
        auto other=b.e;other.translate(delta);auto distance=measure::gap(a.e,other);
        return distance&&distance->edgeDistance>=gap;
    };
    // Fixed panel-level features are search obstacles, exactly like the other
    // planners; otherwise the budget burns on candidates generate() must reject.
    // With automatic avoidance they are relocated after the array instead.
    QVector<Shape> obstacles;
    if(base.aux.size()>200)throw std::runtime_error("单个 SET 辅助图形最多 200 个。");
    if(!base.auxAutoAvoid)for(const auto& f:base.aux){
        if(!geo::finite(f.position)||!std::isfinite(f.size)||f.size<=0||f.size>1e4)throw std::runtime_error("辅助图形坐标或尺寸无效。");
        Entity e;if(f.kind==AuxFeature::Kind::MarkSquare){double r=f.size/2;e.kind=Kind::Polyline;e.closed=true;e.points={f.position+QPointF(-r,-r),f.position+QPointF(r,-r),f.position+QPointF(r,r),f.position+QPointF(-r,r)};}
        else if(f.kind==AuxFeature::Kind::ToolingHole||f.kind==AuxFeature::Kind::Fiducial){e.kind=Kind::Circle;e.points={f.position};e.radius=f.size;}
        else throw std::runtime_error("辅助图形类型无效。");
        obstacles.append({e,contour::region(e,base.tolerance),contour::bounds(e)});
    }
    auto obstacleClear=[&](const Shape& ob,const Shape& cell,QPointF delta){
        if(stop())return false;
        ++out.considered;
        QTransform t;t.translate(delta.x(),delta.y());if(ob.path.intersects(t.map(cell.path)))return false;
        if(qint64(ob.e.points.size())*cell.e.points.size()>1000000)return false;
        auto moved=cell.e;moved.translate(delta);auto distance=measure::gap(ob.e,moved);
        return distance&&distance->edgeDistance>=gap;
    };
    for(const auto& p:proposals) {
        if(stop())break;
        if(p.rows*p.cols<out.pieces)break;
        // Concave feasibility is not monotone; try separate basins and validate.
        for(double factor:{1.,0.95,0.875,0.75})for(double phase:{0.,0.5,-0.5}) {
            if(stop())break;
            double dx=p.dx*factor,dy=p.dy;
            double offset=p.rows>1&&p.cols>1?phase*std::min(dx,(W-p.w)*0.25):0;
            if(p.w+(p.cols-1)*dx+std::abs(offset)>W+base.tolerance)continue;
            double occupied=(p.w+(p.cols-1)*dx+std::abs(offset))*(p.h+(p.rows-1)*dy);
            if(p.rows*p.cols==out.pieces&&occupied>=bestArea-1e-8)continue;
            auto index=[&](int r,int c){bool flip=((p.mode&1)&&(r%2))!=((p.mode&2)&&(c%2));return (p.angle/90+(flip?2:0))%4;};
            auto position=[&](int r,int c){return QPointF(c*dx+(r%2?offset:0),r*dy);};
            bool ok=true;
            // All unique parity/displacement pairs, including distant collisions.
            for(int r0=0;r0<std::min(2,p.rows)&&ok;++r0)for(int c0=0;c0<std::min(2,p.cols)&&ok;++c0)
                for(int r=r0;r<p.rows&&ok;++r)for(int c=0;c<p.cols&&ok;++c) {
                    if(r==r0&&c<=c0)continue;
                    if(!clear(index(r0,c0),index(r,c),position(r,c)-position(r0,c0)))ok=false;
                }
            // Fixed aux features are obstacles in absolute SET coordinates; the
            // regular array is centred by generate(), so replicate that shift here.
            if(ok&&!obstacles.isEmpty()) {
                double arrayW=p.w+(p.cols-1)*dx+std::abs(offset),arrayH=p.h+(p.rows-1)*dy;
                QPointF origin(base.left+(W-arrayW)/2,base.bottom+(H-arrayH)/2);
                for(int r=0;r<p.rows&&ok;++r)for(int c=0;c<p.cols&&ok;++c)
                    for(const auto& ob:obstacles)if(!obstacleClear(ob,shapes[index(r,c)],origin+position(r,c))){ok=false;break;}
            }
            if(!ok){++out.rejected;continue;}
            Options o=base;o.independent=false;o.placements.clear();o.fitCount=false;o.explicitPitch=true;o.rows=p.rows;o.columns=p.cols;
            o.rotation=p.angle;o.pitchX=dx;o.pitchY=dy;o.gapX=o.gapY=base.minimumGap;o.rowOffset=offset;
            o.alternateRows=p.mode&1;o.alternateColumns=p.mode&2;o.bridges.clear();
            try {auto result=generate(source,o,true);out.options=o;out.pieces=result.pcs.size();bestArea=occupied;out.occupiedArea=occupied;}
            catch(const std::exception& e){++out.rejected;if(out.firstRejection.isEmpty())out.firstRejection=QString::fromUtf8(e.what());}
        }
    }
    if(out.cancelled){out.pieces=0;out.options=Options{};}
    out.message=QString("固定边界接触搜索：%1 PCS；自动计算步距、同向互扣、隔行 / 隔列 180° 及错位。%2")
        .arg(out.pieces).arg(out.truncated?"已达预算，保留已验证方案。":"有限搜索，非全局最优。");
    if(!out.pieces&&!out.firstRejection.isEmpty())out.message+="\n首个方案校验失败："+out.firstRejection;
    return out;
}
}
