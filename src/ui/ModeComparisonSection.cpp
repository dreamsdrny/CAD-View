#include "ModeComparisonSection.h"
#include "engineering/Panelization.h"
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>

namespace cad::ui {
using engineering::panel::ModeComparison;
using engineering::panel::ModeCandidate;
ModeComparisonSection::ModeComparisonSection(QWidget* parent):QWidget(parent){
    auto* layout=new QVBoxLayout(this);
    auto* hint=new QLabel("固定 SET 的多种排版独立搜索；材料尺寸、四边预留、SET 间距、良率及订单数量使用“WPNL / 材料方案 / 开料”页当前输入。点击行预览，确认后应用。");
    hint->setWordWrap(true);layout->addWidget(hint);
    auto* bar=new QHBoxLayout;summary_=new QLabel;summary_->setObjectName("panelModeMaterialSummary");summary_->setWordWrap(true);bar->addWidget(summary_,1);
    settingsBtn_=new QPushButton("设置材料尺寸 / 出货");settingsBtn_->setObjectName("panelModeMaterialSettings");bar->addWidget(settingsBtn_);layout->addLayout(bar);
    table_=new QTableWidget(0,13);table_->setObjectName("panelModeResults");
    table_->setHorizontalHeaderLabels({"排版方式","SET 尺寸 mm","PCS/SET","最小净距 mm","辅助PCS占SET%","SET/WPNL","拼版利用率SET占WPNL%","辅助PCS占WPNL%","毛PCS/WPNL","已有材料预计出货","订单所需WPNL","订单预计出货","状态 / 失败原因"});
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);table_->setSelectionMode(QAbstractItemView::SingleSelection);table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);layout->addWidget(table_);
    auto* actions=new QHBoxLayout;apply_=new QPushButton("应用选中方案到 SET");apply_->setObjectName("panelApplyMode");apply_->setEnabled(false);actions->addWidget(apply_);
    actions->addWidget(new QLabel("预览为 SET 图；应用后可继续在材料页查看 WPNL 与出货明细。"));layout->addLayout(actions);
    connect(settingsBtn_,&QPushButton::clicked,this,[this]{emit settingsRequested();});
    connect(apply_,&QPushButton::clicked,this,[this]{int r=table_->currentRow();if(r>=0&&r<candidates_.size()&&candidates_[r].valid)emit applyRequested(candidates_[r]);});
    connect(table_,&QTableWidget::itemSelectionChanged,this,[this]{int r=table_->currentRow();bool ok=r>=0&&r<candidates_.size()&&candidates_[r].valid;apply_->setEnabled(ok&&!busy());if(ok)emit previewRequested(candidates_[r]);});
}
void ModeComparisonSection::setMaterialSummary(const QString& text){summary_->setText(text);}
bool ModeComparisonSection::busy()const{return fast_.busy()||heavy_.busy();}
void ModeComparisonSection::cancel(){fast_.cancel();heavy_.cancel();}
void ModeComparisonSection::wait(){fast_.wait();heavy_.wait();}
void ModeComparisonSection::invalidate(){candidates_.clear();table_->setRowCount(0);apply_->setEnabled(false);}
void ModeComparisonSection::start(const Entity& source,const engineering::panel::Options& process,const engineering::fpc::Material& material,const engineering::panel::NestSettings& settings,engineering::panel::LayoutStrategy selected,bool portfolio){
    source_=source;process_=process;material_=material;nestSettings_=settings;portfolio_=portfolio;
    invalidate();emit busyChanged(true);
    auto s=source;auto p=process;auto m=material;auto st=settings;auto sel=selected;const bool fast=portfolio;
    fast_.start([s,p,m,st,sel,fast](std::function<bool()> cancelled){return engineering::panel::compareModes(s,p,m,sel,st,cancelled,fast,false);},
        [this](ModeComparison r){
            if(r.cancelled){emit busyChanged(false);emit status("方案搜索已取消或输入已变化，未应用结果。");return;}
            candidates_=r.candidates;populate();
            if(portfolio_)launchHeavy();
            else{emit busyChanged(false);
                bool any=false;for(const auto& c:candidates_)any|=c.valid;
                emit status(QString("方案比较完成：%1 项；%2").arg(candidates_.size()).arg(any?"已选中已验证 PCS 数量最多的方案；点击“应用选中方案到 SET”后生成图纸。":"没有可应用的 SET 方案，请查看“状态 / 失败原因”列。"));}
        });
}
void ModeComparisonSection::launchHeavy(){
    heavyPending_=true;
    auto s=source_;auto p=process_;auto m=material_;auto st=nestSettings_;
    heavy_.start([s,p,m,st](std::function<bool()> cancelled){return engineering::panel::compareModes(s,p,m,engineering::panel::LayoutStrategy::Automatic,st,cancelled,false,true);},
        [this](ModeComparison r){heavyPending_=false;emit busyChanged(false);
            if(r.cancelled)return;
            candidates_+=r.candidates;populate();
            bool any=false;for(const auto& c:candidates_)any|=c.valid;
            emit status(QString("方案比较完成：%1 项（含交错 / 嵌套 / 斜向）；%2").arg(candidates_.size()).arg(any?"有限搜索，非全局最优；已选中 PCS 最多的已验证方案。":"没有可应用的 SET 方案，请查看“状态 / 失败原因”列。"));});
}
void ModeComparisonSection::populate(){
    table_->setRowCount(candidates_.size());
    int best=-1;
    for(int row=0;row<candidates_.size();++row){const auto& c=candidates_[row];
        if(c.valid&&(best<0||c.result.pcs.size()>candidates_[best].result.pcs.size()))best=row;
        auto val=[](double v){return QString::number(v,'f',3);};
        auto pct=[](double v){return QString::number(v,'f',2)+"%";};
        QStringList cells{c.name,c.valid?val(c.result.panelBounds.width())+" × "+val(c.result.panelBounds.height()):"—",c.valid?QString::number(c.result.pcs.size()):"无可行方案",c.valid?val(c.result.minimumGap):"—",c.valid?pct(c.result.utilization):"—"};
        if(c.material){const auto& x=c.material->metrics;cells<<QString::number(x.setsPerPanel)<<pct(x.setPanelUtilization)<<pct(x.pcsPanelUtilization)<<QString::number(x.piecesPerPanel)<<QString::number(x.availableShipment)<<QString::number(x.panelsRequired)<<QString::number(x.expectedShipment);}
        else cells<<"—"<<"—"<<"—"<<"—"<<"—"<<"—"<<"—";
        cells<<(c.valid?(c.material?"SET / WPNL 已计算：":"SET 有效，WPNL 未计算："):"不可应用：")+c.message;
        for(int col=0;col<cells.size();++col){auto* item=new QTableWidgetItem(cells[col]);item->setToolTip(c.message);table_->setItem(row,col,item);}
        if(auto* n=table_->item(row,0))n->setToolTip(c.name+"\n"+engineering::panel::methodNote(c.strategy)+"\n"+c.message);}
    if(best>=0)table_->selectRow(best);else if(!candidates_.isEmpty())table_->selectRow(0);
}
}