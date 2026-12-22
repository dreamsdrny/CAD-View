#include "DimensionLayout.h"
#include "Document.h"
#include <algorithm>
#include <cmath>

namespace cad::dimension {
namespace {
QPointF unit(QPointF v) {double n=geo::length({},v);return n>geo::epsilon?v/n:QPointF{};}
QString lengthText(const Entity& e,int units,double value) {
    if(e.dimensionFormat==1)return QString::number(value*Document::mmPerUnit(units),'f',std::clamp(e.dimensionPrecision,0,6));
    return Document::dualLengthInUnits(value,units);
}
}
double measurement(const Entity& e) {
    if(e.points.size()<2)return 0;
    if(e.dimensionType==3||e.dimensionType==4)return geo::length(e.points[0],e.points[1]);
    if(e.dimensionType==5) {
        if(e.points.size()<3)return 0;
        double first=geo::angle(e.points[0],e.points[1]),second=geo::angle(e.points[0],e.points[2]);
        double value=std::abs(first-second);
        return value>180?360-value:value;
    }
    if(e.dimensionType==1)return std::abs(e.points[1].x()-e.points[0].x());
    if(e.dimensionType==2)return std::abs(e.points[1].y()-e.points[0].y());
    return geo::length(e.points[0],e.points[1]);
}
QString label(const Entity& e,int units) {
    double value=measurement(e);
    QString replacement;
    if(e.dimensionType==5)replacement=QString::number(value,'f',std::clamp(e.dimensionPrecision,0,6))+"°";
    else if(e.dimensionType==3)replacement="R"+lengthText(e,units,value);
    else if(e.dimensionType==4)replacement="Ø"+lengthText(e,units,value);
    else replacement=lengthText(e,units,value);
    QString result=e.text;
    if(!result.contains("<>"))return result;
    // Avoid "RR10" / "ØØ10" when the user already typed the conventional prefix.
    if(e.dimensionType==3&&result.contains('R'))replacement=lengthText(e,units,value);
    else if(e.dimensionType==4&&(result.contains("Ø")||result.contains("%%C")))replacement=lengthText(e,units,value);
    else if(e.dimensionType==5&&result.contains("°"))replacement=QString::number(value,'f',std::clamp(e.dimensionPrecision,0,6));
    result.replace("<>",replacement);
    return result;
}
QVector<Entity> graphics(const Entity& e,int units) {
    QVector<Entity> result;
    if(e.points.isEmpty())return result;
    auto line=[&](QPointF p,QPointF q) {
        if(geo::length(p,q)<=geo::epsilon)return;
        Entity l;l.points={p,q};l.layer=e.layer;l.color=e.color;
        l.lineType=e.lineType;l.lineTypeScale=e.lineTypeScale;l.lineWeight=e.lineWeight;
        result.append(l);
    };
    auto arrow=[&](QPointF tip,QPointF direction,double size) {
        auto d=unit(direction);if(geo::length({},d)<=geo::epsilon)return;
        auto normal=QPointF(-d.y(),d.x());
        line(tip,tip-d*size+normal*(size/3));
        line(tip,tip-d*size-normal*(size/3));
    };
    auto centeredText=[&](QPointF position,double rotation,bool explicitPosition) {
        Entity t;t.kind=Kind::Text;t.layer=e.layer;t.color=e.color;
        t.lineType=e.lineType;t.lineTypeScale=e.lineTypeScale;t.lineWeight=e.lineWeight;
        t.height=e.height>geo::epsilon?e.height:2.5;t.text=label(e,units);t.rotation=rotation;
        if(explicitPosition) {
            // Stored label points keep the historical baseline semantics used by
            // Document::editText / text dragging. Only automatic layout centres.
            t.points={position};
        } else {
            t.points={{0,0}};
            t.translate(position-t.bounds().center());
        }
        result.append(t);
        return t;
    };
    const double h=e.height>geo::epsilon?e.height:2.5;
    if(e.dimensionType==1||e.dimensionType==2) {
        if(e.points.size()<3)return result;
        auto a=e.points[0],b=e.points[1],c=e.points[2];
        QPointF aa,bb;double rotation=0;
        if(e.dimensionType==1){aa={a.x(),c.y()};bb={b.x(),c.y()};}
        else {aa={c.x(),a.y()};bb={c.x(),b.y()};rotation=90;}
        line(a,aa);line(b,bb);line(aa,bb);
        double length=geo::length(aa,bb);
        if(length>geo::epsilon) {
            double size=std::clamp(h*0.6,0.05,std::min(1.,length/4));
            arrow(aa,aa-bb,size);arrow(bb,bb-aa,size);
        }
        auto normal=e.dimensionType==1?QPointF(0,1):QPointF(1,0);
        bool explicitPosition=e.points.size()>3;
        auto position=explicitPosition?e.points[3]:(aa+bb)/2+normal*(h*0.9);
        centeredText(position,rotation,explicitPosition);
        return result;
    }
    if(e.dimensionType==3||e.dimensionType==4) {
        if(e.points.size()<2)return result;
        auto center=e.points[0],edge=e.points[1];
        auto radius=geo::length(center,edge);
        if(radius<=geo::epsilon)return result;
        auto direction=unit(edge-center);
        double size=std::clamp(h*0.6,0.05,radius/3);
        if(e.dimensionType==3) {
            line(center,edge);arrow(edge,direction,size);
        } else {
            line(center-direction*radius,center+direction*radius);
            arrow(center+direction*radius,direction,size);
            arrow(center-direction*radius,-direction,size);
        }
        bool explicitPosition=e.points.size()>2;
        auto position=explicitPosition?e.points[2]:edge+direction*(h*1.2);
        centeredText(position,0,explicitPosition);
        return result;
    }
    if(e.dimensionType==5) {
        if(e.points.size()<3)return result;
        auto vertex=e.points[0],first=e.points[1],second=e.points[2];
        auto l1=geo::length(vertex,first),l2=geo::length(vertex,second);
        if(l1<=geo::epsilon||l2<=geo::epsilon)return result;
        double radius=0;
        if(e.points.size()>3)radius=geo::length(vertex,e.points[3]);
        if(radius<=geo::epsilon)radius=std::max(h*2,std::min(l1,l2)*0.45);
        double start=geo::angle(vertex,first),end=geo::angle(vertex,second);
        double sweep=geo::normalizeAngle(end-start);
        if(sweep>180)sweep-=360;
        Entity arc;arc.kind=Kind::Arc;arc.layer=e.layer;arc.color=e.color;
        arc.lineType=e.lineType;arc.lineTypeScale=e.lineTypeScale;arc.lineWeight=e.lineWeight;
        arc.points={vertex};arc.radius=radius;arc.start=start;arc.sweep=sweep;
        result.append(arc);
        auto ray=[&](QPointF p,double length,double angle) {
            auto direction=QPointF(std::cos(angle*geo::pi/180),std::sin(angle*geo::pi/180));
            if(radius>length)line(p,vertex+direction*radius);
        };
        ray(first,l1,start);ray(second,l2,end);
        auto pointAt=[&](double angle){return vertex+QPointF(std::cos(angle*geo::pi/180),std::sin(angle*geo::pi/180))*radius;};
        double size=std::clamp(h*0.5,0.05,radius/4);
        auto tangent=[](double angle){return QPointF(-std::sin(angle*geo::pi/180),std::cos(angle*geo::pi/180));};
        arrow(pointAt(start),tangent(start)*(sweep>0?-1:1),size);
        arrow(pointAt(end),tangent(end)*(sweep>0?1:-1),size);
        double middle=start+sweep/2;
        bool explicitPosition=e.points.size()>4;
        QPointF position;
        if(explicitPosition)position=e.points[4];
        else {
            auto direction=QPointF(std::cos(middle*geo::pi/180),std::sin(middle*geo::pi/180));
            position=vertex+direction*(radius+h*1.2);
        }
        centeredText(position,0,explicitPosition);
        return result;
    }
    // Aligned (and legacy dimensions with no explicit type).
    if(e.points.size()<3)return result;
    auto a=e.points[0],b=e.points[1],c=e.points[2],delta=c-geo::project(c,a,b,false),aa=a+delta,bb=b+delta;
    line(a,aa);line(b,bb);line(aa,bb);
    double length=geo::length(aa,bb);
    if(length>geo::epsilon) {
        double size=std::clamp(h*0.6,0.05,std::min(1.,length/4));
        arrow(aa,aa-bb,size);arrow(bb,bb-aa,size);
    }
    auto direction=unit(bb-aa);
    auto normal=QPointF(-direction.y(),direction.x());
    bool explicitPosition=e.points.size()>3;
    auto position=explicitPosition?e.points[3]:(aa+bb)/2+normal*(h*0.9);
    double rotation=geo::angle(aa,bb);
    if(e.dimensionFormat!=1)rotation=0;
    else if(rotation>90&&rotation<=270)rotation=geo::normalizeAngle(rotation+180);
    centeredText(position,rotation,explicitPosition);
    return result;
}
}
