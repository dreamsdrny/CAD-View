#pragma once
#include "Document.h"
#include <memory>

namespace cad {
// Balanced bounding-volume hierarchy: no duplicated cells for very long CAD lines.
class SpatialIndex {
public:
    void rebuild(const Document& document);
    // Incremental maintenance between rebuilds. Bounds are supplied by the caller
    // (e.g. the canvas bounds cache); removed leaves keep loose boxes until the
    // next rebuild, which only costs query performance, never correctness.
    void remove(EntityId id);
    void insert(EntityId id,QRectF box);
    void update(EntityId id,QRectF box){remove(id);insert(id,box);}
    QVector<EntityId> query(QRectF region) const;
private:
    struct Entry { EntityId id; QRectF box; };
    struct Node { QRectF box; QVector<Entry> entries; std::unique_ptr<Node> left,right; };
    std::unique_ptr<Node> root_;
    QHash<EntityId,Node*> locations_;
    static std::unique_ptr<Node> build(QVector<Entry> entries);
    static void collect(const Node* node,QRectF region,QVector<EntityId>& out);
    void registerNode(Node* node);
};
}
