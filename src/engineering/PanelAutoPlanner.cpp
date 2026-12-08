#include "Panelization.h"
#include "core/ContourOperations.h"
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}}

OptimizeResult autoPairPanel(const Entity& source,const Options& input,const NestSettings& settings,const std::function<bool()>& cancelled){
    if(!input.bridges.isEmpty()||!input.aux.isEmpty())fail("正反双块模式不自动带入连接筋或辅助图形，请先清空并在生成后复核。");
    if(!std::isfinite(input.minimumGap)||input.minimumGap<0||input.minimumGap>1e4)fail("对拼净距无效。");
    for(double margin:{input.left,input.right,input.bottom,input.top})if(!std::isfinite(margin)||margin<0||margin>1e4)fail("对拼外框预留无效。");
    if(cancelled&&cancelled()){OptimizeResult result;result.cancelled=true;result.message="对拼已取消，未应用结果。";return result;}
    contour::validate(source,input.tolerance);auto bounds=contour::bounds(source);
    const double safety=std::max(0.00001,input.tolerance*0.05);
    const double searchExtent=std::max(10.,2*(bounds.width()+bounds.height()+input.minimumGap*2+10));
    if(!std::isfinite(searchExtent)||searchExtent>1e6)fail("对拼外形或净距超过搜索范围。");
    Options search=input;search.fixedPanel=true;search.independent=false;search.placements.clear();search.fitCount=false;search.explicitPitch=false;
    search.panelWidth=search.panelHeight=searchExtent;search.left=search.right=search.bottom=search.top=2;
    search.gapX=search.gapY=search.minimumGap;search.rails=false;search.automaticBridges=false;search.frameRadius=0;
    NestSettings budget=settings;budget.maxPieces=2;budget.maxChecks=std::min(settings.maxChecks,20000);budget.maxMilliseconds=std::min(settings.maxMilliseconds,5000);
    auto found=offsetPairs(source,search,budget,cancelled);
    if(found.cancelled)return found;
    if(found.pieces!=2){found.pieces=0;found.message="未找到满足净距的两块正反对拼；请检查轮廓和净距。";return found;}
    auto pair=generate(source,found.options,true);auto box=pair.arrayBounds;
    Options result=found.options;result.left=input.left;result.right=input.right;result.bottom=input.bottom;result.top=input.top;
    result.panelWidth=box.width()+result.left+result.right+2*safety;result.panelHeight=box.height()+result.bottom+result.top+2*safety;
    for(auto& p:result.placements)p.offset+=QPointF(result.left+safety-box.left(),result.bottom+safety-box.top());
    if(result.panelWidth>1e6||result.panelHeight>1e6)fail("对拼外框超过尺寸限制。");
    auto checked=generate(source,result,true);if(checked.pcs.size()!=2)fail("对拼校验失败。");
    found.options=result;found.pieces=2;found.message=QString("正反对拼：2 PCS，最小净距 %1 mm；X/Y 双向错位搜索，外框由预留自动计算，不含工艺边、连接筋与辅助孔。%2双轮廓和短线仅预览，须人工复核。")
        .arg(value(checked.minimumGap,4)).arg(found.truncated?"部分搜索达到预算，未穷举。":"");return found;
}

