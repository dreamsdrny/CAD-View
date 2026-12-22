#include "Editing.h"
#include "Geometry.h"
#include <stdexcept>
#include <cmath>
#include <algorithm>
#include <limits>

namespace cad::edit {
namespace {
void fail(const char* message) {throw std::runtime_error(message);}
bool finite(double v) {return std::isfinite(v);}
QPointF unit(QPointF v) {double n=geo::length({},v);if(n<geo::epsilon)return {};return v/n;}
bool samePoint(QPointF a,QPointF b,double tolerance=1e-9){return geo::length(a,b)<=tolerance;}
QVector<QPointF> lineCircleHits(QPointF a,QPointF b,QPointF center,double radius) {
    auto d=b-a,f=a-center;
    double A=QPointF::dotProduct(d,d);
    if(A<geo::epsilon||radius<=0)return {};
    double B=2*QPointF::dotProduct(f,d);
    double C=QPointF::dotProduct(f,f)-radius*radius;
    double discriminant=B*B-4*A*C;
    if(discriminant<-1e-9*std::max(1.,B*B))return {};
    if(discriminant<0)discriminant=0;
    double root=std::sqrt(discriminant);
    QVector<QPointF> result;
    for(double t:{(-B-root)/(2*A),(-B+root)/(2*A)}) {
        if(!finite(t))continue;
        auto p=a+d*t;
        if(!geo::finite(p))continue;
        if(std::none_of(result.cbegin(),result.cend(),[&](QPointF q){return samePoint(p,q);}))result.append(p);
    }
    return result;
}
struct Corner {
    QPointF point,keepFirst,keepSecond,u1,u2;
    double length1=0,length2=0;
};
Corner corner(const Entity& first,const Entity& second) {
    if(first.kind!=Kind::Line||second.kind!=Kind::Line||first.points.size()!=2||second.points.size()!=2)
        fail("圆角/倒角需要两条有效直线。");
    auto hit=geo::intersection(first.points[0],first.points[1],second.points[0],second.points[1],false);
    if(!hit)fail("两条直线平行，无法生成圆角/倒角。");
    Corner c;c.point=*hit;
    double d00=geo::length(c.point,first.points[0]),d01=geo::length(c.point,first.points[1]);
    double d10=geo::length(c.point,second.points[0]),d11=geo::length(c.point,second.points[1]);
    c.keepFirst=(d00>=d01)?first.points[0]:first.points[1];
    c.keepSecond=(d10>=d11)?second.points[0]:second.points[1];
    c.length1=geo::length(c.point,c.keepFirst);c.length2=geo::length(c.point,c.keepSecond);
    if(c.length1<geo::epsilon||c.length2<geo::epsilon)fail("交点到直线的保留端点长度为零。");
    c.u1=(c.keepFirst-c.point)/c.length1;c.u2=(c.keepSecond-c.point)/c.length2;
    double cosine=std::clamp(QPointF::dotProduct(c.u1,c.u2),-1.,1.);
    double theta=std::acos(cosine);
    if(theta<1e-6||theta>geo::pi-1e-6)fail("两条直线共线，无法生成圆角/倒角。");
    return c;
}
Entity trimmedLine(const Entity& line,QPointF keep,QPointF replacement) {
    Entity result=line;
    // `keep` is the far endpoint; the endpoint nearer the corner is replaced by
    // the tangent point, so replace the one with the LARGER distance to keep.
    if(geo::length(line.points[0],keep)<=geo::length(line.points[1],keep))result.points[1]=replacement;
    else result.points[0]=replacement;
    return result;
}
}
Entity clone(const Entity& e) {auto result=e;result.id=0;result.sourceKey.clear();result.sourceAttributes.clear();result.readOnly=false;result.dimensionTextKey.clear();result.dimensionTextOverride.clear();result.dimensionAutoText.clear();return result;}
Entity scale(const Entity& e,QPointF center,double factor) {
    if(!geo::finite(center)||!finite(factor)||factor<=0||factor>1e12)fail("缩放中心或比例无效。");
    auto r=e;
    auto map=[&](QPointF p){return center+(p-center)*factor;};
    if(e.kind==Kind::Text) {
        r.points={map(e.points.value(0))};
        r.height=e.height*factor;r.textBoxWidth=e.textBoxWidth*factor;
    } else if(e.kind==Kind::Dimension) {
        r.points.clear();for(auto p:e.points)r.points.append(map(p));
        r.height=e.height*factor;
    } else if(e.kind==Kind::Circle||e.kind==Kind::Arc) {
        r.points={map(e.points.value(0))};r.radius=e.radius*factor;
    } else if(e.kind==Kind::Ellipse) {
        if(e.points.size()<2)fail("椭圆数据不完整，无法缩放。");
        r.points={map(e.points[0]),e.points[1]*factor};
    } else {
        r.points.clear();for(auto p:e.points)r.points.append(map(p));
        r.constantWidth=e.constantWidth*factor;
        for(auto& w:r.widths){w.first*=factor;w.second*=factor;}
    }
    if(r.kind==Kind::Arc) {r.start=e.start;r.sweep=e.sweep;}
    if(r.kind==Kind::Ellipse) {r.start=e.start;r.sweep=e.sweep;}
    if(!std::isfinite(r.radius)||r.radius<0)fail("缩放后的半径无效。");
    return r;
}
Entity offset(const Entity& e,double amount) {
    if(!finite(amount))fail("偏移距离无效。");
    auto r=clone(e);
    if(e.kind==Kind::Circle) {r.radius+=amount;if(r.radius<=geo::epsilon)fail("偏移后的半径必须大于 0。");}
    else if(e.kind==Kind::Line) {
        if(e.points.size()!=2)fail("直线数据不完整，无法偏移。");
        auto d=e.points[1]-e.points[0];double n=geo::length({},d);
        if(n<geo::epsilon)fail("零长度直线无法偏移。");
        r.translate(QPointF(-d.y(),d.x())*(amount/n));
    } else if((e.kind==Kind::Polyline||e.kind==Kind::Rectangle)&&e.closed) {
        if(e.points.size()<3)fail("闭合轮廓至少需要 3 个顶点。");
        for(auto b:e.bulges)if(std::abs(b)>geo::epsilon)fail("偏移暂不支持含圆弧段的多段线；请先分解或使用专业 CAD。");
        // Offset every edge, then intersect adjacent infinite lines. Concave
        // vertices work with the same miter construction; the self-intersection
        // check below rejects an offset that folded over itself.
        double side=geo::signedArea(e.points)>0?-1:1;
        QVector<Entity> shifted;
        for(qsizetype i=0;i<e.points.size();++i) {
            Entity line;line.points={e.points[i],e.points[(i+1)%e.points.size()]};
            shifted.append(offset(line,amount*side));
        }
        r.points.clear();
        for(qsizetype i=0;i<shifted.size();++i) {
            const auto& a=shifted[(i+shifted.size()-1)%shifted.size()];const auto& b=shifted[i];
            auto hit=geo::intersection(a.points[0],a.points[1],b.points[0],b.points[1],false);
            if(!hit)fail("轮廓含平行相邻边，请先清理顶点。");
            r.points.append(*hit);
        }
        for(qsizetype i=0;i<r.points.size();++i)if(QPointF::dotProduct(e.points[(i+1)%e.points.size()]-e.points[i],r.points[(i+1)%r.points.size()]-r.points[i])<=geo::epsilon)
            fail("偏移过大，轮廓已坍缩。");
        double originalArea=std::abs(geo::signedArea(e.points));
        double resultArea=std::abs(geo::signedArea(r.points));
        if(resultArea<geo::epsilon||resultArea>originalArea*1e6)fail("偏移后的轮廓无效。");
        // Non-adjacent edges must not cross after mitering.
        for(qsizetype i=0;i<r.points.size();++i)for(qsizetype j=i+1;j<r.points.size();++j) {
            if(j==i||(j+1)%r.points.size()==i||(i+1)%r.points.size()==j)continue;
            if(geo::intersection(r.points[i],r.points[(i+1)%r.points.size()],r.points[j],r.points[(j+1)%r.points.size()],true))
                fail("偏移后的轮廓自交；请减小距离或先清理顶点。");
        }
    } else fail("偏移支持直线、圆、闭合多段线（直边）。");
    return r;
}
QVector<Entity> explode(const Entity& e) {
    if(e.kind!=Kind::Polyline&&e.kind!=Kind::Rectangle)fail("请选择多段线或矩形进行分解。");
    if(e.maximumWidth()>0)fail("带宽多段线分解会丢失实体宽度，已禁止操作。");
    QVector<Entity> result;
    qsizetype count=e.closed?e.points.size():e.points.size()-1;
    for(qsizetype i=0;i<count;++i) {
        auto a=e.points[i],b=e.points[(i+1)%e.points.size()];auto arc=geo::bulgeArc(a,b,e.bulges.value(i));
        Entity p;p.layer=e.layer;p.color=e.color;p.lineType=e.lineType;p.lineTypeScale=e.lineTypeScale;p.lineWeight=e.lineWeight;
        if(arc) {p.kind=Kind::Arc;p.points={arc->center};p.radius=arc->radius;p.start=arc->start;p.sweep=arc->sweep;
            if(p.sweep<0){p.start+=p.sweep;p.sweep=-p.sweep;}}
        else {p.points={a,b};}result.append(p);
    }return result;
}
Entity join(const QVector<Entity>& lines,double tolerance) {
    if(lines.size()<2)fail("至少选择两条端点连续的直线。");
    for(const auto& e:lines){if(e.kind!=Kind::Line||e.layer!=lines[0].layer)fail("合并需要同图层直线。");
        if(e.points.size()!=2)fail("合并需要有效的两点直线。");
        if(e.color!=lines[0].color)fail("合并直线的颜色属性不同，请先统一属性。");}
    Entity result=clone(lines[0]);result.kind=Kind::Polyline;
    auto remaining=lines.mid(1);
    while(!remaining.isEmpty()) {
        bool found=false;
        for(qsizetype i=0;i<remaining.size();++i) {
            auto a=remaining[i].points[0],b=remaining[i].points[1];
            if(geo::length(result.points.last(),a)<=tolerance)result.points.append(b);
            else if(geo::length(result.points.last(),b)<=tolerance)result.points.append(a);
            else if(geo::length(result.points.first(),a)<=tolerance)result.points.prepend(b);
            else if(geo::length(result.points.first(),b)<=tolerance)result.points.prepend(a);
            else continue;
            remaining.removeAt(i);found=true;break;
        }
        if(!found)fail("选中直线不连续，无法合并。");
    }
    result.closed=geo::length(result.points.first(),result.points.last())<=tolerance;
    if(result.closed)result.points.removeLast();
    if(result.closed&&result.points.size()<3)fail("无法生成有效闭合轮廓。");
    return result;
}
Entity trimExtend(const Entity& target,const Entity& boundary,int endpoint,bool extend) {
    if(target.kind!=Kind::Line||target.points.size()!=2||endpoint<0||endpoint>1)fail("修剪/延伸需要一个有效直线目标。");
    auto a=target.points[0],b=target.points[1];
    double length=geo::length(a,b);
    if(length<geo::epsilon)fail("目标直线长度为零。");
    QVector<QPointF> hits;
    if(boundary.kind==Kind::Line) {
        if(boundary.points.size()!=2)fail("边界直线数据不完整。");
        auto c=boundary.points[0],dd=boundary.points[1];
        auto hit=geo::intersection(a,b,c,dd,false);
        if(!hit)fail("目标与边界平行，没有有效交点。");
        // Keep the historical behaviour: a line boundary is used as an infinite
        // construction line, but the hit must lie on that line.
        if(geo::length(*hit,geo::project(*hit,c,dd,false))>1e-6)fail("没有有效边界交点。");
        hits.append(*hit);
    } else if(boundary.kind==Kind::Circle||boundary.kind==Kind::Arc) {
        if(boundary.points.isEmpty()||boundary.radius<=0)fail("边界圆/圆弧数据不完整。");
        for(auto p:lineCircleHits(a,b,boundary.points[0],boundary.radius)) {
            if(boundary.kind==Kind::Arc&&!geo::angleOnArc(geo::angle(boundary.points[0],p),boundary.start,boundary.sweep))continue;
            hits.append(p);
        }
        if(hits.isEmpty())fail("目标与边界圆/圆弧没有有效交点。");
    } else if(boundary.kind==Kind::Polyline||boundary.kind==Kind::Rectangle){
        qsizetype count=boundary.closed?boundary.points.size():boundary.points.size()-1;
        if(count<1)fail("边界多段线数据不完整。");
        for(qsizetype i=0;i<count;++i){
            auto c=boundary.points[i],dd=boundary.points[(i+1)%boundary.points.size()];
            auto bulge=boundary.bulges.value(i);
            if(std::abs(bulge)>geo::epsilon){
                auto arc=geo::bulgeArc(c,dd,bulge);if(!arc)continue;
                double start=arc->start,sweep=arc->sweep;if(sweep<0){start+=sweep;sweep=-sweep;}
                for(auto p:lineCircleHits(a,b,arc->center,arc->radius))
                    if(geo::angleOnArc(geo::angle(arc->center,p),start,sweep))hits.append(p);
            } else {
                auto hit=geo::intersection(a,b,c,dd,true);if(hit)hits.append(*hit);
            }
        }
        if(hits.isEmpty())fail("目标与边界多段线没有有效交点。");
    } else fail("修剪/延伸的边界支持直线、圆、圆弧和多段线。");

    auto parameter=[](QPointF p,QPointF a,QPointF b){return QPointF::dotProduct(p-a,b-a)/QPointF::dotProduct(b-a,b-a);};
    std::optional<QPointF> chosen;
    double best=std::numeric_limits<double>::max();
    for(auto hit:hits) {
        double t=parameter(hit,a,b);
        if(extend) {
            if(endpoint==0?!(t<-1e-9):!(t>1+1e-9))continue;
        } else {
            if(t<=1e-9||t>=1-1e-9)continue;
        }
        double distance=geo::length(hit,target.points[endpoint]);
        if(distance<best){best=distance;chosen=hit;}
    }
    if(!chosen)fail(extend?"没有位于所选端点外侧的有效交点。":"交点不在目标直线内部，或与端点重合，无法修剪。");
    if(extend&&geo::length(*chosen,target.points[endpoint])>geo::length(*chosen,target.points[1-endpoint])+1e-9)
        fail("请选择靠近交点的端点。");
    auto result=target;result.points[endpoint]=*chosen;
    if(geo::length(result.points[0],result.points[1])<geo::epsilon)fail("操作会生成零长度直线。");
    return result;
}
FilletResult fillet(const Entity& first,const Entity& second,double radius) {
    if(!finite(radius)||radius<=0)fail("圆角半径必须大于 0。");
    auto c=corner(first,second);
    double theta=std::acos(std::clamp(QPointF::dotProduct(c.u1,c.u2),-1.,1.));
    double tangent=radius/std::tan(theta/2);
    if(tangent>c.length1+1e-9||tangent>c.length2+1e-9)fail("圆角半径过大，切线超出直线长度。");
    auto t1=c.point+c.u1*tangent,t2=c.point+c.u2*tangent;
    auto bisector=unit(c.u1+c.u2);
    if(geo::length({},bisector)<geo::epsilon)fail("两条直线夹角无效。");
    auto center=c.point+bisector*(radius/std::sin(theta/2));
    double start=geo::angle(center,t1),end=geo::angle(center,t2);
    double sweep=geo::normalizeAngle(end-start);
    if(sweep>180)sweep-=360;
    Entity arc;arc.kind=Kind::Arc;arc.layer=first.layer;arc.color=first.color;
    arc.lineType=first.lineType;arc.lineTypeScale=first.lineTypeScale;arc.lineWeight=first.lineWeight;
    arc.points={center};arc.radius=radius;arc.start=start;arc.sweep=sweep;
    return {trimmedLine(first,c.keepFirst,t1),trimmedLine(second,c.keepSecond,t2),arc};
}
ChamferResult chamfer(const Entity& first,const Entity& second,double firstDistance,double secondDistance) {
    if(!finite(firstDistance)||!finite(secondDistance)||firstDistance<=0||secondDistance<=0)fail("倒角距离必须大于 0。");
    auto c=corner(first,second);
    if(firstDistance>c.length1+1e-9||secondDistance>c.length2+1e-9)fail("倒角距离过大，超出直线长度。");
    auto t1=c.point+c.u1*firstDistance,t2=c.point+c.u2*secondDistance;
    if(geo::length(t1,t2)<geo::epsilon)fail("倒角距离过小，生成零长度连接线。");
    Entity connector;connector.points={t1,t2};connector.layer=first.layer;connector.color=first.color;
    connector.lineType=first.lineType;connector.lineTypeScale=first.lineTypeScale;connector.lineWeight=first.lineWeight;
    return {trimmedLine(first,c.keepFirst,t1),trimmedLine(second,c.keepSecond,t2),connector};
}
}
