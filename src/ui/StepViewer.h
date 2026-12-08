#pragma once
#include "io/StepAdapter.h"
#include <QWidget>
#include <QPointF>
#include <QPolygonF>
#include <QColor>
#include <functional>

class QTreeWidget;
class QTreeWidgetItem;
class QLabel;

namespace cad::ui {
class StepCanvas : public QWidget {
public:
    enum class View { Isometric, Top, Bottom, Front, Back, Left, Right };
    explicit StepCanvas(const io::StepModel& model,QWidget* parent=nullptr);
    void resetView();
    void fitView();
    void setView(View view);
    void zoomAt(QPointF anchor,double factor);
    void setSelectedNode(int node);
    void setVisibleNodes(const QVector<bool>& visible);
    bool isNodeVisible(int node) const {return node>=0&&node<visible_.size()&&visible_[node];}
    int selectedNode() const {return selected_;}
    void fitSelected();
    std::function<void(int)> onSelection;
    double zoomFactor() const {return zoom_;}
    QPointF panOffset() const {return pan_;}
    double yaw() const {return yaw_;}
    double pitch() const {return pitch_;}
protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void showEvent(QShowEvent*) override;
private:
    double baseScale() const;
    void fit(bool selectionOnly);
    bool containsSelection(int node) const;
    struct Face {QPolygonF points;double depth;QColor color;int node=-1;};
    const io::StepModel& model_;
    QVector<Face> faces_;
    QVector<bool> visible_;
    int selected_=-1;
    QPointF pressed_;
    bool viewDirty_=true;
    bool initialFit_=true;
    // Interactive rotation decimates the mesh (LOD); release restores full quality.
    bool interacting_=false;
    QPointF last_,pan_;
    double yaw_=45,pitch_=-30,zoom_=1;
};
class StepViewer : public QWidget {
public:
    explicit StepViewer(io::StepModel model,QWidget* parent=nullptr);
    ~StepViewer() override;
private:
    void showNode(int index);
    void updateVisibility();
    io::StepModel model_;
    StepCanvas* canvas_=nullptr;
    QTreeWidget* tree_=nullptr;
    QLabel* details_=nullptr;
    QVector<QTreeWidgetItem*> items_;
};
}
