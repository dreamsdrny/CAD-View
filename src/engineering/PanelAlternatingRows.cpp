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
Shape moved(const Shape& shape,QPointF offset){auto s=shape;s.entity.translate(offset);s.box.translate(offset);QTransform t;t.translate(offset.x(),offset.y());s.path=t.map(shape.path);return s;}
}
OptimizeResult alternatingRows(const Entity& input,const Options& base,const NestSettings& settings,const std::function<bool()>& cancelled){
    if(!base.fixedPanel||!std::isfinite(base.panelWidth)||!std::isfinite(base.panelHeight)||base.panelWidth<=0||base.panelHeight<=0||base.panelWidth>1e6||base.panelHeight>1e6)fail("交错异形排版需要有效固定 SET 宽高。");
    if(!base.bridges.isEmpty())fail("交错排版前请先清空手动连接筋，排版后重新确认。");
    if(base.rotation%90||!std::isfinite(base.tolerance)||base.tolerance<1e-6||base.tolerance>0.1)fail("旋转角度或几何公差无效。");
    if(settings.maxPieces<1||settings.maxPieces>400||settings.maxChecks<1||settings.maxChecks>200000||settings.maxMilliseconds<1||settings.maxMilliseconds>120000)fail("交错排版搜索预算无效。");
    for(double n:{base.left,base.right,base.bottom,base.top,base.minimumGap,base.gapX,base.gapY})if(!std::isfinite(n)||n<0||n>1e6)fail("预留及间距必须是有效非负数。");
    if(base.rails){if(!std::isfinite(base.railWidth)||!std::isfinite(base.railClearance)||base.railWidth<=2*base.tolerance||base.railClearance<0)fail("工艺边宽度或净距无效。");if(!railMarginsFit(base,base.tolerance))fail("带工艺边那一边的预留必须覆盖工艺边宽度 + PCS 到工艺边净距；请调整参数或关闭工艺框架。");}
    contour::validate(input,base.tolerance);
    QRectF work(base.left,base.bottom,base.panelWidth-base.left-base.right,base.panelHeight-base.bottom-base.top);
    if(work.width()<=0||work.height()<=0)fail("四边预留占满 SET 工作区。");
    OptimizeResult out;QElapsedTimer timer;timer.start();
    auto stop=[&]{if(cancelled&&cancelled()){out.cancelled=true;return true;}if(out.considered>=settings.maxChecks||timer.elapsed()>=settings.maxMilliseconds){out.truncated=true;return true;}return false;};
    const double gap=base.minimumGap+gapSlack(base.tolerance);
    auto shape=[&](int angle){Entity e=input;e.id=0;e.sourceKey.clear();e.sourceAttributes.clear();e.widths.clear();e.constantWidth=0;
        if(base.mirrorX)e.mirror({0,0},{0,1});
        if(base.mirrorY)e.mirror({0,0},{1,0});
        e.rotate({},angle);e.translate(-contour::bounds(e).topLeft());return Shape{e,contour::region(e,base.tolerance),contour::bounds(e)};};
    QVector<Shape> obstacles;
    if(base.aux.size()>200)fail("单个 SET 辅助图形最多 200 个。");
    if(!base.auxAutoAvoid)for(const auto& f:base.aux){
        if(!geo::finite(f.position)||!std::isfinite(f.size)||f.size<=0||f.size>1e4)fail("辅助图形坐标或尺寸无效。");
        Entity e;if(f.kind==AuxFeature::Kind::MarkSquare){double r=f.size/2;e.kind=Kind::Polyline;e.closed=true;e.points={f.position+QPointF(-r,-r),f.position+QPointF(r,-r),f.position+QPointF(r,r),f.position+QPointF(-r,r)};}
        else if(f.kind==AuxFeature::Kind::ToolingHole||f.kind==AuxFeature::Kind::Fiducial){e.kind=Kind::Circle;e.points={f.position};e.radius=f.size;}
        else fail("辅助图形类型无效。");
        obstacles.append({e,contour::region(e,base.tolerance),contour::bounds(e)});
    }
    double searchGap=gap;
    auto clear=[&](const Shape& a,const Shape& b){
        if(stop())return false;
        ++out.considered;
        if(geo::boxGap(a.box,b.box)>=searchGap)return true;
        if(a.path.intersects(b.path)){++out.rejected;return false;}
        if(qint64(a.entity.points.size())*b.entity.points.size()>1000000){++out.rejected;out.truncated=true;return false;}
        auto d=measure::gap(a.entity,b.entity);if(!d||d->edgeDistance<searchGap){++out.rejected;return false;}return true;
    };
    // Search from left to right, then refine the first feasible interval. A
    // concave contour can have multiple collision intervals, so no global
    // monotonicity assumption is made during the initial scan.
    auto contact=[&](const Shape& a,const Shape& b,double width){
        double last=0,upper=width+gap;bool found=false;
        for(int i=1;i<=96&&!stop();++i){double x=upper*i/96.;if(clear(a,moved(b,{x,0}))){upper=x;found=true;break;}last=x;}
        if(!found)return std::numeric_limits<double>::infinity();
        for(int i=0;i<18&&!stop();++i){double mid=(last+upper)/2;if(clear(a,moved(b,{mid,0})))upper=mid;else last=mid;}
        // clear() already requires minimumGap + gapSlack, so the found contact
        // pitch carries the safety slack once; adding it here double-counted it.
        return upper;
    };
    QVector<int> angles=settings.quarterTurn?QVector<int>{0,90,180,270}:QVector<int>{int(geo::normalizeAngle(base.rotation)),int(geo::normalizeAngle(base.rotation+180))};
    double bestArea=std::numeric_limits<double>::infinity(),bestStagger=-1;
    const double arrayClearance=std::max(base.minimumGap,base.gapX);
    const int rowPhases=obstacles.isEmpty()?1:5;
    const double phases[]{0.5,0.,1.,0.25,0.75};
    for(int angle:angles){
        if(stop())break;
        auto a=shape(angle),b=shape(angle+180);double w=a.box.width(),h=a.box.height();
        if(w>work.width()||h>work.height())continue;
        // Opposite long strips often interlock only with a longitudinal shift.
        // Search the available Y slack as well as same-height alternation; do not
        // hard-code a part number, supplier coordinates or scale the source.
        double available=std::min(h,work.height()-h);
        QVector<double> shifts{0};
        if(available>base.tolerance)for(double f:{1.,0.75,0.5,0.25}){shifts.append(available*f);shifts.append(-available*f);}
        // Prefer useful high-stagger candidates early when time is limited;
        // ties still undergo full manufactured-geometry validation below.
        if(settings.preferLongitudinalStagger)std::stable_sort(shifts.begin(),shifts.end(),[](double a,double b){return std::abs(a)>std::abs(b);});
        for(double shift:shifts){
        if(stop())break;
        double aY=std::max(0.,-shift),bY=std::max(0.,shift),height=h+std::abs(shift);
        auto rowA=moved(a,{0,aY}),rowB=moved(b,{0,bY});
        double ab=contact(rowA,rowB,w),ba=contact(rowB,rowA,w);if(!std::isfinite(ab)||!std::isfinite(ba))continue;
        // Optional spacing target helps reserve room for an offset / routing
        // channel. Search it separately: increasing displacement is not assumed
        // to make concave outlines monotonically feasible.
        if(arrayClearance>base.minimumGap){searchGap=arrayClearance+gapSlack(base.tolerance);
            double expandedAb=contact(rowA,rowB,w),expandedBa=contact(rowB,rowA,w);searchGap=gap;
            if(std::isfinite(expandedAb)&&std::isfinite(expandedBa)){ab=expandedAb;ba=expandedBa;}}
        double period=ab+ba;
        // Same-direction neighbours two columns apart may also overlap.
        if(!clear(a,moved(a,{period,0}))||!clear(b,moved(b,{period,0})))continue;
        double rowGap=std::max(base.gapY,gap),dy=height+rowGap;
        int pairs=int(std::clamp(std::floor((work.width()-w)/period+1e-9),0.,199.));
        // Scan vertical pitches too: adjacent rows may interlock even when their
        // bounding boxes overlap, provided all actual outlines remain clear.
        for(double pitchFactor:{1.,0.875,0.75,0.625,0.5,0.375,0.25}){
        if(pitchFactor!=1.&&work.height()-height<dy*0.25)continue;
        double rowPitch=dy*pitchFactor;
        int maxRows=int(std::clamp(std::floor((work.height()-height)/rowPitch+1+1e-9),0.,400.));
        for(int rows=maxRows;rows>=1&&!stop();--rows)for(int count=2*pairs+2;count>=1&&!stop();--count){
            if(qint64(rows)*count>settings.maxPieces||rows<1||qint64(rows)*count<out.pieces)continue;
            auto rowWidth=[&](bool reversed){int steps=count-1;return w+(steps/2)*period+(steps%2?(reversed?ba:ab):0);};
            double width0=rowWidth(false),width1=rowWidth(true);
            if(width0>work.width()+1e-8||(rows>1&&width1>work.width()+1e-8))continue;
            double slackY=work.height()-(rows-1)*rowPitch-height;
            // Try the centre first, then symmetric grid phases. Fixed tooling
            // holes often block a centred array although a nearby shift fits.
            for(int yi=0;yi<rowPhases;++yi)for(int xi=0;xi<rowPhases;++xi){double fy=phases[yi],fx=phases[xi];
                if(stop())break;
                double originY=work.top()+slackY*fy;
                QVector<PcsPlacement> list;QVector<Shape> placed;bool ok=true;
                for(int row=0;row<rows&&ok&&!stop();++row){
                    bool reversed=row%2;double x=work.left()+(work.width()-(reversed?width1:width0))*fx;
                    for(int col=0;col<count&&ok&&!stop();++col){
                         bool useA=(col%2==0)!=reversed;const auto& s=useA?a:b;double y=originY+row*rowPitch+(useA?aY:bY);auto candidate=moved(s,{x,y});
                        for(const auto& obstacle:obstacles)if(geo::boxGap(candidate.box,obstacle.box)<gap&&!clear(candidate,obstacle)){ok=false;break;}
                        if(!ok)break;
                        for(const auto& previous:placed)if(geo::boxGap(candidate.box,previous.box)<gap&&!clear(candidate,previous)){ok=false;break;}
                        if(!ok)break;
                        list.append({{x,y},int(geo::normalizeAngle(angle+(useA?0:180))),0});placed.append(candidate);
                        x+=useA?ab:ba;
                    }
                }
                if(!ok||stop()||list.isEmpty())continue;
                Options o=base;o.independent=true;o.fitCount=false;o.placements=list;o.bridges.clear();
                try{auto r=generate(input,o,false);double occupied=r.arrayBounds.width()*r.arrayBounds.height();
                    bool better=r.pcs.size()>out.pieces;
                    if(r.pcs.size()==out.pieces){
                        if(settings.preferLongitudinalStagger&&out.pieces>=2)
                            better=std::abs(shift)>bestStagger+base.tolerance||(std::abs(std::abs(shift)-bestStagger)<=base.tolerance&&occupied<bestArea-1e-8);
                        else better=occupied<bestArea-1e-8;
                    }
                    if(!better)continue;
                    generate(input,o,true);if(stop())break;out.options=o;out.pieces=r.pcs.size();out.fillers=out.pieces;bestArea=occupied;out.occupiedArea=occupied;bestStagger=std::abs(shift);
                }catch(const std::exception&){++out.rejected;}
            }
        }
        if(stop())break;
        }
        }
    }
    if(out.cancelled){out.pieces=0;out.options.placements.clear();out.message="交错异形排版已取消，未应用。";}
    else if(!out.pieces)out.message="未找到满足 SET、预留、净距及辅助图形的交错排法；请检查参数。";
    else out.message=QString("交错异形排版：%1 PCS；相邻 PCS 旋转 180°，纵向错位 %2 mm，真实轮廓净距已校验。%3%4有限搜索，连接筋和工艺须复核。")
        .arg(out.pieces).arg(value(bestStagger,3)).arg(settings.preferLongitudinalStagger?"同数量优先较大纵向错位。":"").arg(out.truncated?"已达预算，未穷举。":"");
    return out;
}
}
