#pragma once
#include "core/Document.h"
#include <functional>

namespace cad::io {
struct DxfReadOptions {
    qint64 maxBytes=256LL*1024*1024;
    qsizetype maxRecords=2000000;
    qsizetype maxTags=4000000;
    qsizetype maxVerticesPerEntity=1000000;
    qsizetype maxExpandedEntities=2000000;
    qsizetype maxExpandedBytes=512LL*1024*1024;
    double maxCoordinate=1e9;
    int maxBlockDepth=32;
    std::function<bool()> cancelled;
};
// Native ASCII and binary DXF input. Binary DXF is normalised to an ASCII
// working copy; file-based reads protect the original from overwrite.
class DxfAdapter {
public:
    static Document read(const QString& path,const DxfReadOptions& options={});
    static Document parse(const QByteArray& bytes,const DxfReadOptions& options={});
    static QByteArray serialize(const Document& document);
    // beforeCommit can reject a stale destination after serialization and before
    // atomic replacement. It must throw on conflict.
    static void write(const Document& document,const QString& path,const std::function<void()>& beforeCommit={});
    static bool sourceLayerInUse(const Document& document,const QString& layer);
    // Explicit bounded-error panelization conversion of unchanged top-level
    // SPLINE records. Does not make their ordinary drawing previews editable.
    static QVector<Entity> panelSplineEdges(const Document& document,const QVector<Entity>& selected,double maxDeviationMm);
};
}
