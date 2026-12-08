#include "Panelization.h"
#include "core/ContourOperations.h"
#include "core/Measure.h"
#include <QElapsedTimer>
#include <QTransform>
#include <QSet>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>

namespace cad::engineering::panel {
namespace {
void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}
struct Shape {Entity entity;QPainterPath path;QRectF box;};
Shape shifted(const Shape& s,QPointF delta){auto r=s;r.entity.translate(delta);QTransform t;t.translate(delta.x(),delta.y());r.path=t.map(s.path);r.box.translate(delta);return r;}
struct Pair {QVector<PcsPlacement> placements;QSizeF size;double area=0;};
}
OptimizeResult nest(const Entity& input,const Options& base,const NestSettings& settings,const std::function<bool()>& cancelled) {
    if(!base.fixedPanel||!std::isfinite(base.panelWidth)||!std::isfinite(base.panelHeight)||base.panelWidth<=0||base.panelHeight<=0||base.panelWidth>1e6||base.panelHeight>1e6)fail("异形套排需要有效固定 SET 尺寸。");
    if(!base.bridges.isEmpty())fail("异形套排不能复用旧手动筋，请先清空，套排后重新确认。");
    if(base.rotation%90!=0)fail("异形套排仅支持直角旋转；镜像需使用“PCS 左右 / 上下镜像”开关。");
    if(!std::isfinite(base.tolerance)||base.tolerance<1e-6||base.tolerance>0.1)fail("异形套排公差需为 0.000001–0.1 mm。");
    if(settings.maxPieces<1||settings.maxPieces>400||settings.maxChecks<1||settings.maxChecks>200000||settings.maxMilliseconds<1||settings.maxMilliseconds>120000)fail("异形套排预算无效。");
    for(double v:{base.left,base.right,base.bottom,base.top,base.minimumGap})if(!std::isfinite(v)||v<0||v>1e6)fail("异形套排预留和净距无效。");
    contour::validate(input,base.tolerance);
    QRectF work(base.left,base.bottom,base.panelWidth-base.left-base.right,base.panelHeight-base.bottom-base.top);
    if(work.width()<=0||work.height()<=0)fail("SET 四边预留占满工作区。");
    OptimizeResult out;QElapsedTimer timer;timer.start();
    auto stopped=[&]{if(cancelled&&cancelled()){out.cancelled=true;return true;}if(out.considered>=settings.maxChecks||timer.elapsed()>=settings.maxMilliseconds){out.truncated=true;return true;}return false;};
    // A small safety slack keeps round-off out of the requested physical gap.
    double gap=base.minimumGap+gapSlack(base.tolerance);
    QVector<int> angles=settings.quarterTurn?QVector<int>{0,90,180,270}:QVector<int>{int(geo::normalizeAngle(base.rotation)),int(geo::normalizeAngle(base.rotation+180))};
    QVector<Shape> shapes;
    for(int angle:angles){Entity e=input;e.id=0;e.sourceKey.clear();e.sourceAttributes.clear();e.widths.clear();e.constantWidth=0;
        if(base.mirrorX)e.mirror({0,0},{0,1});
        if(base.mirrorY)e.mirror({0,0},{1,0});
        e.rotate({},angle);auto b=contour::bounds(e);e.translate(-b.topLeft());shapes.append({e,contour::region(e,base.tolerance),contour::bounds(e)});}
    QVector<Shape> obstacles;
    if(base.aux.size()>200)fail("单个 SET 辅助图形最多 200 个。");
    // With automatic avoidance the features are placed after nesting, so they
    // must not shrink the PCS layout; otherwise the denser verified array is lost.
    if(!base.auxAutoAvoid)for(const auto& f:base.aux){if(!geo::finite(f.position)||!std::isfinite(f.size)||f.size<=0||f.size>1e4)fail("辅助图形坐标 / 尺寸无效。");Entity e;
        if(f.kind==AuxFeature::Kind::MarkSquare){double half=f.size/2;e.kind=Kind::Polyline;e.closed=true;e.points={f.position+QPointF(-half,-half),f.position+QPointF(half,-half),f.position+QPointF(half,half),f.position+QPointF(-half,half)};}
        else{e.kind=Kind::Circle;e.points={f.position};e.radius=f.size;}
        obstacles.append({e,contour::region(e,base.tolerance),contour::bounds(e)});}
    auto shapeFor=[&](int angle)->const Shape& {return shapes[angles.indexOf(int(geo::normalizeAngle(angle)))];};
    auto compatible=[&](const Shape& a,const Shape& b){
        if(stopped())return false;
        ++out.considered;
        if(geo::boxGap(a.box,b.box)>=gap)return true;
        if(a.path.intersects(b.path)){++out.rejected;return false;}
        if(qint64(a.entity.points.size())*b.entity.points.size()>1000000){++out.rejected;out.truncated=true;return false;}
        auto distance=measure::gap(a.entity,b.entity);
        if(!distance||distance->edgeDistance<gap){++out.rejected;return false;}return true;
    };
    auto allowed=[&](const Shape& candidate,const QVector<Shape>& placed){
        if(candidate.box.left()<work.left()-1e-8||candidate.box.right()>work.right()+1e-8||candidate.box.top()<work.top()-1e-8||candidate.box.bottom()>work.bottom()+1e-8)return false;
        // Box pre-filter: distant shapes must not consume the geometry budget,
        // otherwise relaxation and greedy filling would exhaust it on trivial pairs.
        for(const auto& p:obstacles)if(geo::boxGap(candidate.box,p.box)<gap&&!compatible(candidate,p))return false;
        for(const auto& p:placed)if(geo::boxGap(candidate.box,p.box)<gap&&!compatible(candidate,p))return false;
        return !stopped();
    };
    auto insideWork=[&](QRectF b){return b.left()>=work.left()-1e-8&&b.right()<=work.right()+1e-8&&b.top()>=work.top()-1e-8&&b.bottom()<=work.bottom()+1e-8;};
    // Local relaxation: a mark square or tooling hole inside a concave pocket
    // usually needs one cell nudged, not the whole grid re-phased.
    QVector<QPointF> nudges{{0,0}};
    if(!obstacles.isEmpty())for(double r:{2.,4.,6.})for(double fx:{-1.,1.})for(double fy:{-1.,1.})nudges.append({r*fx,r*fy});
    double bestArea=std::numeric_limits<double>::infinity();
    auto publish=[&](const QVector<PcsPlacement>& list){
        if(list.isEmpty()||out.cancelled)return;
        if(settings.pairSeedOnly&&std::none_of(list.cbegin(),list.cend(),[](const PcsPlacement& p){return p.group>0;}))return;
        Options o=base;o.independent=true;o.placements=list;o.fitCount=false;o.bridges.clear();
        try{auto plan=generate(input,o,true);double area=plan.arrayBounds.width()*plan.arrayBounds.height();
            if(plan.pcs.size()<out.pieces||(plan.pcs.size()==out.pieces&&area>=bestArea-1e-8))return;
            if(cancelled&&cancelled()){out.cancelled=true;return;}
            out.options=o;out.pieces=list.size();bestArea=area;out.occupiedArea=area;QSet<int> groups;out.fillers=0;for(const auto& p:list){if(p.group)groups.insert(p.group);else ++out.fillers;}out.pairs=groups.size();
        }catch(const std::exception& e){++out.rejected;if(out.firstRejection.isEmpty())out.firstRejection=QString::fromUtf8(e.what());}
    };
    if(base.independent&&base.placements.size()<=settings.maxPieces){bool permitted=true;for(const auto& p:base.placements)permitted&=angles.contains(int(geo::normalizeAngle(p.rotation)));if(permitted)publish(base.placements);}
    else if(!base.independent){
        // Preserve a valid current grid as an independent fallback. Nesting must
        // not reduce a previously verified count just because its search ends.
        try{auto current=generate(input,base,false);QVector<PcsPlacement> list;
            for(int i=0;i<current.pcs.size();++i){int row=i/current.columns,col=i%current.columns;int angle=int(geo::normalizeAngle(base.rotation+(((base.alternateRows&&(row%2))!=(base.alternateColumns&&(col%2)))?180:0)));
                if(!angles.contains(angle)){list.clear();break;}list.append({contour::bounds(current.pcs[i]).topLeft(),angle,0});}
            if(list.size()<=settings.maxPieces)publish(list);
        }catch(const std::exception&){}
    }
    // Guaranteed simple alternatives before the bounded nesting search.
    for(int angle:angles){
        const auto& s=shapeFor(angle);double dx=s.box.width()+gap,dy=s.box.height()+gap;
        int cols=int(std::clamp(std::floor((work.width()+gap)/dx),0.,400.)),rows=int(std::clamp(std::floor((work.height()+gap)/dy),0.,400.));
        // Cheap guaranteed fallback: cells that collide with an auxiliary feature
        // are dropped here; relaxation belongs to the pair-grid strategies.
        QVector<PcsPlacement> list;for(int y=0;y<rows&&list.size()<settings.maxPieces;++y)for(int x=0;x<cols&&list.size()<settings.maxPieces;++x){QPointF offset=work.topLeft()+QPointF(x*dx,y*dy);if(!obstacles.isEmpty()&&!allowed(shifted(s,offset),{}))continue;list.append({offset,angle,0});}
        publish(list);if(stopped())break;
    }
    // Seed the general nesting search with a continuous two-axis pair search.
    // Coarse vertex contacts alone miss S/Z pairs whose X and Y both need tuning.
    if(settings.maxChecks>=20&&settings.maxMilliseconds>=20&&!stopped()){
        NestSettings local=settings;local.maxChecks=std::max(1,settings.maxChecks/4);local.maxMilliseconds=std::max(1,settings.maxMilliseconds/4);
        auto paired=offsetPairs(input,base,local,cancelled);out.considered+=paired.considered;out.rejected+=paired.rejected;out.truncated|=paired.truncated;
        if(paired.cancelled)out.cancelled=true;
        else if(paired.pieces)publish(paired.options.placements);
    }
    QVector<Pair> pairs;
    const int pairBudget=std::max(1,settings.maxChecks/3);
    const int pairStartChecks=out.considered;
    const qint64 pairDeadline=settings.maxMilliseconds/3;
    // Translate the opposite PCS relative to the first. Coarse translations
    // plus vertex contacts discover concave interlocks rather than box spacing.
    for(int angleIndex=0;angleIndex<angles.size();++angleIndex){
        if(stopped())break;
        int angle=angles[angleIndex];
        int remaining=angles.size()-angleIndex;
        int angleEnd=out.considered+std::max(1,(pairBudget-(out.considered-pairStartChecks))/remaining);
        qint64 angleDeadline=timer.elapsed()+std::max<qint64>(1,(pairDeadline-timer.elapsed())/remaining);
        const auto& a=shapeFor(angle);const auto& b=shapeFor(angle+180);double w=a.box.width(),h=a.box.height();
        QVector<QPointF> offsets;QSet<QString> seen;
        auto add=[&](QPointF p){if(!geo::finite(p))return;QString k=value(p.x(),5)+":"+value(p.y(),5);if(!seen.contains(k)){seen.insert(k);offsets.append(p);}};
        for(int y=-10;y<=10;++y)for(int x=-10;x<=10;++x)add({x*(w+gap)/10,y*(h+gap)/10});
        int strideA=std::max(1,int((a.entity.points.size()+23)/24)),strideB=std::max(1,int((b.entity.points.size()+23)/24));
        for(int i=0;i<a.entity.points.size();i+=strideA)for(int j=0;j<b.entity.points.size();j+=strideB){auto d=a.entity.points[i]-b.entity.points[j];for(auto n:QVector<QPointF>{{gap,0},{-gap,0},{0,gap},{0,-gap}})add(d+n);}
        QVector<Pair> local;
        for(auto delta:offsets){
            if(stopped())break;
            if(out.considered>=angleEnd||timer.elapsed()>=angleDeadline){out.truncated=true;break;}
            auto moved=shifted(b,delta);auto bounds=a.box.united(moved.box);
            if(bounds.width()>work.width()+1e-8||bounds.height()>work.height()+1e-8)continue;
            // A useful nesting pair must overlap its bounding boxes, not merely
            // be two ordinary neighbouring rectangles.
            if(geo::boxGap(a.box,moved.box)>1e-8)continue;
            if(bounds.width()*bounds.height()>=2*w*h)continue;
            if(!compatible(a,moved))continue;
            Pair p;p.size=bounds.size();p.area=bounds.width()*bounds.height();p.placements={{-bounds.topLeft(),angle,1},{delta-bounds.topLeft(),int(geo::normalizeAngle(angle+180)),1}};local.append(p);
        }
        std::stable_sort(local.begin(),local.end(),[](const Pair& x,const Pair& y){return x.area<y.area;});
        // Retain different aspect ratios, not only nearly identical best pairs.
        int admitted=0;
        for(const auto& p:local){bool similar=false;for(const auto& kept:pairs)if(kept.placements.first().rotation==angle&&std::abs(kept.size.width()-p.size.width())<0.05&&std::abs(kept.size.height()-p.size.height())<0.05)similar=true;if(!similar){pairs.append(p);++admitted;}if(admitted>=6)break;}
    }
    auto fillSingles=[&](QVector<PcsPlacement>& list,QVector<Shape>& placed,const QVector<QPointF>& extra){
        if(!settings.fillSingles)return;
        int startChecks=out.considered;const int localBudget=std::max(2000,settings.maxChecks/(obstacles.isEmpty()?8:24));
        // Adding pieces only removes space, so a rejected position never becomes
        // valid later; memoising it keeps the greedy loop inside its budget.
        QSet<QString> tried;
        auto attempt=[&](QPointF offset,const Shape& s,int angle){
            QString key=QString("%1:%2:%3").arg(angle).arg(value(offset.x(),5)).arg(value(offset.y(),5));
            if(tried.contains(key))return false;
            tried.insert(key);
            auto candidate=shifted(s,offset);
            if(!allowed(candidate,placed))return false;
            list.append({offset,angle,0});placed.append(candidate);return true;
        };
        while(list.size()<settings.maxPieces&&!stopped()&&out.considered-startChecks<localBudget){
            bool fitted=false;
            for(int angle:angles){
                const auto& s=shapeFor(angle);if(s.box.width()>work.width()||s.box.height()>work.height())continue;
                // Offsets rejected by the pair grid are retried as singles so one
                // tooling hole cannot cost both pieces of a pair.
                for(const auto& offset:extra){if(stopped()||out.considered-startChecks>=localBudget)break;if(attempt(offset,s,angle)){fitted=true;break;}}
                if(fitted||stopped()||out.considered-startChecks>=localBudget)break;
                QVector<double> xs{work.left(),work.right()-s.box.width()},ys{work.top(),work.bottom()-s.box.height()};
                // Edge contacts reach both the boundary and leftover strips.
                for(const auto& existing:placed){auto b=existing.box;xs+={b.right()+gap,b.left()-s.box.width()-gap,b.left(),b.right()-s.box.width()};ys+={b.bottom()+gap,b.top()-s.box.height()-gap,b.top(),b.bottom()-s.box.height()};}
                for(const auto& o:obstacles){auto b=o.box;xs+={b.right()+gap,b.left()-s.box.width()-gap};ys+={b.bottom()+gap,b.top()-s.box.height()-gap};}
                // A bounded raster also samples concave pockets where boxes overlap.
                for(int n=1;n<16;++n){xs.append(work.left()+(work.width()-s.box.width())*n/16);ys.append(work.top()+(work.height()-s.box.height())*n/16);}
                auto unique=[](QVector<double>& v){std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end(),[](double a,double b){return std::abs(a-b)<1e-6;}),v.end());};unique(xs);unique(ys);
                for(double y:ys){for(double x:xs){if(stopped()||out.considered-startChecks>=localBudget)break;if(attempt({x,y},s,angle)){fitted=true;break;}}if(fitted||stopped()||out.considered-startChecks>=localBudget)break;}
                if(fitted||stopped()||out.considered-startChecks>=localBudget)break;
            }
            if(!fitted)break;
        }
        if(out.considered-startChecks>=localBudget)out.truncated=true;
    };
    auto fill=[&](QVector<PcsPlacement>& list,QVector<Shape>& placed){fillSingles(list,placed,{});};
    std::stable_sort(pairs.begin(),pairs.end(),[&](const Pair& a,const Pair& b){auto capacity=[&](const Pair& p){return std::floor((work.width()+gap)/(p.size.width()+gap))*std::floor((work.height()+gap)/(p.size.height()+gap));};double x=capacity(a),y=capacity(b);return x!=y?x>y:a.area<b.area;});
    // Reference-style rows can contain an odd number of PCS: alternating
    // directions with alternating short/long pitches, then a reversed row.
    // Unlike a grid of pair rectangles, this does not lose the single PCS at
    // each edge. Positions are checked individually against the true contours,
    // fixed auxiliary features, and every previous row.
    {
        const int startChecks=out.considered, budget=std::max(1,settings.maxChecks/5);
        const qint64 deadline=timer.elapsed()+std::max<qint64>(1,settings.maxMilliseconds/5);
        auto rowStopped=[&]{if(stopped())return true;if(out.considered-startChecks>=budget||timer.elapsed()>=deadline){out.truncated=true;return true;}return false;};
        for(int angle:angles){
            if(rowStopped())break;
            const auto& first=shapeFor(angle);const auto& reverse=shapeFor(angle+180);
            double w=first.box.width(),h=first.box.height();
            if(w>work.width()||h>work.height())continue;
            for(int separationStep=4;separationStep<=20&&!rowStopped();++separationStep){
                double separation=w*separationStep/20.;
                if(!compatible(first,shifted(reverse,{separation,0})))continue;
                if(!compatible(reverse,shifted(first,{w+gap-separation,0})))continue;
                double pitch=w+gap;
                for(double rowGap:{gap,std::max(gap,0.1*h)})for(double phase:{0.,separation,-separation}){
                    if(rowStopped())break;
                    QVector<PcsPlacement> list;QVector<Shape> placed;int rows=int(std::clamp(std::floor(work.height()/(h+rowGap))+1.,0.,400.));
                    int cols=int(std::clamp(std::floor(work.width()/pitch)+2.,0.,400.));
                    for(int y=0;y<rows&&!rowStopped()&&list.size()<settings.maxPieces;++y){
                        bool flip=y%2;int firstAngle=flip?int(geo::normalizeAngle(angle+180)):angle;
                        for(int k=-1;k<=cols&&!rowStopped()&&list.size()<settings.maxPieces;++k)for(int part=0;part<2&&!rowStopped()&&list.size()<settings.maxPieces;++part){
                            int a=part?int(geo::normalizeAngle(firstAngle+180)):firstAngle;
                            QPointF offset=work.topLeft()+QPointF(k*pitch+part*separation+(flip?phase:0),y*(h+rowGap));
                            auto candidate=shifted(shapeFor(a),offset);if(!allowed(candidate,placed))continue;
                            list.append({offset,a,0});placed.append(candidate);
                        }
                    }
                    publish(list);
                }
                // Retain time for other separations and orientations; each row
                // pattern is already a complete odd-count candidate.
            }
        }
    }
    // A pair is not a rectangle: adjacent pairs can occupy each other's empty
    // pockets. Search a small periodic lattice before the conservative box grid.
    // Every actual PCS is checked against all previously placed shapes; the
    // final candidate still goes through the ordinary manufacturing validator.
    if(settings.denseLattice){
        const int startChecks=out.considered;
        const int latticeBudget=std::max(1,settings.maxChecks/4);
        const qint64 latticeDeadline=timer.elapsed()+std::max<qint64>(1,settings.maxMilliseconds/4);
        auto latticeStopped=[&]{if(stopped())return true;if(out.considered-startChecks>=latticeBudget||timer.elapsed()>=latticeDeadline){out.truncated=true;return true;}return false;};
        int pairCount=0;QHash<int,int> perAngle;
        for(const auto& pair:pairs){
            if(latticeStopped()||pairCount>=8)break;
            int angle=pair.placements.first().rotation;
            if(perAngle.value(angle)>=2)continue;
            ++perAngle[angle];++pairCount;
            auto cell=[&](bool flip,QPointF origin){
                QVector<PcsPlacement> result;
                for(const auto& p:pair.placements){
                    PcsPlacement q=p;
                    if(flip){const auto& s=shapeFor(p.rotation);q.offset=QPointF(pair.size.width()-p.offset.x()-s.box.width(),pair.size.height()-p.offset.y()-s.box.height());q.rotation=int(geo::normalizeAngle(p.rotation+180));}
                    q.offset+=origin;result.append(q);
                }
                return result;
            };
            auto cellsClear=[&](const QVector<PcsPlacement>& a,const QVector<PcsPlacement>& b){
                for(const auto& p:a)for(const auto& q:b){
                    if(latticeStopped())return false;
                    auto x=shifted(shapeFor(p.rotation),p.offset),y=shifted(shapeFor(q.rotation),q.offset);
                    if(geo::boxGap(x.box,y.box)<gap&&!compatible(x,y))return false;
                }
                return true;
            };
            const auto first=cell(false,{}),flipped=cell(true,{});
            if(!cellsClear(flipped.mid(0,1),flipped.mid(1,1)))continue;
            // Sample the contact distance instead of assuming that feasibility
            // is monotone: concave shapes can collide again after a translation.
            double dx=pair.size.width()+gap;
            for(int i=6;i<=24&&!latticeStopped();++i){double trial=(pair.size.width()+gap)*i/24.;
                if(cellsClear(first,cell(false,{trial,0}))){dx=trial;break;}}
            for(bool flip:{false,true})for(double phaseFactor:{0.,0.5,-0.5}){
                if(latticeStopped())break;
                double phase=dx*phaseFactor,dy=pair.size.height()+gap;
                for(int i=6;i<=24&&!latticeStopped();++i){double trial=(pair.size.height()+gap)*i/24.;
                    // Check the row above at the three closest column positions.
                    bool clear=true;for(int k=-1;k<=1&&clear;++k)clear=cellsClear(first,cell(flip,{phase+k*dx,trial}));
                    if(clear){dy=trial;break;}}
                // Also try slightly looser pitches: a tight neighbour contact can
                // conflict with the next row or with a fixed auxiliary feature.
                for(int extra=0;extra<3&&!latticeStopped();++extra){
                    double stepY=dy+extra*(pair.size.height()+gap)/24.;
                    int rows=int(std::clamp(std::floor(work.height()/stepY)+1.,0.,400.));
                    int cols=int(std::clamp(std::floor(work.width()/dx)+1.,0.,400.));
                    QVector<PcsPlacement> list;QVector<Shape> placed;int group=0;
                    for(int y=0;y<rows&&!latticeStopped()&&list.size()+2<=settings.maxPieces;++y)
                        for(int x=-1;x<=cols&&!latticeStopped()&&list.size()+2<=settings.maxPieces;++x){
                            auto parts=cell(flip&&(y%2),work.topLeft()+QPointF(x*dx+(y%2?phase:0),y*stepY));
                            QVector<Shape> candidates;bool fits=true;
                            for(const auto& p:parts){auto s=shifted(shapeFor(p.rotation),p.offset);if(!allowed(s,placed)){fits=false;break;}candidates.append(s);}
                            if(!fits)continue;
                            ++group;for(auto p:parts){p.group=group;list.append(p);}placed+=candidates;
                        }
                    publish(list);
                    if(!latticeStopped()){fillSingles(list,placed,{});publish(list);}
                }
            }
        }
    }
    int strategies=0;
    // Auxiliary features turn the grid into a packing problem with holes: sample
    // grid origins and recover dropped cells, instead of trusting one alignment.
    const int maxStrategies=obstacles.isEmpty()?12:60;
    for(const auto& pair:pairs){
        if(stopped())break;
        double dx=pair.size.width()+gap,dy=pair.size.height()+gap;
        if(dx<=base.tolerance||dy<=base.tolerance)continue;
        int cols=int(std::clamp(std::floor((work.width()+gap)/dx),0.,200.)),rows=int(std::clamp(std::floor((work.height()+gap)/dy),0.,200.));
        if(cols<1||rows<1)continue;
        QVector<QPointF> phases{{0,0}};
        if(!obstacles.isEmpty())for(double fy:{0.125,-0.125})for(double fx:{0.125,-0.125})phases.append({dx*fx,dy*fy});
        // A brick offset (odd rows shifted by half a pitch) is what lets a fixed
        // hole or mark sit in a neighbour's concave pocket instead of deleting a
        // whole column; the reference panel uses exactly that arrangement.
        QVector<QPair<QPointF,double>> grids;
        for(const QPointF& phase:phases){grids.append({phase,0});if(!obstacles.isEmpty())grids.append({phase,dx/2});}
        for(const auto& grid:grids){
            const QPointF& phase=grid.first;double brick=grid.second;
            if(stopped()||strategies>=maxStrategies){out.truncated=true;break;}
            ++strategies;
            QVector<PcsPlacement> list;QVector<Shape> placed;QVector<QPointF> dropped;int group=0;
            for(int y=0;y<=rows&&list.size()+2<=settings.maxPieces;++y)for(int x=0;x<=cols&&list.size()+2<=settings.maxPieces;++x){
                QVector<PcsPlacement> cells;QVector<Shape> cellShapes;bool fits=true;
                for(const auto& p:pair.placements){PcsPlacement q=p;q.offset+=work.topLeft()+QPointF(x*dx+((y%2)?brick:0),y*dy)+phase;auto sh=shifted(shapeFor(q.rotation),q.offset);
                    if(!insideWork(sh.box))fits=false;
                    cells.append(q);cellShapes.append(sh);}
                if(!fits)continue;
                bool clear=true;if(!obstacles.isEmpty())for(const auto& sh:cellShapes)if(!allowed(sh,placed)){clear=false;break;}
                if(!clear){
                    bool relaxed=false;
                    for(const QPointF& nudge:nudges){
                        if(nudge.isNull()||stopped())continue;
                        QVector<Shape> shiftedCells;bool ok=true;
                        for(const auto& q:cells){auto sh=shifted(shapeFor(q.rotation),q.offset+nudge);
                            if(!insideWork(sh.box)){ok=false;break;}
                            shiftedCells.append(sh);}
                        if(!ok)continue;
                        for(const auto& sh:shiftedCells)if(!allowed(sh,placed)){ok=false;break;}
                        if(!ok)continue;
                        ++group;for(int i=0;i<cells.size();++i){PcsPlacement s=cells[i];s.offset+=nudge;s.group=group;list.append(s);}
                        for(const auto& sh:shiftedCells)placed.append(sh);
                        relaxed=true;break;}
                    if(relaxed)continue;
                    // Keep the recovery list bounded; the greedy filler re-samples
                    // edges anyway, so only the closest nudges are useful here.
                    for(qsizetype k=0;k<nudges.size();++k)for(const auto& q:cells)dropped.append(q.offset+nudges[k]);
                    continue;}
                ++group;for(const auto& q:cells){PcsPlacement s=q;s.group=group;list.append(s);}
                for(const auto& sh:cellShapes)placed.append(sh);
            }
            publish(list);fillSingles(list,placed,dropped);publish(list);
        }
    }
    // Single-only greedy strategy is useful when a pair blocks a narrow remainder.
    if(!stopped()) {QVector<PcsPlacement> list;QVector<Shape> placed;fill(list,placed);publish(list);}
    if(out.cancelled){out.pieces=0;out.options.placements.clear();out.message="异形套排已取消，未应用结果。";}
    else if(!out.pieces)out.message=QString("未找到已验证的异形方案。%1请检查 SET 尺寸、预留、净距和工艺边；不代表无解。").arg(out.truncated?"已达搜索预算。":"");
    else out.message=QString("异形套排：%1 PCS（%2 个配对组合 + %3 个单块）；校验 %4 次。%5仅直角旋转、无镜像；有限搜索非全局最优，连接筋需复核。")
        .arg(out.pieces).arg(out.pairs).arg(out.fillers).arg(out.considered).arg(out.truncated?"已达预算，未穷举。":"");
    if(!out.pieces&&!out.firstRejection.isEmpty())out.message+="\n首个方案校验失败："+out.firstRejection;
    return out;
}
}
