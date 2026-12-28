#include "PanelModePlanner.h"
#include "core/ContourOperations.h"
#include <QElapsedTimer>
#include <algorithm>
#include <stdexcept>

namespace cad::engineering::panel {
namespace {
QVector<PcsPlacement> ringPlacements(const Entity& source,const Options& base){
    const double tol=base.tolerance,slack=gapSlack(tol),gap=base.minimumGap+slack;
    auto b=contour::bounds(source);const double bw=b.width(),bh=b.height();
    const double w=base.panelWidth,h=base.panelHeight,L=base.left,R=base.right,B=base.bottom,T=base.top;
    QVector<PcsPlacement> pl;
    for(double x=L;x+bw<=w-R+tol;x+=bw+gap){pl.append({{x,h-T-bh},0,0});pl.append({{x,B},180,0});}
    for(double y=B+bh+gap;y+bw<=h-T-bh-gap+tol;y+=bw+gap){pl.append({{L,y},90,0});pl.append({{w-R-bh,y},270,0});}
    return pl;
}
// Shared tail: WPNL material feasibility + mirror notice, identical for every strategy.
void finalizeCandidate(ModeCandidate& c,const Entity& source,const Options& base,const fpc::Material& material){
    if(!c.valid)return;
    c.message+=base.mirrorX||base.mirrorY?" 按已启用的 PCS 镜像校验，制造方向需确认。":" 未启用 PCS 镜像。";
    auto set=fpc::fromPanel(c.name,c.result,c.options);
    try{auto layouts=fpc::compare(material,{set});if(!layouts.isEmpty())c.material=layouts.first();
        else c.message+=" WPNL 无可行 SET 排布；请检查材料尺寸、边距及阻抗条 / 中裁。";
    }catch(const std::exception& e){c.message+=" WPNL 计算失败："+QString::fromUtf8(e.what());}
}
Options regularBase(const Options& base){
    Options p=base;p.independent=false;p.placements.clear();p.fitCount=false;p.bridges.clear();return p;
}
ModeCandidate genCurrent(const Entity& s,const Options& base,const fpc::Material&,const NestSettings&,const std::function<bool()>&){
    ModeCandidate c;c.strategy=LayoutStrategy::Current;c.options=base;c.result=generate(s,c.options,true);c.valid=true;
    c.message="按当前行列 / 独立位置及原步距校验；不以搜索结果替换当前输入。";return c;
}
ModeCandidate genRegular(const Entity& s,const Options& base,const fpc::Material&,const NestSettings&,const std::function<bool()>&){
    ModeCandidate c;c.strategy=LayoutStrategy::Regular;Options p=regularBase(base);
    p.fitCount=true;p.explicitPitch=base.explicitPitch;p.alternateRows=p.alternateColumns=false;p.rowOffset=0;
    double slack=std::max(0.00001,p.tolerance*0.05);
    if(base.explicitPitch)p.gapX=p.gapY=p.minimumGap;
    p.gapX=std::max(p.gapX,p.minimumGap+slack);p.gapY=std::max(p.gapY,p.minimumGap+slack);
    c.result=generate(s,p,true);c.options=p;c.valid=true;
    c.options.rows=c.result.rows;c.options.columns=c.result.columns;c.options.fitCount=false;
    c.message=base.explicitPitch?QString("按指定步距 X %1 / Y %2 mm 自动计算行列；步距不是净距，允许外接框互扣，仍校验真实轮廓。").arg(value(base.pitchX,6),value(base.pitchY,6))
        :QString("按 PCS 外接尺寸 + 净距自动计算规则行列。");
    return c;
}
ModeCandidate genTransform(const Entity& s,const Options& base,const fpc::Material&,const NestSettings&,const std::function<bool()>&,LayoutStrategy kind){
    ModeCandidate c;c.strategy=kind;Options p=regularBase(base);
    p.fitCount=true;p.explicitPitch=false;p.rowOffset=0;
    double slack=std::max(0.00001,p.tolerance*0.05);p.gapX=p.gapY=p.minimumGap+slack;
    p.alternateRows=p.alternateColumns=false;
    if(kind==LayoutStrategy::Rotated)p.rotation=90;
    if(kind==LayoutStrategy::Mirror||kind==LayoutStrategy::YinYang)p.mirrorX=true;
    if(kind==LayoutStrategy::YinYang)p.alternateRows=true;
    c.result=generate(s,p,true);c.options=p;c.valid=true;
    c.options.rows=c.result.rows;c.options.columns=c.result.columns;c.options.fitCount=false;
    c.message=kind==LayoutStrategy::Rotated?"单板整体旋转 90° 平移排列；优化连接器朝向 / 利用率，贴片与过炉方向需评估。"
        :kind==LayoutStrategy::Mirror?"单板水平镜像后排列；注意丝印、焊盘、极性器件与贴片坐标。"
        :"同一拼板内 A/B 面交替（ABAB）；可减少钢网 / 换线，重器件 / BGA / 耐热差器件慎用。";
    return c;
}
ModeCandidate genRing(const Entity& s,const Options& base,const fpc::Material&,const NestSettings&,const std::function<bool()>&){
    ModeCandidate c;c.strategy=LayoutStrategy::Ring;
    auto pl=ringPlacements(s,base);
    if(pl.size()<4)throw std::runtime_error("回字形需要 SET 四边能容纳至少 4 块；请增大 SET 或减小净距。");
    Options p=regularBase(base);p.independent=true;p.placements=pl;p.rows=p.columns=1;p.explicitPitch=false;
    c.result=generate(s,p,true);c.options=p;c.valid=true;
    c.message="单板沿 SET 四边环形排列，中间留工艺 / 镂空区；适合异形板 / 屏蔽框 / 四周工艺边。";return c;
}
ModeCandidate genSearch(const Entity& s,const Options& base,const fpc::Material&,const NestSettings& settings,const std::function<bool()>& cancelled,LayoutStrategy kind){
    ModeCandidate c;c.strategy=kind;Options p=regularBase(base);p.explicitPitch=false;p.gapX=p.gapY=p.minimumGap;
    OptimizeResult found;
    if(kind==LayoutStrategy::Automatic)found=autoPanelize(s,p,settings,cancelled);
    else if(kind==LayoutStrategy::Alternating){
        QElapsedTimer timer;timer.start();auto local=settings;local.maxChecks=std::max(1,settings.maxChecks/2);local.maxMilliseconds=std::max(1,settings.maxMilliseconds/2);
        found=offsetPairs(s,p,local,cancelled);
        int checks=settings.maxChecks-found.considered,ms=int(settings.maxMilliseconds-timer.elapsed());
        if(!found.cancelled&&checks>0&&ms>0){local.maxChecks=checks;local.maxMilliseconds=ms;auto rows=alternatingRows(s,p,local,cancelled);
            int considered=found.considered+rows.considered,rejected=found.rejected+rows.rejected;bool truncated=found.truncated||rows.truncated;
            if(rows.cancelled||rows.pieces>found.pieces)found=rows;
            found.considered=considered;found.rejected=rejected;found.truncated=truncated;}
    }else if(kind==LayoutStrategy::Radial){
        auto local=settings;local.preferLongitudinalStagger=true;local.maxMilliseconds=std::max(1,settings.maxMilliseconds/2);local.maxChecks=std::max(1,settings.maxChecks/2);
        found=alternatingRows(s,p,local,cancelled);
    }else{auto config=settings;config.fillSingles=true;config.pairSeedOnly=kind==LayoutStrategy::PairFill;
        if(config.pairSeedOnly){config.quarterTurn=false;config.denseLattice=false;}
        found=nest(s,p,config,cancelled);}
    if(found.cancelled){c.message="cancelled";return c;}
    c.message=found.message;c.truncated=found.truncated;
    if(found.pieces){c.options=found.options;c.result=generate(s,c.options,true);c.valid=true;}
    if(c.valid&&kind==LayoutStrategy::Radial)c.message="斜向 / 交错放射排列（行错位 + 180° 交替）；SMT 坐标与过炉方向需重点评估。";
    return c;
}
struct Spec {LayoutStrategy strategy;const char* name;const char* note;bool heavy;
    ModeCandidate (*run)(const Entity&,const Options&,const fpc::Material&,const NestSettings&,const std::function<bool()>&);};
ModeCandidate runRotated(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genTransform(s,b,m,n,c,LayoutStrategy::Rotated);}
ModeCandidate runMirror(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genTransform(s,b,m,n,c,LayoutStrategy::Mirror);}
ModeCandidate runYinYang(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genTransform(s,b,m,n,c,LayoutStrategy::YinYang);}
ModeCandidate runAlternating(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genSearch(s,b,m,n,c,LayoutStrategy::Alternating);}
ModeCandidate runMulti(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genSearch(s,b,m,n,c,LayoutStrategy::MultiDirection);}
ModeCandidate runPairFill(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genSearch(s,b,m,n,c,LayoutStrategy::PairFill);}
ModeCandidate runRadial(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genSearch(s,b,m,n,c,LayoutStrategy::Radial);}
ModeCandidate runAutomatic(const Entity&s,const Options&b,const fpc::Material&m,const NestSettings&n,const std::function<bool()>&c){return genSearch(s,b,m,n,c,LayoutStrategy::Automatic);}
// Single registry: adding a panelization method only touches this table + a generator.
const QVector<Spec>& registry(){
    static const QVector<Spec> r{
        {LayoutStrategy::Regular,"正排 / 平移拼板","所有单板方向一致、只平移不旋转不镜像；贴片程序最简单、元件朝向统一，适合常规 SMT 量产。",false,genRegular},
        {LayoutStrategy::Rotated,"旋转拼板（90°）","单板旋转 90°/180° 排列；常用于异形板、金手指、连接器朝向优化以提高利用率，但增加贴片/AOI/过炉方向复杂度。",false,runRotated},
        {LayoutStrategy::Alternating,"180° 对拼 / 倒扣拼板","相邻单板旋转 180°（PDPD/上下颠倒）；适合连接器/金手指/板边器件多的产品，可利用板边空间；注意器件重心、过炉掉件与分板应力。",true,runAlternating},
        {LayoutStrategy::Mirror,"镜像拼板","单板水平/垂直镜像后排列；常用于对称结构、异形板或提高利用率；注意丝印、焊盘、极性器件与贴片坐标。",false,runMirror},
        {LayoutStrategy::YinYang,"阴阳拼板 / 鸳鸯板（ABAB）","同一拼板内 A/B 面交替（ABAB/ABBA）；可减少钢网、换线与贴片程序准备；不适合双面器件差异大、重器件、BGA 或耐热较差器件较多的板。",false,runYinYang},
        {LayoutStrategy::MultiDirection,"嵌套 / 套拼拼板","大板镂空区放入小板或大小板组合；提高利用率、适合异形板与边角料利用；需考虑铣刀间距、连接筋与分板方式。",true,runMulti},
        {LayoutStrategy::Ring,"回字形拼板","单板围绕中间区域环形/方框排列，中间可放工艺区、镂空区或小板；常用于异形板、结构件、屏蔽框、金手指或需四周工艺边的产品。",false,genRing},
        {LayoutStrategy::Radial,"放射状 / 斜向拼板","单板按一定角度围绕中心或斜向排列；多用于特殊异形板、圆形/扇形产品；SMT 坐标与过炉方向需重点评估。",true,runRadial},
        {LayoutStrategy::PairFill,"配对组合＋单块补位","配对组合＋单块补位；提高异形板利用率。",true,runPairFill},
        {LayoutStrategy::Current,"当前输入方案（原行列 / 位置）","按当前输入的行列/位置/步距校验。",false,genCurrent},
        {LayoutStrategy::Automatic,"自动多排（数量优先，无需步距）","数量优先自动搜索多种排法并择优。",true,runAutomatic},
    };
    return r;
}
const Spec* find(LayoutStrategy s){for(const auto& x:registry())if(x.strategy==s)return &x;return nullptr;}
}
QString nameFor(LayoutStrategy s){auto* x=find(s);return x?QString::fromUtf8(x->name):QString();}
QString methodNote(LayoutStrategy s){auto* x=find(s);return x?QString::fromUtf8(x->note):QString();}
ModeComparison compareModes(const Entity& source,const Options& base,const fpc::Material& material,LayoutStrategy strategy,
                            const NestSettings& settings,const std::function<bool()>& cancelled,bool fastOnly,bool heavyOnly){
    fpc::workArea(material);
    if(!base.fixedPanel)throw std::runtime_error("排版方案比较需要固定 SET，请先输入 SET 宽高。");
    if(!base.bridges.isEmpty())throw std::runtime_error("方案搜索不能复用手动连接筋，请先清空并在应用方案后复核。");
    if(strategy!=LayoutStrategy::CompareAll&&strategy!=LayoutStrategy::Automatic&&!find(strategy))throw std::runtime_error("排版方式无效。");
    QVector<LayoutStrategy> modes;
    if(strategy==LayoutStrategy::CompareAll||strategy==LayoutStrategy::Automatic){
        for(const auto& x:registry()){
            if(x.strategy==LayoutStrategy::Current||x.strategy==LayoutStrategy::Automatic||x.strategy==LayoutStrategy::PairFill)continue;
            if(fastOnly&&x.heavy)continue;
            if(heavyOnly&&!x.heavy)continue;
            modes.append(x.strategy);
        }
    }else modes=QVector<LayoutStrategy>{strategy};
    if(!heavyOnly&&strategy!=LayoutStrategy::Automatic&&(base.explicitPitch||base.independent))modes.prepend(LayoutStrategy::Current);
    ModeComparison out;
    for(auto mode:modes){
        if(cancelled&&cancelled()){out.cancelled=true;break;}
        auto* spec=find(mode);if(!spec)continue;
        ModeCandidate c;
        try{c=spec->run(source,base,material,settings,cancelled);
            if(c.message=="cancelled"){out.cancelled=true;break;}
            finalizeCandidate(c,source,base,material);
        }catch(const std::exception& e){c.strategy=mode;c.name=nameFor(mode);c.message=QString::fromUtf8(e.what());}
        out.candidates.append(std::move(c));
    }
    if(cancelled&&cancelled())out.cancelled=true;
    if(out.cancelled)out.candidates.clear();
    return out;
}
}