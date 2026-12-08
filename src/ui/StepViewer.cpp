#include "StepViewer.h"
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QShowEvent>
#include <QSplitter>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QAbstractItemView>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <limits>

namespace cad::ui {
StepCanvas::StepCanvas(const io::StepModel& model,QWidget* parent):QWidget(parent),model_(model){
    setMinimumSize(320,240);setMouseTracking(true);setFocusPolicy(Qt::StrongFocus);visible_.fill(true,model_.nodes.size());
}
double StepCanvas::baseScale() const {
    const auto& b=model_.bounds;
    double span=std::max({b[3]-b[0],b[4]-b[1],b[5]-b[2],1e-6});
    return std::max(1,std::min(width(),height()))*0.7/span;
}
bool StepCanvas::containsSelection(int node) const {
    while(node>=0&&node<model_.nodes.size()){if(node==selected_)return true;node=model_.nodes[node].parent;}return false;
}
void StepCanvas::setSelectedNode(int node){selected_=node>=0&&node<model_.nodes.size()?node:-1;update();}
void StepCanvas::setVisibleNodes(const QVector<bool>& visible){if(visible.size()!=model_.nodes.size())return;visible_=visible;update();}
void StepCanvas::fitView(){fit(false);}
void StepCanvas::fitSelected(){fit(true);}
void StepCanvas::fit(bool selectionOnly){
    // Fit the actual projected triangles rather than assuming that the model's
    // AABB remains axis-aligned after rotation. Preserve the chosen orientation.
    const auto& b=model_.bounds;
    const double cx=(b[0]+b[3])/2,cy=(b[1]+b[4])/2,cz=(b[2]+b[5])/2;
    const double a=yaw_*3.141592653589793/180,c=pitch_*3.141592653589793/180;
    const double ca=std::cos(a),sa=std::sin(a),cc=std::cos(c),sc=std::sin(c);
    double minX=std::numeric_limits<double>::infinity(),maxX=-minX,minY=minX,maxY=-minX;
    for(int i=0;i<model_.triangles.size();++i){int node=model_.triangleNodes.value(i,-1);if(node>=0&&(!visible_.value(node,true)||(selectionOnly&&!containsSelection(node))))continue;if(node<0&&selectionOnly)continue;
        const auto& triangle=model_.triangles[i];for(const auto& point:triangle){
        double x=point.x()-cx,y=point.y()-cy,z=point.z()-cz;
        double projectedX=x*ca-y*sa,projectedY=-((x*sa+y*ca)*cc-z*sc);
        minX=std::min(minX,projectedX);maxX=std::max(maxX,projectedX);
        minY=std::min(minY,projectedY);maxY=std::max(maxY,projectedY);
    }}
    if(!std::isfinite(minX)||!std::isfinite(minY)){if(!selectionOnly){zoom_=1;pan_={};update();}return;}
    double extentX=std::max(maxX-minX,1e-9),extentY=std::max(maxY-minY,1e-9);
    double scale=std::min(std::max(1,width())*0.85/extentX,std::max(1,height())*0.85/extentY);
    zoom_=std::clamp(scale/baseScale(),0.001,10000.);
    pan_=-QPointF((minX+maxX)/2,(minY+maxY)/2)*baseScale()*zoom_;
    update();
}
void StepCanvas::resetView(){yaw_=45;pitch_=-30;viewDirty_=true;fitView();}
void StepCanvas::setView(View view){
    switch(view){
    case View::Isometric:yaw_=45;pitch_=-30;break;
    case View::Top:yaw_=0;pitch_=0;break;
    case View::Bottom:yaw_=180;pitch_=180;break;
    case View::Front:yaw_=0;pitch_=-90;break;
    case View::Back:yaw_=180;pitch_=-90;break;
    case View::Left:yaw_=90;pitch_=-90;break;
    case View::Right:yaw_=-90;pitch_=-90;break;
    }
    viewDirty_=true;fitView();
}
void StepCanvas::zoomAt(QPointF anchor,double factor){
    if(!std::isfinite(factor)||factor<=0)return;
    const double next=std::clamp(zoom_*factor,0.001,10000.);
    const double ratio=next/zoom_;
    const QPointF center(width()/2.,height()/2.);
    pan_=anchor-center-(anchor-center-pan_)*ratio;zoom_=next;update();
}
void StepCanvas::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),QColor("#101922"));p.setRenderHint(QPainter::Antialiasing);
    const auto& b=model_.bounds;double scale=baseScale()*zoom_;
    if(viewDirty_){
        QVector3D centre((b[0]+b[3])/2,(b[1]+b[4])/2,(b[2]+b[5])/2);
        double a=yaw_*3.141592653589793/180,c=pitch_*3.141592653589793/180;
        const double ca=std::cos(a),sa=std::sin(a),cc=std::cos(c),sc=std::sin(c);
        auto transform=[&](QVector3D point){point-=centre;double x=point.x()*ca-point.y()*sa,y=point.x()*sa+point.y()*ca;return QVector3D(x,y*cc-point.z()*sc,y*sc+point.z()*cc);};
        faces_.clear();faces_.reserve(model_.triangles.size());const auto lamp=QVector3D(0.2,0.4,0.89).normalized();
        // LOD while the user is dragging: transform/light/sort at most ~20000
        // triangles so large STEP models rotate smoothly; full quality on release.
        const int stride=interacting_?std::max(1,int(std::ceil(double(model_.triangles.size())/20000.))):1;
        for(int i=0;i<model_.triangles.size();i+=stride){const auto& triangle=model_.triangles[i];auto a1=transform(triangle[0]),b1=transform(triangle[1]),c1=transform(triangle[2]);auto normal=QVector3D::crossProduct(b1-a1,c1-a1).normalized();double light=0.30+0.65*std::abs(QVector3D::dotProduct(normal,lamp));
            auto projected=[](QVector3D v){return QPointF(v.x(),-v.y());};
            int node=model_.triangleNodes.value(i,-1);QColor base=model_.triangleColors.value(i);
            if(!base.isValid()&&node>=0&&node<model_.nodes.size())base=model_.nodes[node].color;
            // Only fallback display colours are generated; never claim they came from STEP.
            if(!base.isValid())base=node<0?QColor("#45c7b8"):QColor::fromHsv((node*137+150)%360,110,220);
            QColor color;color.setRgbF(base.redF()*light,base.greenF()*light,base.blueF()*light);faces_.append({QPolygonF{projected(a1),projected(b1),projected(c1)},double(a1.z()+b1.z()+c1.z())/3,color,node});}
        std::sort(faces_.begin(),faces_.end(),[](const Face& a1,const Face& b1){return a1.depth<b1.depth;});viewDirty_=false;
    }
    p.save();p.translate(width()/2.+pan_.x(),height()/2.+pan_.y());p.scale(scale,scale);p.setPen(Qt::NoPen);for(const auto& face:faces_){if(face.node>=0&&!visible_.value(face.node,true))continue;p.setBrush(containsSelection(face.node)?QColor("#ffd35a"):face.color);p.drawPolygon(face.points);}p.restore();
    p.setPen(QColor("#e0eef4"));p.drawText(12,24,"单击选择 · 滚轮缩放 · 左键旋转 · 右键/中键平移");
}
void StepCanvas::showEvent(QShowEvent* e){QWidget::showEvent(e);if(initialFit_){initialFit_=false;fitView();}}
void StepCanvas::mousePressEvent(QMouseEvent* e){last_=pressed_=e->position();if(e->button()==Qt::LeftButton)interacting_=true;setFocus(Qt::MouseFocusReason);e->accept();}
void StepCanvas::mouseReleaseEvent(QMouseEvent* e){
    if(interacting_){interacting_=false;viewDirty_=true;update();}
    if(e->button()==Qt::LeftButton&&(e->position()-pressed_).manhattanLength()<4&&onSelection){
        QPointF point=(e->position()-QPointF(width()/2.,height()/2.)-pan_)/(baseScale()*zoom_);int selected=-1;
        for(auto it=faces_.crbegin();it!=faces_.crend();++it)if(it->node>=0&&visible_.value(it->node,true)&&it->points.containsPoint(point,Qt::OddEvenFill)){selected=it->node;break;}
        onSelection(selected);e->accept();return;
    }QWidget::mouseReleaseEvent(e);
}
void StepCanvas::mouseDoubleClickEvent(QMouseEvent* e){if(e->button()==Qt::MiddleButton){fitView();e->accept();}else QWidget::mouseDoubleClickEvent(e);}
void StepCanvas::mouseMoveEvent(QMouseEvent* e){
    auto delta=e->position()-last_;last_=e->position();
    if((e->buttons()&Qt::LeftButton)||((e->buttons()&Qt::MiddleButton)&&(e->modifiers()&Qt::ShiftModifier))){
        yaw_=std::remainder(yaw_+delta.x()*0.5,360.);pitch_=std::remainder(pitch_+delta.y()*0.5,360.);viewDirty_=true;update();e->accept();
    }else if(e->buttons()&(Qt::RightButton|Qt::MiddleButton)){pan_+=delta;update();e->accept();}
}
void StepCanvas::wheelEvent(QWheelEvent* e){
    double delta=e->angleDelta().y();if(delta==0)delta=e->pixelDelta().y()*2.;
    if(delta!=0){zoomAt(e->position(),std::exp(std::clamp(delta/120.*std::log(1.2),-20.,20.)));e->accept();}else e->ignore();
}
void StepCanvas::keyPressEvent(QKeyEvent* e){
    QPointF center(width()/2.,height()/2.);double step=e->modifiers()&Qt::ShiftModifier?100.:25.;
    switch(e->key()){
    case Qt::Key_Plus:case Qt::Key_Equal:zoomAt(center,1.2);break;
    case Qt::Key_Minus:zoomAt(center,1/1.2);break;
    case Qt::Key_Home:case Qt::Key_F:fitView();break;
    case Qt::Key_Left:pan_.rx()-=step;update();break;
    case Qt::Key_Right:pan_.rx()+=step;update();break;
    case Qt::Key_Up:pan_.ry()-=step;update();break;
    case Qt::Key_Down:pan_.ry()+=step;update();break;
    default:QWidget::keyPressEvent(e);return;
    }e->accept();
}
StepViewer::StepViewer(io::StepModel model,QWidget* parent):QWidget(parent),model_(std::move(model)){
    setWindowTitle("STEP 三维预览 - "+model_.path);resize(1100,750);auto* layout=new QVBoxLayout(this);auto* bar=new QHBoxLayout;layout->addLayout(bar);
    canvas_=new StepCanvas(model_);canvas_->setObjectName("stepCanvas");
    auto button=[&](const QString& text,const char* name,const std::function<void()>& callback){auto* b=new QPushButton(text);b->setObjectName(name);bar->addWidget(b);connect(b,&QPushButton::clicked,this,[this,callback]{callback();canvas_->setFocus(Qt::OtherFocusReason);});return b;};
    button("适应全部","stepFit",[this]{canvas_->fitView();});
    button("放大 +","stepZoomIn",[this]{canvas_->zoomAt(QPointF(canvas_->width()/2.,canvas_->height()/2.),1.2);});
    button("缩小 −","stepZoomOut",[this]{canvas_->zoomAt(QPointF(canvas_->width()/2.,canvas_->height()/2.),1/1.2);});
    button("等轴","stepIso",[this]{canvas_->setView(StepCanvas::View::Isometric);});
    button("俯视","stepTop",[this]{canvas_->setView(StepCanvas::View::Top);});
    button("仰视","stepBottom",[this]{canvas_->setView(StepCanvas::View::Bottom);});
    button("前视","stepFront",[this]{canvas_->setView(StepCanvas::View::Front);});
    button("后视","stepBack",[this]{canvas_->setView(StepCanvas::View::Back);});
    button("左视","stepLeft",[this]{canvas_->setView(StepCanvas::View::Left);});
    button("右视","stepRight",[this]{canvas_->setView(StepCanvas::View::Right);});bar->addStretch(1);
    auto* label=new QLabel(QString("X %1 mm   Y %2 mm   Z 高度 %3 mm ｜ 面 %4 ｜ 实体 %5 ｜ 几何检查 %6%7")
        .arg(model_.bounds[3]-model_.bounds[0],0,'f',4).arg(model_.bounds[4]-model_.bounds[1],0,'f',4).arg(model_.bounds[5]-model_.bounds[2],0,'f',4).arg(model_.faces).arg(model_.solids).arg(model_.valid?"无已检测缺陷":"发现缺陷，需复核").arg(model_.missingFaces?QString(" ｜ %1 个面未显示").arg(model_.missingFaces):""));label->setObjectName("stepHeightLabel");label->setWordWrap(true);layout->addWidget(label);
    auto* split=new QSplitter(Qt::Horizontal);layout->addWidget(split,1);
    auto* side=new QWidget;auto* sideLayout=new QVBoxLayout(side);sideLayout->setContentsMargins(0,0,0,0);
    auto* title=new QLabel("装配结构 / 器件");sideLayout->addWidget(title);
    tree_=new QTreeWidget;tree_->setObjectName("stepTree");tree_->setHeaderLabels({"名称 / 位号"});tree_->setSelectionMode(QAbstractItemView::SingleSelection);sideLayout->addWidget(tree_,1);
    auto* find=new QLineEdit;find->setObjectName("stepSearch");find->setPlaceholderText("查找位号或名称");sideLayout->insertWidget(1,find);
    auto* sideButtons=new QHBoxLayout;sideLayout->addLayout(sideButtons);
    auto* focus=new QPushButton("定位选中");focus->setObjectName("stepFocusSelected");sideButtons->addWidget(focus);
    auto* all=new QPushButton("全部显示");all->setObjectName("stepShowAll");sideButtons->addWidget(all);
    details_=new QLabel("选择左侧对象或单击三维模型查看信息。\n未提供源颜色时使用自动区分色。");details_->setObjectName("stepDetails");details_->setWordWrap(true);details_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* propertyScroll=new QScrollArea;propertyScroll->setObjectName("stepDetailsScroll");propertyScroll->setWidgetResizable(true);propertyScroll->setWidget(details_);propertyScroll->setMinimumHeight(100);propertyScroll->setMaximumHeight(190);sideLayout->addWidget(propertyScroll);
    split->addWidget(side);split->addWidget(canvas_);split->setStretchFactor(0,0);split->setStretchFactor(1,1);split->setSizes({280,800});
    items_.reserve(model_.nodes.size());for(int i=0;i<model_.nodes.size();++i){const auto& node=model_.nodes[i];auto name=node.name.isEmpty()?(node.definition.isEmpty()?QString("未命名对象 %1").arg(i+1):node.definition):node.name;
        auto* item=node.parent<0?new QTreeWidgetItem(tree_):new QTreeWidgetItem(items_[node.parent]);item->setText(0,name);item->setData(0,Qt::UserRole,i);item->setFlags(item->flags()|Qt::ItemIsUserCheckable);item->setCheckState(0,Qt::Checked);items_.append(item);}
    tree_->expandToDepth(1);
    connect(tree_,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem* item,QTreeWidgetItem*){showNode(item?item->data(0,Qt::UserRole).toInt():-1);});
    connect(tree_,&QTreeWidget::itemChanged,this,[this](QTreeWidgetItem*,int){updateVisibility();});
    canvas_->onSelection=[this](int index){if(index<0){tree_->setCurrentItem(nullptr);showNode(-1);return;}if(index<items_.size()){tree_->setCurrentItem(items_[index]);tree_->scrollToItem(items_[index]);}};
    connect(focus,&QPushButton::clicked,this,[this]{canvas_->fitSelected();});
    connect(all,&QPushButton::clicked,this,[this]{tree_->blockSignals(true);for(auto* item:items_)item->setCheckState(0,Qt::Checked);tree_->blockSignals(false);updateVisibility();});
    connect(find,&QLineEdit::textChanged,this,[this](const QString& input){auto text=input.trimmed();for(int i=items_.size()-1;i>=0;--i){bool show=text.isEmpty()||items_[i]->text(0).contains(text,Qt::CaseInsensitive)||model_.nodes[i].definition.contains(text,Qt::CaseInsensitive);for(int c=0;c<items_[i]->childCount();++c)show|=!items_[i]->child(c)->isHidden();items_[i]->setHidden(!show);}if(!text.isEmpty())tree_->expandAll();});
    auto* note=new QLabel(QString("左侧选择、勾选和搜索对象；单击模型选取，选中高亮。滚轮缩放；左键或 Shift+中键旋转；右键/中键平移；Home 适应全部。\n高度为坐标轴包围盒 Z 尺寸，不是局部板厚或安装高度。源文件无颜色时使用区分色。网格为近似显示；模型根 %1 / 转换 %2，未显示面 %3。几何检查不代表源文件完整或生产工艺合格。STEP 只读。")
        .arg(model_.roots).arg(model_.transferred).arg(model_.missingFaces));note->setWordWrap(true);layout->addWidget(note);
}
void StepViewer::showNode(int index){
    canvas_->setSelectedNode(index);
    if(index<0||index>=model_.nodes.size()){details_->setText("选择左侧对象或单击三维模型查看信息。\n未提供源颜色时使用自动区分色。");return;}
    const auto& node=model_.nodes[index];QString name=node.name.isEmpty()?"未提供":node.name,definition=node.definition.isEmpty()?"未提供":node.definition;
    QString info=QString("名称 / 位号：%1\n定义名称：%2\n类型：%3\n三角面：%4").arg(name,definition,node.assembly?"装配节点":"几何对象").arg(node.triangleCount);
    if(node.hasBounds){const auto& b=node.bounds;info+=QString("\n包围 X × Y × Z：%1 × %2 × %3 mm\nZ 最小 / 最大：%4 / %5 mm")
        .arg(b[3]-b[0],0,'f',4).arg(b[4]-b[1],0,'f',4).arg(b[5]-b[2],0,'f',4).arg(b[2],0,'f',4).arg(b[5],0,'f',4);}
    else info+="\n包围尺寸：不可用";
    info+=QString("\n对象颜色：%1\nZ 为全局坐标包围高度，不是板面安装高度。").arg(node.color.isValid()?node.color.name():QString("未提供（面颜色可能独立设置；否则为自动区分色）"));details_->setTextFormat(Qt::PlainText);details_->setText(info);
}
void StepViewer::updateVisibility(){
    QVector<bool> visible(model_.nodes.size(),true);for(int i=0;i<items_.size();++i){int parent=model_.nodes[i].parent;visible[i]=items_[i]->checkState(0)==Qt::Checked&&(parent<0||visible[parent]);}canvas_->setVisibleNodes(visible);
}
StepViewer::~StepViewer(){delete canvas_;}
}