OptimizeResult autoPanelize(const Entity& source,const Options& fixedOptions,const NestSettings& settings,const std::function<bool()>& cancelled){
    // Only manufacturing constraints survive at this boundary. Manual layout
    // controls and previously published pitches cannot become search inputs.
    Options input=fixedOptions;input.gapX=input.gapY=input.minimumGap;
    input.pitchX=input.pitchY=1;input.rows=input.columns=1;input.rowOffset=0;
    input.explicitPitch=input.fitCount=input.independent=input.alternateRows=input.alternateColumns=false;input.placements.clear();
    if(!input.fixedPanel||!std::isfinite(input.panelWidth)||!std::isfinite(input.panelHeight)||input.panelWidth<=0||input.panelHeight<=0||input.panelWidth>1e6||input.panelHeight>1e6)fail("自动拼版需要有效的固定 SET 宽高。");
    if(!input.bridges.isEmpty())fail("自动拼版不能复用手动连接筋，请先清空后重新确认。");
    if(settings.maxPieces<1||settings.maxPieces>400||settings.maxChecks<2||settings.maxChecks>200000||settings.maxMilliseconds<2||settings.maxMilliseconds>120000)fail("自动拼版搜索预算无效。");
    if(input.rotation%90||!std::isfinite(input.tolerance)||input.tolerance<1e-6||input.tolerance>0.1)fail("自动拼版旋转角度或几何公差无效。");
    for(double n:{input.left,input.right,input.bottom,input.top,input.minimumGap,input.gapX,input.gapY})if(!std::isfinite(n)||n<0||n>1e6)fail("四边预留和间距必须为有效非负数。");
    if(input.rails){if(!std::isfinite(input.railWidth)||!std::isfinite(input.railClearance)||input.railWidth<=2*input.tolerance||input.railClearance<0)fail("工艺边宽度或净距无效。");if(!railMarginsFit(input,input.tolerance))fail("带工艺边那一边的预留必须覆盖工艺边宽度 + PCS 到工艺边净距；请调整参数或关闭工艺框架。");}
    contour::validate(source,input.tolerance);
    if(input.panelWidth<=input.left+input.right||input.panelHeight<=input.bottom+input.top)fail("四边预留占满 SET 工作区。");
    OptimizeResult out;QElapsedTimer timer;timer.start();QString chosen;double bestArea=std::numeric_limits<double>::infinity();int checked=0,rejected=0;bool truncated=false;
    auto stopped=[&]{return (cancelled&&cancelled())||timer.elapsed()>=settings.maxMilliseconds;};
    // Every sub-strategy publishes only layouts that already passed a full
    // generate(true) manufacturing check and reports their occupied area, so
    // re-validating them here doubled the search cost. Only the unverified
    // regular fit-count candidate still needs the validator (and its row/column
    // conversion); verified results are ranked directly.
    auto publish=[&](const Options& candidate,const QString& method,int verifiedPieces=0,double verifiedArea=0){
        if(stopped())return;
        try{int pieces=verifiedPieces;double occupied=verifiedArea;Options resolved=candidate;
            if(!verifiedPieces){auto r=generate(source,candidate,true);pieces=r.pcs.size();occupied=r.arrayBounds.width()*r.arrayBounds.height();
                if(candidate.fitCount){resolved.rows=r.rows;resolved.columns=r.columns;resolved.fitCount=false;}}
            if(pieces>settings.maxPieces)return;
            if(pieces>out.pieces||(pieces==out.pieces&&occupied<bestArea-1e-8)){out.options=resolved;out.pieces=pieces;bestArea=occupied;out.occupiedArea=occupied;chosen=method;out.fillers=out.pieces;}}
        catch(const std::exception&){++rejected;}
    };
    Options regular=input;regular.independent=false;regular.placements.clear();regular.fitCount=true;regular.explicitPitch=false;regular.alternateRows=regular.alternateColumns=false;regular.rowOffset=0;
    const double slack=std::max(0.00001,input.tolerance*0.05);regular.gapX=regular.gapY=input.minimumGap+slack;
    auto first=int(geo::normalizeAngle(input.rotation));QVector<int> angles=settings.quarterTurn?QVector<int>{first,(first+90)%360}:QVector<int>{first};
    for(int angle:angles){if(stopped())break;regular.rotation=angle;++checked;publish(regular,"规则阵列");}
    auto stage=[&](int method,int maxChecks,int maxMilliseconds){
        if(stopped()||maxChecks<1||maxMilliseconds<1)return;
        NestSettings local=settings;local.maxChecks=maxChecks;local.maxMilliseconds=maxMilliseconds;
        Options options=input;options.independent=false;options.placements.clear();options.fitCount=false;options.explicitPitch=false;
        options.gapX=options.gapY=input.minimumGap;
        try{auto result=method==3?contactLattice(source,options,local,cancelled):method==0?offsetPairs(source,options,local,cancelled):method==1?alternatingRows(source,options,local,cancelled):nest(source,options,local,cancelled);
            checked+=result.considered;rejected+=result.rejected;truncated|=result.truncated;
            if(result.cancelled)return;
            if(result.pieces)publish(result.options,method==3?"固定边界互扣 / 交替阵列":method==0?"二维错位对拼":method==1?"交错异形":"异形套排",result.pieces,result.occupiedArea);}
        catch(const std::exception&){++rejected;}
    };
    stage(3,settings.maxChecks/4,std::min(settings.maxMilliseconds/4,int(settings.maxMilliseconds-timer.elapsed())));
    stage(1,settings.maxChecks/4,std::min(settings.maxMilliseconds/4,int(settings.maxMilliseconds-timer.elapsed())));
    stage(0,settings.maxChecks/4,std::min(settings.maxMilliseconds/4,int(settings.maxMilliseconds-timer.elapsed())));
    int remainingChecks=std::max(0,settings.maxChecks-checked);int remainingMs=std::max(0,int(settings.maxMilliseconds-timer.elapsed()));
    stage(2,remainingChecks,remainingMs);
    if(cancelled&&cancelled()){out={};out.cancelled=true;out.message="自动拼版已取消，未应用结果。";return out;}
    truncated|=timer.elapsed()>=settings.maxMilliseconds;out.considered=checked;out.rejected=rejected;out.truncated=truncated;
    if(out.pieces)out.message=QString("自动拼版：%1 PCS；最佳方案：%2；检查 %3 次。%4仅使用当前单板，不读取参考文件；有限搜索不保证全局最优，工艺需复核。")
        .arg(out.pieces).arg(chosen).arg(out.considered).arg(truncated?"部分搜索达到预算，未穷举。":"");
    else out.message=QString("未找到满足当前 SET、预留、净距和工艺边的已验证方案。%1请检查输入；不代表无解。")
        .arg(truncated?"已达到搜索预算。":"");
    return out;
}
}
