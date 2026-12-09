#include "PanelParameterSections.h"
#include <QCheckBox>
#include <QFormLayout>
#include <QSet>
#include <QScrollArea>
#include <QTabWidget>
#include <algorithm>

namespace cad::ui {
namespace {
enum Section { Set, Panel, Advanced, Output, SectionCount };

const QStringList& setOrder() {
    static const QStringList names{
        "panelSimpleHint","panelContourCandidates","panelInnerSlots","panelFixed",
        "panelWidth","panelHeight","panelMinimumGap","panelRails","panelRailWidth",
        "panelRailClearance","panelRailSides","panelAutoMargins","panelSimpleRun",
        "panelOptimizeCancel"
    };
    return names;
}

Section sectionFor(const QWidget* field) {
    const auto name=field->objectName();
    if(name.startsWith("panelSet"))return Panel;
    static const QSet<QString> outputFields{
        "panelContent","panelDimensions","panelReference","panelExportFormats",
        "panelPrecision","panelArrayArtwork"
    };
    if(setOrder().contains(name))return Set;
    if(outputFields.contains(name))return Output;
    return Advanced;
}

QFormLayout* sectionForm(QWidget* page) {
    auto* form=new QFormLayout(page);
    form->setContentsMargins(6,8,6,8);
    // Labels above fields avoid squeezing numeric editors at narrow window sizes.
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setVerticalSpacing(8);
    return form;
}
}

QTabWidget* organizePanelParameters(QFormLayout* source,QCheckBox* advanced) {
    auto* parent=source->parentWidget();
    auto* tabs=new QTabWidget(parent);tabs->setObjectName("panelParameterTabs");
    tabs->setUsesScrollButtons(true);tabs->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    QFormLayout* forms[SectionCount]{};
    const QStringList titles{"SET 参数","Panel 尺寸","高级编辑","图纸输出"};
    for(int section=0;section<SectionCount;++section){
        auto* page=new QWidget;page->setObjectName(QString("panelParameterPage%1").arg(section));
        forms[section]=sectionForm(page);
        auto* scroll=new QScrollArea;scroll->setWidgetResizable(true);scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidget(page);tabs->addTab(scroll,titles[section]);
    }
    struct Row {QWidget* label;QWidget* field;Section section;};
    QVector<Row> rows;
    while(source->rowCount()){
        auto row=source->takeRow(0);
        QWidget* field=nullptr;
        if(row.fieldItem){
            field=row.fieldItem->widget();
            if(!field&&row.fieldItem->layout()){
                // QLayout is itself its QLayoutItem; don't delete it after moving.
                auto* nested=row.fieldItem->layout();nested->setParent(nullptr);
                field=new QWidget;field->setLayout(nested);row.fieldItem=nullptr;
            }
        }
        auto* label=row.labelItem?row.labelItem->widget():nullptr;
        if(field==advanced){delete row.fieldItem;delete row.labelItem;continue;}
        if(field)rows.append({label,field,sectionFor(field)});
        delete row.fieldItem;delete row.labelItem;
    }
    // Keep the common workflow explicit: outline -> SET size -> clearance/rails
    // -> calculate/cancel. Advanced and output retain their original order.
    std::stable_sort(rows.begin(),rows.end(),[](const Row& a,const Row& b){
        if(a.section!=b.section)return a.section<b.section;
        if(a.section==Set)return setOrder().indexOf(a.field->objectName())<setOrder().indexOf(b.field->objectName());
        return false;
    });
    for(const auto& row:rows){
        auto* target=forms[row.section];
        if(row.label)target->addRow(row.label,row.field);else target->addRow(row.field);
    }
    source->addRow(advanced);source->addRow(tabs);
    tabs->setTabVisible(Advanced,advanced->isChecked());
    QObject::connect(advanced,&QCheckBox::toggled,tabs,[tabs](bool visible){
        if(!visible&&tabs->currentIndex()==Advanced)tabs->setCurrentIndex(Set);
        tabs->setTabVisible(Advanced,visible);
    });
    return tabs;
}
}
