#include "DrawingFormat.h"
#include <QFile>
#include <QFileInfo>
#include <stdexcept>

namespace cad::io {
namespace {
[[noreturn]] void fail(const QString& text){throw std::runtime_error(text.toUtf8().constData());}
bool asciiDxf(const QByteArray& prefix){
    QByteArray data=prefix;if(data.startsWith("\xEF\xBB\xBF"))data.remove(0,3);
    // A DXF can start with comments before SECTION. Inspect complete group
    // pairs only; never infer DXF from the word SECTION inside arbitrary text.
    qsizetype pos=0;
    while(pos<data.size()){
        auto end=data.indexOf('\n',pos);if(end<0)return false;
        auto code=data.mid(pos,end-pos).trimmed();pos=end+1;
        end=data.indexOf('\n',pos);if(end<0)return false;
        auto value=data.mid(pos,end-pos).trimmed();pos=end+1;
        bool ok=false;int number=code.toInt(&ok);if(!ok||number<0||number>1071)return false;
        if(number==0&&value=="SECTION")return true;
        if(number==0&&value=="EOF")return false;
    }
    return false;
}
QString kindName(DrawingFormat f){switch(f){case DrawingFormat::AsciiDxf:return "ASCII DXF";case DrawingFormat::BinaryDxf:return "二进制 DXF";case DrawingFormat::Dwg:return "DWG";case DrawingFormat::Step:return "STEP";}return {};}
}
FormatInfo detectDrawingFormat(const QString& path){
    QFileInfo info(path);auto suffix=info.suffix().toLower();
    if(suffix!="dxf"&&suffix!="dwg"&&suffix!="stp"&&suffix!="step")fail("不支持此文件扩展名；请使用 .dxf、.dwg、.stp 或 .step。");
    if(!info.isFile())fail("文件不存在或不是普通文件："+path);
    QFile file(path);if(!file.open(QIODevice::ReadOnly))fail("无法读取文件："+file.errorString());
    // Bounded but large enough for long leading DXF comment records.
    constexpr qint64 maxPrefix=4LL*1024*1024;
    auto prefix=file.read(maxPrefix);if(prefix.isEmpty())fail("文件为空，无法识别图纸格式。");
    if(file.error()!=QFileDevice::NoError)fail("读取文件头失败："+file.errorString());
    DrawingFormat detected;bool recognized=true;
    if(prefix.startsWith(QByteArray("AutoCAD Binary DXF\r\n\x1a\0",22)))detected=DrawingFormat::BinaryDxf;
    else if(prefix.size()>=6&&prefix.startsWith("AC")&&prefix[2]>='0'&&prefix[2]<='9'&&prefix[3]>='0'&&prefix[3]<='9'&&prefix[4]>='0'&&prefix[4]<='9'&&prefix[5]>='0'&&prefix[5]<='9')detected=DrawingFormat::Dwg;
    else {
        auto text=prefix;if(text.startsWith("\xEF\xBB\xBF"))text.remove(0,3);text=text.trimmed();
        if(text.startsWith("ISO-10303-21;"))detected=DrawingFormat::Step;
        else if(asciiDxf(prefix))detected=DrawingFormat::AsciiDxf;
        else recognized=false;
    }
    if(!recognized){
        if(!file.atEnd())fail("在前 4 MiB 文件头中无法确定格式；可能存在过长的前导内容，请核对原文件。不会按扩展名强行读取。");
        fail("无法识别文件头和文件内容；它可能损坏、为空、使用不支持的编码或并非 DXF / DWG / STEP。不会按扩展名强行读取。");
    }
    bool matches=(suffix=="dxf"&&(detected==DrawingFormat::AsciiDxf||detected==DrawingFormat::BinaryDxf))||(suffix=="dwg"&&detected==DrawingFormat::Dwg)||((suffix=="stp"||suffix=="step")&&detected==DrawingFormat::Step);
    if(!matches)fail(QString("文件扩展名 .%1 与实际文件头 %2 不一致；请核对原文件，程序不会自动改名或覆盖。").arg(suffix,kindName(detected)));
    return {detected,suffix,kindName(detected)+(detected==DrawingFormat::Step?QString(" (.%1)").arg(suffix):QString())};
}
}
