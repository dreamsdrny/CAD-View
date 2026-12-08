#include "Measure.h"
#include "Geometry.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace cad::measure {
namespace {
bool linearKind(Kind kind) {return kind==Kind::Line||kind==Kind::Polyline||kind==Kind::Rectangle;}
bool roundKind(Kind kind) {return kind==Kind::Circle||kind==Kind::Arc;}
geo::Arc asArc(const Entity& e) {return {e.points[0],e.radius,e.kind==Kind::Circle?0:e.start,e.kind==Kind::Circle?360:e.sweep};}

struct Segment { QPointF a,b; std::optional<geo::Arc> arc; };
QRectF segmentBounds(const Segment& segment) {
    double xmin=std::min(segment.a.x(),segment.b.x()),xmax=std::max(segment.a.x(),segment.b.x());
    double ymin=std::min(segment.a.y(),segment.b.y()),ymax=std::max(segment.a.y(),segment.b.y());
    if(segment.arc)for(double angle:{0.,90.,180.,270.})if(geo::angleOnArc(angle,segment.arc->start,segment.arc->sweep)){
        auto p=geo::arcPointAt(*segment.arc,angle);xmin=std::min(xmin,p.x());xmax=std::max(xmax,p.x());ymin=std::min(ymin,p.y());ymax=std::max(ymax,p.y());
    }
    // Expand slightly so floating-point error can never prune an actual minimum.
    double slack=1e-10*std::max({1.,std::abs(xmin),std::abs(xmax),std::abs(ymin),std::abs(ymax)});
    return QRectF(QPointF(xmin-slack,ymin-slack),QPointF(xmax+slack,ymax+slack));
}
QVector<Segment> segmentsOf(const Entity& e) {
    QVector<Segment> result;
    if(e.kind==Kind::Line) {
        if(e.points.size()>=2) result.append({e.points[0],e.points[1],{}});
        return result;
    }
    if(e.points.size()<2) return result;
    qsizetype count=e.closed?e.points.size():e.points.size()-1;
    for(qsizetype i=0;i<count;++i) {
        auto a=e.points[i],b=e.points[(i+1)%e.points.size()];
        result.append({a,b,geo::bulgeArc(a,b,e.bulges.value(i))});
    }
    return result;
}
std::optional<geo::Closest> segmentGap(const Segment& first,const Segment& second) {
    if(first.arc&&second.arc) return geo::closestArcs(*first.arc,*second.arc);
    if(first.arc) return geo::closestArcSegment(*first.arc,second.a,second.b);
    if(second.arc) {
        if(auto c=geo::closestArcSegment(*second.arc,first.a,first.b)) return geo::Closest{c->distance,c->b,c->a};
        return std::nullopt;
    }
    return geo::closestSegments(first.a,first.b,second.a,second.b);
}
// Conservative width correction: the rendered stroke (flat caps) is contained in
// the round-cap stadium = centerline (+) disk(halfWidth), so centerline distance
// minus half widths is a LOWER BOUND on the true copper-edge distance for any
// approach direction -- exact for parallel and perpendicular approaches, and never
// overstating clearance for oblique ones (DFM-safe).
std::optional<geo::Closest> outlineClosest(const Entity& x,const Entity& y) {
    geo::TessellationStatus sx,sy;
    auto px=x.outline(0.005,&sx),py=y.outline(0.005,&sy);
    if(sx.budgetExceeded||sy.budgetExceeded) return std::nullopt;
    if(px.size()<2||py.size()<2||qint64(px.size()-1)*(py.size()-1)>1000000) return std::nullopt;
    QVector<QRectF> xboxes,yboxes;xboxes.reserve(px.size());yboxes.reserve(py.size());
    for(qsizetype i=1;i<px.size();++i)xboxes.append(segmentBounds({px[i-1],px[i],{}}));
    for(qsizetype j=1;j<py.size();++j)yboxes.append(segmentBounds({py[j-1],py[j],{}}));
    geo::Closest best{std::numeric_limits<double>::infinity(),{},{}};
    for(qsizetype i=1;i<px.size();++i) for(qsizetype j=1;j<py.size();++j) {
        if(best.distance<std::numeric_limits<double>::infinity()&&geo::boxGap(xboxes[i-1],yboxes[j-1])>best.distance)continue;
        if(auto c=geo::closestSegments(px[i-1],px[i],py[j-1],py[j]))
            if(c->distance<best.distance) best=*c;
    }
    if(best.distance==std::numeric_limits<double>::infinity()) return std::nullopt;
    // Inscribed chords sit inside the true curves, so the polyline distance can
    // overstate the real gap by up to each side's sagitta; subtract the reported
    // error bounds to keep the result conservative.
    best.distance=std::max(0.,best.distance-sx.maxError-sy.maxError);
    return best;
}
}
bool measurable(const Entity& e) {
    switch(e.kind) {
    case Kind::Line:case Kind::Polyline:case Kind::Rectangle:case Kind::Circle:case Kind::Arc:
        return (e.kind==Kind::Circle||e.kind==Kind::Arc)?!e.points.isEmpty()&&std::isfinite(e.radius)&&e.radius>0:e.points.size()>=2;
    case Kind::Ellipse: return e.points.size()>=2;
    default: return false;
    }
}
std::optional<Gap> gap(const Entity& first,const Entity& second) {
    if(!measurable(first)||!measurable(second)) return std::nullopt;
    // Arc/circle to arc/circle: exact edge-to-edge distance between the curves.
    if(roundKind(first.kind)&&roundKind(second.kind)) {
        auto c=geo::closestArcs(asArc(first),asArc(second));
        if(!c) return std::nullopt;
        Gap result;
        result.edgeDistance=c->distance;
        result.a=c->a; result.b=c->b;
        result.centerDistance=geo::length(first.points[0],second.points[0]);
        return result;
    }
    // Arc/circle to linear: exact arc-outline-to-centerline distance, minus a
    // conservative half trace width (lower bound on the copper-edge distance).
    if((roundKind(first.kind)&&linearKind(second.kind))||(roundKind(second.kind)&&linearKind(first.kind))) {
        const Entity& roundE=roundKind(first.kind)?first:second;
        const Entity& linE=roundKind(first.kind)?second:first;
        bool roundIsSecond=roundKind(second.kind);
        auto arc=asArc(roundE);
        if(linE.points.size()>1000000)return std::nullopt;
        auto segments=segmentsOf(linE);
        if(segments.size()>1000000)return std::nullopt;
        std::optional<geo::Closest> best;
        for(const auto& seg:segments) {
            auto c=seg.arc?geo::closestArcs(arc,*seg.arc):geo::closestArcSegment(arc,seg.a,seg.b);
            if(c&&(!best||c->distance<best->distance)) best=c;
        }
        if(!best) return std::nullopt;
        // Closest.a always lies on the arc, Closest.b on the linear entity.
        QPointF arcPoint=best->a,segPoint=best->b;
        Gap result;
        double half=linE.maximumWidth()/2;
        if(half>geo::epsilon&&best->distance>geo::epsilon) {
            result.edgeFromCenter=true;
            result.edgeDistance=std::max(0.,best->distance-half);
            segPoint=segPoint+(arcPoint-segPoint)*(std::min(half,best->distance)/best->distance);
        } else result.edgeDistance=best->distance;
        result.a=roundIsSecond?segPoint:arcPoint;
        result.b=roundIsSecond?arcPoint:segPoint;
        return result;
    }
    // Linear to linear: exact centerline-to-centerline distance; edge distance
    // subtracts half trace widths as a conservative lower bound for any approach
    // direction (exact for parallel/perpendicular, never overstating clearance).
    if(linearKind(first.kind)&&linearKind(second.kind)) {
        if(qint64(first.points.size())*second.points.size()>10000000)return std::nullopt;
        auto xs=segmentsOf(first),ys=segmentsOf(second);
        if(qint64(xs.size())*ys.size()>10000000)return std::nullopt;
        QVector<QRectF> xboxes,yboxes;xboxes.reserve(xs.size());yboxes.reserve(ys.size());
        for(const auto& s:xs)xboxes.append(segmentBounds(s));
        for(const auto& s:ys)yboxes.append(segmentBounds(s));
        std::optional<geo::Closest> best;
        Segment winnerFirst{},winnerSecond{};
        for(qsizetype i=0;i<xs.size();++i)for(qsizetype j=0;j<ys.size();++j) {
            if(best&&geo::boxGap(xboxes[i],yboxes[j])>best->distance)continue;
            auto c=segmentGap(xs[i],ys[j]);
            if(c&&(!best||c->distance<best->distance)) {best=c;winnerFirst=xs[i];winnerSecond=ys[j];}
        }
        if(!best) return std::nullopt;
        Gap result;
        result.centerDistance=best->distance;
        double halfFirst=first.maximumWidth()/2,halfSecond=second.maximumWidth()/2;
        double adjustFirst=0,adjustSecond=0;
        if(halfFirst>geo::epsilon&&!winnerFirst.arc) adjustFirst=halfFirst;
        if(halfSecond>geo::epsilon&&!winnerSecond.arc) adjustSecond=halfSecond;
        double span=geo::length(best->a,best->b);
        QPointF a=best->a,b=best->b;
        if(adjustFirst>0&&span>geo::epsilon) a+=QPointF(b-a)*(adjustFirst/span);
        if(adjustSecond>0&&span>geo::epsilon) b+=QPointF(a-b)*(adjustSecond/span);
        result.edgeDistance=std::max(0.,span-adjustFirst-adjustSecond);
        result.edgeFromCenter=adjustFirst>0||adjustSecond>0;
        if(result.edgeDistance<geo::epsilon) a=b=(best->a+best->b)/2;
        result.a=a; result.b=b;
        return result;
    }
    // Ellipses and mixed curves: tessellated outline distance.
    auto c=outlineClosest(first,second);
    if(!c) return std::nullopt;
    Gap result;
    result.edgeDistance=c->distance;
    result.a=c->a; result.b=c->b;
    return result;
}
std::optional<Gap> pointGap(QPointF point,const Entity& entity) {
    if(!geo::finite(point)||!measurable(entity)) return std::nullopt;
    Gap result;
    result.a=point;
    if(roundKind(entity.kind)) {
        auto c=geo::closestPointArc(point,asArc(entity));
        if(!c) return std::nullopt;
        result.edgeDistance=c->distance;result.b=c->b;
        result.centerDistance=geo::length(point,entity.points[0]);
        return result;
    }
    if(linearKind(entity.kind)) {
        std::optional<geo::Closest> best;
        for(const auto& seg:segmentsOf(entity)) {
            std::optional<geo::Closest> c;
            if(seg.arc) c=geo::closestPointArc(point,*seg.arc);
            else {auto foot=geo::project(point,seg.a,seg.b);c=geo::Closest{geo::length(point,foot),point,foot};}
            if(c&&(!best||c->distance<best->distance)) best=c;
        }
        if(!best) return std::nullopt;
        result.b=best->b;
        double half=entity.maximumWidth()/2;
        if(half>geo::epsilon&&best->distance>geo::epsilon) {
            result.edgeFromCenter=true;
            result.edgeDistance=std::max(0.,best->distance-half);
        } else result.edgeDistance=best->distance;
        return result;
    }
    // Ellipse / mixed curves: inscribed outline with sagitta compensation.
    geo::TessellationStatus status;auto pts=entity.outline(0.005,&status);
    if(status.budgetExceeded||pts.size()<2) return std::nullopt;
    double best=std::numeric_limits<double>::infinity();QPointF foot;
    for(qsizetype i=1;i<pts.size();++i) {
        auto candidate=geo::project(point,pts[i-1],pts[i]);
        double d=geo::length(point,candidate);
        if(d<best){best=d;foot=candidate;}
    }
    if(!std::isfinite(best)) return std::nullopt;
    result.edgeDistance=std::max(0.,best-status.maxError);result.b=foot;
    return result;
}
}
