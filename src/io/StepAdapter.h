#pragma once
#include <QVector3D>
#include <QColor>
#include <QString>
#include <array>
#include <functional>
#include <QVector>

namespace cad::io {
struct StepNode {
    QString name,definition;
    int parent=-1,firstTriangle=0,triangleCount=0;
    bool assembly=false,hasBounds=false;
    std::array<double,6> bounds{};
    QColor color; // Invalid means no colour was supplied by STEP.
};
struct StepModel {
    QString path;
    std::array<double,6> bounds{}; // xmin,ymin,zmin,xmax,ymax,zmax in mm
    QVector<std::array<QVector3D,3>> triangles;
    QVector<StepNode> nodes;
    QVector<int> triangleNodes;
    QVector<QColor> triangleColors; // Invalid means use node colour or display fallback.
    int faces=0,solids=0,roots=0,transferred=0,missingFaces=0;
    bool valid=false;
    double deflection=0;
};
class StepAdapter {
public:
    static QString findReader();
    static StepModel read(const QString& path,const std::function<bool()>& cancelled={});
};
}
