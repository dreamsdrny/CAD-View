#include "FpcMaterialPlanner.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <QElapsedTimer>

namespace cad::engineering::fpc {
namespace {
void fail(QString text){throw std::runtime_error(text.toUtf8().constData());}
bool separated(QRectF a,QRectF b,double clearance){return a.right()+clearance<=b.left()+1e-6||b.right()+clearance<=a.left()+1e-6||a.bottom()+clearance<=b.top()+1e-6||b.bottom()+clearance<=a.top()+1e-6;}
void validCoupon(const CouponSpec& c){if(!c.enabled)return;for(double v:{c.width,c.height,c.clearance})if(!std::isfinite(v)||v<0||v>100000)fail("阻抗条尺寸或净距无效。");if(c.width<=0||c.height<=0||c.count<1||c.count>100)fail("阻抗条需正尺寸，数量 1–100。");}
Entity rect(QRectF b,QString layer){Entity e;e.kind=Kind::Polyline;e.closed=true;e.layer=layer;e.points={b.topLeft(),b.topRight(),b.bottomRight(),b.bottomLeft()};return e;}
}
bool placeCoupons(const Material& m,Layout& layout){
    validCoupon(m.coupon);layout.coupons.clear();if(!m.coupon.enabled)return true;auto work=workArea(m);const auto& c=m.coupon;
    // Coupons may not sit inside a through-break band.
    QVector<QRectF> blockers;for(const auto& p:layout.placements)blockers.append(p.box);
    try{for(const auto& line:findBreaks(m,layout))blockers.append(line.horizontal?QRectF(work.left(),line.coordinate-m.breaks.width/2,work.width(),m.breaks.width):QRectF(line.coordinate-m.breaks.width/2,work.top(),m.breaks.width,work.height()));}
    catch(const std::exception& e){layout.warning=QString("中裁预检失败（阻抗条暂按无中裁带放置，方案随后会被中裁校验过滤）：%1").arg(QString::fromUtf8(e.what()));}
    qint64 comparisons=0;
    for(int n=0;n<c.count;++n){bool placed=false;
        for(int orientation=0;orientation<(c.allowRotate?2:1)&&!placed;++orientation){double w=orientation?c.height:c.width,h=orientation?c.width:c.height;
            if(w>work.width()||h>work.height())continue;
            QVector<double> xs{work.left(),work.right()-w},ys{work.top(),work.bottom()-h};
            auto contacts=[&](QRectF b){xs+={b.right()+c.clearance,b.left()-w-c.clearance,b.left()};ys+={b.bottom()+c.clearance,b.top()-h-c.clearance,b.top()};};
            for(const auto& b:blockers)contacts(b);
            for(const auto& b:layout.coupons)contacts(b);
            auto unique=[](QVector<double>& v){std::sort(v.begin(),v.end());v.erase(std::unique(v.begin(),v.end()),v.end());};unique(xs);unique(ys);
            int checks=0;for(double y:ys){for(double x:xs){if(++checks>100000)break;QRectF b(x,y,w,h);if(!work.adjusted(-1e-6,-1e-6,1e-6,1e-6).contains(b))continue;bool clear=true;
                for(const auto& p:blockers){if(++comparisons>2000000){layout.coupons.clear();layout.truncated=true;layout.warning="阻抗条放置比较超过 200 万次预算，搜索中止；不代表几何上放不下。";return false;}if(!separated(b,p,c.clearance)){clear=false;break;}}
                if(!clear)continue;
                for(const auto& other:layout.coupons)if(!separated(b,other,c.clearance)){clear=false;break;}
                if(clear){layout.coupons.append(b);placed=true;break;}}
                if(placed||checks>100000)break;}
        }
        if(!placed){layout.coupons.clear();return false;}
    }return true;
}
void validateScheme(const Material& m,const Scheme& s){
    auto work=workArea(m);validCoupon(m.coupon);Layout a,b;
    for(const auto& p:s.layout.placements){if(p.variant==0)a.placements.append(p);else if(p.variant==1&&s.alternative)b.placements.append(p);else fail("SET 方案索引无效。");}
    if(a.placements.isEmpty()&&b.placements.isEmpty())fail("WPNL 未放置 SET。");
    if(s.layout.placements.size()>10000)fail("WPNL 超过 10000 SET。");
    if(!a.placements.isEmpty())validateLayout(m,s.set,a);
    if(!b.placements.isEmpty())validateLayout(m,*s.alternative,b);
    if(m.whiteOil){for(const SetSpec* set:QVector<const SetSpec*>{&s.set,s.alternative?&*s.alternative:nullptr})if(set&&(!set->hasGeometry||!set->options.rails||set->options.railWidth<4.5||set->width<4.5||set->height<4.5))fail("白油块需至少 4.5 mm 宽的已验证 SET 工艺边。");}
    if(qint64(a.placements.size())*b.placements.size()>1000000)fail("A/B 净距检查超过预算，请缩小范围。");
    if(!b.placements.isEmpty())for(const auto& x:a.placements)for(const auto& y:b.placements){if(!separated(x.box,y.box,0)||!(x.box.right()+m.gapX<=y.box.left()+1e-6||y.box.right()+m.gapX<=x.box.left()+1e-6||x.box.bottom()+m.gapY<=y.box.top()+1e-6||y.box.bottom()+m.gapY<=x.box.top()+1e-6))fail("A/B SET 重叠或不满足 WPNL 间距。");}
    if(m.coupon.enabled&&s.layout.coupons.size()!=m.coupon.count)fail("未放齐要求的阻抗条，请调整间距或 WPNL 尺寸。");
    if(!m.coupon.enabled&&!s.layout.coupons.isEmpty())fail("阻抗条已关闭但排布中仍有阻抗条。");
    for(int i=0;i<s.layout.coupons.size();++i){auto c=s.layout.coupons[i];bool size=(std::abs(c.width()-m.coupon.width)<1e-6&&std::abs(c.height()-m.coupon.height)<1e-6)||(m.coupon.allowRotate&&std::abs(c.width()-m.coupon.height)<1e-6&&std::abs(c.height()-m.coupon.width)<1e-6);
        if(!geo::finite(c.topLeft())||!geo::finite(c.bottomRight())||!size||!work.adjusted(-1e-6,-1e-6,1e-6,1e-6).contains(c))fail("阻抗条尺寸或 WPNL 位置无效。");
        for(const auto& p:s.layout.placements)if(!separated(c,p.box,m.coupon.clearance))fail("阻抗条与 SET 净距不足。");
        for(int j=0;j<i;++j)if(!separated(c,s.layout.coupons[j],m.coupon.clearance))fail("阻抗条之间净距不足。");
    }
    findBreaks(m,s.layout);
}
Metrics calculateScheme(const Material& m,const Scheme& s){
    validateScheme(m,s);if(!s.alternative)return calculate(m,s.set,s.layout);
    Metrics x;auto work=workArea(m);x.panelArea=m.width*m.height;x.workArea=work.width()*work.height();x.setsPerPanel=s.layout.placements.size();qint64 counts[2]{};double pcsArea=0,totalArea=0,innerArea=0;x.trueAreaKnown=true;
    for(const auto& p:s.layout.placements){const auto& set=p.variant?*s.alternative:s.set;++counts[p.variant];x.piecesPerPanel+=set.units;totalArea+=set.width*set.height;innerArea+=(set.width-set.left-set.right)*(set.height-set.bottom-set.top);pcsArea+=set.unitArea*set.units;if(set.unitArea<=0)x.trueAreaKnown=false;}
    x.setArea=totalArea/x.setsPerPanel;x.setInnerArea=innerArea/x.setsPerPanel;x.setPanelUtilization=100*totalArea/x.panelArea;x.setWorkUtilization=100*totalArea/x.workArea;x.setInnerPanelUtilization=100*innerArea/x.panelArea;
    if(x.trueAreaKnown){x.pcsSetUtilization=100*pcsArea/totalArea;x.pcsSetInnerUtilization=100*pcsArea/innerArea;x.pcsPanelUtilization=100*pcsArea/x.panelArea;x.pcsWorkUtilization=100*pcsArea/x.workArea;}
    // Same comprehensive occupancy as the plain path: A/B SET boxes + coupons +
    // through-break bands, so mixed and single schemes compare on equal terms.
    for(const auto& c:s.layout.coupons)x.couponArea+=c.width()*c.height();
    if(m.breaks.enabled){try{for(const auto& line:findBreaks(m,s.layout))x.breakArea+=(line.horizontal?work.width():work.height())*m.breaks.width;}catch(const std::exception&){x.breakArea=0;}}
    x.occupiedArea=totalArea+x.couponArea+x.breakArea;
    x.occupiedPanelUtilization=100*x.occupiedArea/x.panelArea;
    auto shipment=[&](qint64 panels){long double value=m.delivery==Delivery::Pieces?std::floor((long double)panels*x.piecesPerPanel*m.yieldPercent/100+1e-9L):std::floor((long double)panels*counts[0]*m.yieldPercent/100+1e-9L)*s.set.units+std::floor((long double)panels*counts[1]*m.yieldPercent/100+1e-9L)*s.alternative->units;if(value>1e15L)fail("预计出货超出数量上限。");return qint64(value);};
    qint64 lo=0,hi=m.order?1:0;
    while(m.order&&shipment(hi)<m.order){if(hi>=1000000000LL)fail("订单超过支持的备料上限。");hi=std::min(1000000000LL,hi*2);}
    while(lo<hi){qint64 mid=(lo+hi)/2;if(shipment(mid)>=m.order)hi=mid;else lo=mid+1;}x.panelsRequired=lo;x.expectedShipment=shipment(lo);x.excess=x.expectedShipment-m.order;x.availableShipment=shipment(m.availablePanels);x.availableGrossPieces=m.availablePanels*x.piecesPerPanel;x.requiredGrossPieces=lo*x.piecesPerPanel;return x;
}
QVector<Scheme> compareAB(const Material& m,const SetSpec& a,const SetSpec& b,const std::function<bool()>& cancelled){
    if(!a.hasGeometry||!b.hasGeometry||a.source!=b.source)fail("A/B 大小拼仅接受同一 PCS 来源的两个已验证 SET，不接受多料号或手动尺寸。");
    if(a.width<=0||a.height<=0||b.width<=0||b.height<=0||!std::isfinite(a.width)||!std::isfinite(a.height)||!std::isfinite(b.width)||!std::isfinite(b.height))fail("A/B SET 尺寸无效。");
    auto verifySet=[](const SetSpec& set){auto r=panel::generate(set.source,set.options,false);if(r.pcs.size()!=set.units||std::abs(r.panelBounds.width()-set.width)>1e-6||std::abs(r.panelBounds.height()-set.height)>1e-6||std::abs(r.source.area()-set.unitArea)>1e-6)fail("A/B SET 尺寸、数量或面积与真实排布不一致。");};verifySet(a);verifySet(b);
    auto work=workArea(m);QVector<Scheme> result;QElapsedTimer timer;timer.start();
    for(bool vertical:{false,true})for(bool swap:{false,true})for(int angle:{0,90}){
        if(angle&&!m.allowRotate)continue;
        const auto& first=swap?b:a;const auto& second=swap?a:b;double extent=vertical?(angle?first.height:first.width):(angle?first.width:first.height);double gap=vertical?m.gapX:m.gapY;int cuts=int(std::clamp(std::floor(((vertical?work.width():work.height())+gap)/(extent+gap)),0.,64.));
        for(int n=1;n<=cuts;++n){Material ma=m,mb=m;double cut=n*extent+(n-1)*gap;
            if(cancelled&&cancelled())fail("A/B 搜索已取消。");
            if(timer.elapsed()>10000)break;
            if(vertical){ma.right=m.width-work.left()-cut;mb.left=work.left()+cut+gap;}else{ma.top=m.height-work.top()-cut;mb.bottom=work.top()+cut+gap;}
            if(mb.width-mb.left-mb.right<=0||mb.height-mb.bottom-mb.top<=0)continue;
            ma.coupon.enabled=mb.coupon.enabled=false;
            QVector<Layout> la,lb;try{la=pack(ma,first.width,first.height);lb=pack(mb,second.width,second.height);}catch(const std::exception&){continue;}if(la.isEmpty()||lb.isEmpty())continue;
            Scheme s;s.set=a;s.alternative=b;s.layout.method=vertical?"同料号 A/B 左右分区":"同料号 A/B 上下分区";s.layout.placements=la.first().placements;for(auto& p:s.layout.placements)p.variant=swap?1:0;for(auto p:lb.first().placements){p.variant=swap?0:1;s.layout.placements.append(p);}if(!placeCoupons(m,s.layout))continue;
            try{s.metrics=calculateScheme(m,s);result.append(std::move(s));if(result.size()>24){std::stable_sort(result.begin(),result.end(),[](const Scheme& x,const Scheme& y){return x.metrics.piecesPerPanel>y.metrics.piecesPerPanel;});result.resize(12);}}catch(const std::exception&){}
        }
    }std::stable_sort(result.begin(),result.end(),[](const Scheme& x,const Scheme& y){return x.metrics.piecesPerPanel>y.metrics.piecesPerPanel;});if(result.size()>12)result.resize(12);return result;
}
QVector<BreakLine> findBreaks(const Material& m,const Layout& layout){
    const auto& b=m.breaks;
    if(!b.enabled){if(b.horizontalLines||b.verticalLines)fail("已填写中裁线数，但未启用中裁。");return {};}
    if(!std::isfinite(b.width)||b.width<=0||b.width>100000)fail("中裁槽宽需为大于 0 且不超过 100000 mm。");
    if(b.horizontalLines<0||b.horizontalLines>8||b.verticalLines<0||b.verticalLines>8)fail("中裁水平 / 垂直线数需为 0–8。");
    auto work=workArea(m);QVector<QRectF> obstacles;
    for(const auto& p:layout.placements)obstacles.append(p.box);
    obstacles+=layout.coupons;
    auto centers=[&](bool horizontal,int count){
        QVector<BreakLine> result;if(count<=0)return result;
        if(obstacles.size()<2)fail("中裁至少需要两个 SET / 阻抗条，才能把 WPNL 分成两块。");
        // A break must genuinely separate units, not trim an empty edge sliver.
        // QRectF::top()/left() are the low bounds and bottom()/right() the high
        // bounds in this coordinate model.
        double lowest=std::numeric_limits<double>::infinity(),highest=-std::numeric_limits<double>::infinity();
        for(const auto& box:obstacles){lowest=std::min(lowest,horizontal?box.bottom():box.right());highest=std::max(highest,horizontal?box.top():box.left());}
        // A slot exactly filling the gap between two units is valid; the tiny
        // tolerance keeps that exact fit from becoming an empty interval.
        constexpr double tolerance=1e-6;
        double lo=std::max(horizontal?work.top():work.left(),lowest)+b.width/2-tolerance;
        double hi=std::min(horizontal?work.bottom():work.right(),highest)-b.width/2+tolerance;
        if(hi<lo-1e-9)fail("中裁线无法把现有 SET 分成两部分，请检查排布或减少线数。");
        QVector<QPair<double,double>> forbidden;
        for(const auto& box:obstacles){double first=(horizontal?box.top():box.left())-b.width/2+tolerance,second=(horizontal?box.bottom():box.right())+b.width/2-tolerance;
            if(second<=lo||first>=hi)continue;
            forbidden.append({std::max(lo,first),std::min(hi,second)});}
        std::sort(forbidden.begin(),forbidden.end(),[](const auto& x,const auto& y){return x.first<y.first;});
        QVector<QPair<double,double>> free;double cursor=lo;
        for(const auto& f:forbidden){if(f.first>cursor+1e-9)free.append({cursor,f.first});cursor=std::max(cursor,f.second);}
        if(hi>cursor+1e-9)free.append({cursor,hi});
        if(free.isEmpty())fail("中裁槽与 SET / 阻抗条冲突：WPNL 中没有可贯通的间隙，请增大 SET 间距、槽间距或减少线数。");
        // Repeatedly use the widest remaining gap so breaks stay well separated.
        for(int n=0;n<count;++n){
            if(free.isEmpty())fail("中裁线数超过 WPNL 可用间隙，请减少水平 / 垂直线数。");
            int best=0;for(int i=1;i<free.size();++i)if(free[i].second-free[i].first>free[best].second-free[best].first)best=i;
            auto interval=free.takeAt(best);if(interval.second<=interval.first+1e-9)fail("中裁线数超过 WPNL 可用间隙，请减少水平 / 垂直线数。");
            double position=(interval.first+interval.second)/2;result.append({horizontal,position});
            if(position-b.width>interval.first+1e-9)free.insert(best,{interval.first,position-b.width});
            if(interval.second>position+b.width+1e-9)free.append({position+b.width,interval.second});
        }
        std::sort(result.begin(),result.end(),[](const BreakLine& x,const BreakLine& y){return x.coordinate<y.coordinate;});
        return result;
    };
    auto lines=centers(true,b.horizontalLines);lines+=centers(false,b.verticalLines);return lines;
}
int breakPieceCount(const Material& m,const Layout& layout){auto lines=findBreaks(m,layout);int h=0,v=0;for(const auto& l:lines)l.horizontal?++h:++v;return (h+1)*(v+1);}
CuttingResult cutStock(const Stock& stock,double w,double h){
    Material m;m.width=stock.width;m.height=stock.height;m.left=stock.left;m.right=stock.right;m.bottom=stock.bottom;m.top=stock.top;m.gapX=m.gapY=stock.kerf;m.allowRotate=stock.allowRotate;m.mixedOrientations=true;m.order=0;m.availablePanels=0;
    auto layouts=pack(m,w,h);if(layouts.isEmpty())fail("大料中无法放入一个 WPNL（已扣预留与裁切槽宽）。");SetSpec spec;spec.width=w;spec.height=h;validateLayout(m,spec,layouts.first());CuttingResult r;r.panels=layouts.first().placements;r.utilization=100*r.panels.size()*w*h/(stock.width*stock.height);return r;
}
Document cuttingDrawing(const Stock& stock,const Material& wpnl,const Scheme& scheme){
    auto metrics=calculateScheme(wpnl,scheme);auto cut=cutStock(stock,wpnl.width,wpnl.height);Document d;d.units=4;d.title="大料开料 - WPNL";
    for(auto [name,color]:QVector<QPair<QString,QString>>{{"CUT_STOCK","#ffce73"},{"CUT_WPNL_0","#56d9bd"},{"CUT_WPNL_90","#a78bfa"},{"CUT_INFO","#8fc8e8"},{"CUT_LINES","#e0bd52"},{"CUT_DIM","#8fc8e8"}})d.layers.insert(name,Layer{name,QColor(color)});
    d.load(rect({0,0,stock.width,stock.height},"CUT_STOCK"));for(int i=0;i<cut.panels.size();++i){const auto& p=cut.panels[i];d.load(rect(p.box,p.rotation?"CUT_WPNL_90":"CUT_WPNL_0"));Entity text;text.kind=Kind::Text;text.layer="CUT_INFO";text.height=4;text.points={p.box.center()};text.text=QString("WPNL %1 [%2 deg]").arg(i+1).arg(p.rotation);d.load(text);}
    // Segment guides are engineering references, not a guillotine-cut proof.
    for(const auto& p:cut.panels){Entity line;line.layer="CUT_LINES";line.points={p.box.topLeft(),p.box.topRight()};d.load(line);line.points={p.box.topRight(),p.box.bottomRight()};d.load(line);}
    Entity dim;dim.kind=Kind::Dimension;dim.layer="CUT_DIM";dim.dimensionFormat=1;dim.height=5;dim.text="STOCK <>";dim.points={{0,0},{stock.width,0},{stock.width/2,-25}};d.load(dim);dim.points={{stock.width,0},{stock.width,stock.height},{stock.width+25,stock.height/2}};d.load(dim);
    Entity remainder;remainder.kind=Kind::Text;remainder.layer="CUT_INFO";remainder.height=5;remainder.points={{0,stock.height+30}};remainder.text="REMAINDER "+value(100-cut.utilization,2)+"% including margins/kerf; cut sequence not verified";d.load(remainder);
    Entity text;text.kind=Kind::Text;text.layer="CUT_INFO";text.height=5;text.points={{0,stock.height+15}};text.text=QString("%1 WPNL/stock; %2 SET/WPNL; %3 PCS/WPNL; %4 PCS/stock; WPNL occupancy %5%; kerf %6 mm; engineering review required").arg(cut.panels.size()).arg(metrics.setsPerPanel).arg(metrics.piecesPerPanel).arg(cut.panels.size()*metrics.piecesPerPanel).arg(value(cut.utilization,2),value(stock.kerf,3));d.load(text);d.markUnsaved();return d;
}
}
