#include "PanelAutoSet.h"
#include "PanelSizeEstimate.h"
#include "core/ContourOperations.h"
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
void fail(QString text){throw std::runtime_error(text.toUtf8().constData());}
int fitCount(double available,double size,double gap){
    if(size<=0||available<size)return 0;
    return std::min(1000000,std::max(0,int(std::floor((available+gap+1e-8)/(size+gap)))));
}
}
AutoSetResult autoSetFromPanel(const Entity& source,const AutoSetOptions& o,const std::function<bool()>& cancelled,const std::function<void(int,int)>& progress){
    if(!std::isfinite(o.panel.width())||!std::isfinite(o.panel.height())||o.panel.width()<=0||o.panel.height()<=0||std::max(o.panel.width(),o.panel.height())>1e6)fail("Panel 尺寸需为正数且不超过 1000000 mm。");
    if(!std::isfinite(o.giftPerAxis)||o.giftPerAxis<0||o.giftPerAxis>=std::min(o.panel.width(),o.panel.height()))fail("厂商赠送边需为非负数且小于 Panel 短边。");
    for(double v:{o.panelMargin,o.panelGap,o.minimumGap,o.ribWidth,o.tolerance,o.left,o.right,o.bottom,o.top})
        if(!std::isfinite(v)||v<0||v>1e6)fail("Panel / SET 预留、间距、连接筋宽与公差需为 0–1000000 mm 内的有限数值。");
    if(o.tolerance<1e-6||o.tolerance>0.1)fail("轮廓公差需在 0.000001–0.1 mm。");
    if(o.maxCandidates<1||o.maxCandidates>12||o.maxChecks<1000||o.maxChecks>2000000||o.maxMilliseconds<1000||o.maxMilliseconds>300000)fail("自动 SET 搜索预算无效。");
    // Gifted vendor allowance never participates in packing or utilization.
    QSizeF effective(o.panel.width()-o.giftPerAxis,o.panel.height()-o.giftPerAxis);
    double workW=effective.width()-2*o.panelMargin,workH=effective.height()-2*o.panelMargin;
    if(workW<=0||workH<=0)fail("Panel 有效尺寸（扣赠送边）小于四边预留，工作区为空。");
    contour::validate(source,o.tolerance);
    AutoSetResult out;QElapsedTimer timer;timer.start();
    auto stopped=[&]{return cancelled&&cancelled();};
    auto setsIn=[&](double w,double h){
        return std::max(qint64(fitCount(workW,w,o.panelGap))*fitCount(workH,h,o.panelGap),
                        qint64(fitCount(workW,h,o.panelGap))*fitCount(workH,w,o.panelGap));
    };
    double panelArea=effective.width()*effective.height();
    // Layer 1: envelope candidates, ranked by total PCS across the whole Panel.
    struct Candidate{QSizeF set;int rows=0,cols=0,rotation=0,sets=0,total=0;double util=0;};
    QVector<Candidate> candidates;
    QSizeF bounds=contour::bounds(source).size();
    // The rib / channel width is added between PCS on top of the process minimum
    // clearance, so the SET envelope derives from the original PCS size plus rib
    // width and neighbouring PCS keep a real, visible separation.
    double clearance=std::max(o.minimumGap,o.ribWidth);
    double gap=clearance+gapSlack(o.tolerance);
    // Regular arrays are centred by generate(), so asymmetric allowances need
    // the larger of each pair on both sides to stay inside the fixed SET.
    double marginX=std::max(o.left,o.right),marginY=std::max(o.bottom,o.top);
    for(int rotation:o.allowRotate?QVector<int>{0,90}:QVector<int>{0})
        for(int rows=1;rows<=20;++rows)for(int cols=1;cols<=20&&rows*cols<=400;++cols){
            SizeEstimateOptions e;e.rows=rows;e.columns=cols;e.rotation=rotation;e.gapX=e.gapY=gap;
            e.left=e.right=marginX;e.bottom=e.top=marginY;
            SizeEstimate r;try{r=estimateSize(bounds,e);}catch(const std::exception&){continue;}
            qint64 sets=setsIn(r.set.width(),r.set.height());
            if(sets<1||sets>1000000)continue;
            candidates.append({r.set,rows,cols,rotation,int(sets),int(sets)*rows*cols,100.*sets*r.set.width()*r.set.height()/panelArea});
        }
    std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b){
        if(a.total!=b.total)return a.total>b.total;
        if(std::abs(a.util-b.util)>1e-9)return a.util>b.util;
        if(a.rows!=b.rows)return a.rows<b.rows;
        return a.cols<b.cols;});
    QVector<Candidate> top;
    for(const auto& c:candidates){
        bool duplicate=false;
        for(const auto& t:top)if(std::abs(t.set.width()-c.set.width())<1e-6&&std::abs(t.set.height()-c.set.height())<1e-6){duplicate=true;break;}
        if(!duplicate)top.append(c);
        if(top.size()>=o.maxCandidates)break;
    }
    if(top.isEmpty()){out.message="Panel 放不下任何 SET：请检查 Panel 尺寸 / 预留、SET 四边预留或 PCS 尺寸。";return out;}
    const auto& env=top.first();
    out.options=Options{};out.options.fixedPanel=true;out.options.fitCount=false;out.options.explicitPitch=false;
    out.options.panelWidth=env.set.width();out.options.panelHeight=env.set.height();
    out.options.rows=env.rows;out.options.columns=env.cols;out.options.rotation=env.rotation;
    out.options.gapX=out.options.gapY=gap;out.options.pitchX=out.options.pitchY=gap;
    out.options.left=o.left;out.options.right=o.right;out.options.bottom=o.bottom;out.options.top=o.top;
    out.options.minimumGap=clearance;out.options.tolerance=o.tolerance;
    out.options.rails=false;out.options.automaticBridges=false;
    out.setSize=env.set;out.pcsPerSet=env.rows*env.cols;out.setsPerPanel=env.sets;out.totalPcs=env.total;
    out.setUtilization=env.util;out.fromEnvelope=true;
    // Layer 2: real-geometry refinement inside each candidate SET, then shrink
    // the SET to the verified array bounds and re-count SETs per Panel.
    int variants=o.allowMirror?2:1,runs=int(top.size())*variants,done=0;
    int perChecks=std::max(1000,o.maxChecks/runs),perMs=std::max(500,o.maxMilliseconds/runs);
    for(const auto& c:top)for(int mirror=0;mirror<variants;++mirror){
        if(stopped()){out.cancelled=true;break;}
        if(timer.elapsed()>=o.maxMilliseconds){out.truncated=true;break;}
        Options base;base.fixedPanel=true;base.fitCount=false;base.explicitPitch=false;
        base.panelWidth=c.set.width();base.panelHeight=c.set.height();
        base.left=o.left;base.right=o.right;base.bottom=o.bottom;base.top=o.top;
        base.minimumGap=clearance;base.tolerance=o.tolerance;
        base.mirrorX=o.allowMirror&&mirror==1;base.rails=false;base.automaticBridges=false;
        NestSettings settings;settings.quarterTurn=o.allowRotate;settings.maxChecks=perChecks;
        settings.maxMilliseconds=std::min(perMs,int(o.maxMilliseconds-timer.elapsed()));
        if(progress)progress(done,runs);
        OptimizeResult found;
        try{found=autoPanelize(source,base,settings,cancelled);}catch(const std::exception&){++done;continue;}
        ++done;
        if(found.cancelled){out.cancelled=true;break;}
        if(!found.pieces)continue;
        // The tight SET needs the verified array bounds; one extra placement-only
        // generate per surviving candidate (<= maxCandidates * variants) is cheap
        // next to the search itself.
        Result verified;
        try{verified=generate(source,found.options,false);}catch(const std::exception&){continue;}
        // Shrink the SET to the verified array bounds. Independent placements keep
        // their search-frame offsets, so rebase them onto the (symmetric) allowance
        // origin; regular arrays are centred by generate() and keep the candidate SET.
        QSizeF tight;
        Options adjusted=found.options;
        if(found.options.independent){
            double mx=std::max(o.left,o.right),my=std::max(o.bottom,o.top);
            // QRectF::top()/left() are the min corner; bottom()/right() are max.
            QPointF shift(mx-verified.arrayBounds.left(),my-verified.arrayBounds.top());
            for(auto& p:adjusted.placements)p.offset+=shift;
            tight=QSizeF(verified.arrayBounds.width()+2*mx,verified.arrayBounds.height()+2*my);
        }else{
            tight=c.set;
        }
        adjusted.panelWidth=tight.width();adjusted.panelHeight=tight.height();adjusted.fixedPanel=true;
        qint64 sets=setsIn(tight.width(),tight.height());
        if(sets<1||sets>1000000)continue;
        int total=int(sets)*found.pieces;
        double setUtil=100.*sets*tight.width()*tight.height()/panelArea;
        double tightArea=tight.width()*tight.height(),bestArea=out.setSize.width()*out.setSize.height();
        if(total>out.totalPcs||(total==out.totalPcs&&(setUtil>out.setUtilization+1e-9||(std::abs(setUtil-out.setUtilization)<=1e-9&&tightArea<bestArea-1e-9)))){
            out.options=adjusted;
            out.setSize=tight;out.pcsPerSet=found.pieces;out.setsPerPanel=int(sets);out.totalPcs=total;
            out.setUtilization=setUtil;
            out.mirrored=found.options.mirrorX||found.options.mirrorY;out.fromEnvelope=false;
        }
    }
    if(progress)progress(runs,runs);
    out.message=QString("按 Panel 自动计算 SET（Array）：Panel 名义 %1 × %2 mm，赠送边 %3 mm/轴，有效 %4 × %5 mm；可放 %6 个 SET；SET %7 × %8 mm；利用率 = SET 数量 × SET 面积 / Panel 有效面积 = %9。%10%11%12")
        .arg(value(o.panel.width(),2),value(o.panel.height(),2),value(o.giftPerAxis,3))
        .arg(value(effective.width(),3),value(effective.height(),3)).arg(out.setsPerPanel)
        .arg(value(out.setSize.width(),3),value(out.setSize.height(),3))
        .arg(value(out.setUtilization,2)+"%")
        .arg(out.fromEnvelope?"包络规则阵列（真实轮廓搜索未超过）。":"真实轮廓搜索（含互扣/交错）。")
        .arg(out.mirrored?"已按镜像模板：制造方向反转，投产前须工程确认。":"未镜像。")
        .arg(out.truncated?"达到搜索预算，未穷举全部候选。":"");
    return out;
}
}