#include "PanelModePlanner.h"
#include "core/ContourOperations.h"
#include <QElapsedTimer>
#include <algorithm>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
QString nameFor(LayoutStrategy s){
    switch(s){case LayoutStrategy::Regular:return "正排 / 平移拼板";case LayoutStrategy::Rotated:return "旋转拼板（90°）";
    case LayoutStrategy::Alternating:return "180° 对拼 / 倒扣拼板";case LayoutStrategy::Mirror:return "镜像拼板";
    case LayoutStrategy::YinYang:return "阴阳拼板 / 鸳鸯板（ABAB）";case LayoutStrategy::Ring:return "回字形拼板";
    case LayoutStrategy::Radial:return "放射状 / 斜向拼板";case LayoutStrategy::PairFill:return "配对组合＋单块补位";
    case LayoutStrategy::MultiDirection:return "嵌套 / 套拼拼板";
    case LayoutStrategy::Current:return "当前输入方案（原行列 / 位置）";
    case LayoutStrategy::Automatic:return "自动多排（数量优先，无需步距）";
    case LayoutStrategy::CompareAll:break;}return {};
}
QVector<PcsPlacement> ringPlacements(const Entity& source,const Options& base){
    const double tol=base.tolerance,slack=gapSlack(tol),gap=base.minimumGap+slack;
    auto b=contour::bounds(source);const double bw=b.width(),bh=b.height();
    const double w=base.panelWidth,h=base.panelHeight,L=base.left,R=base.right,B=base.bottom,T=base.top;
    QVector<PcsPlacement> pl;
    for(double x=L;x+bw<=w-R+tol;x+=bw+gap){pl.append({{x,h-T-bh},0,0});pl.append({{x,B},180,0});}
    for(double y=B+bh+gap;y+bw<=h-T-bh-gap+tol;y+=bw+gap){pl.append({{L,y},90,0});pl.append({{w-R-bh,y},270,0});}
    return pl;
}
}
QString methodNote(LayoutStrategy s){
    switch(s){
    case LayoutStrategy::Regular:return "所有单板方向一致、只平移不旋转不镜像；贴片程序最简单、元件朝向统一，适合常规 SMT 量产。";
    case LayoutStrategy::Rotated:return "单板旋转 90°/180° 排列；常用于异形板、金手指、连接器朝向优化以提高利用率，但增加贴片/AOI/过炉方向复杂度。";
    case LayoutStrategy::Alternating:return "相邻单板旋转 180°（PDPD/上下颠倒）；适合连接器/金手指/板边器件多的产品，可利用板边空间；注意器件重心、过炉掉件与分板应力。";
    case LayoutStrategy::YinYang:return "同一拼板内 A/B 面交替（ABAB/ABBA）；可减少钢网、换线与贴片程序准备；不适合双面器件差异大、重器件、BGA 或耐热较差器件较多的板。";
    case LayoutStrategy::Mirror:return "单板水平/垂直镜像后排列；常用于对称结构、异形板或提高利用率；注意丝印、焊盘、极性器件与贴片坐标。";
    case LayoutStrategy::Ring:return "单板围绕中间区域环形/方框排列，中间可放工艺区、镂空区或小板；常用于异形板、结构件、屏蔽框、金手指或需四周工艺边的产品。";
    case LayoutStrategy::MultiDirection:return "大板镂空区放入小板或大小板组合；提高利用率、适合异形板与边角料利用；需考虑铣刀间距、连接筋与分板方式。";
    case LayoutStrategy::Radial:return "单板按一定角度围绕中心或斜向排列；多用于特殊异形板、圆形/扇形产品；SMT 坐标与过炉方向需重点评估。";
    case LayoutStrategy::PairFill:return "配对组合＋单块补位；提高异形板利用率。";
    case LayoutStrategy::Current:return "按当前输入的行列/位置/步距校验。";
    case LayoutStrategy::Automatic:return "数量优先自动搜索多种排法并择优。";
    case LayoutStrategy::CompareAll:break;}return {};
}
ModeComparison compareModes(const Entity& source,const Options& base,const fpc::Material& material,LayoutStrategy strategy,
                            const NestSettings& settings,const std::function<bool()>& cancelled){
    fpc::workArea(material);
    if(!base.fixedPanel)throw std::runtime_error("排版方案比较需要固定 SET，请先输入 SET 宽高。");
    if(!base.bridges.isEmpty())throw std::runtime_error("方案搜索不能复用手动连接筋，请先清空并在应用方案后复核。");
    if(strategy!=LayoutStrategy::Regular&&strategy!=LayoutStrategy::Alternating&&strategy!=LayoutStrategy::PairFill&&strategy!=LayoutStrategy::MultiDirection&&strategy!=LayoutStrategy::CompareAll&&strategy!=LayoutStrategy::Automatic
       &&strategy!=LayoutStrategy::Rotated&&strategy!=LayoutStrategy::Mirror&&strategy!=LayoutStrategy::YinYang&&strategy!=LayoutStrategy::Ring&&strategy!=LayoutStrategy::Radial)throw std::runtime_error("排版方式无效。");
    const QVector<LayoutStrategy> portfolio{LayoutStrategy::Regular,LayoutStrategy::Rotated,LayoutStrategy::Alternating,LayoutStrategy::Mirror,LayoutStrategy::YinYang,LayoutStrategy::MultiDirection,LayoutStrategy::Ring,LayoutStrategy::Radial};
    QVector<LayoutStrategy> modes=(strategy==LayoutStrategy::CompareAll||strategy==LayoutStrategy::Automatic)?portfolio:QVector<LayoutStrategy>{strategy};
    if(strategy!=LayoutStrategy::Automatic&&(base.explicitPitch||base.independent))modes.prepend(LayoutStrategy::Current);
    ModeComparison out;
    for(auto mode:modes){
        if(cancelled&&cancelled()){out.cancelled=true;break;}
        ModeCandidate c;c.strategy=mode;c.name=nameFor(mode);
        try{
            Options process=base;process.independent=false;process.placements.clear();process.fitCount=false;process.bridges.clear();
            OptimizeResult found;
            if(mode==LayoutStrategy::Current){
                c.options=base;c.result=generate(source,c.options,true);c.valid=true;
                c.message="按当前行列 / 独立位置及原步距校验；不以搜索结果替换当前输入。";
            }else if(mode==LayoutStrategy::Regular){
                process.fitCount=true;process.explicitPitch=base.explicitPitch;process.alternateRows=process.alternateColumns=false;process.rowOffset=0;
                double slack=std::max(0.00001,process.tolerance*0.05);
                if(base.explicitPitch)process.gapX=process.gapY=process.minimumGap;
                process.gapX=std::max(process.gapX,process.minimumGap+slack);process.gapY=std::max(process.gapY,process.minimumGap+slack);
                c.result=generate(source,process,true);c.options=process;c.valid=true;
                c.options.rows=c.result.rows;c.options.columns=c.result.columns;c.options.fitCount=false;
                c.message=base.explicitPitch?QString("按指定步距 X %1 / Y %2 mm 自动计算行列；步距不是净距，允许外接框互扣，仍校验真实轮廓。").arg(value(base.pitchX,6),value(base.pitchY,6))
                    :QString("按 PCS 外接尺寸 + 净距自动计算规则行列。");
            }else if(mode==LayoutStrategy::Rotated||mode==LayoutStrategy::Mirror||mode==LayoutStrategy::YinYang){
                process.fitCount=true;process.explicitPitch=false;process.rowOffset=0;
                double slack=std::max(0.00001,process.tolerance*0.05);
                process.gapX=process.gapY=process.minimumGap+slack;
                process.alternateRows=process.alternateColumns=false;
                if(mode==LayoutStrategy::Rotated)process.rotation=90;
                if(mode==LayoutStrategy::Mirror||mode==LayoutStrategy::YinYang)process.mirrorX=true;
                if(mode==LayoutStrategy::YinYang)process.alternateRows=true;
                c.result=generate(source,process,true);c.options=process;c.valid=true;
                c.options.rows=c.result.rows;c.options.columns=c.result.columns;c.options.fitCount=false;
                c.message=mode==LayoutStrategy::Rotated?"单板整体旋转 90° 平移排列；优化连接器朝向 / 利用率，贴片与过炉方向需评估。"
                    :mode==LayoutStrategy::Mirror?"单板水平镜像后排列；注意丝印、焊盘、极性器件与贴片坐标。"
                    :"同一拼板内 A/B 面交替（ABAB）；可减少钢网 / 换线，重器件 / BGA / 耐热差器件慎用。";
            }else if(mode==LayoutStrategy::Ring){
                auto pl=ringPlacements(source,base);
                if(pl.size()<4)throw std::runtime_error("回字形需要 SET 四边能容纳至少 4 块；请增大 SET 或减小净距。");
                process.independent=true;process.placements=pl;process.rows=process.columns=1;process.explicitPitch=false;
                c.result=generate(source,process,true);c.options=process;c.valid=true;
                c.message="单板沿 SET 四边环形排列，中间留工艺 / 镂空区；适合异形板 / 屏蔽框 / 四周工艺边。";
            }else if(mode==LayoutStrategy::Radial){
                process.explicitPitch=false;process.gapX=process.gapY=process.minimumGap;
                auto local=settings;local.preferLongitudinalStagger=true;local.maxMilliseconds=std::max(1,settings.maxMilliseconds/2);local.maxChecks=std::max(1,settings.maxChecks/2);
                found=alternatingRows(source,process,local,cancelled);
                if(found.cancelled){out.cancelled=true;break;}
                c.message=found.message;c.truncated=found.truncated;
                if(found.pieces){c.options=found.options;c.result=generate(source,c.options,true);c.valid=true;}
                if(c.valid)c.message="斜向 / 交错放射排列（行错位 + 180° 交替）；SMT 坐标与过炉方向需重点评估。";
            }else{
                process.explicitPitch=false;
                // UI gapX/Y share controls with pitchX/Y. Once a strategy
                // searches its own pitch, neither input pitch is a clearance.
                process.gapX=process.gapY=process.minimumGap;
                if(mode==LayoutStrategy::Automatic)found=autoPanelize(source,process,settings,cancelled);
                else if(mode==LayoutStrategy::Alternating){
                    QElapsedTimer timer;timer.start();auto local=settings;local.maxChecks=std::max(1,settings.maxChecks/2);local.maxMilliseconds=std::max(1,settings.maxMilliseconds/2);
                    found=offsetPairs(source,process,local,cancelled);
                    int checks=settings.maxChecks-found.considered,ms=int(settings.maxMilliseconds-timer.elapsed());
                    if(!found.cancelled&&checks>0&&ms>0){local.maxChecks=checks;local.maxMilliseconds=ms;auto rows=alternatingRows(source,process,local,cancelled);
                        int considered=found.considered+rows.considered,rejected=found.rejected+rows.rejected;bool truncated=found.truncated||rows.truncated;
                        if(rows.cancelled||rows.pieces>found.pieces)found=rows;
                        found.considered=considered;found.rejected=rejected;found.truncated=truncated;}
                }
                else {auto config=settings;config.fillSingles=true;config.pairSeedOnly=mode==LayoutStrategy::PairFill;
                    if(config.pairSeedOnly){config.quarterTurn=false;config.denseLattice=false;}
                    found=nest(source,process,config,cancelled);}
                if(found.cancelled){out.cancelled=true;break;}
                c.message=found.message;c.truncated=found.truncated;
                if(found.pieces){c.options=found.options;c.result=generate(source,c.options,true);c.valid=true;}
            }
            if(c.valid){
                c.message+=base.mirrorX||base.mirrorY?" 按已启用的 PCS 镜像校验，制造方向需确认。":" 未启用 PCS 镜像。";
                auto set=fpc::fromPanel(c.name,c.result,c.options);
                try{auto layouts=fpc::compare(material,{set});if(!layouts.isEmpty())c.material=layouts.first();
                    else c.message+=" WPNL 无可行 SET 排布；请检查材料尺寸、边距及阻抗条 / 中裁。";
                }catch(const std::exception& e){c.message+=" WPNL 计算失败："+QString::fromUtf8(e.what());}
            }
        }catch(const std::exception& e){c.message=QString::fromUtf8(e.what());}
        out.candidates.append(std::move(c));
    }
    if(cancelled&&cancelled())out.cancelled=true;
    if(out.cancelled)out.candidates.clear();
    return out;
}
}
