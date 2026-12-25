#include "PanelModePlanner.h"
#include "core/ContourOperations.h"
#include <QElapsedTimer>
#include <algorithm>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
QString nameFor(LayoutStrategy s){
    switch(s){case LayoutStrategy::Regular:return "正排／规则阵列";case LayoutStrategy::Alternating:return "倒扣对拼／交错";
    case LayoutStrategy::PairFill:return "配对组合＋单块补位";case LayoutStrategy::MultiDirection:return "多方向异形套排";
    case LayoutStrategy::Current:return "当前输入方案（原行列 / 位置）";
    case LayoutStrategy::Automatic:return "自动多排（数量优先，无需步距）";
    case LayoutStrategy::CompareAll:break;}return {};
}
}
ModeComparison compareModes(const Entity& source,const Options& base,const fpc::Material& material,LayoutStrategy strategy,
                            const NestSettings& settings,const std::function<bool()>& cancelled){
    fpc::workArea(material);
    if(!base.fixedPanel)throw std::runtime_error("排版方案比较需要固定 SET，请先输入 SET 宽高。");
    if(!base.bridges.isEmpty())throw std::runtime_error("方案搜索不能复用手动连接筋，请先清空并在应用方案后复核。");
    if(strategy!=LayoutStrategy::Regular&&strategy!=LayoutStrategy::Alternating&&strategy!=LayoutStrategy::PairFill&&strategy!=LayoutStrategy::MultiDirection&&strategy!=LayoutStrategy::CompareAll&&strategy!=LayoutStrategy::Automatic)throw std::runtime_error("排版方式无效。");
    QVector<LayoutStrategy> modes=strategy==LayoutStrategy::CompareAll?QVector<LayoutStrategy>{LayoutStrategy::Regular,LayoutStrategy::Alternating,LayoutStrategy::PairFill,LayoutStrategy::MultiDirection}
        :strategy==LayoutStrategy::Automatic?QVector<LayoutStrategy>{LayoutStrategy::Regular,LayoutStrategy::Alternating,LayoutStrategy::PairFill,LayoutStrategy::MultiDirection,LayoutStrategy::Automatic}
        :QVector<LayoutStrategy>{strategy};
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
