#include "FpcMaterialPlanner.h"
#include "core/ContourOperations.h"
#include "core/Editing.h"
#include "core/SpatialIndex.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <QElapsedTimer>

namespace cad::engineering::fpc {
namespace {
void fail(QString text){throw std::runtime_error(text.toUtf8().constData());}
constexpr int maxSets=10000;
qint64 multiply(qint64 a,qint64 b) {
    if(a<0||b<0||(a&&b>std::numeric_limits<qint64>::max()/a))fail("数量计算溢出，请减少订单/材料数量。");
    return a*b;
}
qint64 floorCount(long double value) {
    if(!std::isfinite(value)||value<0||value>1e15L)fail("出货数量超出支持范围。");
    return qint64(std::floor(value+1e-9L));
}
void validateMaterial(const Material& m) {
    for(double v:{m.width,m.height,m.left,m.right,m.bottom,m.top,m.gapX,m.gapY,m.yieldPercent})if(!std::isfinite(v))fail("材料参数必须是有限数值。");
    if(m.width<=0||m.height<=0||std::max(m.width,m.height)>100000)fail("软板材料长宽需为正数且不超过 100000 mm。");
    if(std::min({m.left,m.right,m.bottom,m.top,m.gapX,m.gapY})<0)fail("材料边距及 SET 间距不能为负。");
    if(m.order<0||m.availablePanels<0||m.order>1000000000LL||m.availablePanels>1000000000LL)fail("订单/材料张数需为 0–10 亿。");
    if(m.yieldPercent<=0||m.yieldPercent>100)fail("预计良率需大于 0 且不超过 100%。");
    if(m.width-m.left-m.right<=0||m.height-m.bottom-m.top<=0)fail("材料尺寸小于四边预留，工作区域为空。");
}
void validateSet(const SetSpec& s) {
    for(double v:{s.width,s.height,s.unitArea,s.left,s.right,s.bottom,s.top})if(!std::isfinite(v))fail("SET 参数必须是有限数值。");
    if(s.width<=0||s.height<=0||s.units<1||s.units>100000||s.unitArea<0||std::min({s.left,s.right,s.bottom,s.top})<0)fail("SET 长宽、PCS 数量、面积或工艺边无效。");
    if(s.width-s.left-s.right<=0||s.height-s.bottom-s.top<=0)fail("SET 工艺边占满整个 SET。");
    if(s.unitArea*s.units>s.width*s.height+1e-6)fail("PCS 实际总面积超过 SET 面积，请核对单位、数量及面积。");
    if(s.unitArea*s.units>(s.width-s.left-s.right)*(s.height-s.bottom-s.top)+1e-6)fail("PCS 总面积超过去工艺边 SET 区域，请核对面积与边距。");
}
int fit(double available,double size,double gap) {
    double count=std::floor((available+gap+1e-8)/(size+gap));
    if(count>maxSets)fail("单张材料容纳超过 10000 SET，请核对尺寸单位或增大 SET。");
    return std::max(0,int(count));
}
Layout grid(QRectF region,double w,double h,double gx,double gy,int angle) {
    Layout layout;layout.method=angle?"整体 90° 网格":"原方向网格";
    int columns=fit(region.width(),w,gx),rows=fit(region.height(),h,gy);
    if(qint64(rows)*columns>maxSets)fail("单张材料超过 10000 SET。");
    for(int r=0;r<rows;++r)for(int c=0;c<columns;++c)layout.placements.append({{region.left()+c*(w+gx),region.top()+r*(h+gy),w,h},angle});
    return layout;
}
double used(int count,double size,double gap){return count?count*size+(count-1)*gap:0;}
// Grid that widens selected inter-row / inter-column gaps to the through-break
// slot width so a straight break never crosses a SET. Break positions are spread
// evenly; the authoritative validator still rejects anything that overlaps.
Layout breakGrid(QRectF region,double w,double h,const Material& m,int angle) {
    const auto& b=m.breaks;Layout l;l.method=angle?"90° 网格 + 中裁预留":"原方向网格 + 中裁预留";
    if(!b.enabled||(!b.horizontalLines&&!b.verticalLines))return l;
    double sw=angle?h:w,sh=angle?w:h;
    auto spanFor=[&](int breaks,double size,double gap,double available){
        double extra=std::max(0.,b.width-gap);
        int n=int(std::floor((available+gap-breaks*extra+1e-8)/(size+gap)));
        return (breaks==0||n>=breaks+1)?std::clamp(n,0,maxSets):0;
    };
    int rows=spanFor(b.horizontalLines,sh,m.gapY,region.height()),cols=spanFor(b.verticalLines,sw,m.gapX,region.width());
    if(rows<1||cols<1||qint64(rows)*cols>maxSets)return l;
    auto coordinates=[&](int count,int spans,double size,double gap,double start){
        QVector<double> out;QVector<int> marks;
        // Break after unit index marks[k] (1..spans-1), evenly spread.
        for(int i=0;i<count;++i)marks.append(int(double(i+1)*spans/(count+1)));
        double cursor=start;int next=marks.isEmpty()?-1:marks.first();
        for(int i=0;i<spans;++i){
            out.append(cursor);cursor+=size;
            if(i==spans-1)break;
            double g=gap;
            if(next==i+1){g=std::max(gap,b.width);marks.removeFirst();next=marks.isEmpty()?-1:marks.first();}
            cursor+=g;
        }
        return out;
    };
    auto ys=coordinates(b.horizontalLines,rows,sh,m.gapY,region.top()),xs=coordinates(b.verticalLines,cols,sw,m.gapX,region.left());
    for(double y:ys)for(double x:xs)l.placements.append({{x,y,sw,sh},angle});
    return l;
}
QString quote(QString s){
    // Spreadsheet applications interpret a leading = + - @ (or tab/CR) as a
    // formula even inside quoted CSV fields; prefix it with an apostrophe and
    // keep the record on one physical line.
    s.replace('\r'," ");s.replace('\n'," ");
    if(!s.isEmpty()&&QString("=+-@\t").contains(s.at(0)))s.prepend('\'');
    s.replace('"',"\"\"");return '"'+s+'"';
}
Entity rectangle(QRectF box,QString layer) {Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;e.points={box.topLeft(),box.topRight(),box.bottomRight(),box.bottomLeft()};return e;}
}
QRectF workArea(const Material& m) {validateMaterial(m);return {m.left,m.bottom,m.width-m.left-m.right,m.height-m.bottom-m.top};}
QVector<Layout> pack(const Material& m,double w,double h,QStringList* diagnostics) {
    auto work=workArea(m);SetSpec spec;spec.width=w;spec.height=h;validateSet(spec);
    QVector<Layout> result;
    auto note=[&](const QString& text){if(diagnostics&&!text.isEmpty()&&!diagnostics->contains(text)&&diagnostics->size()<40)diagnostics->append(text);};
    auto append=[&](Layout layout){if(layout.placements.isEmpty())return;for(const auto& existing:result)if(existing.placements.size()==layout.placements.size()&&existing.method==layout.method)return;result.append(std::move(layout));};
    append(grid(work,w,h,m.gapX,m.gapY,0));
    if(m.allowRotate)append(grid(work,h,w,m.gapX,m.gapY,90));
    if(m.staggered)for(int angle:{0,90}){if(angle&&!m.allowRotate)continue;double sw=angle?h:w,sh=angle?w:h;Layout l;l.method=angle?"90° 半步错位行排":"0° 半步错位行排";int rows=fit(work.height(),sh,m.gapY);for(int r=0;r<rows;++r){double shift=(r%2)*(sw+m.gapX)/2;int cols=fit(std::max(0.,work.width()-shift),sw,m.gapX);for(int c=0;c<cols;++c)l.placements.append({{work.left()+shift+c*(sw+m.gapX),work.top()+r*(sh+m.gapY),sw,sh},angle});if(l.placements.size()>maxSets)fail("错位排布超过数量预算。");}append(std::move(l));}
    if(m.alternateRows&&m.allowRotate)for(bool firstRotate:{false,true}){Layout l;l.method="横直料：相邻 SET 行交替 90°";double y=work.top();for(int row=0;row<10000;++row){bool rot=bool(row%2)!=firstRotate;double sw=rot?h:w,sh=rot?w:h;if(y+sh>work.bottom()+1e-8)break;int cols=fit(work.width(),sw,m.gapX);if(cols==0)break;for(int c=0;c<cols;++c)l.placements.append({{work.left()+c*(sw+m.gapX),y,sw,sh},rot?90:0});y+=sh+m.gapY;if(l.placements.size()>maxSets)fail("横直排布超过数量预算。");}append(std::move(l));}
    if(m.allowRotate&&m.mixedOrientations&&std::abs(w-h)>1e-8) {
        // Two horizontal or vertical shelves, each internally a verified grid.
        // Enumerate cuts at occupied-row/column boundaries, not an arbitrary
        // continuous cut; no SET straddles a cut. Not global optimal nesting.
        for(bool vertical:{false,true})for(bool firstRotated:{false,true}) {
            double aw=firstRotated?h:w,ah=firstRotated?w:h,bw=firstRotated?w:h,bh=firstRotated?h:w;
            int count=fit(vertical?work.width():work.height(),vertical?aw:ah,vertical?m.gapX:m.gapY);
            if(count>250)fail("混排分区搜索超过 250 个切分位置，请增大 SET 或关闭分区混排。");
            Layout best;best.method=vertical?"分区混排（左右 0°/90°）":"分区混排（上下 0°/90°）";
            for(int n=1;n<=count;++n) {
                double extent=used(n,vertical?aw:ah,vertical?m.gapX:m.gapY);
                QRectF first=work,second=work;
                if(vertical){first.setWidth(extent);second.setLeft(work.left()+extent+m.gapX);}
                else{first.setHeight(extent);second.setTop(work.top()+extent+m.gapY);}
                auto a=grid(first,aw,ah,m.gapX,m.gapY,firstRotated?90:0);
                Layout combined=a;combined.method=best.method;
                if(second.width()>0&&second.height()>0){auto b=grid(second,bw,bh,m.gapX,m.gapY,firstRotated?0:90);combined.placements+=b.placements;}
                if(combined.placements.size()>maxSets)fail("混排超过 10000 SET。");
                bool has0=false,has90=false;for(const auto& p:combined.placements){has0|=p.rotation==0;has90|=p.rotation==90;}
                if(has0&&has90&&combined.placements.size()>best.placements.size())best=std::move(combined);
            }
            append(std::move(best));
        }
    }
    // Build every variant first, then apply the two independent placement
    // filters. Coupons avoid already-known break bands, and bands must still be
    // free of the placed coupons before a layout is published.
    if(m.coupon.enabled)for(bool side:{false,true}) {
        Material reserved=m;reserved.coupon.enabled=false;
        double reserve=(side?m.coupon.width:m.coupon.height)+m.coupon.clearance;
        if(side)reserved.left+=reserve;else reserved.bottom+=reserve;
        if(reserved.width-reserved.left-reserved.right<=0||reserved.height-reserved.bottom-reserved.top<=0)continue;
        for(auto l:pack(reserved,w,h,diagnostics)){l.method+=side?" + 纵向阻抗条预留":" + 横向阻抗条预留";append(std::move(l));}
    }
    if(m.breaks.enabled&&(m.breaks.horizontalLines||m.breaks.verticalLines)) {
        append(breakGrid(work,w,h,m,0));
        if(m.allowRotate)append(breakGrid(work,w,h,m,90));
    }
    if(m.coupon.enabled){QVector<Layout> admitted;for(auto l:result){if(placeCoupons(m,l))admitted.append(std::move(l));else note(l.warning);}result=std::move(admitted);}
    if(m.breaks.enabled&&(m.breaks.horizontalLines||m.breaks.verticalLines)) {
        QVector<Layout> admitted;
        for(auto l:result){try{findBreaks(m,l);admitted.append(std::move(l));}catch(const std::exception& e){note(QString("中裁校验过滤排布：%1").arg(QString::fromUtf8(e.what())));}}
        result=std::move(admitted);
    }
    std::stable_sort(result.begin(),result.end(),[](const Layout& a,const Layout& b){return a.placements.size()>b.placements.size();});
    return result;
}
void validateLayout(const Material& m,const SetSpec& s,const Layout& layout) {
    auto work=workArea(m);validateSet(s);
    if(layout.placements.isEmpty()||layout.placements.size()>maxSets)fail("该方案不能放入材料或超过数量限制。");
    Document rectangles;
    for(int i=0;i<layout.placements.size();++i){const auto& box=layout.placements[i].box;if(!geo::finite(box.topLeft())||!geo::finite(box.bottomRight())||box.width()<=0||box.height()<=0)fail("SET 排布含无效坐标/尺寸。");auto e=rectangle(box,"0");e.id=i+1;rectangles.load(e);}
    SpatialIndex index;index.rebuild(rectangles);
    for(int i=0;i<layout.placements.size();++i) {
        auto p=layout.placements[i];if(p.rotation!=0&&p.rotation!=90&&p.rotation!=180&&p.rotation!=270)fail("SET 排布只允许直角旋转，不允许镜像。");
        if(p.rotation%180&&!m.allowRotate)fail("材料方向禁止横直互换，此方案无效。");
        double w=p.rotation%180?s.height:s.width,h=p.rotation%180?s.width:s.height;
        if(!geo::finite(p.box.topLeft())||!geo::finite(p.box.bottomRight())||std::abs(p.box.width()-w)>1e-6||std::abs(p.box.height()-h)>1e-6)fail("SET 位置/尺寸与实际方案不一致。");
        if(p.box.left()<work.left()-1e-6||p.box.right()>work.right()+1e-6||p.box.top()<work.top()-1e-6||p.box.bottom()>work.bottom()+1e-6)fail("SET 超出材料工作区域。");
        for(auto candidate:index.query(p.box.adjusted(-m.gapX-1e-6,-m.gapY-1e-6,m.gapX+1e-6,m.gapY+1e-6))) {
            int j=int(candidate)-1;if(j>=i)continue;
            const auto& b=layout.placements[j].box;
            bool xSeparated=p.box.right()+m.gapX<=b.left()+1e-6||b.right()+m.gapX<=p.box.left()+1e-6;
            bool ySeparated=p.box.bottom()+m.gapY<=b.top()+1e-6||b.bottom()+m.gapY<=p.box.top()+1e-6;
            if(!xSeparated&&!ySeparated)fail("SET 重叠或不满足材料上的 X/Y 加工间距。");
        }
    }
}
Metrics calculate(const Material& m,const SetSpec& s,const Layout& layout) {
    validateScheme(m,Scheme{s,layout,{}});Metrics x;auto work=workArea(m);
    x.panelArea=m.width*m.height;x.workArea=work.width()*work.height();x.setArea=s.width*s.height;x.setInnerArea=(s.width-s.left-s.right)*(s.height-s.bottom-s.top);
    x.setsPerPanel=layout.placements.size();x.piecesPerPanel=multiply(x.setsPerPanel,s.units);
    x.setPanelUtilization=100*x.setsPerPanel*x.setArea/x.panelArea;x.setWorkUtilization=100*x.setsPerPanel*x.setArea/x.workArea;
    x.setInnerPanelUtilization=100*x.setsPerPanel*x.setInnerArea/x.panelArea;
    x.trueAreaKnown=s.unitArea>0;
    if(x.trueAreaKnown){x.pcsSetUtilization=100*s.unitArea*s.units/x.setArea;x.pcsSetInnerUtilization=100*s.unitArea*s.units/x.setInnerArea;x.pcsPanelUtilization=100*s.unitArea*x.piecesPerPanel/x.panelArea;x.pcsWorkUtilization=100*s.unitArea*x.piecesPerPanel/x.workArea;}
    // Comprehensive occupancy: coupons and verified through-break slot bands are
    // real WPNL material take and must not stay invisible in the utilization.
    for(const auto& c:layout.coupons)x.couponArea+=c.width()*c.height();
    if(m.breaks.enabled){try{for(const auto& line:findBreaks(m,layout))x.breakArea+=(line.horizontal?work.width():work.height())*m.breaks.width;}catch(const std::exception&){x.breakArea=0;}}
    x.occupiedArea=x.setsPerPanel*x.setArea+x.couponArea+x.breakArea;
    x.occupiedPanelUtilization=100*x.occupiedArea/x.panelArea;
    long double yield=m.yieldPercent/100.L;
    auto shipment=[&](qint64 panels){return m.delivery==Delivery::Pieces?floorCount(multiply(panels,x.piecesPerPanel)*yield):multiply(floorCount(multiply(panels,x.setsPerPanel)*yield),s.units);};
    x.availableGrossPieces=multiply(m.availablePanels,x.piecesPerPanel);x.availableShipment=shipment(m.availablePanels);
    if(m.order) {
        long double goodNeeded=m.delivery==Delivery::CompleteSets?std::ceil((long double)m.order/s.units):m.order;
        long double grossPerPanel=m.delivery==Delivery::CompleteSets?x.setsPerPanel:x.piecesPerPanel;
        long double required=std::ceil(goodNeeded/(grossPerPanel*yield));
        if(required>1000000000LL)fail("预计需要超过 10 亿张材料，请核对良率与订单。");
        x.panelsRequired=qint64(required);
        // Rounding/floor yield can require a small adjustment; bound the search
        // so an invalid combination cannot spin indefinitely.
        for(int guard=0;shipment(x.panelsRequired)<m.order;++guard) {
            if(guard>1000000||x.panelsRequired>=1000000000LL)fail("出货张数无法在限制内满足订单，请核对良率与 PCS 数量。");
            ++x.panelsRequired;
        }
        for(int guard=0;x.panelsRequired>0&&shipment(x.panelsRequired-1)>=m.order;++guard) {
            if(guard>1000000)fail("出货张数无法在限制内满足订单，请核对良率与 PCS 数量。");
            --x.panelsRequired;
        }
    }
    x.requiredGrossPieces=multiply(x.panelsRequired,x.piecesPerPanel);x.expectedShipment=shipment(x.panelsRequired);x.excess=std::max(qint64(0),x.expectedShipment-m.order);
    return x;
}
QVector<Scheme> compare(const Material& m,const QVector<SetSpec>& sets) {
    QVector<Scheme> result;for(const auto& s:sets){validateSet(s);
        // Layouts that cannot host the configured coupons / through-breaks are
        // skipped instead of aborting the whole comparison.
        for(const auto& layout:pack(m,s.width,s.height)){Scheme scheme{s,layout,{}};try{scheme.metrics=calculateScheme(m,scheme);}catch(const std::exception&){continue;}result.append(std::move(scheme));}}
    std::stable_sort(result.begin(),result.end(),[](const Scheme& a,const Scheme& b){if(a.metrics.piecesPerPanel!=b.metrics.piecesPerPanel)return a.metrics.piecesPerPanel>b.metrics.piecesPerPanel;return a.metrics.setPanelUtilization>b.metrics.setPanelUtilization;});
    return result;
}
SetSpec fromPanel(QString name,const panel::Result& r,const panel::Options& options) {
    SetSpec s;s.name=std::move(name);s.width=r.panelBounds.width();s.height=r.panelBounds.height();s.units=r.pcs.size();s.unitArea=r.source.area();s.left=options.left;s.right=options.right;s.bottom=options.bottom;s.top=options.top;
    s.hasGeometry=true;s.source=r.source;s.options=options;
    // `r.source` already carries the normalisation and any approved mirror, so
    // the snapshot must not re-apply either: internal contours are stored in the
    // same frame the result used, and the mirror flags are cleared to keep a
    // regenerated SET identical to the one that was verified.
    s.options.innerContours=r.inner;
    s.options.mirrorX=s.options.mirrorY=false;
    return s;
}
SearchResult search(const Material& m,const Entity& pcs,const panel::Options& process,const SearchOptions& settings,const std::function<bool()>& cancelled,const std::function<void(int,int)>& progress) {
    workArea(m);contour::validate(pcs,process.tolerance);
    if(settings.maxRows<1||settings.maxColumns<1||settings.maxRows>400||settings.maxColumns>400||settings.minPieces<1||settings.maxPieces<settings.minPieces||settings.maxPieces>400||settings.maxResults<1||settings.maxResults>50)fail("自动搜索范围无效：PCS 最多 400，保留方案最多 50。");
    for(double v:{settings.minSetWidth,settings.minSetHeight,settings.maxSetWidth,settings.maxSetHeight})if(!std::isfinite(v)||v<0||v>100000)fail("SET 工艺尺寸上下限无效。");
    if(settings.maxSetWidth<=0||settings.maxSetHeight<=0||settings.minSetWidth>settings.maxSetWidth||settings.minSetHeight>settings.maxSetHeight)fail("SET 尺寸上限必须大于零且不小于下限。");
    if(process.rails&&!panel::railMarginsFit(process,1e-9))fail("SET 带工艺边那一侧的预留不足，先在拼版界面调整工艺边宽度/净距。");
    SearchResult output;QVector<Scheme> proposals;QSet<QString> seen;QElapsedTimer timer;timer.start();qsizetype proposalPlacements=0;
    QVector<int> angles=settings.allowPcsQuarterTurn?QVector<int>{0,90}:QVector<int>{int(geo::normalizeAngle(process.rotation))};
    int maxRows=settings.automaticCounts?settings.maxPieces:settings.maxRows,maxCols=settings.automaticCounts?settings.maxPieces:settings.maxColumns;
    for(int angle:angles)for(int rows=1;rows<=maxRows;++rows)for(int cols=1;cols<=std::min(maxCols,settings.maxPieces/rows);++cols) {
        if(cancelled&&cancelled())fail("软板方案搜索已取消。");
        if(timer.elapsed()>45000||proposals.size()>=6000||proposalPlacements>=200000){output.truncated=true;break;}
        if(rows*cols<settings.minPieces||rows*cols>settings.maxPieces)continue;
        auto source=pcs;source.rotate({},angle);auto b=contour::bounds(source);
        auto propose=[&](panel::Options o,QString mode) {
            double dx=o.explicitPitch?o.pitchX:b.width()+o.gapX,dy=o.explicitPitch?o.pitchY:b.height()+o.gapY;
            SetSpec s;s.name=QString("%1x%2 PCS %3° %4").arg(rows).arg(cols).arg(angle).arg(mode);if(o.explicitPitch)s.name+=QString(" Δ%1/%2").arg(value(dx,3),value(dy,3));s.width=b.width()+(cols-1)*dx+o.left+o.right;s.height=b.height()+(rows-1)*dy+o.bottom+o.top;s.units=rows*cols;s.unitArea=pcs.area();s.left=o.left;s.right=o.right;s.bottom=o.bottom;s.top=o.top;
            s.hasGeometry=true;s.source=pcs;s.options=o;
            if(s.width+1e-6<settings.minSetWidth||s.height+1e-6<settings.minSetHeight||s.width>settings.maxSetWidth+1e-6||s.height>settings.maxSetHeight+1e-6)return;
            if(s.unitArea*s.units>(s.width-s.left-s.right)*(s.height-s.bottom-s.top)+1e-6)return;
            QString key=QString("%1:%2:%3:%4:%5").arg(rows).arg(cols).arg(angle).arg(o.alternateColumns).arg(o.alternateRows)+":"+value(dx,6)+":"+value(dy,6)+":"+value(o.left,6)+":"+value(o.right,6)+":"+value(o.bottom,6)+":"+value(o.top,6);
            if(cancelled&&cancelled())fail("软板方案搜索已取消。");
            if(timer.elapsed()>45000){output.truncated=true;return;}
            if(seen.contains(key))return;
            seen.insert(key);
            try{auto layouts=pack(m,s.width,s.height,&output.notes);if(!layouts.isEmpty()){if(proposalPlacements+layouts.first().placements.size()>200000){output.truncated=true;return;}proposalPlacements+=layouts.first().placements.size();proposals.append({s,layouts.first(),calculate(m,s,layouts.first())});}}catch(const std::exception&){++output.rejectedGeometry;}
        };
        auto o=process;o.independent=false;o.placements.clear();o.rows=rows;o.columns=cols;o.rotation=angle;o.fixedPanel=false;o.fitCount=false;o.rowOffset=0;o.explicitPitch=false;o.alternateRows=false;o.alternateColumns=false;o.bridges.clear();
        if(process.explicitPitch){o.gapX=o.gapY=std::max(2.,process.minimumGap);}
        propose(o,"规则");
        if(settings.exchangeMargins){auto exchanged=o;std::swap(exchanged.left,exchanged.bottom);std::swap(exchanged.right,exchanged.top);propose(exchanged,"交换横纵工艺边");}
        if(settings.nested) {
            for(double fraction:{0.55,0.65,0.75,0.85,0.95}) {
                if(cols>1){auto tight=o;tight.explicitPitch=true;tight.alternateColumns=true;tight.pitchX=b.width()*fraction+o.minimumGap;tight.pitchY=b.height()+o.gapY;propose(tight,"交替列 180° 紧排");
                    if(rows>1){tight.alternateRows=true;propose(tight,"行列交替 180° 列紧排");}}
                if(rows>1){auto tight=o;tight.explicitPitch=true;tight.alternateRows=true;tight.pitchX=b.width()+o.gapX;tight.pitchY=b.height()*fraction+o.minimumGap;propose(tight,"交替行 180° 紧排");
                    if(cols>1){tight.alternateColumns=true;propose(tight,"行列交替 180° 行紧排");}}
            }
        }
    }
    std::stable_sort(proposals.begin(),proposals.end(),[](const Scheme& a,const Scheme& b){if(a.metrics.piecesPerPanel!=b.metrics.piecesPerPanel)return a.metrics.piecesPerPanel>b.metrics.piecesPerPanel;return a.metrics.setPanelUtilization>b.metrics.setPanelUtilization;});
    int limit=std::min(512,int(proposals.size()));
    // Establish two ordinary fallbacks, then test ranked tight layouts as well.
    // Do not exhaust the result quota on ordinary grids before trying nesting.
    QVector<int> validationOrder;
    for(int i=0;i<proposals.size()&&validationOrder.size()<2;++i)if(!proposals[i].set.options.explicitPitch)validationOrder.append(i);
    for(int i=0;i<proposals.size();++i)if(!validationOrder.contains(i))validationOrder.append(i);
    for(int i=0;i<limit;++i) {
        if(cancelled&&cancelled())fail("软板方案搜索已取消。");
        if(timer.elapsed()>45000){output.truncated=true;output.notes<<"达到 45 秒计算预算，保留已经完成几何验证的方案。";break;}
        if(progress)progress(i,limit);
        ++output.considered;
        const auto& p=proposals[validationOrder[i]];
        try {
            auto r=panel::generate(p.set.source,p.set.options,false);
            auto s=fromPanel(p.set.name,r,p.set.options);auto layouts=pack(m,s.width,s.height,&output.notes);
            if(layouts.isEmpty())continue;
            // Keep alternative orientations/mixed shelves for every admitted SET.
            for(const auto& layout:layouts) {
                Scheme scheme{s,layout,{}};scheme.metrics=calculateScheme(m,scheme);output.schemes.append(std::move(scheme));
            }
        }catch(const std::exception&){++output.rejectedGeometry;}
        if(output.schemes.size()>=settings.maxResults*3&&i>=20) {output.truncated=i+1<proposals.size();break;}
    }
    if(limit<proposals.size())output.truncated=true;
    if(cancelled&&cancelled())fail("软板方案搜索已取消。");
    std::stable_sort(output.schemes.begin(),output.schemes.end(),[](const Scheme& a,const Scheme& b){if(a.metrics.piecesPerPanel!=b.metrics.piecesPerPanel)return a.metrics.piecesPerPanel>b.metrics.piecesPerPanel;return a.metrics.setPanelUtilization>b.metrics.setPanelUtilization;});
    if(output.schemes.size()>settings.maxResults)output.schemes.resize(settings.maxResults);
    output.notes<<"在行列、方向、工艺边及时间预算内枚举；真实几何校验后发布。不是全局最优，胶片/补强方向及连筋强度需工程确认。";
    if(output.truncated)output.notes<<"达到候选/结果预算，未穷举全部方案。";
    if(!process.bridges.isEmpty())output.notes<<"自动方案未复用原手动连接筋；应用方案后需重新确认工艺筋。";
    return output;
}
Document drawing(const Material& m,const Scheme& s,bool detailed) {
    auto metrics=calculateScheme(m,s);Document d;d.title="WPNL 拼版 - "+s.set.name;d.units=4;
    for(auto [name,color]:QVector<QPair<QString,QString>>{{"FPC_MATERIAL","#ffce73"},{"FPC_WORK","#8196a6"},{"FPC_SET","#56d9bd"},{"FPC_PCS","#c4b5fd"},{"FPC_DIM","#8fc8e8"},{"FPC_INFO","#8fc8e8"}})d.layers.insert(name,Layer{name,QColor(color)});
    d.load(rectangle({0,0,m.width,m.height},"FPC_MATERIAL"));d.load(rectangle(workArea(m),"FPC_WORK"));
    d.layers.insert("WPNL_COUPON",Layer{"WPNL_COUPON",QColor("#e59cff")});d.layers.insert("SET_WHITE_OIL",Layer{"SET_WHITE_OIL",QColor("#ffffff")});d.layers.insert("FPC_SET_B",Layer{"FPC_SET_B",QColor("#ff9b52")});d.layers.insert("FPC_SET_ROTATED",Layer{"FPC_SET_ROTATED",QColor("#a78bfa")});
    d.layers.insert("WPNL_BREAK",Layer{"WPNL_BREAK",QColor("#e0bd52")});d.layers.insert("WPNL_BREAK_DIM",Layer{"WPNL_BREAK_DIM",QColor("#8fc8e8")});
    QVector<Entity> pcs,pcsB,process,processB,slotEntities,slotEntitiesB,aux,auxB;
    Entity setFrame,setFrameB;
    d.layers.insert("WPNL_SET_RAIL",Layer{"WPNL_SET_RAIL",QColor("#ffce73")});d.layers.insert("WPNL_SET_BRIDGE",Layer{"WPNL_SET_BRIDGE",QColor("#e59cff")});
    d.layers.insert("WPNL_SET_SLOT",Layer{"WPNL_SET_SLOT",QColor("#8196a6")});
    for(auto [name,color]:QVector<QPair<QString,QString>>{{"WPNL_SET_TOOLING","#ff5555"},{"WPNL_SET_FIDUCIAL","#7ea7ff"},{"WPNL_SET_MARK","#c4b5fd"}})d.layers.insert(name,Layer{name,QColor(color)});
    if(detailed&&s.set.hasGeometry){
        auto vertices=[](const panel::Result& r){qint64 total=r.frame.points.size();for(const auto& list:{r.pcs,r.rails,r.bridges,r.aux})for(const auto& e:list)total+=e.points.size();for(const auto& group:r.inners)for(const auto& in:group)total+=in.points.size();return total;};
        auto pa=panel::generate(s.set.source,s.set.options);
        qint64 verticesA=vertices(pa),verticesB=0,total=0;
        pcs=pa.pcs;process=pa.rails;process+=pa.bridges;aux=pa.aux;if(!s.set.options.rails)setFrame=pa.frame;for(const auto& group:pa.inners)slotEntities+=group;
        if(s.alternative&&s.alternative->hasGeometry){auto pb=panel::generate(s.alternative->source,s.alternative->options);verticesB=vertices(pb);pcsB=pb.pcs;processB=pb.rails;processB+=pb.bridges;auxB=pb.aux;if(!s.alternative->options.rails)setFrameB=pb.frame;for(const auto& group:pb.inners)slotEntitiesB+=group;}
        for(const auto& p:s.layout.placements)total+=p.variant?verticesB:verticesA;
        if(metrics.piecesPerPanel>2000||total>200000)fail("详细 WPNL 图超过 2000 PCS / 200000 顶点，请关闭详细外形或缩小范围。");
    }
    for(int i=0;i<s.layout.placements.size();++i) {
        const auto& p=s.layout.placements[i];const auto& set=p.variant?*s.alternative:s.set;
        auto transform=[&](Entity e){if(p.rotation){e.rotate({},p.rotation);QPointF delta=p.rotation==90?QPointF(set.height,0):p.rotation==180?QPointF(set.width,set.height):QPointF(0,set.width);e.translate(delta);}e.translate(p.box.topLeft());return e;};
        auto frame=p.variant?setFrameB:setFrame;frame=frame.points.isEmpty()?rectangle(p.box,"FPC_SET"):transform(edit::clone(frame));frame.layer="FPC_SET";frame.color=p.variant?QColor("#ff9b52"):p.rotation%180?QColor("#a78bfa"):QColor("#56d9bd");d.load(frame);
        for(auto e:p.variant?pcsB:pcs){e=edit::clone(e);e.layer="FPC_PCS";e=transform(e);auto b=contour::bounds(e);if(b.left()<p.box.left()-1e-6||b.right()>p.box.right()+1e-6||b.top()<p.box.top()-1e-6||b.bottom()>p.box.bottom()+1e-6)fail("详细 PCS 超出对应 SET，禁止输出。");d.load(e);}
        for(auto e:p.variant?processB:process){bool rail=e.layer=="PANEL_RAIL";e=edit::clone(e);e.layer=rail?"WPNL_SET_RAIL":"WPNL_SET_BRIDGE";d.load(transform(e));}
        for(auto e:p.variant?slotEntitiesB:slotEntities){e=edit::clone(e);e.layer="WPNL_SET_SLOT";d.load(transform(e));}
        for(auto e:p.variant?auxB:aux){e=edit::clone(e);e.layer=e.layer=="PANEL_TOOLING"?"WPNL_SET_TOOLING":e.layer=="PANEL_FIDUCIAL"?"WPNL_SET_FIDUCIAL":"WPNL_SET_MARK";d.load(transform(e));}
        if(m.whiteOil){double rw=set.hasGeometry&&set.options.rails?set.options.railWidth:0;if(rw<4.5)fail("SET 实际工艺边宽小于 4.5 mm，不能放置白油块；请增加工艺边宽并满足 PCS 净距。");d.load(transform(rectangle({0,0,4.5,4.5},"SET_WHITE_OIL")));}
        Entity label;label.kind=Kind::Text;label.layer="FPC_INFO";label.height=std::clamp(std::min(p.box.width(),p.box.height())/15,1.,4.);label.points={p.box.center()};label.text=QString("%1 %2 [%3°] %4PCS").arg(i+1).arg(p.variant?"B":"A").arg(p.rotation).arg(set.units);d.load(label);
    }
    // Bands are the exact verified break positions from findBreaks; the wide
    // polyline renders as a semi-transparent slot and the dimension carries the
    // double-headed leader required for centre-break drawings.
    for(const auto& line:findBreaks(m,s.layout)){
        double half=m.breaks.width/2;QVector<QPointF> axis=line.horizontal?QVector<QPointF>{{0,line.coordinate},{m.width,line.coordinate}}:QVector<QPointF>{{line.coordinate,0},{line.coordinate,m.height}};
        Entity band;band.kind=Kind::Polyline;band.layer="WPNL_BREAK";band.constantWidth=m.breaks.width;band.color=QColor(224,189,82,95);band.points=axis;d.load(band);
        Entity arrow;arrow.kind=Kind::Dimension;arrow.layer="WPNL_BREAK_DIM";arrow.dimensionFormat=1;arrow.height=std::clamp(std::min(m.width,m.height)/80,2.,6.);arrow.text="BREAK <>";
        QPointF normal=line.horizontal?QPointF(0,half+arrow.height*2):QPointF(half+arrow.height*2,0);arrow.points={axis.first(),axis.last(),(axis.first()+axis.last())/2+normal};d.load(arrow);
    }
    for(int i=0;i<s.layout.coupons.size();++i){auto box=s.layout.coupons[i];d.load(rectangle(box,"WPNL_COUPON"));Entity label;label.kind=Kind::Text;label.layer="WPNL_COUPON";label.height=std::clamp(std::min(box.width(),box.height())/3,1.,3.);label.points={box.center()};label.text=QString("IMPEDANCE COUPON %1 (outline only)").arg(i+1);d.load(label);}
    double h=std::clamp(std::min(m.width,m.height)/80,2.,6.);Entity dim;dim.kind=Kind::Dimension;dim.layer="FPC_DIM";dim.dimensionFormat=1;dim.height=h;dim.text="PANEL <>";
    dim.text="WPNL <>";dim.points={{0,0},{m.width,0},{m.width/2,-h*5}};d.load(dim);dim.points={{m.width,0},{m.width,m.height},{m.width+h*5,m.height/2}};d.load(dim);
    auto info=[&](QString text,int line){Entity e;e.kind=Kind::Text;e.layer="FPC_INFO";e.height=h;e.points={{0,m.height+h*(3+line*2)}};e.text=std::move(text);d.load(e);};
    info(QString("WPNL: %1 SET / %2 PCS; panelization utilization (SET area x count / WPNL) %3%; %4").arg(metrics.setsPerPanel).arg(metrics.piecesPerPanel).arg(value(metrics.setPanelUtilization,2)).arg(metrics.trueAreaKnown?QString("auxiliary PCS outline area %1% (WPNL), %2% (work area), excludes holes").arg(value(metrics.pcsPanelUtilization,2),value(metrics.pcsWorkUtilization,2)):QString("PCS area unknown")),0);
    info(QString("SET A %1 x %2 mm%7; gap %3/%4 mm; rotation %5; %6").arg(value(s.set.width,3),value(s.set.height,3),value(m.gapX,3),value(m.gapY,3),m.allowRotate?"allowed":"forbidden",s.layout.method).arg(s.alternative?QString("; B %1 x %2 mm").arg(value(s.alternative->width,3),value(s.alternative->height,3)):QString()),1);
    info(QString("Order %1 PCS; expected yield %2%; required %3 WPNL; expected shipment %4 PCS (estimate, not guaranteed); coupons %5 outline only; breaks %6 -> %7 pieces (slot width verified, cut sequence not verified)").arg(m.order).arg(value(m.yieldPercent,2)).arg(metrics.panelsRequired).arg(metrics.expectedShipment).arg(s.layout.coupons.size()).arg(m.breaks.enabled?QString("%1H/%2V @%3mm").arg(m.breaks.horizontalLines).arg(m.breaks.verticalLines).arg(value(m.breaks.width,2)):QString("off"),breakPieceCount(m,s.layout)),2);
    d.markUnsaved();return d;
}
QString csv(const Material& m,const QVector<Scheme>& schemes,int baseline) {
    QString text(QChar(0xFEFF));
    text+="软板方案,大料宽mm,大料高mm,SET宽mm,SET高mm,PCS每SET,排布方式,SET每Panel,PCS每Panel,SET面积占大料%,SET面积占工作区%,去边SET面积占大料%,PCS实际面积占SET%,PCS实际面积占去边SET%,PCS实际面积占大料%,PCS实际面积占工作区%,订单PCS,预计良率%,出货规则,所需大料张数,预计出货PCS,预计超交PCS,已有材料张数,已有材料预计出货PCS,基准方案,相对基准SET面积变化%,相对基准PCS每Panel变化,相对基准SET占料百分点,相对基准材料张数变化,大料左预留mm,大料右预留mm,大料下预留mm,大料上预留mm,SET在材料上X间距mm,SET在材料上Y间距mm,SET左工艺边mm,SET右工艺边mm,SET下工艺边mm,SET上工艺边mm,允许SET转90,PCS实际面积mm2,PCS来源,层级口径,A数量,B数量,B宽mm,B高mm,B每SETPCS,阻抗条数量,阻抗条宽mm,阻抗条高mm,阻抗条净距mm,中裁启用,中裁槽宽mm,中裁水平线数,中裁垂直线数,中裁块数,阻抗条面积mm2,中裁槽面积mm2,综合占料率%\r\n";
    for(const auto& s:schemes){auto x=calculateScheme(m,s);QStringList cells{quote(s.set.name),value(m.width,6),value(m.height,6),value(s.set.width,6),value(s.set.height,6),QString::number(s.set.units),quote(s.layout.method),QString::number(x.setsPerPanel),QString::number(x.piecesPerPanel),value(x.setPanelUtilization,4),value(x.setWorkUtilization,4),value(x.setInnerPanelUtilization,4),x.trueAreaKnown?value(x.pcsSetUtilization,4):"未知",x.trueAreaKnown?value(x.pcsSetInnerUtilization,4):"未知",x.trueAreaKnown?value(x.pcsPanelUtilization,4):"未知",x.trueAreaKnown?value(x.pcsWorkUtilization,4):"未知",QString::number(m.order),value(m.yieldPercent,4),m.delivery==Delivery::Pieces?"按PCS预计良率":"整SET预计良率",QString::number(x.panelsRequired),QString::number(x.expectedShipment),QString::number(x.excess),QString::number(m.availablePanels),QString::number(x.availableShipment)};
        if(baseline>=0&&baseline<schemes.size()){const auto& b=schemes[baseline];auto bm=calculateScheme(m,b);cells<<quote(b.set.name)<<value(100*(x.setArea/bm.setArea-1),4)<<QString::number(x.piecesPerPanel-bm.piecesPerPanel)<<value(x.setPanelUtilization-bm.setPanelUtilization,4)<<QString::number(x.panelsRequired-bm.panelsRequired);}else cells<<""<<""<<""<<""<<"";
        cells<<value(m.left,6)<<value(m.right,6)<<value(m.bottom,6)<<value(m.top,6)<<value(m.gapX,6)<<value(m.gapY,6)<<value(s.set.left,6)<<value(s.set.right,6)<<value(s.set.bottom,6)<<value(s.set.top,6)<<(m.allowRotate?"是":"否")<<value(s.set.unitArea,6)<<(s.set.hasGeometry?"CAD外轮廓包围面积；不扣内部孔槽":"手动尺寸/面积；未验证PCS内部几何");
        int a=0,b=0;for(const auto& p:s.layout.placements)(p.variant?b:a)++;
        cells<<"SET→WPNL；旧Panel/大料列表示WPNL"<<QString::number(a)<<QString::number(b)<<(s.alternative?value(s.alternative->width,6):"")<<(s.alternative?value(s.alternative->height,6):"")<<(s.alternative?QString::number(s.alternative->units):"")<<QString::number(s.layout.coupons.size())<<value(m.coupon.width,6)<<value(m.coupon.height,6)<<value(m.coupon.clearance,6);
        cells<<(m.breaks.enabled?"是":"否")<<value(m.breaks.width,6)<<QString::number(m.breaks.horizontalLines)<<QString::number(m.breaks.verticalLines)<<QString::number(breakPieceCount(m,s.layout))<<value(x.couponArea,6)<<value(x.breakArea,6)<<value(x.occupiedPanelUtilization,4);
        text+=cells.join(',')+"\r\n";}
    return text;
}
}
