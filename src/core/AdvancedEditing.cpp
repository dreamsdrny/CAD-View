#include "AdvancedEditing.h"
#include "Editing.h"
#include "ContourOperations.h"
#include "Geometry.h"
#include <cmath>
#include <stdexcept>

namespace cad::edit {
QVector<Entity> booleanOp(const Entity& a,const Entity& b,BoolOp op,double tolerance){
    if(!a.isClosed()||!b.isClosed())throw std::runtime_error("布尔运算需要两个闭合轮廓。");
    auto ra=contour::region(a,tolerance),rb=contour::region(b,tolerance);
    QPainterPath r;
    switch(op){case BoolOp::Union:r=ra.united(rb);break;case BoolOp::Difference:r=ra.subtracted(rb);break;case BoolOp::Intersection:r=ra.intersected(rb);break;}
    auto out=contour::boundaries(r,tolerance);
    if(out.isEmpty())throw std::runtime_error("布尔结果为空（两轮廓不相交或完全包含）。");
    return out;
}
QVector<Entity> breakAt(const Entity& e,QPointF at,double tolerance){
    if(e.kind==Kind::Line&&e.points.size()==2){
        auto a=e.points[0],b=e.points[1];auto p=geo::project(at,a,b,true);
        if(geo::length(a,p)<tolerance||geo::length(p,b)<tolerance)throw std::runtime_error("断点太靠近端点。");
        Entity l=e,r=e;l.points={a,p};r.points={p,b};return {l,r};
    }
    if((e.kind==Kind::Polyline||e.kind==Kind::Rectangle)&&!e.closed&&e.points.size()>=2){
        int best=-1;double bd=1e300;QPointF bp;
        for(int i=0;i+1<e.points.size();++i){auto p=geo::project(at,e.points[i],e.points[i+1],true);double d=geo::length(at,p);if(d<bd){bd=d;best=i;bp=p;}}
        if(best<0)throw std::runtime_error("无法定位断点。");
        Entity l=e,r=e;l.points.clear();r.points.clear();l.bulges.clear();r.bulges.clear();
        for(int i=0;i<=best;++i){l.points.append(e.points[i]);l.bulges.append(e.bulges.value(i));}
        l.points.append(bp);l.bulges.append(0);
        r.points.append(bp);
        for(int i=best+1;i<e.points.size();++i){r.points.append(e.points[i]);r.bulges.append(e.bulges.value(i));}
        if(l.points.size()<2||r.points.size()<2)throw std::runtime_error("断点太靠近端点。");
        return {l,r};
    }
    throw std::runtime_error("打断仅支持直线 / 开放多段线。");
}
Entity lengthen(const Entity& e,double delta,int endpoint){
    if(e.kind!=Kind::Line||e.points.size()!=2)throw std::runtime_error("拉长仅支持直线。");
    Entity r=e;auto a=r.points[0],b=r.points[1];double L=geo::length(a,b);
    if(L<1e-12)throw std::runtime_error("直线长度为零。");
    QPointF u=(b-a)/L;
    if(endpoint==0)r.points[0]=a-u*delta;else r.points[1]=b+u*delta;
    if(geo::length(r.points[0],r.points[1])<1e-9)throw std::runtime_error("拉长后长度为零。");
    return r;
}
Entity stretchVertex(const Entity& e,int index,QPointF delta){
    if(index<0||index>=e.points.size())throw std::runtime_error("顶点索引无效。");
    Entity r=e;r.points[index]+=delta;return r;
}
QVector<Entity> align(const QVector<Entity>& in,QPointF s1,QPointF s2,QPointF d1,QPointF d2){
    double sl=geo::length(s1,s2),dl=geo::length(d1,d2);
    if(sl<1e-12||dl<1e-12)throw std::runtime_error("对齐源/目标线段长度为零。");
    double ang=geo::angle(d1,d2)-geo::angle(s1,s2);double factor=dl/sl;
    QVector<Entity> out;
    for(auto e:in){e.translate(-s1);e.rotate({0,0},ang);e=edit::scale(e,{0,0},factor);e.translate(d1);out.append(e);}
    return out;
}
QVector<Entity> stretchWindow(const QVector<Entity>& in,const QRectF& window,QPointF delta){
    QVector<Entity> out;
    for(auto e:in){
        if(e.kind==Kind::Line||e.kind==Kind::Polyline||e.kind==Kind::Rectangle){
            for(auto& p:e.points)if(window.contains(p))p+=delta;
        } else if(window.contains(e.bounds().center())) e.translate(delta);
        out.append(e);
    }
    return out;
}
QVector<Entity> matchProperties(const Entity& source,const QVector<Entity>& targets){
    QVector<Entity> out;
    for(auto e:targets){e.layer=source.layer;e.color=source.color;e.lineType=source.lineType;e.lineTypeScale=source.lineTypeScale;e.lineWeight=source.lineWeight;out.append(e);}
    return out;
}
}