#pragma once
#include "core/SpatialIndex.h"
#include "core/Measure.h"
#include <QWidget>
#include <QPainterPath>
#include <memory>

namespace cad::ui {
enum class Tool {Select,Line,Polyline,Rectangle,Circle,Arc,Ellipse,Text,Move,Copy,Mirror,Distance,Gap,Horizontal,Vertical,Continuous,Angle,Coordinate,Dimension,Zoom};
class CadCanvas : public QWidget {
    Q_OBJECT
public:
    explicit CadCanvas(std::shared_ptr<Document> document,QWidget* parent=nullptr);
    std::shared_ptr<Document> document;
    QSet<EntityId> selection;
    bool snap=true,ortho=false,polar=false,grid=true;
    Tool tool() const {return tool_;}
    const QVector<QPointF>& inputPoints() const {return points_;}
    QPointF cursorPoint() const {return cursor_;}
    QPointF coordinateOrigin() const {return origin_;}
    void setCoordinateOrigin(QPointF o){origin_=o;emit coordinates(cursor_);}
    QPointF modelAt(QPointF screen) const;
    QPointF screenAt(QPointF model) const;
    void synchronize();
    void fitDrawing();
    void fitRegion(QRectF region);
    // Move the drawing on screen by a pixel delta. Positive X/Y move the
    // drawing right/down; arrow keys use this so the sheet follows the key.
    void panByPixels(QPointF delta);
    // Zoom around the mouse position when it is over the canvas, otherwise
    // around the viewport centre.
    void zoomBy(double factor);
    double zoomScale() const {return scale_;}
    void setTool(Tool tool);
    void acceptPoint(QPointF point);
    void finish(bool closed=false);
    void deleteSelection();
    void undo();
    void redo();
    void selectIds(QSet<EntityId> ids);
    void centerOnSelection();
    void renderDocument(QPainter& painter,QRectF target,bool darkBackground=false);
    static QString toolName(Tool tool);
    // document=nullptr keeps the legacy single-unit label; otherwise dimension
    // labels carry a dual mm / mil readout.
    static QPainterPath pathFor(const Entity& entity, const Document* document = nullptr);
signals:
    void documentChanged();
    void selectionChanged();
    void textEditRequested();
    void message(QString text);
    void coordinates(QPointF point);
    void toolChanged();
    // Live values while picking points or objects (dual-unit text).
    void liveMeasure(QString text);
    // Completed measurement: text includes kind and dual-unit values, ids locate
    // the involved objects in the drawing.
    void measured(QString text, QVector<EntityId> ids);
protected:
    void paintEvent(QPaintEvent*) override;
    void wheelEvent(QWheelEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
private:
    struct Cached {Entity entity;QPainterPath path;bool pathReady=false;};
    QHash<EntityId,Cached> cache_;
    SpatialIndex index_;
    Tool tool_=Tool::Select;
    QVector<QPointF> points_;
    QPointF center_{},cursor_{};
    QPointF origin_{};
    double scale_=8;
    bool panning_=false,dragging_=false,hasCursor_=false,hasMouseScreen_=false;
    QPointF lastPan_,dragStart_,dragEnd_,lastMouseScreen_;
    std::optional<QPair<QPointF,QString>> snapPoint_;
    EntityId gapFirst_=0, gapHover_=0;
    EntityId draggedText_=0;
    QPointF textDragStart_,textDragDelta_;
    std::optional<measure::Gap> gapPreview_;
    QTransform viewTransform() const;
    const QPainterPath& cachedPath(EntityId id);
    QPointF constrained(QPointF point);
    void refreshCursorFromMouse();
    EntityId add(Entity entity);
    EntityId pickEntity(QPointF modelPosition, bool measurableOnly = false);
    EntityId pickTextForEditing(QPointF modelPosition);
    void pickForGap(QPointF modelPosition);
    QString gapReport(const Entity& first, const Entity& second, const measure::Gap& result) const;
};
}
