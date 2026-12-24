#pragma once
#include "DxfAdapter.h"

namespace cad::io {
class DwgAdapter {
public:
    static QString findConverter(const QString& configured={});
    static QString findReader();
    static QString findWriter();
    static QString version(const QString& path);
    // Inspection only identifies the header and available engines; it cannot
    // prove that a DWG is complete or that every object will be rendered.
    static QString inspect(const QString& path,const QString& converter={});
    static Document open(const QString& path,const QString& converter,const DxfReadOptions& options={});
    static void save(const Document& document,const QString& path,const QString& converter,const std::function<void()>& beforeCommit={});
    static void convert(const QString& input,const QString& output,const QString& executable,const std::function<bool()>& cancelled={},qint64 maxOutputBytes=256LL*1024*1024,const std::function<void()>& beforeCommit={});
};
}
