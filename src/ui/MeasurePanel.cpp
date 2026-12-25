#include "MeasurePanel.h"
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTime>
#include <QVariant>
#include <QFileDialog>
#include <QMessageBox>
#include <QSaveFile>

namespace cad::ui {
MeasurePanel::MeasurePanel(QWidget* parent):QWidget(parent) {
    auto* layout=new QVBoxLayout(this);
    auto* liveCaption=new QLabel("实时测量（mm / mil 同步显示）");
    liveCaption->setObjectName("measureCaption");
    layout->addWidget(liveCaption);
    live_=new QLabel("—");
    live_->setObjectName("measureLive");
    live_->setWordWrap(true);
    QFont liveFont=live_->font();liveFont.setBold(true);liveFont.setPointSize(liveFont.pointSize()+1);live_->setFont(liveFont);
    live_->setMinimumHeight(42);
    layout->addWidget(live_);
    note_=new QLabel;
    note_->setObjectName("measureNote");
    note_->setWordWrap(true);
    note_->hide();
    layout->addWidget(note_);
    auto* legend=new QLabel;
    legend->setObjectName("measureSnapLegend");
    legend->setWordWrap(true);
    legend->setTextFormat(Qt::RichText);
    legend->setText("吸附图例（优先级从上到下）：<br>"
        "<span style='color:#00e5ff;'>⊕ 圆心</span> · <span style='color:#3ddc84;'>□ 端点</span> · <span style='color:#ff9b3d;'>× 交点</span><br>"
        "<span style='color:#ffd93d;'>◇ 中点</span> · <span style='color:#b06dff;'>◇ 象限点</span> · <span style='color:#ff6db3;'>● 边上</span> · <span style='color:#9aa7b8;'>· 自由点(0.01mm)</span>");
    legend->setToolTip("测距时鼠标靠近图形自动吸附：圆心→端点→交点→中点→象限点→边上→自由点。光标旁显示类型标签，底部状态栏同步“吸附：xxx”。");
    layout->addWidget(legend);
    layout->addWidget(new QLabel("测量记录（单击定位对象）"));
    records_=new QListWidget;
    records_->setObjectName("measureRecords");
    layout->addWidget(records_,1);
    auto* buttons=new QHBoxLayout;
    auto* clear=new QPushButton("清空记录");
    connect(clear,&QPushButton::clicked,this,&MeasurePanel::clearRecords);
    buttons->addWidget(clear);
    auto* exportCsv=new QPushButton("导出 CSV…");exportCsv->setObjectName("measureExportCsv");
    exportCsv->setToolTip("将全部测量记录导出为 UTF-8 CSV（时间 / 内容 / 对象 ID），可用 Excel 打开做检验记录。");
    connect(exportCsv,&QPushButton::clicked,this,[this]{
        if(records_->count()==0){QMessageBox::information(this,"导出测量记录","当前没有测量记录。");return;}
        auto path=QFileDialog::getSaveFileName(this,"导出测量记录","测量记录.csv","CSV (*.csv)");
        if(path.isEmpty())return;
        if(!path.endsWith(".csv",Qt::CaseInsensitive))path+=".csv";
        QString error;
        if(exportRecords(path,&error))QMessageBox::information(this,"导出测量记录","已导出 "+QString::number(records_->count())+" 条记录：\n"+path);
        else QMessageBox::warning(this,"导出测量记录",error);
    });
    buttons->addWidget(exportCsv);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    connect(records_,&QListWidget::itemClicked,this,[this](QListWidgetItem* item){
        QVector<EntityId> ids;
        for(const auto& value:item->data(Qt::UserRole).toList()) ids.append(value.toULongLong());
        emit recordActivated(ids);
    });
}
void MeasurePanel::setLive(QString text) {
    live_->setText(text.isEmpty()?"—":text);
}
void MeasurePanel::setUnitNote(QString text) {
    note_->setText(text);
    note_->setVisible(!text.isEmpty());
}
void MeasurePanel::addRecord(QString text, const QVector<EntityId>& ids) {
    auto* item=new QListWidgetItem(QTime::currentTime().toString("HH:mm:ss")+" · "+text,records_);
    QVariantList values;
    for(auto id:ids) if(id) values.append(QVariant::fromValue<qulonglong>(id));
    item->setData(Qt::UserRole,values);
    // Keep the record widget bounded for long measurement sessions.
    while(records_->count()>5000)delete records_->takeItem(0);
    records_->scrollToBottom();
}
void MeasurePanel::clearRecords() {
    records_->clear();
}
bool MeasurePanel::exportRecords(const QString& path,QString* error) const {
    auto reject=[&](QString text){if(error)*error=std::move(text);return false;};
    if(path.isEmpty())return reject("导出路径为空。");
    auto cell=[](QString text){
        if(text.contains(',')||text.contains('"')||text.contains('\n')||text.contains('\r'))
            return '"'+text.replace('"',"\"\"")+'"';
        return text;
    };
    QString csv="时间,测量内容,对象ID\n";
    for(int i=0;i<records_->count();++i) {
        auto* item=records_->item(i);
        QString text=item->text(),time,content;
        int split=text.indexOf(" · ");
        if(split>=0){time=text.left(split);content=text.mid(split+3);}
        else content=text;
        QStringList ids;for(const auto& value:item->data(Qt::UserRole).toList())ids.append(QString::number(value.toULongLong()));
        csv+=cell(time)+","+cell(content)+","+cell(ids.join(';'))+"\n";
    }
    QSaveFile file(path);file.setDirectWriteFallback(false);
    auto bytes=csv.toUtf8();
    if(!file.open(QIODevice::WriteOnly))return reject("无法创建 CSV："+file.errorString());
    if(file.write(bytes)!=bytes.size()||!file.commit())return reject("CSV 原子保存失败："+file.errorString());
    return true;
}
}
