#include "StepAdapter.h"
#include "DrawingFormat.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <cmath>
#include <stdexcept>

namespace cad::io {
namespace {void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}}
QString StepAdapter::findReader(){
    QString path=qEnvironmentVariableIsSet("CAD_STEP_READER")?qEnvironmentVariable("CAD_STEP_READER"):QCoreApplication::applicationDirPath()+"/tools/step-v2/cad-step-reader.exe";
    QFileInfo file(path);return file.isFile()&&file.isExecutable()?file.absoluteFilePath():QString{};
}
StepModel StepAdapter::read(const QString& path,const std::function<bool()>& cancelled){
    QFileInfo info(path);if(!info.isFile()||(info.suffix().compare("stp",Qt::CaseInsensitive)&&info.suffix().compare("step",Qt::CaseInsensitive)))fail("请选择有效的 .stp / .step 文件。");
    if(info.size()<=0||info.size()>256LL*1024*1024)fail("STEP 文件为空或超过 256 MiB。");
    if(detectDrawingFormat(path).format!=DrawingFormat::Step)fail("请选择 STEP 三维模型。");
    QString reader=findReader();if(reader.isEmpty())fail("未找到 STEP 三维读取组件，请使用包含 tools/step-v2 的完整程序包。");
    if(cancelled&&cancelled())fail("STEP 读取已取消。");
    QTemporaryDir temp;if(!temp.isValid())fail("无法创建 STEP 临时目录。");
    // Copy to an ASCII filename for OCCT builds that cannot read Unicode paths.
    QFile source(path),copy(temp.filePath("model.step"));if(!source.open(QIODevice::ReadOnly)||!copy.open(QIODevice::WriteOnly))fail("无法读取或复制 STEP 文件。");
    QCryptographicHash copiedHash(QCryptographicHash::Sha256);qint64 copiedBytes=0;
    while(!source.atEnd()){if(cancelled&&cancelled())fail("STEP 读取已取消。");auto block=source.read(1024*1024);if(block.isEmpty()&&source.error()!=QFileDevice::NoError)fail("STEP 读取失败。");copiedBytes+=block.size();if(copiedBytes>256LL*1024*1024)fail("STEP 文件超过 256 MiB。");copiedHash.addData(block);if(copy.write(block)!=block.size())fail("STEP 临时文件写入失败。");}
    copy.close();source.close();
    // Reopen the path: this also detects replacement of the source while copying.
    QFile verify(path);if(!verify.open(QIODevice::ReadOnly))fail("无法重新检查 STEP 源文件。");
    QCryptographicHash sourceHash(QCryptographicHash::Sha256);qint64 checkedBytes=0;
    while(!verify.atEnd()){if(cancelled&&cancelled())fail("STEP 读取已取消。");auto block=verify.read(1024*1024);if(block.isEmpty()&&verify.error()!=QFileDevice::NoError)fail("重新检查 STEP 源文件失败。");checkedBytes+=block.size();if(checkedBytes>256LL*1024*1024)fail("STEP 文件在读取期间发生变化，请重新打开。");sourceHash.addData(block);}
    if(checkedBytes!=copiedBytes||sourceHash.result()!=copiedHash.result())fail("STEP 文件在读取期间发生变化，请重新打开。");
    QProcess process;process.setWorkingDirectory(temp.path());process.start(reader,{"model.step","result.json"});
    if(!process.waitForStarted(10000))fail("无法启动 STEP 读取组件："+process.errorString());
    QElapsedTimer timer;timer.start();QByteArray diagnostics;
    while(process.state()!=QProcess::NotRunning){process.waitForFinished(100);diagnostics+=process.readAllStandardError();process.readAllStandardOutput();if(diagnostics.size()>65536)diagnostics=diagnostics.right(65536);
        bool stop=cancelled&&cancelled();if(stop||timer.elapsed()>120000||QFileInfo(temp.filePath("result.json")).size()>128LL*1024*1024){process.kill();process.waitForFinished(5000);fail(stop?"STEP 读取已取消。":timer.elapsed()>120000?"STEP 读取超时。":"STEP 预览结果超过 128 MiB。");}}
    diagnostics+=process.readAllStandardError();if(cancelled&&cancelled())fail("STEP 读取已取消。");if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0)fail("STEP 读取失败："+QString::fromUtf8(diagnostics));
    QFile result(temp.filePath("result.json"));if(!result.open(QIODevice::ReadOnly)||result.size()<=0||result.size()>128LL*1024*1024)fail("STEP 预览结果不存在或超出大小限制。");
    QJsonParseError error;auto document=QJsonDocument::fromJson(result.readAll(),&error);if(error.error!=QJsonParseError::NoError||!document.isObject())fail("STEP 读取结果格式无效。");
    auto json=document.object();auto bounds=json.value("bounds_mm").toArray(),triangles=json.value("triangles").toArray(),nodes=json.value("nodes").toArray();
    if(!json.value("ok").toBool()||json.value("schema").toInt()!=2||bounds.size()!=6||triangles.isEmpty()||triangles.size()>500000||nodes.isEmpty()||nodes.size()>10000||!json.value("valid").isBool())fail("STEP 读取结果不完整、版本不匹配或超过数量限制；请更新完整 STEP 读取组件。");
    StepModel model;model.path=info.absoluteFilePath();model.valid=json.value("valid").toBool();
    for(int i=0;i<6;++i){if(!bounds[i].isDouble()||!std::isfinite(bounds[i].toDouble())||std::abs(bounds[i].toDouble())>1e9)fail("STEP 包围尺寸无效。");model.bounds[i]=bounds[i].toDouble();}
    for(int i=0;i<3;++i)if(model.bounds[i]>model.bounds[i+3])fail("STEP 包围尺寸顺序无效。");
    auto integer=[&](const char* key){auto v=json.value(key);if(!v.isDouble()||v.toDouble()<0||v.toDouble()>100000||std::floor(v.toDouble())!=v.toDouble())fail("STEP 模型统计无效。");return v.toInt();};
    model.faces=integer("faces");model.solids=integer("solids");model.roots=integer("roots");model.transferred=integer("transferred");model.missingFaces=integer("missing_faces");model.deflection=json.value("deflection_mm").toDouble();
    if(model.deflection<=0||!std::isfinite(model.deflection)||model.transferred<=0||model.transferred>model.roots||model.missingFaces>model.faces)fail("STEP 模型元数据无效。");
    auto parseColor=[&](const QJsonValue& value){QColor color;if(value.isNull())return color;auto rgb=value.toArray();if(rgb.size()!=3)fail("STEP 颜色数据无效。");for(const auto& c:rgb)if(!c.isDouble()||!std::isfinite(c.toDouble())||c.toDouble()<0||c.toDouble()>1)fail("STEP 颜色数值无效。");color.setRgbF(rgb[0].toDouble(),rgb[1].toDouble(),rgb[2].toDouble());return color;};
    auto parseInteger=[&](const QJsonValue& value,int min,int max){if(!value.isDouble()||!std::isfinite(value.toDouble())||value.toDouble()<min||value.toDouble()>max||std::floor(value.toDouble())!=value.toDouble())fail("STEP 装配统计无效。");return value.toInt();};
    model.nodes.reserve(nodes.size());int nextTriangle=0;
    for(int i=0;i<nodes.size();++i){if(cancelled&&cancelled())fail("STEP 读取已取消。");auto object=nodes[i].toObject();StepNode node;
        if(!object.value("name").isString()||!object.value("definition").isString()||!object.value("assembly").isBool())fail("STEP 装配节点无效。");
        node.name=object.value("name").toString();node.definition=object.value("definition").toString();if(node.name.size()>1024||node.definition.size()>1024)fail("STEP 对象名称超过限制。");
        node.parent=parseInteger(object.value("parent"),-1,i-1);node.assembly=object.value("assembly").toBool();
        if(node.parent>=0&&!model.nodes[node.parent].assembly)fail("STEP 装配父节点无效。");
        node.firstTriangle=parseInteger(object.value("first_triangle"),0,triangles.size());node.triangleCount=parseInteger(object.value("triangle_count"),0,triangles.size());
        if(node.firstTriangle!=nextTriangle||node.triangleCount>triangles.size()-nextTriangle||(node.assembly&&node.triangleCount))fail("STEP 装配网格范围无效。");
        nextTriangle+=node.triangleCount;
        if(!object.value("bounds_mm").isNull()){auto box=object.value("bounds_mm").toArray();if(box.size()!=6)fail("STEP 对象包围尺寸无效。");for(int j=0;j<6;++j){if(!box[j].isDouble()||!std::isfinite(box[j].toDouble())||std::abs(box[j].toDouble())>1e9)fail("STEP 对象坐标无效。");node.bounds[j]=box[j].toDouble();}for(int j=0;j<3;++j)if(node.bounds[j]>node.bounds[j+3])fail("STEP 对象尺寸顺序无效。");node.hasBounds=true;}
        if(node.triangleCount&&!node.hasBounds)fail("STEP 对象缺少包围尺寸。");
        node.color=parseColor(object.value("color"));model.nodes.append(node);
    }
    if(nextTriangle!=triangles.size())fail("STEP 装配网格数量不匹配。");
    model.triangles.reserve(triangles.size());model.triangleNodes.reserve(triangles.size());model.triangleColors.reserve(triangles.size());int nodeIndex=0;
    for(int i=0;i<triangles.size();++i){if(cancelled&&cancelled())fail("STEP 读取已取消。");while(nodeIndex<model.nodes.size()&&i>=model.nodes[nodeIndex].firstTriangle+model.nodes[nodeIndex].triangleCount)++nodeIndex;
        auto values=triangles[i].toArray();if((values.size()!=10&&values.size()!=13)||nodeIndex>=model.nodes.size()||parseInteger(values[9],0,model.nodes.size()-1)!=nodeIndex)fail("STEP 网格对象索引无效。");std::array<QVector3D,3> tri;
        for(int k=0;k<3;++k){for(int j=0;j<3;++j)if(!values[k*3+j].isDouble()||!std::isfinite(values[k*3+j].toDouble())||std::abs(values[k*3+j].toDouble())>1e9)fail("STEP 网格坐标无效。");tri[k]=QVector3D(values[k*3].toDouble(),values[k*3+1].toDouble(),values[k*3+2].toDouble());}
        QColor faceColor;if(values.size()==13)faceColor=parseColor(QJsonArray{values[10],values[11],values[12]});model.triangles.append(tri);model.triangleNodes.append(nodeIndex);model.triangleColors.append(faceColor);}
    return model;
}
}
