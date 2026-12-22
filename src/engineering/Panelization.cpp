#include "Panelization.h"
#include "core/ContourOperations.h"
#include "core/Measure.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <QElapsedTimer>
#include <QSet>

namespace cad::engineering::panel {
namespace {
void fail(QString message){throw std::runtime_error(message.toUtf8().constData());}
Entity rectangle(QRectF b,QString layer) {
    Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;
    e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};return e;
}
Entity roundedRectangle(QRectF b,QString layer,double radius) {
    Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;
    if(radius<=1e-9){e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};return e;}
    double k=std::tan(22.5*geo::pi/180); // bulge of a quarter circle
    e.points={{b.left()+radius,b.top()},{b.right()-radius,b.top()},{b.right(),b.top()+radius},{b.right(),b.bottom()-radius},
              {b.right()-radius,b.bottom()},{b.left()+radius,b.bottom()},{b.left(),b.bottom()-radius},{b.left(),b.top()+radius}};
    e.bulges={0,k,0,k,0,k,0,k};return e;
}
bool insideRoundedRectangle(QPointF p,QRectF box,double radius,double allowance=1e-8) {
    if(p.x()<box.left()-allowance||p.x()>box.right()+allowance||p.y()<box.top()-allowance||p.y()>box.bottom()+allowance)return false;
    if(radius<=0)return true;
    QPointF nearest{std::clamp(p.x(),box.left()+radius,box.right()-radius),std::clamp(p.y(),box.top()+radius,box.bottom()-radius)};
    return geo::length(p,nearest)<=radius+allowance;
}
Entity auxShape(const AuxFeature& feature,QPointF position) {
    Entity a;
    if(feature.kind==AuxFeature::Kind::MarkSquare) {
        double half=feature.size/2;QRectF box(position-QPointF(half,half),position+QPointF(half,half));
        a.kind=Kind::Polyline;a.closed=true;a.layer="PANEL_MARK";a.points={box.topLeft(),box.topRight(),box.bottomRight(),box.bottomLeft()};
    } else {
        a.kind=Kind::Circle;a.points={position};a.radius=feature.size;a.layer=feature.kind==AuxFeature::Kind::ToolingHole?"PANEL_TOOLING":"PANEL_FIDUCIAL";
    }
    return a;
}
double auxMargin(const AuxFeature& feature){return feature.kind==AuxFeature::Kind::MarkSquare?feature.size/2:feature.size;}
Entity bridgeShape(const Bridge& bridge,double tolerance,bool waist=false) {
    auto d=bridge.b-bridge.a;double length=geo::length(bridge.a,bridge.b);
    if(!std::isfinite(bridge.width)||bridge.width<=2*tolerance||length<=tolerance||!geo::finite(bridge.a)||!geo::finite(bridge.b))fail("连接筋宽度/端点无效，宽度需大于两倍融合公差。");
    auto u=d/length;double h=bridge.width/2;auto n=QPointF(-u.y(),u.x())*h;
    auto a=bridge.a-u*(tolerance*4),b=bridge.b+u*(tolerance*4);
    Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer="PANEL_BRIDGE";e.points={a+n,b+n,b-n,a-n};
    e.bulges={0,0,0,0};
    if(waist) {
        // Both long sides curve toward the tab centre line, leaving a flexible
        // hourglass waist like the milled tabs on supplier panels. For a chord L
        // and sagitta s the polyline bulge is tan(theta/4) = 2s/L. A positive
        // bulge bows to the right of the direction of travel, which is toward
        // the centre line for both the a+n->b+n and the b-n->a-n side.
        double span=geo::length(a,b),sagitta=std::min(h*0.9,span/8),k=2*sagitta/span;
        if(k>1e-12)e.bulges={k,0,k,0};
    }
    return e;
}
// A rail only constrains the edge it sits on: a panel with left/right rails
// must not be rejected because its top/bottom allowance is small.
bool railSidedMarginFits(bool enabled,double margin,double width,double clearance,double slack) {
    return !enabled||margin+slack>=width+clearance;
}
}
bool railMarginsFit(const Options& o,double slack) {
    if(!o.rails)return true;
    return railSidedMarginFits(o.railLeft,o.left,o.railWidth,o.railClearance,slack)
        &&railSidedMarginFits(o.railRight,o.right,o.railWidth,o.railClearance,slack)
        &&railSidedMarginFits(o.railBottom,o.bottom,o.railWidth,o.railClearance,slack)
        &&railSidedMarginFits(o.railTop,o.top,o.railWidth,o.railClearance,slack);
}
Result generate(const Entity& source,const Options& o,bool manufacturing) {
    if(!o.independent&&(o.rows<1||o.columns<1||o.rows>400||o.columns>400))fail("行列数需为 1–400，且总数不超过 400 PCS。");
    if(o.independent&&(!o.fixedPanel||o.placements.isEmpty()||o.placements.size()>400))fail("独立异形排布需固定 SET，且包含 1–400 个 PCS 位置。");
    for(double n:{o.gapX,o.gapY,o.pitchX,o.pitchY,o.rowOffset,o.minimumGap,o.panelWidth,o.panelHeight,o.left,o.right,o.bottom,o.top,o.railWidth,o.railClearance,o.bridgeWidth,o.tolerance})
        if(!std::isfinite(n)||std::abs(n)>1e6)fail("拼版参数不是有限有效数值或超过限制。");
    if(o.gapX<0||o.gapY<0||o.minimumGap<0||std::min({o.left,o.right,o.bottom,o.top,o.railClearance})<0)fail("间距/四边预留不能为负数；交错紧排请使用步距模式。");
    if(o.rotation%90!=0)fail("仅支持 0/90/180/270° 旋转；镜像需使用“PCS 左右 / 上下镜像”开关。");
    if(o.rails&&(o.railWidth<=0||o.railWidth<=2*o.tolerance))fail("工艺边宽度需大于两倍融合公差。");
    if(source.readOnly)fail("不能使用只读预览作为 PCS 模板。");
    if(o.tolerance<1e-6||o.tolerance>0.1)fail("融合公差需在 0.000001–0.1 mm 范围内。");
    contour::validate(source,o.tolerance);
    if(!std::isfinite(o.frameRadius)||o.frameRadius<0||o.frameRadius>10)fail("SET 外框圆角需为 0–10 mm。");
    if(o.aux.size()>200)fail("单个 SET 辅助图形最多 200 个，请减少数量。");
    for(const auto& f:o.aux){
        if(!geo::finite(f.position)||std::abs(f.position.x())>1e6||std::abs(f.position.y())>1e6)fail("辅助图形坐标无效。");
        if(!std::isfinite(f.size)||f.size<=0||f.size>1e4)fail("辅助图形半径 / 方块边长无效。");
        if(f.kind!=AuxFeature::Kind::ToolingHole&&f.kind!=AuxFeature::Kind::Fiducial&&f.kind!=AuxFeature::Kind::MarkSquare)fail("辅助图形类型无效。");
    }
    Result r;r.source=source;r.source.id=0;r.source.sourceKey.clear();r.source.sourceAttributes.clear();
    r.source.layer="PANEL_PCS";r.source.color={};r.source.widths.clear();r.source.constantWidth=0;
    auto original=contour::bounds(r.source);r.sourceOrigin=original.topLeft();r.source.translate(-original.topLeft());
    // Mirroring is applied about the PCS's own normalised frame, then the frame
    // is re-anchored. Internal contours follow the identical transform below, so
    // a mirrored template and its slots stay in the same coordinate system.
    if(o.mirrorX)r.source.mirror({0,0},{0,1});
    if(o.mirrorY)r.source.mirror({0,0},{1,0});
    const QPointF mirrorShift=contour::bounds(r.source).topLeft();
    if(o.mirrorX||o.mirrorY)r.source.translate(-mirrorShift);
    r.pcsBounds=contour::bounds(r.source);
    auto oriented=r.source;oriented.rotate({},o.rotation);auto box=contour::bounds(oriented);
    const QPointF orientedOrigin=box.topLeft();oriented.translate(-orientedOrigin);box=contour::bounds(oriented);
    // Internal slots / windows share the outer contour's normalisation and every
    // placement transform, so they repeat exactly with the PCS.
    QVector<Entity> innerNormalized,innerOriented;
    QVector<Entity> innerOriginal; // kept in the model frame for the slot checks
    QVector<QPainterPath> innerRegions;
    auto sourceRegion=contour::region(source,o.tolerance);
    qsizetype innerVertices=0;
    qint64 slotBudget=0;
    // The polygon test uses curves sampled at the requested tolerance. Require
    // a conservative margin as well as the analytic edge distance so touching
    // or near-boundary arcs cannot silently become separate cutting contours.
    const double slotBoundaryMargin=std::max(1e-8,2*o.tolerance);
    for(auto in:o.innerContours) {
        if(in.readOnly)fail("内部槽 / 窗口不能使用只读预览对象。");
        contour::validate(in,o.tolerance);
        if(in.area()>=r.source.area())fail("内部槽 / 窗口面积不小于 PCS 外轮廓，请确认选择正确。");
        auto ib=contour::bounds(in);
        if(ib.left()<original.left()-1e-6||ib.right()>original.right()+1e-6||ib.top()<original.top()-1e-6||ib.bottom()>original.bottom()+1e-6)
            fail("内部槽 / 窗口超出 PCS 外轮廓，请只选择同一单板的闭合轮廓。");
        in.id=0;in.sourceKey.clear();in.sourceAttributes.clear();in.color={};in.widths.clear();in.constantWidth=0;in.layer="PANEL_SLOT";
        auto region=contour::region(in,o.tolerance);
        slotBudget+=qint64(source.points.size())*in.points.size();
        if(slotBudget>10000000)fail("内部槽包含关系检查超过计算预算，请减少或简化轮廓。");
        // r.source has already been normalised; compare both contours in the
        // original coordinate system instead. PCS display widths do not define
        // the actual physical board boundary.
        auto originalOuter=source;
        auto edge=measure::gap(originalOuter,in);
        if(!edge||!region.subtracted(sourceRegion).isEmpty()||!sourceRegion.contains(region)||edge->edgeDistance<=slotBoundaryMargin)
            fail(QString("内部槽 / 窗口 %1 未完整位于 PCS 材料内部，或距外轮廓不大于 %2 mm；请检查凹口和边界。").arg(innerNormalized.size()+1).arg(value(slotBoundaryMargin,6)));
        for(int i=0;i<innerNormalized.size();++i){
            auto previous=innerOriginal[i];
            slotBudget+=qint64(previous.points.size())*in.points.size();
            if(slotBudget>10000000)fail("内部槽相互检查超过计算预算，请减少或简化轮廓。");
            auto separation=measure::gap(previous,in);
            if(!separation||innerRegions[i].intersects(region)||separation->edgeDistance<=slotBoundaryMargin)
                fail(QString("内部槽 / 窗口 %1 与 %2 重叠、包含、相接或间距不大于 %3 mm。").arg(i+1).arg(innerNormalized.size()+1).arg(value(slotBoundaryMargin,6)));
        }
        innerRegions.append(region);
        innerOriginal.append(in);
        in.translate(-original.topLeft());
        if(o.mirrorX)in.mirror({0,0},{0,1});
        if(o.mirrorY)in.mirror({0,0},{1,0});
        if(o.mirrorX||o.mirrorY)in.translate(-mirrorShift);
        innerVertices+=in.points.size();
        auto io_=in;io_.rotate({},o.rotation);io_.translate(-orientedOrigin);
        innerNormalized.append(in);innerOriented.append(io_);
    }
    r.inner=innerNormalized;
    // Arrayed original artwork follows exactly the outer contour's transform.
    // It is never validated as material: it is reference geometry that lets a
    // supplier-style panel stay readable without claiming to be manufacturable.
    if(o.sourceArtwork.size()>20000)fail("阵列原图图形超过 20000 个，请缩小选区。");
    QVector<Entity> artworkNormalized,artworkOriented;
    qsizetype artworkVertices=0;
    for(auto a:o.sourceArtwork) {
        for(auto p:a.points)if(!geo::finite(p))fail("阵列原图图形包含无效坐标。");
        for(double b:a.bulges)if(!std::isfinite(b))fail("阵列原图图形包含无效 bulge。");
        a.id=0;a.sourceKey.clear();a.sourceAttributes.clear();a.color={};a.widths.clear();a.constantWidth=0;
        // Not marked readOnly: DXF writing rejects read-only preview objects,
        // and this geometry is meant to be saved with the panel. Its layer name
        // and the in-drawing notice carry the "reference, not manufacturing"
        // meaning instead.
        a.layer="PANEL_ARTWORK";
        a.translate(-original.topLeft());
        if(o.mirrorX)a.mirror({0,0},{0,1});
        if(o.mirrorY)a.mirror({0,0},{1,0});
        if(o.mirrorX||o.mirrorY)a.translate(-mirrorShift);
        artworkVertices+=a.points.size();
        auto ao=a;ao.rotate({},o.rotation);ao.translate(-orientedOrigin);
        artworkNormalized.append(a);artworkOriented.append(ao);
    }
    double dx=o.explicitPitch?o.pitchX:box.width()+o.gapX,dy=o.explicitPitch?o.pitchY:box.height()+o.gapY;
    if(!o.independent&&(dx<=o.tolerance||dy<=o.tolerance))fail("阵列步距必须为正数。");
    r.rows=o.rows;r.columns=o.columns;
    if(o.fitCount&&!o.fixedPanel)fail("自动数量需启用固定大板。");
    if(o.fixedPanel) {
        double availableW=o.panelWidth-o.left-o.right,availableH=o.panelHeight-o.bottom-o.top;
        if(availableW<=0||availableH<=0)fail("固定大板尺寸小于四边预留。");
        if(o.fitCount&&!o.independent) {
            // Use the same tolerance as the final boundary check. A measured
            // 38.500758 mm outline at 40.5 pitch fits five rows in a declared
            // 200.5 mm SET within 0.001 mm; fit-count must not drop that last row
            // when generate(manual-count) already accepts it. The count is the
            // inverse of fitsWithin(size+(n-1)*pitch, available, tolerance); the
            // 1e-9 only guards division round-off, not a wider boundary.
            r.rows=int(std::clamp(std::floor((availableH-box.height()+o.tolerance)/dy+1+1e-9),0.,400.));
            double offset=r.rows>1?std::abs(o.rowOffset):0;
            r.columns=int(std::clamp(std::floor((availableW-box.width()-offset+o.tolerance)/dx+1+1e-9),0.,400.));
            if(r.rows<1||r.columns<1)fail("固定大板中无法容纳一个 PCS（已扣除边距和交错偏移）。");
        }
    }
    qint64 count=o.independent?o.placements.size():qint64(r.rows)*r.columns;
    if(count>400)fail("单次拼版最多 400 PCS，请减小数量。");
    if(count*(source.points.size()+innerVertices)>200000)fail("拼版超过 200000 个几何顶点，请减少 PCS 数量或整理外轮廓 / 内部槽。");
    // Artwork is reference geometry, so it gets its own larger vertex budget and
    // must never push the manufacturing geometry over its limit.
    if(count*artworkVertices>2000000)fail("阵列原图超过 2000000 个几何顶点，请减少 PCS 数量或关闭“阵列原图全部图形”。");
    auto placeInner=[&](const QVector<Entity>& base,bool flip,QPointF shift,QPointF grid) {
        QVector<Entity> out;out.reserve(base.size());
        for(auto e:base){if(flip){e.rotate({},180);e.translate(shift);}e.translate(grid);out.append(e);}
        return out;
    };
    if(o.independent) {
        r.rows=r.columns=0;
        for(const auto& p:o.placements){
            if(!geo::finite(p.offset)||std::abs(p.offset.x())>1e6||std::abs(p.offset.y())>1e6||p.rotation%90!=0||p.group<0)fail("PCS 独立位置、角度或组合编号无效；仅允许直角旋转，不镜像。");
            auto e=r.source;e.rotate({},p.rotation);QPointF anchor=p.offset-contour::bounds(e).topLeft();e.translate(anchor);
            auto b=contour::bounds(e);
            // Same fitsWithin rule as the regular-array boundary below: the old
            // 1e-8 hard edge was stricter than the fusion tolerance every other
            // boundary check uses. No synthetic test relies on rejecting an
            // intrusion between 1e-8 and tolerance; reference import keeps its
            // own 2e-6 rounding allowance for six-decimal UI coordinates.
            if(!fitsWithin(o.left,b.left(),o.tolerance)||!fitsWithin(b.right(),o.panelWidth-o.right,o.tolerance)||!fitsWithin(o.bottom,b.top(),o.tolerance)||!fitsWithin(b.bottom(),o.panelHeight-o.top,o.tolerance))fail("独立 PCS 超出 SET 工作区或侵入四边预留。");
            r.pcs.append(e);
            QVector<Entity> is;is.reserve(innerNormalized.size());
            for(auto in:innerNormalized){in.rotate({},p.rotation);in.translate(anchor);is.append(in);}
            r.inners.append(is);
            for(auto a:artworkNormalized){a.rotate({},p.rotation);a.translate(anchor);r.artwork.append(a);}
        }
    } else for(int row=0;row<r.rows;++row)for(int col=0;col<r.columns;++col) {
        auto e=oriented;
        bool flip=(o.alternateRows&&(row%2))!=(o.alternateColumns&&(col%2));QPointF shift{0,0};
        if(flip){e.rotate({},180);shift=-contour::bounds(e).topLeft();e.translate(shift);}
        QPointF grid{col*dx+(row%2?o.rowOffset:0),row*dy};e.translate(grid);r.pcs.append(e);
        r.inners.append(placeInner(innerOriented,flip,shift,grid));
        r.artwork+=placeInner(artworkOriented,flip,shift,grid);
    }
    QVector<QPointF> extrema;
    for(const auto& e:r.pcs){auto b=contour::bounds(e);extrema+={b.topLeft(),b.bottomRight()};}
    auto array=geo::bounds(extrema);
    double width=o.fixedPanel?o.panelWidth:array.width()+o.left+o.right;
    double height=o.fixedPanel?o.panelHeight:array.height()+o.bottom+o.top;
    if(!fitsWithin(array.width()+o.left+o.right,width,o.tolerance)||!fitsWithin(array.height()+o.bottom+o.top,height,o.tolerance))fail("PCS 阵列超出固定大板或侵入四边预留，请减少数量/步距。");
    QPointF position(o.left+(width-o.left-o.right-array.width())/2,o.bottom+(height-o.bottom-o.top-array.height())/2);
    // The array centring shift must move internal slots exactly like the outer.
    if(!o.independent){QPointF centering=position-array.topLeft();for(auto& e:r.pcs)e.translate(centering);
        for(auto& group:r.inners)for(auto& in:group)in.translate(centering);
        for(auto& a:r.artwork)a.translate(centering);}
    r.arrayBounds=o.independent?array:QRectF(position,array.size());r.panelBounds={0,0,width,height};
    if(o.frameRadius>std::min(width,height)/2-1e-9)fail("SET 外框圆角超过短边的一半，请减小圆角。");
    r.frame=roundedRectangle(r.panelBounds,"PANEL_FRAME",o.frameRadius);
    // Panel-level features are absolute SET coordinates. They are validated, and
    // optionally relocated, after the final PCS placement below.
    qsizetype sampledPoints=0;
    for(const auto& e:r.pcs){auto path=contour::region(e,o.tolerance);sampledPoints+=path.elementCount();if(sampledPoints>200000)fail("融合预览超过 200000 个离散顶点，请减少 PCS 数量或调整弦高公差。");r.regions.append(path);
        if(!o.rails&&o.frameRadius>0)for(auto p:e.outline(o.tolerance))if(!insideRoundedRectangle(p,r.panelBounds,o.frameRadius,o.tolerance))fail("PCS 超出 SET 圆角边界，请增加预留或减小圆角。");}
    r.minimumGap=std::numeric_limits<double>::infinity();
    qint64 pairBudget=0;
    for(int i=0;i<r.pcs.size();++i)for(int j=i+1;j<r.pcs.size();++j) {
        auto a=contour::bounds(r.pcs[i]),b=contour::bounds(r.pcs[j]);
        double lower=geo::boxGap(a,b);
        if(lower>r.minimumGap&&lower>=o.minimumGap)continue;
        pairBudget+=qint64(r.pcs[i].points.size())*r.pcs[j].points.size();
        if(pairBudget>10000000)fail("精确间距检查超过计算预算，请缩小拼版或简化外轮廓。");
        if(r.regions[i].intersects(r.regions[j]))fail(QString("PCS %1 与 %2 重叠或相接，请调整旋转、步距及交错偏移。").arg(i+1).arg(j+1));
        auto gap=measure::gap(r.pcs[i],r.pcs[j]);if(!gap)fail("无法计算 PCS 真实间距。");
        r.minimumGap=std::min(r.minimumGap,gap->edgeDistance);
        if(gap->edgeDistance+1e-8<o.minimumGap)fail(QString("PCS %1 / %2 实际净距 %3 mm，小于要求 %4 mm。").arg(i+1).arg(j+1).arg(value(gap->edgeDistance,6),value(o.minimumGap,6)));
    }
    if(r.pcs.size()==1)r.minimumGap=0;
    r.utilization=100*r.source.area()*r.pcs.size()/(width*height);
    // Tooling holes, fiducials and marks must keep the same physical clearance
    // as PCS parts, and must not touch each other. Automatic avoidance moves a
    // conflicting feature to the nearest legal position instead of rejecting the
    // verified PCS layout, which matches how holes are adjusted in practice.
    auto auxFits=[&](const Entity& a,const QPainterPath& region,const QVector<Entity>& accepted,const QVector<QPainterPath>& acceptedRegions) {
        auto box=contour::bounds(a);
        for(int j=0;j<r.pcs.size();++j) {
            if(geo::boxGap(box,contour::bounds(r.pcs[j]))<o.minimumGap) {
                if(r.regions[j].intersects(region))return false;
                auto gap=measure::gap(a,r.pcs[j]);if(!gap)return false;
                if(gap->edgeDistance+1e-8<o.minimumGap)return false;}}
        for(int j=0;j<accepted.size();++j) {
            if(geo::boxGap(box,contour::bounds(accepted[j]))<o.minimumGap) {
                if(acceptedRegions[j].intersects(region))return false;
                auto gap=measure::gap(a,accepted[j]);if(!gap)return false;
                if(gap->edgeDistance+1e-8<o.minimumGap)return false;}}
        return true;};
    auto insideFrame=[&](const Entity& a,QPointF centre,double margin) {
        if(!r.panelBounds.adjusted(margin,margin,-margin,-margin).contains(centre))return false;
        if(o.rails||o.frameRadius<=0)return true;
        if(a.kind==Kind::Circle)return insideRoundedRectangle(centre,r.panelBounds.adjusted(margin,margin,-margin,-margin),std::max(0.,o.frameRadius-margin));
        for(auto p:a.points)if(!insideRoundedRectangle(p,r.panelBounds,o.frameRadius))return false;
        return true;};
    qint64 relocationTries=0;
    for(const auto& f:o.aux) {
        double margin=auxMargin(f);
        if(2*margin>width||2*margin>height)fail(QString("辅助图形尺寸超过 SET 短边（%1 mm），请减小半径 / 边长。").arg(value(f.size,3)));
        Entity a=auxShape(f,f.position);
        if(!insideFrame(a,f.position,margin))fail(QString("辅助图形超出 SET 外框或圆角边界（边缘需留 %1 mm），请调整位置或尺寸。").arg(value(margin,3)));
        r.aux.append(a);
    }
    QVector<QPainterPath> builtRegions;for(const auto& a:r.aux)builtRegions.append(contour::region(a,o.tolerance));
    QVector<Entity> acceptedAux;QVector<QPainterPath> acceptedRegions;
    for(int i=0;i<o.aux.size();++i) {
        if(auxFits(r.aux[i],builtRegions[i],acceptedAux,acceptedRegions)){acceptedAux.append(r.aux[i]);acceptedRegions.append(builtRegions[i]);continue;}
        if(!o.auxAutoAvoid)fail(QString("辅助图形 %1 与 PCS 或其他辅助图形净距不足，请调整位置 / 尺寸，或启用“自动就近避让”。").arg(i+1));
        const auto& f=o.aux[i];double margin=auxMargin(f),step=std::clamp(f.size,0.5,2.);bool placed=false;
        for(double radius=step;radius<=20&&!placed;radius+=step) {
            int samples=std::max(8,int(2*geo::pi*radius/step));
            for(int s=0;s<samples&&!placed;++s) {
                if(++relocationTries>60000)break;
                double angle=2*geo::pi*s/samples;
                QPointF candidate=f.position+QPointF(std::cos(angle)*radius,std::sin(angle)*radius);
                Entity moved=auxShape(f,candidate);
                if(!insideFrame(moved,candidate,margin))continue;
                auto region=contour::region(moved,o.tolerance);
                if(!auxFits(moved,region,acceptedAux,acceptedRegions))continue;
                r.auxMoved.append({i+1,f.position,candidate});
                acceptedAux.append(moved);acceptedRegions.append(region);placed=true;}}
        if(!placed)fail(QString("辅助图形 %1 自动避让失败：20 mm 范围内没有满足 %2 mm 净距的位置，请调整排布或尺寸。").arg(i+1).arg(value(o.minimumGap,3)));
    }
    if(relocationTries>60000)fail("辅助图形自动避让超过搜索预算，请减少冲突图形数量或调整排布。");
    r.aux=acceptedAux;
    r.auxMinimumGap=std::numeric_limits<double>::infinity();
    QVector<QPainterPath> auxRegions;QVector<QRectF> auxBounds;
    for(const auto& a:r.aux){auto path=contour::region(a,o.tolerance);sampledPoints+=path.elementCount();if(sampledPoints>200000)fail("辅助图形及 PCS 超过 200000 个离散顶点，请减少数量或调整公差。");auxRegions.append(path);auxBounds.append(contour::bounds(a));}
    auto checkAuxBudget=[&](const Entity& a,const Entity& b){pairBudget+=qint64(a.points.size())*b.points.size();if(pairBudget>10000000)fail("辅助图形间距检查超过计算预算，请减少数量或简化轮廓。");};
    for(int i=0;i<r.aux.size();++i) {
        for(int j=0;j<r.pcs.size();++j) {
            double lower=geo::boxGap(auxBounds[i],contour::bounds(r.pcs[j]));
            if(lower>r.auxMinimumGap&&lower>=o.minimumGap)continue;
            checkAuxBudget(r.aux[i],r.pcs[j]);
            if(r.regions[j].intersects(auxRegions[i]))fail(QString("辅助图形 %1 与 PCS %2 重叠，请调整位置或尺寸。").arg(i+1).arg(j+1));
            auto gap=measure::gap(r.aux[i],r.pcs[j]);if(!gap)fail("无法计算辅助图形与 PCS 的间距。");
            r.auxMinimumGap=std::min(r.auxMinimumGap,gap->edgeDistance);
            if(gap->edgeDistance+1e-8<o.minimumGap)fail(QString("辅助图形 %1 与 PCS %2 实际净距 %3 mm，小于要求 %4 mm。").arg(i+1).arg(j+1).arg(value(gap->edgeDistance,6),value(o.minimumGap,6)));
        }
        for(int j=0;j<i;++j) {
            double lower=geo::boxGap(auxBounds[i],auxBounds[j]);if(lower>r.auxMinimumGap&&lower>=o.minimumGap)continue;
            checkAuxBudget(r.aux[i],r.aux[j]);
            if(auxRegions[i].intersects(auxRegions[j]))fail(QString("辅助图形 %1 / %2 重叠或包含，请调整位置或尺寸。").arg(i+1).arg(j+1));
            auto gap=measure::gap(r.aux[i],r.aux[j]);if(!gap)fail("无法计算辅助图形之间的间距。");
            r.auxMinimumGap=std::min(r.auxMinimumGap,gap->edgeDistance);
            if(gap->edgeDistance+1e-8<o.minimumGap)fail(QString("辅助图形 %1 / %2 实际净距 %3 mm，小于要求 %4 mm。").arg(i+1).arg(j+1).arg(value(gap->edgeDistance,6),value(o.minimumGap,6)));
        }
    }
    if(o.aux.isEmpty())r.auxMinimumGap=0;
    else {
        for(const auto& move:r.auxMoved)
            r.warnings.append(QString("辅助图形 %1 自动避让：(%2, %3) → (%4, %5)，移动 %6 mm。").arg(move.index)
                .arg(value(move.from.x(),3),value(move.from.y(),3),value(move.to.x(),3),value(move.to.y(),3),value(geo::length(move.from,move.to),3)));
        r.warnings.append(QString("已校验 %1 个辅助图形（其中 %2 个自动移动），实测最小净距 %3 mm；定位孔 / 标记孔未包含钻孔、镀孔与电气禁布规则。").arg(o.aux.size()).arg(r.auxMoved.size()).arg(value(r.auxMinimumGap,3)));
    }
    if(!manufacturing)return r; // Planning ranks validated PCS layouts, without expensive rail/bridge union.
    if(o.rails) {
        double rw=o.railWidth;
        if(!railMarginsFit(o,o.tolerance))fail("带工艺边那一边的预留必须覆盖工艺边宽度 + PCS 到工艺边净距。");
        if(o.railLeft&&o.railRight&&width<=2*rw)fail("左右工艺边宽度之和超过大板宽度。");
        if(o.railTop&&o.railBottom&&height<=2*rw)fail("上下工艺边宽度之和超过大板高度。");
        // A rail spans the whole side it belongs to and is shortened only where
        // a perpendicular rail already occupies that corner, so a panel with
        // left/right rails alone gets two full-height strips.
        double y0=o.railBottom?rw:0,y1=o.railTop?height-rw:height;
        QVector<Entity> list;
        if(o.railBottom)list.append(rectangle({0,0,width,rw},"PANEL_RAIL"));
        if(o.railTop)list.append(rectangle({0,height-rw,width,rw},"PANEL_RAIL"));
        if(o.railLeft)list.append(rectangle({0,y0,rw,y1-y0},"PANEL_RAIL"));
        if(o.railRight)list.append(rectangle({width-rw,y0,rw,y1-y0},"PANEL_RAIL"));
        if(list.isEmpty())fail("已启用工艺边但四条边都被取消，请至少保留一条边。");
        r.rails=list;
    }
    QVector<Entity> shapes=r.pcs;shapes+=r.rails;
    QVector<QPainterPath> regions=r.regions;
    for(const auto& e:r.rails)regions.append(contour::region(e,o.tolerance));
    QVector<int> parent(shapes.size());for(int i=0;i<parent.size();++i)parent[i]=i;
    auto root=[&](int i){while(parent[i]!=i)i=parent[i];return i;};
    auto unite=[&](int a,int b){parent[root(a)]=root(b);};
    // Rail pieces that actually meet form one frame; rails on opposite sides
    // with no perpendicular rail between them stay separate groups, so an
    // unconnected PCS is still reported honestly.
    for(int i=r.pcs.size();i<shapes.size();++i)for(int j=i+1;j<shapes.size();++j)
        if(geo::boxGap(contour::bounds(shapes[i]),contour::bounds(shapes[j]))<=4*o.tolerance)unite(i,j);
    // Check proposed bridges against slots and auxiliary features before they
    // join material. The configured minimumGap is also the bridge-to-feature
    // clearance; it is a geometric rule, not a substitute for a DFM review.
    QVector<Entity> bridgeObstacles=r.aux;QVector<QPainterPath> bridgeObstacleRegions=auxRegions;
    QVector<QString> obstacleNames;for(int i=0;i<r.aux.size();++i)obstacleNames.append(QString("辅助图形 %1").arg(i+1));
    for(int i=0;i<r.inners.size();++i)for(int j=0;j<r.inners[i].size();++j){
        bridgeObstacles.append(r.inners[i][j]);bridgeObstacleRegions.append(contour::region(r.inners[i][j],o.tolerance));
        obstacleNames.append(QString("PCS %1 内部槽 %2").arg(i+1).arg(j+1));
    }
    auto bridgeConflict=[&](const Entity& bridge,const QPainterPath& path)->QString {
        auto box=contour::bounds(bridge);
        for(int i=0;i<bridgeObstacles.size();++i){
            const auto& obstacle=bridgeObstacles[i];
            if(geo::boxGap(box,contour::bounds(obstacle))>o.minimumGap+1e-8)continue;
            pairBudget+=qint64(bridge.points.size())*std::max<qsizetype>(1,obstacle.points.size());
            if(pairBudget>10000000)fail("连接筋与孔槽的间距检查超过计算预算，请减少图形数量或简化轮廓。");
            if(path.intersects(bridgeObstacleRegions[i]))return obstacleNames[i]+"发生重叠";
            auto gap=measure::gap(bridge,obstacle);
            if(!gap)fail("无法计算连接筋与孔槽的间距。");
            if(gap->edgeDistance<=1e-8||gap->edgeDistance+1e-8<o.minimumGap)
                return QString("%1 净距 %2 mm，小于要求 %3 mm 或相接").arg(obstacleNames[i],value(gap->edgeDistance,6),value(o.minimumGap,6));
        }
        return {};
    };
    int skippedAutomatic=0;
    auto addBridge=[&](Bridge bridge,bool automatic) {
        auto e=bridgeShape(bridge,o.tolerance,o.bridgeWaist);auto path=contour::region(e,o.tolerance);
        if(!r.panelBounds.adjusted(-o.tolerance,-o.tolerance,o.tolerance,o.tolerance).contains(path.boundingRect())) {
            // A shortest contact can lie at an exposed board corner: widening
            // it into a tab would protrude past SET. An automatic suggestion
            // must be skipped, not invalidate an otherwise feasible layout.
            if(automatic){++skippedAutomatic;return false;}
            fail("连接筋超出 SET 外边界，请调整端点或筋宽。");
        }
        auto conflict=bridgeConflict(e,path);
        if(!conflict.isEmpty()){
            if(automatic){++skippedAutomatic;return false;}
            fail("手动连接筋与"+conflict+"；请调整筋位或孔槽位置。");
        }
        QVector<int> contacts;bool endpointA=false,endpointB=false;
        for(int i=0;i<shapes.size();++i) {
            auto onMaterial=[&](QPointF p){if(regions[i].contains(p))return true;Entity probe;probe.kind=Kind::Circle;probe.points={p};probe.radius=o.tolerance*2;return regions[i].intersects(contour::region(probe,o.tolerance/4));};
            endpointA|=onMaterial(bridge.a);
            endpointB|=onMaterial(bridge.b);
            if(regions[i].intersects(path))contacts.append(i);
        }
        if(contacts.size()<2||(!automatic&&(!endpointA||!endpointB)))fail("连接筋没有有效连接两个 PCS / 工艺边，请把端点放到实际轮廓内或边界上。");
        bool distinct=false;for(int i:contacts)if(root(i)!=root(contacts.first()))distinct=true;
        if(!automatic&&!distinct)r.warnings.append("一条手动连接筋连接到已连通区域，请确认是否需要。");
        for(int i:contacts)unite(contacts.first(),i);
        r.bridges.append(e);r.bridgeDefinitions.append(bridge);return true;
    };
    if(o.bridges.size()>1000)fail("手动连接筋超过 1000 条，请减少数量。");
    for(const auto& bridge:o.bridges)addBridge(bridge,false);
    if(o.automaticBridges&&o.rails) {
        struct Candidate{int a,b;measure::Gap gap;};QVector<Candidate> candidates;
        for(int i=0;i<shapes.size();++i)for(int j=i+1;j<shapes.size();++j) {
            if(i>=r.pcs.size()&&j>=r.pcs.size())continue;
            // Minimum-distance spanning tree only needs neighbouring PCS; all rails stay candidates.
            if(j<r.pcs.size()&&!o.independent) {
                int rowI=i/r.columns,colI=i%r.columns,rowJ=j/r.columns,colJ=j%r.columns;
                if(std::abs(rowI-rowJ)>1||std::abs(colI-colJ)>1)continue;
            }
            if(o.independent&&j<r.pcs.size()&&geo::boxGap(contour::bounds(shapes[i]),contour::bounds(shapes[j]))>std::max(r.pcsBounds.width(),r.pcsBounds.height())*1.5)continue;
            pairBudget+=qint64(shapes[i].points.size())*shapes[j].points.size();
            if(pairBudget>10000000)fail("连接筋建议超过计算预算，请减少数量/简化轮廓或手动放置连接筋。");
            auto gap=measure::gap(shapes[i],shapes[j]);if(!gap)continue;
            // Regions that already meet need no bridge: a zero-length tab is
            // invalid geometry, and the two pieces are one material group.
            // This is how a PCS abutting its process rail is fixed.
            if(gap->edgeDistance<=4*o.tolerance||geo::length(gap->a,gap->b)<=4*o.tolerance) {
                unite(i,j);continue;
            }
            candidates.append({i,j,*gap});
        }
        std::sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b){return a.gap.edgeDistance<b.gap.edgeDistance;});
        for(const auto& c:candidates)if(root(c.a)!=root(c.b))addBridge({c.gap.a,c.gap.b,o.bridgeWidth},true);
    }
    if(skippedAutomatic)r.warnings.append(QString("已跳过 %1 条超出 SET 或与辅助图形 / 内部槽冲突的自动连接筋候选；需复核连接方式。").arg(skippedAutomatic));
    if(o.rails&&!r.rails.isEmpty())for(int i=0;i<r.pcs.size();++i) {
        // Any rail counts: a panel with left/right rails only has two separate
        // rail groups, and a PCS joined to either one is connected.
        bool joined=false;for(int j=r.pcs.size();j<shapes.size();++j)if(root(i)==root(j)){joined=true;break;}
        if(!joined){r.warnings.append("存在未连接工艺边的 PCS；融合图不代表一体框架，请增加连接筋。");break;}
    }
    QPainterPath material;
    for(const auto& path:regions)material=material.isEmpty()?path:material.united(path);
    for(const auto& e:r.bridges)material=material.united(contour::region(e,o.tolerance));
    // Internal slots are voids: subtract them so the fused boundary keeps real
    // inner processing windows instead of silently filling them.
    QPainterPath slotPaths;
    for(const auto& group:r.inners)for(const auto& in:group)slotPaths=slotPaths.united(contour::region(in,o.tolerance));
    if(!slotPaths.isEmpty())material=material.subtracted(slotPaths);
    r.fused=contour::boundaries(material,o.tolerance);
    for(auto& e:r.fused)e.layer="PANEL_FUSED";
    r.utilization=100*r.source.area()*r.pcs.size()/(width*height);
    if(!o.innerContours.isEmpty())r.warnings.append(QString("已按 %1 条内部闭合槽 / 窗口扣除融合材料；重叠与净距仍只按 PCS 外轮廓计算。").arg(o.innerContours.size()));
    r.warnings.append(QString("融合边界为折线近似，圆弧弦高公差 %1 mm；PCS 参考外形保留真实圆弧。").arg(value(o.tolerance,6)));
    r.warnings.append("仅完成当前输入条件下的二维几何检查，不代表生产工艺合格；铜层、补强、刀路、连接强度及设备要求须由工程人员复核。");
    return r;
}
OptimizeResult optimize(const Entity& source,const Options& base,const std::function<bool()>& cancelled,int maxCandidates,int maxMilliseconds) {
    if(base.independent)fail("当前为独立异形排布，请切回规则阵列再进行阵列优化，或使用异形套排。");
    if(!base.fixedPanel||base.panelWidth<=0||base.panelHeight<=0)fail("请先启用固定 SET 并输入尺寸，自动优化以该尺寸为约束。");
    if(!base.bridges.isEmpty())fail("自动优化不能复用手动连接筋，请先清空并在优化后重新放置。");
    if(maxCandidates<1||maxCandidates>100000||maxMilliseconds<1||maxMilliseconds>120000)fail("自动优化预算无效。");
    contour::validate(source,base.tolerance);
    double availableW=base.panelWidth-base.left-base.right,availableH=base.panelHeight-base.bottom-base.top;
    if(availableW<=0||availableH<=0)fail("固定 SET 的四边预留超过 SET 尺寸。");
    struct Candidate { Options options; int count; double occupied; };
    double bestOccupied=std::numeric_limits<double>::infinity();
    QVector<Candidate> proposals;QSet<QString> seen;OptimizeResult out;QElapsedTimer timer;timer.start();
    QString firstRejection;
    double area=source.area();
    const int maxPieces=int(std::clamp(std::floor(availableW*availableH/std::max(area,1e-12)+1e-8),1.,400.));
    auto stopped=[&](){if(cancelled&&cancelled()){out.cancelled=true;return true;}if(timer.elapsed()>=maxMilliseconds){out.truncated=true;return true;}return false;};
    constexpr qsizetype maxProposals=60000;
    auto add=[&](int angle,int rows,int cols,bool ar,bool ac,double dx,double dy,double offset,double w,double h) {
        if(proposals.size()>=maxProposals){out.truncated=true;return;}
        if(rows<1||cols<1||rows*cols>maxPieces||dx<=base.tolerance||dy<=base.tolerance)return;
        double usedW=w+(cols-1)*dx+(rows>1?std::abs(offset):0),usedH=h+(rows-1)*dy;
        if(usedW>availableW+1e-8||usedH>availableH+1e-8)return;
        QString key=QString("%1:%2:%3:%4:%5:%6:%7:%8").arg(angle).arg(rows).arg(cols).arg(ar).arg(ac).arg(value(dx,6),value(dy,6),value(offset,6));
        if(seen.contains(key))return;
        seen.insert(key);
        Options o=base;o.rotation=angle;o.rows=rows;o.columns=cols;o.fitCount=false;o.explicitPitch=true;o.pitchX=dx;o.pitchY=dy;o.alternateRows=ar;o.alternateColumns=ac;o.rowOffset=offset;o.bridges.clear();
        proposals.append({o,rows*cols,usedW*usedH});
    };
    // Always retain an actual verified fallback, including the user's current
    // layout; high-count infeasible proposals must not exhaust the whole budget.
    auto verify=[&](const Options& o) {
        if(stopped()||out.considered>=maxCandidates)return;
        ++out.considered;
        try{if(stopped())return;auto manufactured=generate(source,o,true);double occupied=manufactured.arrayBounds.width()*manufactured.arrayBounds.height();if(manufactured.pcs.size()>out.pieces||(manufactured.pcs.size()==out.pieces&&occupied+1e-7<bestOccupied)){out.options=o;out.options.rows=manufactured.rows;out.options.columns=manufactured.columns;out.options.fitCount=false;out.pieces=manufactured.pcs.size();bestOccupied=occupied;}}
        catch(const std::exception& e){++out.rejected;if(firstRejection.isEmpty())firstRejection=QString::fromUtf8(e.what());}
    };
    if(!base.fitCount)verify(base);
    for(int angle:{0,90,180,270}){
        Options ordinary=base;ordinary.rotation=angle;ordinary.fitCount=true;ordinary.explicitPitch=false;ordinary.alternateRows=ordinary.alternateColumns=false;ordinary.rowOffset=0;ordinary.gapX=std::max(base.gapX,base.minimumGap);ordinary.gapY=std::max(base.gapY,base.minimumGap);ordinary.bridges.clear();verify(ordinary);
    }
    if(!base.fitCount&&base.rows>0&&base.columns>0) {
        for(int angle:{0,90,180,270}){
            auto oriented=source;oriented.rotate({},angle);auto box=contour::bounds(oriented);
            double w=box.width(),h=box.height();
            QVector<double> fx{0.25,0.35,0.45,0.55,0.65,0.75,0.85,0.95};auto fy=fx;
            if(base.columns>1)for(double slack:{0.001,0.1,0.4,1.})fx.append(std::clamp((availableW-w)/(base.columns-1)/w-slack/w,0.01,1.5));
            if(base.rows>1)for(double slack:{0.001,0.1,0.4,1.})fy.append(std::clamp((availableH-h)/(base.rows-1)/h-slack/h,0.01,1.5));
            for(int mode=1;mode<4;++mode)for(double f:(mode==1?fy:fx)) {
                if(stopped()||out.considered>=maxCandidates)break;
                Options o=base;o.rotation=angle;o.fitCount=false;o.explicitPitch=true;o.bridges.clear();
                o.alternateRows=mode==1||mode==3;o.alternateColumns=mode==2||mode==3;
                o.pitchX=mode==1?w+std::max(base.gapX,base.minimumGap):w*f;
                o.pitchY=mode==2?h+std::max(base.gapY,base.minimumGap):h*f;
                o.rowOffset=0;verify(o);
            }
        }
    }
    // Also try a larger grid with one axis still in ordinary safe spacing;
    // this reaches common pairwise nesting without spending the whole search
    // budget on impossible two-axis overlaps.
    for(int angle:{0,90,180,270}){
        auto oriented=source;oriented.rotate({},angle);auto box=contour::bounds(oriented);double w=box.width(),h=box.height();
        if(w<=base.tolerance||h<=base.tolerance)continue;
        if(w>availableW||h>availableH)continue;
        for(int mode=1;mode<=2;++mode)for(double f:{0.25,0.35,0.45,0.55,0.65,0.75,0.85,0.95}) {
            if(stopped()||out.considered>=maxCandidates)break;
            Options o=base;o.rotation=angle;o.fitCount=true;o.explicitPitch=true;o.bridges.clear();o.rowOffset=0;
            o.alternateRows=mode==1;o.alternateColumns=mode==2;
            o.pitchX=mode==1?w+std::max(base.gapX,base.minimumGap):w*f;
            o.pitchY=mode==2?h+std::max(base.gapY,base.minimumGap):h*f;
            verify(o);
            int outerRows=int(std::clamp(std::floor((availableH-h)/(h+std::max(base.gapY,base.minimumGap))+1),0.,400.));
            int outerCols=int(std::clamp(std::floor((availableW-w)/(w+std::max(base.gapX,base.minimumGap))+1),0.,400.));
            o.fitCount=false;
            if(mode==1){o.columns=outerCols;o.rows=int(std::clamp(std::floor((availableH-h)/o.pitchY+1),0.,400.));}
            else{o.rows=outerRows;o.columns=int(std::clamp(std::floor((availableW-w)/o.pitchX+1),0.,400.));}
            while(o.rows>0&&o.columns>0&&qint64(o.rows)*o.columns>400){if(mode==1)--o.rows;else --o.columns;}
            if(o.rows>0&&o.columns>0)verify(o);
        }
    }
    // Candidate pitches cover tight nesting and coarse row offsets, including
    // half-pitch staggering. The geometry validator is authoritative.
    for(int angle:{0,90,180,270}) {
        if(stopped())break;
        auto oriented=source;oriented.rotate({},angle);auto box=contour::bounds(oriented);double w=box.width(),h=box.height();
        if(w<=base.tolerance||h<=base.tolerance||w>availableW+1e-8||h>availableH+1e-8)continue;
        QVector<double> xs,ys;
        for(double f:{0.25,0.35,0.45,0.55,0.65,0.75,0.85,0.95}){xs.append(w*f+base.minimumGap);ys.append(h*f+base.minimumGap);}
        xs.append(w+std::max(base.gapX,base.minimumGap));ys.append(h+std::max(base.gapY,base.minimumGap));
        for(double dx:xs)for(double dy:ys)for(int mode=0;mode<4;++mode) {
            if(stopped()||proposals.size()>=maxProposals){out.truncated=true;break;}
            bool ar=mode==1||mode==3,ac=mode==2||mode==3;
            for(double factor:{0.,0.25,0.5,-0.25,-0.5}) {
                double offset=dx*factor;
                int rows=int(std::clamp(std::floor((availableH-h)/dy+1+1e-9),0.,400.));
                int cols=int(std::clamp(std::floor((availableW-w-(rows>1?std::abs(offset):0))/dx+1+1e-9),0.,400.));
                if(rows<1||cols<1)continue;
                // Explore each feasible row count, deriving the highest possible
                // column count under the area / safety budget; not user row limits.
                for(int r=1;r<=rows&&proposals.size()<maxProposals;++r){double maxColumns=std::floor((availableW-w-(r>1?std::abs(offset):0))/dx+1+1e-9);int c=std::min(int(std::clamp(maxColumns,0.,400.)),maxPieces/r);add(angle,r,c,ar,ac,dx,dy,offset,w,h);
                    // Geometry can reject a maximum column count while a smaller
                    // count remains feasible; don't discard all such candidates.
                    if(c>1)add(angle,r,c-1,ar,ac,dx,dy,offset,w,h);}
            }
        }
    }
    if(out.cancelled)return out;
    auto nestingScore=[](const Candidate& c){
        return (c.options.alternateRows||c.options.alternateColumns?2:0)+(std::abs(c.options.rowOffset)>1e-9?1:0);
    };
    std::stable_sort(proposals.begin(),proposals.end(),[&](const Candidate& a,const Candidate& b){if(a.count!=b.count)return a.count<b.count;int x=nestingScore(a),y=nestingScore(b);if(x!=y)return x>y;return a.occupied>b.occupied;});
    // Ascending counts find practical improvements before spending the budget on
    // aggressive upper-bound layouts that are usually geometrically impossible.
    for(const auto& candidate:proposals){
        if(stopped())break;
        if(out.considered>=maxCandidates){out.truncated=true;break;}
        if(candidate.count<=out.pieces)continue;
        verify(candidate.options);
    }
    if(out.cancelled)out.message="搜索已取消，未应用结果。";
    else if(out.pieces)out.message=QString("自动优化：%1 PCS；校验 %2 个候选，拒绝 %3 个。%4有限候选搜索，不保证全局最优；%5连接筋需复核。%6")
        .arg(out.pieces).arg(out.considered).arg(out.rejected).arg(out.truncated?"达到搜索预算，未穷举。":"")
        .arg(out.options.mirrorX||out.options.mirrorY?"已按镜像模板（制造方向已反转，需工程确认）：":"未镜像，")
        .arg(out.options.automaticBridges?"":"自动连接筋已关闭，需手动确认 PCS 固定方式。");
    else out.message=QString("未找到已验证可行方案（校验 %1 个）。%2请检查 SET 尺寸、预留、净距和工艺边。")
        .arg(out.considered).arg(out.truncated?"达到搜索预算，未穷举。":"");
    if(!out.pieces&&!firstRejection.isEmpty())out.message+="\n首个方案校验失败："+firstRejection;
    return out;
}
Document drawing(const Result& r,const Options& o,bool fused,bool dimensions,bool reference,double visualOffset,bool artwork,const DimensionOffsets& dimOffsets) {
    if(!std::isfinite(visualOffset)||visualOffset<0||visualOffset>10)fail("显示参考线偏置距离必须为 0–10 mm。");
    Document d;d.units=4;d.title="PCB-FPC 拼版";
    for(auto [name,color]:QVector<QPair<QString,QString>>{{"PANEL_PCS","#56d9bd"},{"PANEL_SLOT","#8196a6"},{"PANEL_RAIL","#ffce73"},{"PANEL_BRIDGE","#e59cff"},{"PANEL_FUSED","#56d9bd"},
            {"PANEL_TOOLING","#ff5555"},{"PANEL_FIDUCIAL","#7ea7ff"},{"PANEL_MARK","#c4b5fd"},
            {"PANEL_REFERENCE","#8196a6"},{"PANEL_FRAME","#e0bd52"},{"PANEL_DIM_PCS","#c4b5fd"},{"PANEL_DIM_ARRAY","#8fc8e8"},{"PANEL_DIM_SET","#ffce73"},{"PANEL_INFO","#8fc8e8"},{"PANEL_PLACEMENT","#8196a6"},
            {"PANEL_ARTWORK","#6bd6a4"}})
        d.layers.insert(name,Layer{name,QColor(color)});
    auto add=[&](const QVector<Entity>& list){for(auto e:list){e.id=0;e.sourceKey.clear();e.sourceAttributes.clear();d.load(e);}};
    QVector<Entity> inners;for(const auto& list:r.inners)inners+=list;
    // Aux features are separate production references, not copper: keep them in
    // both design and fused output, and never merge them into the fused outline.
    if(fused)add(r.fused);else{add(r.pcs);add(inners);add(r.rails);add(r.bridges);}
    if(!o.rails&&r.frame.points.size())d.load(r.frame);
    add(r.aux);
    // Arrayed original geometry is reference only: it is never part of the
    // fused boundary and never drives spacing, rails or bridges. The notice is
    // written into the drawing so a recipient sees it even with layer names
    // hidden in another CAD application.
    if(artwork&&!r.artwork.isEmpty()) {
        add(r.artwork);
        Entity notice;notice.kind=Kind::Text;notice.layer="PANEL_INFO";
        notice.height=std::clamp(std::min(r.panelBounds.width(),r.panelBounds.height())/100,0.5,1.5);
        notice.points={{r.panelBounds.left(),r.panelBounds.bottom()-notice.height*3}};
        notice.text=QString("PANEL_ARTWORK = ARRAYED ORIGINAL GEOMETRY, REFERENCE ONLY, NOT GERBER / CUT DATA (%1 PLACEMENTS)").arg(r.pcs.size());
        d.load(notice);
    }
    if(fused&&reference){auto list=r.pcs;for(auto& e:list)e.layer="PANEL_REFERENCE";list+=inners;add(list);}
    if(visualOffset>0) {
        if(r.pcs.isEmpty()||(!o.independent&&r.columns<1)||(o.independent&&o.placements.size()!=r.pcs.size()))fail("参考线缺少有效的 PCS 放置数据。");
        // This is deliberately separate from PCS and fused/cutter geometry.
        // A rounded stroke supplies a visually useful approximation; it does not
        // reproduce the supplier's drawings or define the manufacturing path.
        auto offsets=contour::previewOuterOffset(r.source,visualOffset,o.tolerance);
        d.layers.insert("PANEL_VISUAL_OFFSET_NOT_FOR_CUT",Layer{"PANEL_VISUAL_OFFSET_NOT_FOR_CUT",QColor("#ff9b52")});
        // Also put the warning in the drawing itself so a recipient sees it
        // even when the layer names are hidden in another CAD application.
        Entity warning;warning.kind=Kind::Text;warning.layer="PANEL_VISUAL_OFFSET_NOT_FOR_CUT";warning.height=std::clamp(std::min(r.panelBounds.width(),r.panelBounds.height())/100,0.5,1.5);
        warning.points={{r.panelBounds.left(),r.panelBounds.bottom()+warning.height*2}};warning.text="VISUAL OFFSET REFERENCE ONLY - NOT A CUTTING PATH";d.load(warning);
        qint64 vertices=0;
        // Visual offset reference must never invade another PCS's material (plus
        // the required clearance): interlocked pairs otherwise show crossing
        // reference lines that read as PCS overlap.
        QPainterPath all;for(const auto& reg:r.regions)all=all.united(reg);
        // Dilate the union once; per-PCS exclusion = dilatedAll - dilatedOwn, i.e.
        // neighbours' material + clearance without the own ring (avoids an O(N^2)
        // whole-panel boolean per PCS, which caused preview/output lag).
        auto dilatedAll=contour::dilateRegion(all,o.minimumGap);
        for(int i=0;i<r.pcs.size();++i) {
            int angle=o.rotation;
            if(o.independent)angle=o.placements.value(i).rotation;
            else {int row=i/r.columns,col=i%r.columns;if((o.alternateRows&&(row%2))!=(o.alternateColumns&&(col%2)))angle+=180;}
            auto rotated=r.source;rotated.rotate({},angle);auto delta=contour::bounds(r.pcs[i]).topLeft()-contour::bounds(rotated).topLeft();
            QVector<Entity> placed;
            for(auto offset:offsets){offset.rotate({},angle);offset.translate(delta);placed.append(offset);}
            auto exclusion=dilatedAll.subtracted(contour::dilateRegion(r.regions[i],o.minimumGap));
            auto clipped=contour::clipOffsetByExclusion(placed,exclusion,r.regions,o.tolerance);
            for(auto offset:clipped){vertices+=offset.points.size();if(vertices>200000)fail("输出参考偏置线超过顶点预算；请减小拼版数量。");
                offset.id=0;offset.sourceKey.clear();offset.sourceAttributes.clear();offset.layer="PANEL_VISUAL_OFFSET_NOT_FOR_CUT";d.load(offset);}
        }
    }
    if(o.independent&&dimensions)for(int i=0;i<o.placements.size();++i){const auto& p=o.placements[i];Entity label;label.kind=Kind::Text;label.layer="PANEL_PLACEMENT";label.height=std::clamp(std::min(r.pcsBounds.width(),r.pcsBounds.height())/25,0.5,1.5);label.points={contour::bounds(r.pcs[i]).center()};label.text=QString("%1 [%2 deg] %3").arg(i+1).arg(p.rotation).arg(p.group?QString("PAIR %1").arg(p.group):QString("SINGLE"));d.load(label);}
    if(dimensions) {
        double h=std::clamp(std::min(r.panelBounds.width(),r.panelBounds.height())/30,1.2,3.0);
        auto dims=[&](QRectF box,QString layer,QString prefix,double offset,bool verticalOnLeft=false) {
            Entity x;x.kind=Kind::Dimension;x.layer=layer;x.dimensionFormat=1;x.dimensionPrecision=o.precision;x.height=h;x.text=prefix+" <>";
            x.points={box.topLeft(),box.topRight(),box.topLeft()+QPointF(box.width()/2,-offset)};d.load(x);
            x.points=verticalOnLeft?QVector<QPointF>{box.topLeft(),box.bottomLeft(),box.topLeft()+QPointF(-offset,box.height()/2)}
                                   :QVector<QPointF>{box.topRight(),box.bottomRight(),box.topRight()+QPointF(offset,box.height()/2)};d.load(x);
        };
        dims(contour::bounds(r.pcs.first()),"PANEL_DIM_PCS","PCS",dimOffsets.pcs>0?dimOffsets.pcs:h*3,true);
        dims(r.arrayBounds,"PANEL_DIM_ARRAY","ARRAY",dimOffsets.array>0?dimOffsets.array:h*6);
        dims(r.panelBounds,"PANEL_DIM_SET","SET",dimOffsets.set>0?dimOffsets.set:h*10);
        Entity info;info.kind=Kind::Text;info.layer="PANEL_INFO";info.height=h;info.points={{0,r.panelBounds.height()+h*3}};
        QString mirror=o.mirrorX&&o.mirrorY?"MIRROR X + Y - REVIEW MANUFACTURING DIRECTION":
            o.mirrorX?"MIRROR X - REVIEW MANUFACTURING DIRECTION":o.mirrorY?"MIRROR Y - REVIEW MANUFACTURING DIRECTION":"NO MIRROR";
        info.text=o.independent?QString("INDEPENDENT NESTED %1 PCS / SET; mm; min gap %2; PCS outline area %3%; %4").arg(r.pcs.size()).arg(value(r.minimumGap,3),value(r.utilization,2),mirror):
            QString("%1 ROW x %2 COL = %3 PCS / SET; mm; min gap %4; PCS area utilization %5%; ROT %6 deg%7; %8")
            .arg(r.rows).arg(r.columns).arg(r.pcs.size()).arg(value(r.minimumGap,3),value(r.utilization,2)).arg(o.rotation).arg(o.alternateRows||o.alternateColumns?" / alternating +180":"").arg(mirror);d.load(info);
    }
    d.currentLayer=fused?"PANEL_FUSED":"PANEL_PCS";d.markUnsaved();return d;
}
}
