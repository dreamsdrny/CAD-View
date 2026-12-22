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
qint64 fitCount(double available,double size,double gap){
    if(size<=0||available+1e-8<size)return 0;
    return qint64(std::clamp(std::floor((available+gap+1e-8)/(size+gap)),0.,1e9));
}
}
PanelSetFit fitSetGrid(QSizeF work,QSizeF set,double gapX,double gapY){
    if(!std::isfinite(gapX)||!std::isfinite(gapY)||gapX<0||gapY<0)return {};
    for(double size:{work.width(),work.height(),set.width(),set.height()})
        if(!std::isfinite(size)||size<=0)return {};
    PanelSetFit fit;
    fit.columns=fitCount(work.width(),set.width(),gapX);
    fit.rows=fitCount(work.height(),set.height(),gapY);
    const auto rotatedColumns=fitCount(work.width(),set.height(),gapX);
    const auto rotatedRows=fitCount(work.height(),set.width(),gapY);
    if(rotatedColumns*rotatedRows>fit.columns*fit.rows){
        fit.columns=rotatedColumns;fit.rows=rotatedRows;fit.rotation=90;
    }
    fit.count=fit.columns*fit.rows;
    return fit;
}
PanelSetFit panelSetFit(QSizeF panel,double gift,double margin,double gap,QSizeF set){
    if(!std::isfinite(gift)||!std::isfinite(margin)||gift<0||margin<0)return {};
    const QSizeF effective(panel.width()-gift,panel.height()-gift);
    auto fit=fitSetGrid({effective.width()-2*margin,effective.height()-2*margin},set,gap,gap);
    if(fit.count)fit.utilization=std::min(100.,100.*fit.count*set.width()*set.height()/(effective.width()*effective.height()));
    return fit;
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
    AutoSetResult out;out.panel=o.panel;QElapsedTimer timer;timer.start();
    auto stopped=[&]{return cancelled&&cancelled();};
    auto setsIn=[&](double w,double h){return panelSetFit(o.panel,o.giftPerAxis,o.panelMargin,o.panelGap,{w,h}).count;};
    double panelArea=effective.width()*effective.height();
    // Layer 1: envelope candidates, ranked by total PCS across the whole Panel.
    struct Candidate{QSizeF set;int rows=0,cols=0,rotation=0,sets=0,total=0;double util=0;bool reference=false;};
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
    auto baseFor=[&](QSizeF size){
        Options base=o.useProcess?o.process:Options{};
        if(!o.useProcess)base.rails=base.automaticBridges=false;
        base.fixedPanel=true;base.fitCount=false;base.explicitPitch=false;
        base.independent=base.alternateRows=base.alternateColumns=false;
        base.placements.clear();base.rowOffset=0;base.rows=base.columns=1;base.rotation=0;
        base.panelWidth=size.width();base.panelHeight=size.height();
        base.left=o.left;base.right=o.right;base.bottom=o.bottom;base.top=o.top;
        base.minimumGap=clearance;base.tolerance=o.tolerance;base.gapX=base.gapY=gap;
        return base;
    };
    // Validate the fallback using the same slots/rails as the final output. Large
    // dense candidates may exceed the geometry budget, so try smaller grids too.
    QString rejection;
    int tested=0;
    for(const auto& env:candidates){
        if(stopped()){out.cancelled=true;return out;}
        if(++tested>32||timer.elapsed()>=o.maxMilliseconds){out.truncated=true;break;}
        auto trial=baseFor(env.set);trial.rows=env.rows;trial.columns=env.cols;trial.rotation=env.rotation;
        try{generate(source,trial,o.useProcess);}
        catch(const std::exception& e){rejection=QString::fromUtf8(e.what());continue;}
        out.options=trial;out.setSize=env.set;out.pcsPerSet=env.rows*env.cols;
        out.setsPerPanel=env.sets;out.totalPcs=env.total;out.setUtilization=env.util;out.fromEnvelope=true;
        break;
    }
    const bool referenceFits=o.referenceSet.isValid()&&!o.referenceSet.isEmpty()&&setsIn(o.referenceSet.width(),o.referenceSet.height())>0;
    if(referenceFits){Candidate reference;reference.set=o.referenceSet;reference.reference=true;top.prepend(reference);}
    if(top.isEmpty()){out.message="Panel 放不下任何 SET：请检查 Panel 尺寸 / 预留、SET 四边预留或 PCS 尺寸。";return out;}
    // Layer 2: real-geometry refinement inside each candidate SET, then shrink
    // the SET to the verified array bounds and re-count SETs per Panel.
    int variants=o.regularOnly?0:(o.allowMirror?2:1),runs=int(top.size())*variants,done=0;
    int perChecks=runs>0?std::clamp(o.maxChecks/runs,1000,200000):0,perMs=runs>0?std::clamp(o.maxMilliseconds/runs,500,120000):0;
    int referencePieces=0;
    for(const auto& c:top)for(int mirror=0;mirror<variants;++mirror){
        if(stopped()){out.cancelled=true;break;}
        if(timer.elapsed()>=o.maxMilliseconds){out.truncated=true;break;}
        auto base=baseFor(c.set);
        if(mirror)base.mirrorX=!base.mirrorX;
        // Absolute tooling coordinates belong to their original frame; do not
        // rebase a layout with them to a different SET origin.
        const bool keepSize=c.reference||!base.aux.isEmpty();
        NestSettings settings;settings.quarterTurn=o.allowRotate;settings.maxChecks=perChecks;
        settings.maxMilliseconds=std::min(perMs,int(o.maxMilliseconds-timer.elapsed()));
        if(progress)progress(done,runs);
        OptimizeResult found;
        try{found=autoPanelize(source,base,settings,cancelled);}catch(const std::exception&){++done;continue;}
        ++done;
        if(found.cancelled){out.cancelled=true;break;}
        out.truncated|=found.truncated;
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
        if(found.options.independent&&!keepSize){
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
        const bool better=total>out.totalPcs||(total==out.totalPcs&&(setUtil>out.setUtilization+1e-9||(std::abs(setUtil-out.setUtilization)<=1e-9&&tightArea<bestArea-1e-9)));
        if(better||c.reference){
            try{generate(source,adjusted,o.useProcess);}
            catch(const std::exception& e){rejection=QString::fromUtf8(e.what());continue;}
        }
        if(c.reference)referencePieces=std::max(referencePieces,found.pieces);
        if(better){
            out.options=adjusted;
            out.setSize=tight;out.pcsPerSet=found.pieces;out.setsPerPanel=int(sets);out.totalPcs=total;
            out.setUtilization=setUtil;
            out.mirrored=found.options.mirrorX||found.options.mirrorY;out.fromEnvelope=false;
        }
    }
    if(stopped()){out.cancelled=true;return out;}
    if(progress)progress(runs,runs);
    if(!out.totalPcs){out.message="未找到通过工艺校验的 SET。"+(rejection.isEmpty()?QString():" "+rejection);return out;}
    out.message=QString("按 Panel 自动计算 SET（Array）：Panel 名义 %1 × %2 mm，赠送边 %3 mm/轴，有效 %4 × %5 mm；可放 %6 个 SET；SET %7 × %8 mm；利用率 = SET 数量 × SET 面积 / Panel 有效面积 = %9。%10%11%12")
        .arg(value(o.panel.width(),2),value(o.panel.height(),2),value(o.giftPerAxis,3))
        .arg(value(effective.width(),3),value(effective.height(),3)).arg(out.setsPerPanel)
        .arg(value(out.setSize.width(),3),value(out.setSize.height(),3))
        .arg(value(out.setUtilization,2)+"%")
        .arg(o.regularOnly?"规则阵列（行列整齐，未做异形互扣）。":(out.fromEnvelope?"包络规则阵列（真实轮廓搜索未超过）。":"真实轮廓搜索（含互扣/交错）。"))
        .arg(out.mirrored?"已按镜像模板：制造方向反转，投产前须工程确认。":"未镜像。")
        .arg(out.truncated?"达到搜索预算，未穷举全部候选。":"");
    if(o.referenceSet.isValid()&&!o.referenceSet.isEmpty()){
        const auto fit=panelSetFit(o.panel,o.giftPerAxis,o.panelMargin,o.panelGap,o.referenceSet);
        const auto name=QString("\n参考 SET %1 × %2 mm：").arg(value(o.referenceSet.width(),2),value(o.referenceSet.height(),2));
        if(referencePieces)out.message+=name+QString("%1 PCS/SET，%2 SET/Panel，合计 %3 PCS/Panel，拼版利用率 %4%。")
            .arg(referencePieces).arg(fit.count).arg(fit.count*referencePieces).arg(value(fit.utilization,2));
        else out.message+=name+(fit.count?"预算内未找到通过校验的排布。":"当前 Panel 放不下。");
    }
    return out;
}
MultiPanelSetResult autoSetAcrossPanels(const Entity& source,const AutoSetOptions& base,const QVector<QSizeF>& panels,
                                        const std::function<bool()>& cancelled,const std::function<void(int,int)>& progress){
    MultiPanelSetResult out;
    if(panels.isEmpty()){out.message="没有候选材料尺寸。";return out;}
    if(panels.size()>32){out.message="候选材料尺寸最多 32 个，请减少。";return out;}
    const int n=panels.size();
    for(int i=0;i<n;++i){
        if(cancelled&&cancelled()){out.cancelled=true;break;}
        AutoSetOptions o=base;o.panel=panels[i];
        // Slice the total budget across materials so one large sheet cannot
        // starve the rest; each material still gets a usable minimum.
        o.maxChecks=std::max(1000,base.maxChecks/n);
        o.maxMilliseconds=std::max(1000,int(base.maxMilliseconds/n));
        if(progress)progress(i,n);
        AutoSetResult r;
        try{r=autoSetFromPanel(source,o,cancelled);}
        catch(const std::exception& e){r.message=QString::fromUtf8(e.what());}
        out.truncated|=r.truncated;
        if(r.cancelled){out.cancelled=true;break;}
        out.results.append(r);
    }
    if(progress)progress(n,n);
    std::stable_sort(out.results.begin(),out.results.end(),[](const AutoSetResult& a,const AutoSetResult& b){
        if(a.totalPcs!=b.totalPcs)return a.totalPcs>b.totalPcs;
        if(std::abs(a.setUtilization-b.setUtilization)>1e-9)return a.setUtilization>b.setUtilization;
        return a.setSize.width()*a.setSize.height()<b.setSize.width()*b.setSize.height();});
    if(out.cancelled){out.message="多材料自动拼版已取消，未应用结果。";return out;}
    if(out.results.isEmpty()||out.results.first().totalPcs<=0){
        out.message="所有候选材料尺寸均未找到通过校验的拼版；请检查 PCS 外形、四边预留、净距与工艺边。";
        return out;
    }
    const auto& best=out.results.first();
    out.message=QString("多材料自动拼版（总 PCS 优先）：最优材料 %1 × %2 mm → SET %3 × %4 mm，%5 PCS/SET × %6 SET = %7 PCS，利用率 %8%。%9%10")
        .arg(value(best.panel.width(),2),value(best.panel.height(),2))
        .arg(value(best.setSize.width(),3),value(best.setSize.height(),3))
        .arg(best.pcsPerSet).arg(best.setsPerPanel).arg(best.totalPcs)
        .arg(value(best.setUtilization,2))
        .arg(best.mirrored?"含镜像互扣（制造方向反转，须工程确认）。":"")
        .arg(out.truncated?"部分材料达到搜索预算，未穷举。":"有限搜索，非全局最优。");
    return out;
}
}
