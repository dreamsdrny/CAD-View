#include "DxfAdapter.h"
#include "FileSafety.h"
#include "core/DimensionLayout.h"
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <limits>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QCryptographicHash>
#include <cstring>
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace cad::io {
namespace {
struct Pair { int code; QByteArray raw; };
using Tags=QVector<Pair>;
struct Record {QString section,type,key;Tags tags;};
[[noreturn]] void fail(QString s) {throw std::runtime_error(s.toUtf8().constData());}
// Resource-budget failures must abort the whole parse (documented read limits);
// only malformed entity geometry is skipped with a warning. The distinct type
// keeps the entity-level catch from swallowing budget exhaustion.
struct ReadBudgetExceeded : std::runtime_error { using std::runtime_error::runtime_error; };
[[noreturn]] void failBudget(QString s) {throw ReadBudgetExceeded(s.toUtf8().constData());}
QString string(const QByteArray& raw) {
    QString text=QString::fromUtf8(raw);
    if(text.contains(QChar::ReplacementCharacter))text=QString::fromLocal8Bit(raw);
    static const QRegularExpression escape(R"(\\U\+([0-9a-fA-F]{4}))");
    auto matches=escape.globalMatch(text);QVector<QRegularExpressionMatch> replacements;
    while(matches.hasNext())replacements.append(matches.next());
    for(auto it=replacements.crbegin();it!=replacements.crend();++it)text.replace(it->capturedStart(),it->capturedLength(),QChar(it->captured(1).toUShort(nullptr,16)));
    // Older AutoCAD MIF escapes otherwise display as long literal strings and
    // inflate hit-test bounds outside a title-block selection rectangle.
    static const QRegularExpression mif(R"(\\M\+([1-5])([0-9a-fA-F]{4}))");
    auto mifMatches=mif.globalMatch(text);replacements.clear();while(mifMatches.hasNext())replacements.append(mifMatches.next());
    for(auto it=replacements.crbegin();it!=replacements.crend();++it) {
        const char* names[]{"","Shift_JIS","Big5","EUC-KR","Johab","GBK"};
        int code=it->captured(1).toInt();QStringDecoder decoder(names[code]);
        auto bytes=QByteArray::fromHex(it->captured(2).toLatin1());QString decoded=decoder(bytes);
        bool valid=decoder.isValid()&&!decoder.hasError()&&!decoded.isEmpty();
#ifdef Q_OS_WIN
        if(!valid){const UINT pages[]{0,932,950,949,1361,936};wchar_t wide[4]{};int count=MultiByteToWideChar(pages[code],MB_ERR_INVALID_CHARS,bytes.constData(),bytes.size(),wide,4);if(count>0){decoded=QString::fromWCharArray(wide,count);valid=true;}}
#endif
        if(valid)text.replace(it->capturedStart(),it->capturedLength(),decoded);
    }
    return text;
}
QByteArray raw(const Tags& tags,int code,QByteArray fallback={}) {for(const auto& p:tags)if(p.code==code)return p.raw.trimmed();return fallback;}
QString str(const Tags& t,int c,QString fallback={}) {return string(raw(t,c,fallback.toUtf8()));}
double num(const Tags& t,int c,double fallback=0) {
    auto v=raw(t,c);if(v.isEmpty())return fallback;bool ok=false;double n=v.toDouble(&ok);
    if(!ok||!std::isfinite(n))fail(QString("DXF 含无效数值（组码 %1）。").arg(c));
    return n;
}
int intNum(const Tags& t,int c,int fallback=0) {
    double n=num(t,c,fallback);
    if(std::floor(n)!=n||n<std::numeric_limits<int>::min()||n>std::numeric_limits<int>::max())
        fail(QString("DXF 组码 %1 的整数值超出范围。").arg(c));
    return int(n);
}
quint32 colorValue(const Tags& t,int c) {
    double n=num(t,c);
    if(std::floor(n)!=n||n<0||n>double(std::numeric_limits<quint32>::max()))
        fail(QString("DXF 组码 %1 的颜色值超出范围。").arg(c));
    return quint32(n);
}
bool saneGeometry(const Entity& e,double limit) {
    for(auto p:e.points)if(!geo::finite(p)||std::abs(p.x())>limit||std::abs(p.y())>limit)return false;
    for(double v:{e.radius,e.height,e.constantWidth,e.textBoxWidth})if(!std::isfinite(v)||std::abs(v)>limit)return false;
    for(auto w:e.widths)if(!std::isfinite(w.first)||!std::isfinite(w.second)||std::abs(w.first)>limit||std::abs(w.second)>limit)return false;
    for(double b:e.bulges)if(!std::isfinite(b)||std::abs(b)>1e6)return false;
    return true;
}
void checkCancelled(const DxfReadOptions& options) {if(options.cancelled&&options.cancelled())fail("DXF 读取已取消。");}
bool binaryDxf(const QByteArray& bytes){return bytes.startsWith(QByteArray("AutoCAD Binary DXF\r\n\x1a\0",22));}
Tags parseBinaryTags(const QByteArray& bytes,const DxfReadOptions& options,int* escapedNewlines){
    if(!binaryDxf(bytes))fail("二进制 DXF 文件头不完整或无效。");
    if(bytes.size()>options.maxBytes)fail("DXF 文件超过大小限制。");
    qsizetype pos=22;Tags result;qsizetype records=0,vertices=0;bool lwpolyline=false;
    // R12 uses one-byte codes (255 introduces a 16-bit extended code); later
    // files use 16-bit little-endian codes. Both start with group 0 SECTION.
    if(bytes.size()<pos+3||bytes[pos]!=0)fail("二进制 DXF 首个组码无效。");
    bool old=bytes[pos+1]!=0,sawEof=false;
    auto require=[&](qsizetype count){if(count<0||pos>bytes.size()-count)fail("二进制 DXF 数据截断。 ");};
    auto readUnsigned=[&](int size)->quint64 {require(size);quint64 value=0;for(int i=0;i<size;++i)value|=quint64(uchar(bytes[pos+i]))<<(8*i);pos+=size;return value;};
    auto in=[](int code,int lo,int hi){return code>=lo&&code<=hi;};
    while(pos<bytes.size()){
        if(result.size()%4096==0)checkCancelled(options);
        int code=int(readUnsigned(old?1:2));if(old&&code==255)code=int(readUnsigned(2));
        if(code<0||code>1071)fail("二进制 DXF 含无效组码。");
        QByteArray value;
        if(in(code,310,319)||code==1004){int length=int(readUnsigned(1));require(length);value=bytes.mid(pos,length).toHex().toUpper();pos+=length;}
        else if(in(code,10,59)||in(code,110,149)||in(code,210,239)||in(code,460,469)||in(code,1010,1059)){
            quint64 bits=readUnsigned(8);double number;std::memcpy(&number,&bits,sizeof(number));
            if(!std::isfinite(number))fail(QString("二进制 DXF 组码 %1 含无效数值。").arg(code));
            value=QByteArray::number(number,'g',17);
        }else if(in(code,60,79)||in(code,170,179)||in(code,270,289)||in(code,370,389)||in(code,400,409)||in(code,1060,1070)){
            quint16 rawValue=quint16(readUnsigned(2));qint16 signedValue;std::memcpy(&signedValue,&rawValue,sizeof(signedValue));value=QByteArray::number(signedValue);
        }else if(in(code,90,99)||in(code,420,429)||in(code,440,459)||code==1071){
            quint32 rawValue=quint32(readUnsigned(4));qint32 signedValue;std::memcpy(&signedValue,&rawValue,sizeof(signedValue));value=QByteArray::number(signedValue);
        }else if(in(code,160,169)){
            quint64 rawValue=readUnsigned(8);qint64 signedValue;std::memcpy(&signedValue,&rawValue,sizeof(signedValue));value=QByteArray::number(signedValue);
        }else if(in(code,290,299))value=QByteArray::number(readUnsigned(1));
        else {
            auto end=bytes.indexOf('\0',pos);if(end<0)fail("二进制 DXF 字符串未终止。");
            if(end-pos>options.maxBytes/2)fail("二进制 DXF 单个字符串过长。");
            value=bytes.mid(pos,end-pos);pos=end+1;
            // An ASCII DXF value occupies one physical line. Translate raw
            // embedded newline controls to DXF text escapes; the file-based
            // path still protects the original binary bytes from overwrite.
            if(value.contains('\n')||value.contains('\r')){
                value.replace("\r\n","\\P");value.replace("\r","\\P");value.replace("\n","\\P");if(escapedNewlines)++*escapedNewlines;
            }
        }
        if(code==0){if(++records>options.maxRecords)fail("DXF 记录数超过限制。");vertices=0;lwpolyline=value.trimmed()=="LWPOLYLINE";}
        if(lwpolyline&&code==10&&++vertices>options.maxVerticesPerEntity)fail("DXF 单个对象的顶点数超过限制。");
        if(result.size()>=options.maxTags)fail("DXF 组码数量超过限制。");
        result.append({code,value});
        if(code==0&&value.trimmed()=="EOF"){sawEof=true;break;}
    }
    if(!sawEof)fail("二进制 DXF 缺少 EOF，文件可能损坏。");
    if(pos!=bytes.size())fail("二进制 DXF 的 EOF 后存在额外数据，无法安全转换；请在专业 CAD 中检查该文件。");
    bool declaresR12=false,declaresLater=false;
    for(qsizetype i=0;i+1<result.size();++i)if(result[i].code==9&&result[i].raw=="$ACADVER"){
        const auto version=result[i+1].raw.trimmed();declaresR12=version.startsWith("AC")&&version<"AC1012";declaresLater=version.startsWith("AC")&&version>="AC1012";break;
    }
    if((old&&declaresLater)||(!old&&declaresR12))fail("二进制 DXF 组码格式与声明版本不一致，文件可能损坏。");
    return result;
}
Tags parseTags(const QByteArray& bytes,const DxfReadOptions& options={},int* binaryEscapedNewlines=nullptr) {
    checkCancelled(options);
    if(bytes.size()>options.maxBytes)fail("DXF 文件超过大小限制。");
    if(bytes.startsWith("AutoCAD Binary DXF"))return parseBinaryTags(bytes,options,binaryEscapedNewlines);
    Tags result;qsizetype records=0,vertices=0,pos=bytes.startsWith("\xEF\xBB\xBF")?3:0;bool lwpolyline=false;
    auto line=[&]() {
        qsizetype end=bytes.indexOf('\n',pos);if(end<0)end=bytes.size();
        auto value=bytes.mid(pos,end-pos);pos=end<bytes.size()?end+1:end;
        if(value.endsWith('\r'))value.chop(1);
        return value;
    };
    while(pos<bytes.size()) {
        if(result.size()%4096==0)checkCancelled(options);
        auto codeLine=line();
        if(codeLine.trimmed().isEmpty()) {bool restEmpty=true;for(qsizetype i=pos;i<bytes.size();++i){if(i%65536==0)checkCancelled(options);char c=bytes[i];if(c!=' '&&c!='\t'&&c!='\r'&&c!='\n'){restEmpty=false;break;}}if(restEmpty)break;}
        if(pos>=bytes.size())fail("DXF 组码和值不成对，文件可能损坏。");
        auto v=line();bool ok=false;int code=codeLine.trimmed().toInt(&ok);if(!ok||code<0||code>1071)fail("DXF 含无效组码。");
        if(code==0){if(++records>options.maxRecords)fail("DXF 记录数超过限制。");vertices=0;lwpolyline=v.trimmed()=="LWPOLYLINE";}
        if(lwpolyline&&code==10&&++vertices>options.maxVerticesPerEntity)fail("DXF 单个对象的顶点数超过限制。");
        if(result.size()>=options.maxTags)fail("DXF 组码数量超过限制。");
        result.append({code,v});
    }return result;
}
QVector<Record> records(const Tags& tags,const DxfReadOptions& options={},bool sequences=true) {
    QVector<Record> result;QString section;
    for(qsizetype i=0;i<tags.size();) {
        if(result.size()%1024==0)checkCancelled(options);
        qsizetype end=i+1;while(end<tags.size()&&tags[end].code!=0)++end;
        auto type=string(tags[i].raw).trimmed();
        if(sequences&&type=="POLYLINE") {
            qsizetype vertices=0;
            while(end<tags.size()&&tags[end].code==0&&string(tags[end].raw).trimmed()=="VERTEX") {
                if(++vertices>options.maxVerticesPerEntity)fail("DXF 单个对象的顶点数超过限制。");
                if(vertices%1024==0)checkCancelled(options);
                ++end;while(end<tags.size()&&tags[end].code!=0)++end;
            }
            if(end>=tags.size()||string(tags[end].raw).trimmed()!="SEQEND")fail("DXF POLYLINE 缺少 SEQEND。");
            ++end;while(end<tags.size()&&tags[end].code!=0)++end;
        }
        auto t=tags.mid(i,end-i);type=str(t,0);
        if(type=="SECTION")section=str(t,2);
        result.append({section,type,QString::number(result.size()),t});
        if(type=="ENDSEC")section.clear();
        i=end;
    }return result;
}
QColor aci(qint64 index) {
    // Standard AutoCAD ACI palette (ezdxf DXF_DEFAULT_COLORS, AutoCAD 2020 default
    // model-space background). Indices 1-255 are exact; 0/256 stay BYBLOCK/BYLAYER.
    static const quint32 table[]={
        0x000000,0xFF0000,0xFFFF00,0x00FF00,0x00FFFF,0x0000FF,0xFF00FF,0xFFFFFF,0x808080,0xC0C0C0,0xFF0000,0xFF7F7F,0xA50000,0xA55252,0x7F0000,0x7F3F3F,
        0x4C0000,0x4C2626,0x260000,0x261313,0xFF3F00,0xFF9F7F,0xA52900,0xA56752,0x7F1F00,0x7F4F3F,0x4C1300,0x4C2F26,0x260900,0x261713,0xFF7F00,0xFFBF7F,
        0xA55200,0xA57C52,0x7F3F00,0x7F5F3F,0x4C2600,0x4C3926,0x261300,0x261C13,0xFFBF00,0xFFDF7F,0xA57C00,0xA59152,0x7F5F00,0x7F6F3F,0x4C3900,0x4C4226,
        0x261C00,0x262113,0xFFFF00,0xFFFF7F,0xA5A500,0xA5A552,0x7F7F00,0x7F7F3F,0x4C4C00,0x4C4C26,0x262600,0x262613,0xBFFF00,0xDFFF7F,0x7CA500,0x91A552,
        0x5F7F00,0x6F7F3F,0x394C00,0x424C26,0x1C2600,0x212613,0x7FFF00,0xBFFF7F,0x52A500,0x7CA552,0x3F7F00,0x5F7F3F,0x264C00,0x394C26,0x132600,0x1C2613,
        0x3FFF00,0x9FFF7F,0x29A500,0x67A552,0x1F7F00,0x4F7F3F,0x134C00,0x2F4C26,0x092600,0x172613,0x00FF00,0x7FFF7F,0x00A500,0x52A552,0x007F00,0x3F7F3F,
        0x004C00,0x264C26,0x002600,0x132613,0x00FF3F,0x7FFF9F,0x00A529,0x52A567,0x007F1F,0x3F7F4F,0x004C13,0x264C2F,0x002609,0x135817,0x00FF7F,0x7FFFBF,
        0x00A552,0x52A57C,0x007F3F,0x3F7F5F,0x004C26,0x264C39,0x002613,0x13581C,0x00FFBF,0x7FFFDF,0x00A57C,0x52A591,0x007F5F,0x3F7F6F,0x004C39,0x264C42,
        0x00261C,0x135858,0x00FFFF,0x7FFFFF,0x00A5A5,0x52A5A5,0x007F7F,0x3F7F7F,0x004C4C,0x264C4C,0x002626,0x135858,0x00BFFF,0x7FDFFF,0x007CA5,0x5291A5,
        0x005F7F,0x3F6F7F,0x00394C,0x26427E,0x001C26,0x135858,0x007FFF,0x7FBFFF,0x0052A5,0x527CA5,0x003F7F,0x3F5F7F,0x00264C,0x26397E,0x001326,0x131C58,
        0x003FFF,0x7F9FFF,0x0029A5,0x5267A5,0x001F7F,0x3F4F7F,0x00134C,0x262F7E,0x000926,0x131758,0x0000FF,0x7F7FFF,0x0000A5,0x5252A5,0x00007F,0x3F3F7F,
        0x00004C,0x26267E,0x000026,0x131358,0x3F00FF,0x9F7FFF,0x2900A5,0x6752A5,0x1F007F,0x4F3F7F,0x13004C,0x2F267E,0x090026,0x171358,0x7F00FF,0xBF7FFF,
        0x5200A5,0x7C52A5,0x3F007F,0x5F3F7F,0x26004C,0x39267E,0x130026,0x1C1358,0xBF00FF,0xDF7FFF,0x7C00A5,0x9152A5,0x5F007F,0x6F3F7F,0x39004C,0x42264C,
        0x1C0026,0x581358,0xFF00FF,0xFF7FFF,0xA500A5,0xA552A5,0x7F007F,0x7F3F7F,0x4C004C,0x4C264C,0x260026,0x581358,0xFF00BF,0xFF7FDF,0xA5007C,0xA55291,
        0x7F005F,0x7F3F6F,0x4C0039,0x4C2642,0x26001C,0x581358,0xFF007F,0xFF7FBF,0xA50052,0xA5527C,0x7F003F,0x7F3F5F,0x4C0026,0x4C2639,0x260013,0x58131C,
        0xFF003F,0xFF7F9F,0xA50029,0xA55267,0x7F001F,0x7F3F4F,0x4C0013,0x4C262F,0x260009,0x581317,0x000000,0x656565,0x666666,0x999999,0xCCCCCC,0xFFFFFF
    };
    auto value=std::abs(index);
    if(value<1||value>255)return {};
    return QColor::fromRgb(table[value]);
}
QColor color(const Tags& t,bool layer=false) {
    if(!raw(t,420).isEmpty())return QColor::fromRgb(colorValue(t,420));
    int code=intNum(t,62,layer?7:256);return code==256||code==0?QColor{}:aci(code);
}
QPointF point(const Tags& t,int c=10) {return {num(t,c),num(t,c+10)};}
bool planar(const Tags& t) {
    // Ignore round-off from CAD transforms, not genuinely elevated/3D geometry.
    constexpr double tolerance=1e-9;
    return std::abs(num(t,210))<=tolerance&&std::abs(num(t,220))<=tolerance&&std::abs(num(t,230,1)-1)<=tolerance&&
        std::abs(num(t,30))<=tolerance&&std::abs(num(t,31))<=tolerance&&std::abs(num(t,38))<=tolerance;
}
// Z-only planarity with a round-off tolerant threshold, used together with ocsMode
// so mirrored (extrusion -Z) 2D outlines from PCB CAD still import.
bool planarZ(const Tags& t) {
    constexpr double tolerance=1e-6;
    return std::abs(num(t,30))<=tolerance&&std::abs(num(t,31))<=tolerance&&std::abs(num(t,38))<=tolerance;
}
// 0 = standard +Z extrusion, 1 = mirrored -Z (OCS X = -WCS X), -1 = unsupported 3D.
int ocsMode(const Tags& t) {
    constexpr double tolerance=1e-6;
    if(std::abs(num(t,210))>tolerance||std::abs(num(t,220))>tolerance)return -1;
    const double nz=num(t,230,1);
    if(std::abs(nz-1)<=tolerance)return 0;
    if(std::abs(nz+1)<=tolerance)return 1;
    return -1;
}
bool model(const Record& r) {return r.section=="ENTITIES"&&num(r.tags,67)==0&&(str(r.tags,410).isEmpty()||str(r.tags,410)=="Model");}
QByteArray sourceAttributes(const Record& r) {
    QByteArray result("source:");
    // Keep unknown tags as well as linetype, visibility, color and XDATA. Only
    // identity and geometry fields can be omitted when considering deletion.
    QSet<int> geometry{0,5,8,10,20,30};
    if(r.type=="LINE")geometry.unite({11,21,31});
    if(r.type=="CIRCLE"||r.type=="ARC")geometry.insert(40);
    if(r.type=="ARC")geometry.unite({50,51});
    if(r.type=="LWPOLYLINE")geometry.unite({40,41,42,43,90});
    if(r.type=="LWPOLYLINE")result+="flags:"+QByteArray::number(intNum(r.tags,70)&~1)+";";
    bool xdata=false;
    for(const auto& p:r.tags) {
        if(p.code==1001)xdata=true;
        if(!xdata&&(geometry.contains(p.code)||(r.type=="LWPOLYLINE"&&p.code==70)))continue;
        result+=QByteArray::number(p.code)+":"+QByteArray::number(p.raw.size())+":"+p.raw+";";
    }
    return result;
}
QString plainMtext(QString text) {
    // A display-only subset of MTEXT formatting; the original string remains in
    // sourceDxf. Never write this approximation back as replacement geometry.
    QString result;
    for(qsizetype i=0;i<text.size();++i) {
        QChar c=text[i];
        // DXF caret-encoded controls are used by real CAD exports alongside \P.
        if(c=='^'&&i+1<text.size()) {
            auto next=text[i+1];
            if(next==' '){result+='^';++i;continue;}
            if(next=='J'||next=='M'){result+='\n';++i;if(next=='M'&&text.mid(i+1,2)=="^J")i+=2;continue;}
            if(next=='I'){result+='\t';++i;continue;}
        }
        if(c=='{'||c=='}')continue;
        if(c!='\\'){result+=c;continue;}
        if(++i==text.size()){result+='\\';break;}
        c=text[i];
        if(c=='P'||c=='X')result+='\n';
        else if(c=='~')result+=' ';
        else if(c=='\\'||c=='{'||c=='}')result+=c;
        else if(QString("LlOoKk").contains(c))continue;
        else if(QString("AaCcFfHhQqTtWwSs").contains(c)) {
            auto end=text.indexOf(';',i+1);
            if(end<0){result+='\\';result+=c;continue;}
            if(c=='S'||c=='s'){auto stack=text.mid(i+1,end-i-1);stack.replace('^','/');stack.replace('#','/');result+=stack;}
            i=end;
        } else {result+='\\';result+=c;}
    }
    result.replace("\r\n","\n");result.replace('\r','\n');return result;
}
bool singleLineDimensionText(const QString& text) {
    return !text.contains('\n')&&!text.contains('\r')&&!text.contains('\\')&&
        !text.contains('{')&&!text.contains('}')&&text.count("<>")<=1;
}
std::optional<Entity> convert(const Record& r,const DxfReadOptions& options,QHash<QString,QByteArray>* attributesCache=nullptr) {
    const auto& t=r.tags;Entity e;e.layer=str(t,8,"0");e.color=color(t);e.sourceKey=r.key;
    e.lineType=str(t,6);
    e.lineTypeScale=num(t,48,1);
    if(!std::isfinite(e.lineTypeScale)||e.lineTypeScale<=0||e.lineTypeScale>1e6)e.lineTypeScale=1;
    // DXF 370 is hundredths of a millimetre. Negative values are BYLAYER /
    // BYBLOCK / DEFAULT; keep the single -1 sentinel used by the model.
    {double lw=num(t,370,-1);e.lineWeight=lw>0?lw/100.:-1;if(e.lineWeight>5)e.lineWeight=5;}
    if(attributesCache) {
        auto it=attributesCache->find(r.key);
        if(it==attributesCache->end())it=attributesCache->insert(r.key,sourceAttributes(r));
        e.sourceAttributes=it.value();
    } else e.sourceAttributes=sourceAttributes(r);
    const int ocs=ocsMode(t);
    if(ocs<0||!planarZ(t))return {};
    if(r.type=="LINE") {e.points={point(t),point(t,11)};if(geo::length(e.points[0],e.points[1])<geo::epsilon)return {};}
    else if(r.type=="CIRCLE"||r.type=="ARC") {
        e.kind=r.type=="CIRCLE"?Kind::Circle:Kind::Arc;e.points={point(t)};e.radius=num(t,40);
        e.start=geo::normalizeAngle(num(t,50));e.sweep=geo::normalizeAngle(num(t,51)-e.start);if(e.radius<=0)return {};
    } else if(r.type=="LWPOLYLINE") {
        e.kind=Kind::Polyline;e.closed=intNum(t,70)&1;e.constantWidth=num(t,43);
        for(const auto& p:t) {
            bool ok=false;double n=p.raw.toDouble(&ok);
            if((p.code==10||p.code==20||p.code==40||p.code==41||p.code==42)&&(!ok||!std::isfinite(n)))fail("多段线包含无效顶点。");
            if(p.code==10){e.points.append({n,0});e.bulges.append(0);e.widths.append(qMakePair(0.,0.));}
            else if(p.code==20&&!e.points.isEmpty())e.points.last().setY(n);
            else if(p.code==42&&!e.bulges.isEmpty())e.bulges.last()=n;
            else if(p.code==40&&!e.widths.isEmpty())e.widths.last().first=n;
            else if(p.code==41&&!e.widths.isEmpty())e.widths.last().second=n;
        }
        if(e.points.size()<2)return {};
    } else if(r.type=="POLYLINE") {
        auto parts=records(t,{},false);const auto& header=parts.first().tags;
        // Curve-fit, spline-fit, 3D polylines and meshes need different geometry.
        if(intNum(header,70)&~(1|128))return {};
        e.kind=Kind::Polyline;e.closed=intNum(header,70)&1;
        for(const auto& part:parts)if(part.type=="VERTEX") {
            if(intNum(part.tags,70)!=0||num(part.tags,30)!=0)return {};
            e.points.append(point(part.tags));e.bulges.append(num(part.tags,42));
            e.widths.append({num(part.tags,40,num(header,40)),num(part.tags,41,num(header,41))});
        }
        if(e.points.size()<2)return {};
    } else if(r.type=="SOLID"||r.type=="TRACE") {
        if(raw(t,10).isEmpty()||raw(t,11).isEmpty()||raw(t,12).isEmpty()||raw(t,13).isEmpty()||num(t,32)!=0||num(t,33)!=0)return {};
        e.kind=Kind::Hatch;e.readOnly=true;e.hatchLoops={0};
        // DXF SOLID stores the last two corners in crossed order.
        e.points={point(t,10),point(t,11),point(t,13),point(t,12)};
        e.bulges={0,0,0,0};
    } else if(r.type=="SPLINE") {
        // Rational B-spline preview only: sample each nonempty knot span.
        // Keep the original record, and exclude approximation from engineering measurements.
        if(intNum(t,70)&2)return {}; // Periodic curves require seam-aware sampling.
        double degreeValue=num(t,71),countValue=num(t,73),knotCountValue=num(t,72);
        if(degreeValue<1||degreeValue>8||degreeValue!=std::floor(degreeValue)||countValue<2||countValue!=std::floor(countValue)||knotCountValue!=std::floor(knotCountValue))return {};
        if(countValue>options.maxVerticesPerEntity||knotCountValue>options.maxVerticesPerEntity+9)failBudget("DXF 单个对象的顶点数超过限制。");
        if(countValue>std::numeric_limits<int>::max()||knotCountValue>std::numeric_limits<int>::max())return {};
        int degree=int(degreeValue),count=int(countValue),knotCount=int(knotCountValue);
        if(count<=degree||knotCount!=count+degree+1)return {};
        QVector<QPointF> controls;QVector<double> knots,weights;
        for(const auto& p:t) {
            if(p.code==10)controls.append({num(Tags{p},10),0});
            else if(p.code==20&&!controls.isEmpty())controls.last().setY(num(Tags{p},20));
            else if(p.code==30&&num(Tags{p},30)!=0)return {};
            else if(p.code==40)knots.append(num(Tags{p},40));
            else if(p.code==41)weights.append(num(Tags{p},41));
        }
        if(controls.size()!=count||knots.size()!=knotCount||(!weights.isEmpty()&&weights.size()!=count))return {};
        if(!std::is_sorted(knots.cbegin(),knots.cend())||knots[degree]>=knots[count])return {};
        for(double w:weights)if(w<=0)return {};
        e.kind=Kind::SplinePreview;e.readOnly=true;
        constexpr int samplesPerSpan=12;constexpr qsizetype maxPreviewPoints=100000;
        auto sample=[&](int span,double u)->std::optional<QPointF> {
            struct Weighted {double x,y,w;};QVector<Weighted> d;d.reserve(degree+1);
            for(int j=0;j<=degree;++j){int index=span-degree+j;double w=weights.isEmpty()?1:weights[index];d.append({controls[index].x()*w,controls[index].y()*w,w});}
            for(int level=1;level<=degree;++level)for(int j=degree;j>=level;--j){int k=span-degree+j;double denom=knots[k+degree-level+1]-knots[k];double a=denom==0?0:(u-knots[k])/denom;
                d[j]={d[j-1].x*(1-a)+d[j].x*a,d[j-1].y*(1-a)+d[j].y*a,d[j-1].w*(1-a)+d[j].w*a};}
            if(d[degree].w<=0)return {};
            QPointF p(d[degree].x/d[degree].w,d[degree].y/d[degree].w);return geo::finite(p)?std::optional<QPointF>(p):std::nullopt;
        };
        for(int span=degree;span<count;++span)if(knots[span]<knots[span+1]) {
            checkCancelled(options);
            if(e.points.size()+samplesPerSpan+1>options.maxVerticesPerEntity)failBudget("DXF 样条预览顶点数超过限制。");
            if(e.points.size()+samplesPerSpan+1>maxPreviewPoints)return {};
            // Preserve discontinuities by declining unsupported full-multiplicity knots.
            if(span>degree){int multiplicity=0;for(int j=span;j>=0&&knots[j]==knots[span];--j)++multiplicity;if(multiplicity>degree)return {};}
            for(int j=e.points.isEmpty()?0:1;j<=samplesPerSpan;++j){auto p=sample(span,knots[span]+(knots[span+1]-knots[span])*j/samplesPerSpan);if(!p)return {};e.points.append(*p);}
        }
        if(e.points.size()<2)return {};
    } else if(r.type=="HATCH") {
        // Display solid polyline boundaries only. Keep the original HATCH and its
        // associations untouched; this entity is a read-only drawing preview.
        // Patterned HATCH is deliberately not rendered as solid: its boundary
        // can be useful for preview, but its original hatch lines are not drawn.
        const bool patterned=intNum(t,70)!=1;
        int style=intNum(t,75);if(style<0||style>2)return {};
        double paths=num(t,91);if(paths<1||paths!=std::floor(paths)||paths>t.size())return {};
        qsizetype pathCount=qsizetype(paths),totalVertices=0;
        e.kind=patterned?Kind::Polyline:Kind::Hatch;e.readOnly=true;e.closed=patterned;
        qsizetype i=0;while(i<t.size()&&t[i].code!=91)++i;
        for(qsizetype path=0;path<pathCount;++path) {
            checkCancelled(options);
            while(i<t.size()&&t[i].code!=92)++i;
            if(i==t.size())return {};
            int flags=intNum(t.mid(i,1),92);++i;
            if(!(flags&2))return {}; // Edge paths require different parsing.
            qsizetype end=i;while(end<t.size()&&t[end].code!=92&&t[end].code!=75)++end;
            auto loop=t.mid(i,end-i);double countValue=num(loop,93);
            if(countValue<2||countValue!=std::floor(countValue))return {};
            if(countValue>options.maxVerticesPerEntity-totalVertices)failBudget("DXF 单个对象的顶点数超过限制。");
            qsizetype count=qsizetype(countValue);totalVertices+=count;
            if(intNum(loop,73)!=1)return {};
            bool include=style==0||(style==1&&(flags&(1|16)))||(style==2&&(flags&1));
            QVector<QPointF> points;QVector<double> bulges;
            bool vertices=false;
            for(const auto& p:loop) {
                if(p.code==93){vertices=true;continue;}
                if(p.code==97)break;
                if(!vertices)continue;
                if(p.code==10){points.append({num(Tags{p},10),0});bulges.append(0);}
                else if(p.code==20&&!points.isEmpty())points.last().setY(num(Tags{p},20));
                else if(p.code==42&&!bulges.isEmpty())bulges.last()=num(Tags{p},42);
            }
            if(points.size()!=count)return {};
            if(include){e.hatchLoops.append(e.points.size());e.points+=points;e.bulges+=bulges;}
            i=end;
        }
        if(e.hatchLoops.isEmpty())return {};
        // A single closed boundary can safely use the normal outline renderer.
        // Multiple loops need a separate multi-loop outline representation.
        if(patterned){if(e.hatchLoops.size()!=1)return {};e.hatchLoops.clear();}
    } else if(r.type=="ELLIPSE") {
        e.kind=Kind::Ellipse;e.points={point(t),point(t,11)};e.ratio=num(t,40,0.5);e.start=num(t,41);e.sweep=num(t,42,2*geo::pi);
        if(e.sweep<=e.start)e.sweep+=2*geo::pi;
        e.closed=std::abs(e.sweep-e.start-2*geo::pi)<1e-7;
        if(e.ratio<=0||e.ratio>1||geo::length({},e.points[1])<geo::epsilon)return {};
    } else if(r.type=="TEXT"||r.type=="MTEXT") {
        e.kind=Kind::Text;e.points={point(t)};e.height=num(t,40,2.5);e.rotation=num(t,50);
        if(r.type=="MTEXT") {
            int anchor=intNum(t,71,1);if(anchor<1||anchor>9||num(t,72,1)==3)return {};
            QByteArray content;for(const auto& p:t)if(p.code==3||p.code==1)content+=p.raw;
            e.text=plainMtext(string(content));e.readOnly=true;
            e.textBoxWidth=num(t,41);e.textLineSpacing=num(t,44,1);
            if(e.textBoxWidth<0||e.textLineSpacing<0.25||e.textLineSpacing>4)return {};
            e.textHorizontal=(anchor-1)%3;e.textVertical=3-(anchor-1)/3;
            // The last rotation/direction tag controls orientation in DXF.
            for(const auto& p:t)if(p.code==50)e.rotation=num(Tags{p},50);
                else if(p.code==11){auto direction=point(t,11);if(geo::length({},direction)>geo::epsilon)e.rotation=geo::angle({},direction);}
        } else {
            int horizontal=intNum(t,72),vertical=intNum(t,73);
            if(horizontal<0||horizontal>5||vertical<0||vertical>3||num(t,51)!=0||num(t,71)!=0)return {};
            e.textWidthFactor=num(t,41,1);if(e.textWidthFactor<=0)return {};
            for(const auto& p:t)if(p.code==1){e.text=string(p.raw);break;}
            if(horizontal==3||horizontal==5)return {}; // Aligned/Fit require stretching between two points.
            e.textHorizontal=horizontal==4?1:horizontal;e.textVertical=horizontal==4?2:vertical;
            if(horizontal||vertical){if(raw(t,11).isEmpty())return {};e.points={point(t,11)};}
            e.readOnly=horizontal||vertical||e.textWidthFactor!=1;
        }
        if(e.height<=0)return {};
    } else if(r.type=="DIMENSION"&&str(t,1001)=="CADWB") {
        e.kind=Kind::Dimension;e.text=str(t,1,"<>");e.height=num(t,1040,2.5);
        const auto subtype=str(t,1000);
        e.dimensionType=intNum(t,1071,0);
        if(subtype=="horizontal")e.dimensionType=1;
        else if(subtype=="vertical")e.dimensionType=2;
        else if(subtype=="radius")e.dimensionType=3;
        else if(subtype=="diameter")e.dimensionType=4;
        else if(subtype=="angular")e.dimensionType=5;
        if(!raw(t,1070).isEmpty()){e.dimensionFormat=1;e.dimensionPrecision=std::clamp(intNum(t,1070,3),0,6);}
        if(e.dimensionType==3||e.dimensionType==4)e.points={point(t,15),point(t,10)};
        else if(e.dimensionType==5) {
            e.points={point(t,15),point(t,13),point(t,14)};
            if(!raw(t,16).isEmpty())e.points.append(point(t,16));
        } else e.points={point(t,13),point(t,14),point(t,10)};
        if(!raw(t,1010).isEmpty()) {
            int labelIndex=e.dimensionType==3||e.dimensionType==4?2:e.dimensionType==5?4:3;
            if(e.points.size()<labelIndex)e.points.resize(labelIndex,QPointF{});
            if(e.points.size()==labelIndex)e.points.append(point(t,1010));
            else e.points[labelIndex]=point(t,1010);
        }
    } else return {};
    // Mirrored OCS (extrusion -Z): project to WCS by negating X; arc angles and
    // polyline bulges reverse handedness. Keeps PCB bottom-side outlines usable.
    if(ocs==1){
        if(e.kind==Kind::Line||e.kind==Kind::Circle||e.kind==Kind::Arc||e.kind==Kind::Polyline||e.kind==Kind::Rectangle){
            for(auto& p:e.points)p.setX(-p.x());
            if(e.kind==Kind::Arc){e.start=geo::normalizeAngle(180-e.start);e.sweep=-e.sweep;}
            if(e.kind==Kind::Polyline||e.kind==Kind::Rectangle)for(auto& b:e.bulges)b=-b;
        } else return {};
    }
    if(!saneGeometry(e,options.maxCoordinate))return {};
    return e;
}
struct Block {QPointF base;QVector<Record> contents;bool supported=true;};
using Blocks=QHash<QString,Block>;
Record dimensionReference(const Record& r) {
    // External dimensions have an anonymous graphics block already positioned in
    // model coordinates. It is not an INSERT at the dimension definition point.
    Tags t{{0,"INSERT"},{2,raw(r.tags,2)},{8,raw(r.tags,8,"0")}};
    for(int code:{62,420,210,220,230,30})if(!raw(r.tags,code).isEmpty())t.append({code,raw(r.tags,code)});
    return {r.section,"DIMENSION",r.key,t};
}
bool transformInsert(Entity& e,const Tags& tags,QPointF base,QPointF offset) {
    double sx=num(tags,41,1),sy=num(tags,42,1),angle=num(tags,50);
    if(sx==0||sy==0)return false;
    bool uniform=std::abs(std::abs(sx)-std::abs(sy))<=1e-10*std::max(std::abs(sx),std::abs(sy));
    bool curved=e.kind==Kind::Circle||e.kind==Kind::Arc||e.kind==Kind::Ellipse||e.kind==Kind::Text;
    for(double b:e.bulges)curved|=b!=0;
    if(!uniform&&(curved||e.constantWidth!=0))return false;
    for(auto w:e.widths)if(!uniform&&(w.first!=0||w.second!=0))return false;
    // Scale about the BLOCK base, then apply the INSERT rotation and translation.
    e.translate(-base);
    if(uniform) {
        if(sx<0)e.mirror({0,0},{0,1});
        if(sy<0)e.mirror({0,0},{1,0});
        double scale=std::abs(sx);
        for(auto& p:e.points)p*=scale;
        e.radius*=scale;e.height*=scale;e.constantWidth*=scale;e.textBoxWidth*=scale;
        for(auto& w:e.widths){w.first*=scale;w.second*=scale;}
    } else for(auto& p:e.points)p={p.x()*sx,p.y()*sy};
    e.translate(offset);e.rotate({},angle);e.translate(point(tags));return true;
}
bool expandInsert(const Record& r,const Blocks& blocks,const DxfReadOptions& options,
                  QVector<Entity>& result,QSet<QString>& active,bool& complete,QString layer="0",QColor byBlock={},int depth=0,
                  QHash<QString,QByteArray>* attributesCache=nullptr,qsizetype* expandedBytes=nullptr) {
    checkCancelled(options);const auto& t=r.tags;QString name=str(t,2);
    if(depth>=options.maxBlockDepth||active.contains(name))fail("DXF 块引用循环或嵌套超过限制。");
    if(!blocks.contains(name)||!blocks.value(name).supported||!planar(t))return false;
    if(num(t,66)!=0)complete=false;
    auto ownLayer=str(t,8,"0");if(ownLayer!="0")layer=ownLayer;
    auto ownColor=color(t);if(ownColor.isValid())byBlock=ownColor;
    else if(num(t,62,256)!=0)byBlock={};
    // Keep only a digest of the parent INSERT attributes on expanded children.
    // Copying the full XDATA into every child caused O(children × INSERT bytes) memory use.
    QByteArray parentTag="|parent:"+QCryptographicHash::hash(sourceAttributes(r),QCryptographicHash::Sha256).toHex();
    const auto& block=blocks[name];active.insert(name);QVector<Entity> local;    for(const auto& child:block.contents) {
        checkCancelled(options);
        if(child.type=="INSERT") {if(!expandInsert(child,blocks,options,local,active,complete,layer,byBlock,depth+1,attributesCache,expandedBytes))complete=false;}
        else if(child.type=="DIMENSION"&&str(child.tags,1001)!="CADWB") {
            complete=false;expandInsert(dimensionReference(child),blocks,options,local,active,complete,layer,byBlock,depth+1,attributesCache,expandedBytes);
        }
        else {
            std::optional<Entity> e;try{e=convert(child,options,attributesCache);}catch(const ReadBudgetExceeded&){throw;}catch(const std::runtime_error&){if(options.cancelled&&options.cancelled())throw;complete=false;continue;}
            if(!e){complete=false;continue;}
            if(e->readOnly)complete=false;
            if(e->layer=="0")e->layer=layer;
            if(num(child.tags,62,256)==0&&!e->color.isValid())e->color=byBlock;
            local.append(*e);
        }
        if(local.size()>options.maxExpandedEntities)fail("DXF 块展开对象数超过限制。");
    }
    active.remove(name);
    double cols=num(t,70,1),rows=num(t,71,1);
    if(cols<1||rows<1||cols!=std::floor(cols)||rows!=std::floor(rows)||cols*rows>options.maxExpandedEntities)fail("DXF 块阵列数量无效或超过限制。");
    if(local.size()*cols*rows>options.maxExpandedEntities-result.size())fail("DXF 块展开对象数超过限制。");
    for(int row=0;row<int(rows);++row)for(int col=0;col<int(cols);++col)for(auto e:local) {
        checkCancelled(options);
        if(r.type!="DIMENSION"&&!transformInsert(e,t,block.base,{col*num(t,44),row*num(t,45)})){complete=false;continue;}
        if(!saneGeometry(e,options.maxCoordinate)){complete=false;continue;}
        e.sourceAttributes+=parentTag;
        if(expandedBytes) {
            *expandedBytes+=e.sourceAttributes.size();
            if(*expandedBytes>options.maxExpandedBytes)fail("DXF 块展开后的属性数据超过内存限制。");
        }
        result.append(e);
    }
    return true;
}
Pair tag(int c,QString v) {
    if(v.contains('\n')||v.contains('\r'))fail("DXF 单行字段不能包含换行；请使用单行文字和图层名。");
    QString escaped;
    for(QChar ch:v) {
        ushort code=ch.unicode();
        if(ch=='\\')escaped+="\\U+005C"; // keep literal backslashes from becoming \U+XXXX escapes
        else if(code>127||code<32||code==127)escaped+=QString("\\U+%1").arg(code,4,16,QChar('0')).toUpper();
        else escaped+=ch;
    }
    return {c,escaped.toUtf8()};
}
Pair tag(int c,double n) {return {c,QByteArray::number(n,'g',16)};}
void addPoint(Tags& t,int code,QPointF p) {t.append(tag(code,p.x()));t.append(tag(code+10,p.y()));}
void set(Tags& t,int code,QByteArray v) {for(auto& p:t)if(p.code==code){p.raw=v;return;}t.append({code,v});}
QString type(Kind k) {switch(k){case Kind::Line:return "LINE";case Kind::Circle:return "CIRCLE";case Kind::Arc:return "ARC";
case Kind::Ellipse:return "ELLIPSE";case Kind::Text:return "TEXT";case Kind::Dimension:return "DIMENSION";case Kind::Hatch:return "SOLID";default:return "LWPOLYLINE";}}
Tags geometry(const Entity& e,QString block={}) {
    Tags t;
    if(e.kind==Kind::Line){t.append(tag(100,"AcDbLine"));addPoint(t,10,e.points[0]);addPoint(t,11,e.points[1]);}
    else if(e.kind==Kind::Circle||e.kind==Kind::Arc){t.append(tag(100,"AcDbCircle"));addPoint(t,10,e.points[0]);t.append(tag(40,e.radius));
        if(e.kind==Kind::Arc){t.append(tag(100,"AcDbArc"));t.append(tag(50,e.start));t.append(tag(51,e.start+e.sweep));}}
    else if(e.kind==Kind::Hatch){
        if(e.hatchLoops!=QVector<qsizetype>{0}||e.points.size()!=4||
           std::any_of(e.bulges.cbegin(),e.bulges.cend(),[](double b){return b!=0;}))
            fail("不能将复杂填充写成四点 SOLID。");
        // Solid fill written as DXF SOLID; import maps {10,11,13,12} -> points.
        t.append(tag(100,"AcDbTrace"));
        addPoint(t,10,e.points.value(0));addPoint(t,11,e.points.value(1));
        addPoint(t,12,e.points.value(3,e.points.value(2)));addPoint(t,13,e.points.value(2));
    }
    else if(e.kind==Kind::Polyline||e.kind==Kind::Rectangle){t+={tag(100,"AcDbPolyline"),tag(90,double(e.points.size())),tag(70,e.closed?1.:0.),tag(43,e.constantWidth)};
        for(qsizetype i=0;i<e.points.size();++i){addPoint(t,10,e.points[i]);t+={tag(40,e.widths.value(i).first),tag(41,e.widths.value(i).second),tag(42,e.bulges.value(i))};}}
    else if(e.kind==Kind::Ellipse){t.append(tag(100,"AcDbEllipse"));addPoint(t,10,e.points[0]);addPoint(t,11,e.points[1]);t+={tag(40,e.ratio),tag(41,e.start),tag(42,e.closed?e.start+2*geo::pi:e.sweep)};}
    else if(e.kind==Kind::Text){t.append(tag(100,"AcDbText"));addPoint(t,10,e.points[0]);t+={tag(40,e.height),tag(1,e.text),tag(50,e.rotation),tag(100,"AcDbText")};}
    else if(e.kind==Kind::Dimension){
        int dimensionType=std::clamp(e.dimensionType,0,5);
        int typeBit=dimensionType==0?1:dimensionType==1||dimensionType==2?0:dimensionType==3?4:dimensionType==4?3:2;
        int labelIndex=dimensionType==3||dimensionType==4?2:dimensionType==5?4:3;
        bool labelOverride=e.points.size()>labelIndex;
        int flags=32|typeBit|(labelOverride?128:0);
        t+={tag(100,"AcDbDimension"),tag(2,block),tag(70,double(flags)),tag(1,e.text),tag(3,"Standard")};
        if(dimensionType==3||dimensionType==4) {
            addPoint(t,10,e.points.value(1));addPoint(t,11,e.points.value(2,e.points.value(1)));
            t.append(tag(100,dimensionType==3?"AcDbRadialDimension":"AcDbDiametricDimension"));
            addPoint(t,15,e.points.value(0));
        } else if(dimensionType==5) {
            addPoint(t,10,e.points.value(2));addPoint(t,11,e.points.value(4,e.points.value(3,e.points.value(2))));
            t.append(tag(100,"AcDb2LineAngularDimension"));
            addPoint(t,13,e.points.value(1));addPoint(t,14,e.points.value(2));addPoint(t,15,e.points.value(0));
            if(e.points.size()>3)addPoint(t,16,e.points[3]);
        } else {
            addPoint(t,10,e.points.value(2));addPoint(t,11,e.points.value(3,(e.points.value(0)+e.points.value(1))/2));
            t.append(tag(100,"AcDbAlignedDimension"));addPoint(t,13,e.points.value(0));addPoint(t,14,e.points.value(1));
            if(dimensionType==1)t.append(tag(50,0.));
            else if(dimensionType==2)t.append(tag(50,90.));
        }
        QString subtype=dimensionType==1?"horizontal":dimensionType==2?"vertical":dimensionType==3?"radius":dimensionType==4?"diameter":dimensionType==5?"angular":"aligned";
        t+={tag(1001,"CADWB"),tag(1000,subtype)};
        t.append(tag(1040,e.height));
        t.append(tag(1071,double(dimensionType)));
        if(e.dimensionFormat==1)t.append(tag(1070,double(e.dimensionPrecision)));
        if(labelOverride){addPoint(t,1010,e.points[labelIndex]);t.append(tag(1030,0.));}
    }
    return t;
}
int lineweightEnum(double hundredths);
Tags fresh(const Entity& e,QString block={},bool legacy=false) {
    if(legacy) {
        if(e.kind==Kind::Ellipse||e.kind==Kind::Dimension)fail("旧版 DXF 不支持新增椭圆/标注，请在新文档中保存为新版 DXF。");
        Tags t{tag(0,(e.kind==Kind::Polyline||e.kind==Kind::Rectangle)?"POLYLINE":type(e.kind)),tag(8,e.layer)};
        if(!e.lineType.isEmpty())t.append(tag(6,e.lineType));
        if(e.color.isValid()) {
            int best=7,distance=std::numeric_limits<int>::max();
            for(int i=1;i<=255;++i){auto c=aci(i);int dr=c.red()-e.color.red(),dg=c.green()-e.color.green(),db=c.blue()-e.color.blue();int delta=dr*dr+dg*dg+db*db;if(delta<distance){distance=delta;best=i;}}
            t.append(tag(62,double(best)));
        }
        if(e.kind==Kind::Polyline||e.kind==Kind::Rectangle) {
            t+={tag(66,1.),tag(10,0.),tag(20,0.),tag(30,0.),tag(70,e.closed?1.:0.)};
            for(qsizetype i=0;i<e.points.size();++i){t+={tag(0,"VERTEX"),tag(8,e.layer)};addPoint(t,10,e.points[i]);t+={tag(40,e.constantWidth?e.constantWidth:e.widths.value(i).first),tag(41,e.constantWidth?e.constantWidth:e.widths.value(i).second),tag(42,e.bulges.value(i))};}
            t+={tag(0,"SEQEND"),tag(8,e.layer)};
        } else {auto g=geometry(e);g.removeIf([](const Pair& p){return p.code==100;});t+=g;}
        return t;
    }
    Tags t{tag(0,type(e.kind)),tag(100,"AcDbEntity"),tag(8,e.layer)};
    if(!e.lineType.isEmpty())t.append(tag(6,e.lineType));
    if(e.lineTypeScale!=1)t.append(tag(48,e.lineTypeScale));
    if(e.lineWeight>=0)t.append(tag(370,double(lineweightEnum(e.lineWeight*100))));
    if(e.color.isValid())t.append(tag(420,double(e.color.rgb()&0xffffff)));
    return t+geometry(e,block);
}
Tags updated(const Record& r,const Entity& e) {
    if(r.type=="POLYLINE") {
        auto parts=records(r.tags,{},false);Tags result;qsizetype vertex=0;
        for(auto& part:parts) {
            if(part.type=="POLYLINE")set(part.tags,70,QByteArray::number((intNum(part.tags,70)&~1)|(e.closed?1:0)));
            if(part.type=="VERTEX") {
                if(vertex>=e.points.size())continue;
                auto p=e.points[vertex];auto w=e.widths.value(vertex);
                for(auto pair:Tags{tag(10,p.x()),tag(20,p.y()),tag(40,e.constantWidth?e.constantWidth:w.first),tag(41,e.constantWidth?e.constantWidth:w.second),tag(42,e.bulges.value(vertex))})set(part.tags,pair.code,pair.raw);
                ++vertex;
            }
            set(part.tags,8,tag(8,e.layer).raw);
            if(part.type=="POLYLINE"&&e.color!=color(part.tags)) {
                part.tags.removeIf([](const Pair& p){return p.code==420||p.code==62;});
                // Fresh legacy records use ACI rather than post-R12 true colors.
                auto attributes=fresh(e,{},true);part.tags.append({62,raw(attributes,62,"256")});
            }
            result+=part.tags;
        }
        if(vertex!=e.points.size())fail("传统多段线顶点数量不匹配。");
        return result;
    }
    // Preserve DXF subclass positions, handles, linetypes and XDATA.
    Tags t=r.tags;
    auto assign=[&](int code,QByteArray v){
        for(auto& p:t)if(p.code==code){p.raw=v;return;}
        qsizetype at=t.size();
        if(e.kind==Kind::Text){bool first=false;for(qsizetype i=0;i<t.size();++i)if(t[i].code==100&&string(t[i].raw)=="AcDbText"){if(first){at=i;break;}first=true;}}
        if(at==t.size())for(qsizetype i=0;i<t.size();++i)if(t[i].code==1001){at=i;break;}
        t.insert(at,{code,v});
    };
    auto point=[&](int code,QPointF p){assign(code,QByteArray::number(p.x(),'g',16));assign(code+10,QByteArray::number(p.y(),'g',16));};
    if(e.kind==Kind::Polyline||e.kind==Kind::Rectangle) {
        QSet<int> codes{10,20,40,41,42,43,90,70};auto replacement=geometry(e);replacement.removeIf([](const Pair& p){return p.code==100;});
        Tags rebuilt;bool inserted=false;
        for(const auto& p:t){if(codes.contains(p.code)){if(!inserted){rebuilt+=replacement;inserted=true;}}else rebuilt.append(p);}
        t=rebuilt;
    } else if(r.type=="SOLID"||r.type=="TRACE") {
        point(10,e.points[0]);point(11,e.points[1]);point(13,e.points[2]);point(12,e.points[3]);
    } else {
        point(10,e.points[0]);
        if(e.kind==Kind::Line||e.kind==Kind::Ellipse)point(11,e.points[1]);
        if(e.kind==Kind::Circle||e.kind==Kind::Arc)assign(40,QByteArray::number(e.radius,'g',16));
        if(e.kind==Kind::Arc){assign(50,QByteArray::number(e.start,'g',16));assign(51,QByteArray::number(e.start+e.sweep,'g',16));}
        if(e.kind==Kind::Ellipse){assign(40,QByteArray::number(e.ratio,'g',16));assign(41,QByteArray::number(e.start,'g',16));assign(42,QByteArray::number(e.closed?e.start+2*geo::pi:e.sweep,'g',16));}
        if(e.kind==Kind::Text){assign(1,tag(1,e.text).raw);assign(40,QByteArray::number(e.height,'g',16));assign(50,QByteArray::number(e.rotation,'g',16));}
    }
    assign(8,tag(8,e.layer).raw);
    if(e.lineType.isEmpty())t.removeIf([](const Pair& p){return p.code==6;});
    else assign(6,tag(6,e.lineType).raw);
    if(e.lineTypeScale==1)t.removeIf([](const Pair& p){return p.code==48;});
    else assign(48,tag(48,e.lineTypeScale).raw);
    if(e.lineWeight<0)t.removeIf([](const Pair& p){return p.code==370;});
    else assign(370,QByteArray::number(lineweightEnum(e.lineWeight*100)));
    t.removeIf([](const Pair& p){return p.code==420||p.code==62;});
    qsizetype commonEnd=1;for(qsizetype i=1;i<t.size();++i)if(t[i].code==100&&string(t[i].raw)!="AcDbEntity"){commonEnd=i;break;}
    t.insert(commonEnd,tag(62,256.));if(e.color.isValid())t.insert(commonEnd,tag(420,double(e.color.rgb()&0xffffff)));
    return t;
}
Tags dimensionBlock(const Entity& e,QString name,int units) {
    Tags t{tag(0,"BLOCK"),tag(100,"AcDbEntity"),tag(8,e.layer),tag(100,"AcDbBlockBegin"),tag(2,name),tag(70,1.),tag(10,0.),tag(20,0.),tag(30,0.),tag(3,name),tag(1,"")};
    for(const auto& part:dimension::graphics(e,units))t+=fresh(part);
    t+={tag(0,"ENDBLK"),tag(100,"AcDbEntity"),tag(8,e.layer),tag(100,"AcDbBlockEnd")};return t;
}
int lineweightEnum(double hundredths) {
    // Snap to the nearest legal DXF lineweight enumeration (1/100 mm). Negative
    // BYLAYER/BYBLOCK/DEFAULT codes and non-finite values fall back to 0.
    static const int values[]={0,5,9,13,15,18,20,25,30,35,40,50,53,60,70,80,90,100,106,120,140,158,200,211};
    if(!std::isfinite(hundredths)||hundredths<=0)return 0;
    int best=0;double distance=hundredths;
    for(int v:values){double delta=std::abs(hundredths-v);if(delta<distance){distance=delta;best=v;}}
    return best;
}
Tags newLayer(const Layer& l) {
    return {tag(0,"LAYER"),tag(100,"AcDbSymbolTableRecord"),tag(100,"AcDbLayerTableRecord"),tag(2,l.name),tag(70,l.locked?4.:0.),tag(62,l.visible?7.:-7.),tag(6,l.lineType.isEmpty()?"CONTINUOUS":l.lineType),
        tag(420,double(l.color.rgb()&0xffffff)),tag(370,double(lineweightEnum(l.lineweight*100)))};
}
QByteArray encode(const Tags& t){QByteArray out;for(const auto& p:t){out+=QByteArray::number(p.code);out+='\n';out+=p.raw;out+='\n';}return out;}
}
QVector<Entity> DxfAdapter::panelSplineEdges(const Document& document,const QVector<Entity>& selected,double maxDeviationMm) {
    if(!std::isfinite(maxDeviationMm)||maxDeviationMm<0.000001||maxDeviationMm>0.1)fail("样条近似误差必须为 0.000001–0.1 mm。");
    double scale=document.mmPerUnit();if(!std::isfinite(scale)||scale<=0)fail("样条图纸单位无效。");
    QHash<QString,Entity> wanted;
    for(const auto& e:selected)if(e.kind==Kind::SplinePreview){
        if(!e.sourceKey.endsWith("/preview")||!document.baseline.contains(e.sourceKey)||document.baseline.value(e.sourceKey)!=e)fail("仅支持未修改的顶层 DXF 样条；不支持块中的样条或已修改预览。");
        wanted.insert(e.sourceKey.section('/',0,0),e);
    }
    if(wanted.isEmpty())return {};
    if(document.sourceDxf.isEmpty())fail("没有样条原始 DXF 数据，不能用显示预览代替精度控制。");
    auto recs=records(parseTags(document.sourceDxf));QVector<Entity> output;
    const double tolerance=maxDeviationMm/scale;
    struct H {double x,y,w;};
    auto blend=[](const H& a,const H& b,double t){return H{a.x*(1-t)+b.x*t,a.y*(1-t)+b.y*t,a.w*(1-t)+b.w*t};};
    for(const auto& r:recs){
        if(!wanted.contains(r.key))continue;
        if(r.type!="SPLINE"||!model(r)||!planar(r.tags))fail("样条记录不是受支持的二维顶层 SPLINE。");
        const auto& t=r.tags;int degree=intNum(t,71),count=intNum(t,73),knotCount=intNum(t,72);
        if((intNum(t,70)&3)||degree<1||degree>8||count<=degree||count>1000||knotCount!=count+degree+1)fail("样条必须是非周期、非闭合且带 1000 个以内控制点的 1–8 次曲线。");
        QVector<QPointF> points;QVector<double> knots,weights;
        for(const auto& p:t){if(p.code==10)points.append({num(Tags{p},10),0});else if(p.code==20&&!points.isEmpty())points.last().setY(num(Tags{p},20));else if(p.code==30&&num(Tags{p},30)!=0)fail("不支持三维样条。");else if(p.code==40)knots.append(num(Tags{p},40));else if(p.code==41)weights.append(num(Tags{p},41));}
        if(points.size()!=count||knots.size()!=knotCount||(!weights.isEmpty()&&weights.size()!=count)||!std::is_sorted(knots.cbegin(),knots.cend())||knots[degree]>=knots[count])fail("样条控制点、权重或节点向量无效。");
        for(int i=0;i<=degree;++i)if(knots[i]!=knots[degree]||knots[count+i]!=knots[count])fail("仅支持端点夹持的样条，不能保证其他端点的近似误差。");
        QVector<H> controls;for(int i=0;i<count;++i){double w=weights.isEmpty()?1:weights[i];if(!std::isfinite(w)||w<=0||!geo::finite(points[i]))fail("样条权重和控制点必须有效且权重为正。");controls.append({points[i].x()*w,points[i].y()*w,w});}
        // Knot insertion converts each span to a rational Bezier curve. Its
        // positive-weight convex hull bounds the deviation from a chord.
        QVector<double> interior;for(int i=degree+1;i<count;++i)if(knots[i]>knots[degree]&&knots[i]<knots[count]&&(interior.isEmpty()||interior.last()!=knots[i]))interior.append(knots[i]);
        for(double u:interior){
            int multiplicity=std::count(knots.cbegin(),knots.cend(),u);if(multiplicity>degree)fail("样条存在不连续节点，无法拼接。");
            while(multiplicity<degree){
                int n=controls.size()-1,k=int(std::upper_bound(knots.cbegin(),knots.cend(),u)-knots.cbegin())-1;QVector<H> next(n+2);
                for(int i=0;i<=k-degree;++i)next[i]=controls[i];
                for(int i=k-multiplicity;i<=n;++i)next[i+1]=controls[i];
                for(int i=k-degree+1;i<=k-multiplicity;++i){double denom=knots[i+degree]-knots[i];if(denom<=0)fail("样条节点退化。");next[i]=blend(controls[i-1],controls[i],(u-knots[i])/denom);}
                knots.insert(k+1,u);controls=std::move(next);++multiplicity;
                if(controls.size()>20000)fail("样条分段超出计算预算。");
            }
        }
        Entity edge=wanted.value(r.key);edge.kind=Kind::Polyline;edge.readOnly=false;edge.closed=false;edge.points.clear();edge.bulges.clear();edge.widths.clear();edge.constantWidth=0;edge.sourceAttributes="panel-spline-approx";
        auto euclidean=[&](const H& h){if(!std::isfinite(h.w)||h.w<=0)fail("样条权重退化。");QPointF p(h.x/h.w,h.y/h.w);if(!geo::finite(p))fail("样条坐标无效。");return p;};
        std::function<void(const QVector<H>&,int)> flatten=[&](const QVector<H>& bezier,int depth){
            auto a=euclidean(bezier.first()),b=euclidean(bezier.last());double error=0;
            for(const auto& h:bezier){auto p=euclidean(h);error=std::max(error,geo::length(p,geo::project(p,a,b)));}
            if(error<=tolerance){if(edge.points.isEmpty())edge.points.append(a);if(geo::length(edge.points.last(),b)>geo::epsilon)edge.points.append(b);return;}
            if(depth>=30||edge.points.size()>20000)fail("样条近似超出精度或顶点预算；请简化图形或增大公差。");
            QVector<H> work=bezier,left{work.first()},right{work.last()};
            while(work.size()>1){QVector<H> next;for(int i=0;i+1<work.size();++i)next.append(blend(work[i],work[i+1],0.5));work=std::move(next);left.append(work.first());right.prepend(work.last());}
            flatten(left,depth+1);flatten(right,depth+1);
        };
        for(int span=degree;span<controls.size();++span)if(knots[span]<knots[span+1]){QVector<H> bezier;for(int i=span-degree;i<=span;++i)bezier.append(controls[i]);flatten(bezier,0);}
        if(edge.points.size()<2||edge.points.size()>20000)fail("样条近似无有效曲线或顶点过多。");
        output.append(edge);wanted.remove(r.key);
    }
    if(!wanted.isEmpty())fail("无法找到全部样条原始记录，不能安全近似。");
    return output;
}
DxfAdapter::InsertTree DxfAdapter::insertTree(const Document& document) {
    InsertTree tree;
    if(document.sourceDxf.isEmpty())return tree;
    auto recs=records(parseTags(document.sourceDxf));
    // Collect block definitions and top-level INSERTs exactly as parse() does.
    QString blockName;QSet<QString> boxed;
    for(const auto& r:recs){
        if(r.section=="BLOCKS"){
            if(r.type=="BLOCK"){blockName=str(r.tags,2);BlockRef b;b.name=blockName;b.base=point(r.tags);tree.blocks.insert(blockName,b);}
            else if(r.type=="ENDBLK")blockName.clear();
            else if(!blockName.isEmpty()){
                auto& b=tree.blocks[blockName];const auto& t=r.tags;
                auto addPoint=[&](QPointF p){if(!geo::finite(p))return;if(!boxed.contains(blockName)){b.bounds=QRectF(p,p);boxed.insert(blockName);}else b.bounds=QRectF(QPointF(std::min(b.bounds.left(),p.x()),std::min(b.bounds.top(),p.y())),QPointF(std::max(b.bounds.right(),p.x()),std::max(b.bounds.bottom(),p.y())));};
                auto addBox=[&](QPointF c,double rad){if(!geo::finite(c)||!std::isfinite(rad)||rad<=0)return;QRectF box(c.x()-rad,c.y()-rad,2*rad,2*rad);if(!boxed.contains(blockName)){b.bounds=box;boxed.insert(blockName);}else b.bounds=b.bounds.united(box);};
                if(r.type=="LINE"){addPoint(point(t));addPoint(point(t,11));++b.geometryCount;}
                else if(r.type=="CIRCLE"){addBox(point(t),num(t,40));++b.geometryCount;}
                else if(r.type=="ARC"){
                    geo::Arc arc{point(t),num(t,40),geo::normalizeAngle(num(t,50)),geo::normalizeAngle(num(t,51)-geo::normalizeAngle(num(t,50)))};
                    addPoint(geo::arcPointAt(arc,arc.start));addPoint(geo::arcPointAt(arc,arc.start+arc.sweep));
                    for(double a:{0.,90.,180.,270.})if(geo::angleOnArc(a,arc.start,arc.sweep))addPoint(geo::arcPointAt(arc,a));
                    ++b.geometryCount;
                }
                else if(r.type=="SPLINE"||r.type=="LWPOLYLINE"){QVector<QPointF> pts;for(const auto& p:t){if(p.code==10)pts.append({num(Tags{p},10),0});else if(p.code==20&&!pts.isEmpty())pts.last().setY(num(Tags{p},20));}for(auto p:pts)addPoint(p);++b.geometryCount;}
                else if(r.type=="INSERT"){InsertRef ref;ref.block=str(t,2);ref.position=point(t);ref.rotation=num(t,50);ref.scale={num(t,41,1),num(t,42,1)};b.inserts.append(ref);}
            }
        } else if(r.section=="ENTITIES"&&r.type=="INSERT"&&model(r)){
            InsertRef ref;ref.block=str(r.tags,2);ref.position=point(r.tags);ref.rotation=num(r.tags,50);ref.scale={num(r.tags,41,1),num(r.tags,42,1)};tree.top.append(ref);
        }
    }
    tree.valid=!tree.blocks.isEmpty()&&!tree.top.isEmpty();
    return tree;
}
Document DxfAdapter::read(const QString& path,const DxfReadOptions& options) {
    QFile file(path);if(!file.open(QIODevice::ReadOnly))fail(file.errorString());
    if(file.size()>options.maxBytes)fail("DXF 文件超过大小限制。");
    QByteArray bytes;
    while(!file.atEnd()){checkCancelled(options);auto chunk=file.read(1024*1024);if(chunk.isEmpty()&&file.error()!=QFileDevice::NoError)fail(file.errorString());bytes+=chunk;if(bytes.size()>options.maxBytes)fail("DXF 文件超过大小限制。");}
    auto d=parse(bytes,options);d.path=path;d.title=QFileInfo(path).completeBaseName();
    if(binaryDxf(bytes))d.protectedSourcePaths.append(QFileInfo(path).absoluteFilePath());
    return d;
}
Document DxfAdapter::parse(const QByteArray& bytes,const DxfReadOptions& options) {
    int binaryEscapedNewlines=0;auto tags=parseTags(bytes,options,&binaryEscapedNewlines);checkCancelled(options);auto recs=records(tags,options);bool entitiesSection=false,eof=false;
    // Remove an optional UTF-8 BOM from the retained source too, otherwise the
    // writer would parse the first group code differently on a subsequent save.
    Document d;d.sourceDxf=binaryDxf(bytes)?encode(tags):(bytes.startsWith("\xEF\xBB\xBF")?bytes.mid(3):bytes);
    if(d.sourceDxf.size()>options.maxBytes)fail("二进制 DXF 转为文本后超过大小限制。");
    d.units=0;QHash<QString,QByteArray> attributesCache;qsizetype expandedBytes=0;
    for(const auto& r:recs){auto layer=str(r.tags,8);if(!layer.isEmpty())d.sourceLayerKeys[layer].insert(r.key);}
    for(qsizetype i=0;i<tags.size();++i)if(tags[i].code==9&&string(tags[i].raw)=="$INSUNITS"&&i+1<tags.size())d.units=intNum(tags.mid(i+1,1),70);
    QMap<QString,int> skipped;int partialInserts=0,splinePreviews=0,textPreviews=0,dimensionPreviews=0,dimensionTextEditors=0,paperEntities=0,complexOutlines=0,patternHatchPreviews=0,badGeometry=0;
    Blocks blocks;QString blockName;
    for(const auto& r:recs)if(r.section=="BLOCKS") {
        checkCancelled(options);
        if(r.type=="BLOCK") {blockName=str(r.tags,2);blocks.insert(blockName,{point(r.tags),{},num(r.tags,30)==0});}
        else if(r.type=="ENDBLK")blockName.clear();
        else if(!blockName.isEmpty())blocks[blockName].contents.append(r);
    }
    qsizetype recordNumber=0;
    for(const auto& r:recs) {
        if(++recordNumber%1024==0)checkCancelled(options);
        if(r.type=="SECTION"&&r.section=="ENTITIES")entitiesSection=true;
        if(r.type=="EOF")eof=true;
        if(r.section=="TABLES"&&r.type=="LAYER") {
            Layer l;l.name=str(r.tags,2);l.color=color(r.tags,true);int flags=intNum(r.tags,70);l.visible=num(r.tags,62,7)>0&&!(flags&1);l.locked=flags&4;l.lineweight=std::max(0.05,lineweightEnum(num(r.tags,370,25))/100.);
            l.lineType=str(r.tags,6,"CONTINUOUS");l.lineTypeScale=num(r.tags,48,1);if(!std::isfinite(l.lineTypeScale)||l.lineTypeScale<=0||l.lineTypeScale>1e6)l.lineTypeScale=1;
            d.layers.insert(l.name,l);
        }
        if(r.section=="ENTITIES"&&r.type!="SECTION"&&r.type!="ENDSEC"&&!model(r))++paperEntities;
        if(model(r)&&r.type!="SECTION"&&r.type!="ENDSEC") {
            bool externalDimension=r.type=="DIMENSION"&&str(r.tags,1001)!="CADWB";
            if(r.type=="INSERT"||externalDimension) {
                QVector<Entity> expanded;QSet<QString> active;bool complete=true;
                if(expandInsert(externalDimension?dimensionReference(r):r,blocks,options,expanded,active,complete,"0",{},0,&attributesCache,&expandedBytes)&&!expanded.isEmpty()) {
                    if(expanded.size()>options.maxExpandedEntities-d.entities.size())fail("DXF 块展开对象数超过限制。");
                    if(externalDimension){complete=false;++dimensionPreviews;}else if(!complete)++partialInserts;
                    if(externalDimension&&blocks.contains(str(r.tags,2))) {
                        // Only a single direct TEXT/MTEXT label is safe to replace.
                        // Nested dimensions, ambiguous labels and complex overrides remain read-only.
                        auto override=str(r.tags,1,"<>");if(override.isEmpty())override="<>";
                        QVector<qsizetype> labels;for(qsizetype i=0;i<expanded.size();++i)if(expanded[i].kind==Kind::Text)labels.append(i);
                        if(labels.size()==1&&singleLineDimensionText(override)) {
                            auto& label=expanded[labels.first()];bool direct=false;
                            for(const auto& child:blocks[str(r.tags,2)].contents)
                                if(child.key==label.sourceKey&&(child.type=="TEXT"||child.type=="MTEXT"))direct=true;
                            QString automatic;int placeholder=override.indexOf("<>");
                            if(placeholder>=0) {
                                auto prefix=override.left(placeholder),suffix=override.mid(placeholder+2);
                                if(label.text.startsWith(prefix)&&label.text.endsWith(suffix)&&label.text.size()>=prefix.size()+suffix.size())
                                    automatic=label.text.mid(prefix.size(),label.text.size()-prefix.size()-suffix.size());
                            } else if(!raw(r.tags,42).isEmpty()) {
                                static const QRegularExpression numeric(R"(^[+-]?\d+(?:\.(\d+))?)");
                                auto match=numeric.match(label.text);int precision=match.hasMatch()?match.captured(1).size():3;
                                automatic=QString::number(num(r.tags,42),'f',std::min(precision,10));
                            }
                            bool numeric=false;automatic.toDouble(&numeric);
                            if(direct&&numeric&&singleLineDimensionText(label.text)) {
                                label.dimensionTextKey=r.key;label.dimensionTextOverride=override;label.dimensionAutoText=automatic;++dimensionTextEditors;
                            }
                        }
                    }
                    for(qsizetype i=0;i<expanded.size();++i){auto& e=expanded[i];if(e.kind==Kind::SplinePreview)++splinePreviews;if(e.kind==Kind::Text&&e.readOnly)++textPreviews;e.readOnly|=!complete;e.sourceKey=r.key+"/"+QString::number(i);d.load(e);}
                    if(!externalDimension){
                        d.importedKeys.insert(r.key);
                        if(num(r.tags,66)==0)d.sourceInserts.insert(r.key);
                    }
                } else skipped[r.type]++;
                continue;
            }
            std::optional<Entity> e;try{e=convert(r,options,&attributesCache);}catch(const ReadBudgetExceeded&){throw;}catch(const std::runtime_error&){if(options.cancelled&&options.cancelled())throw;++badGeometry;continue;}
            if(e){if(e->kind==Kind::SplinePreview)++splinePreviews;if(e->kind==Kind::Text&&e->readOnly)++textPreviews;if(r.type=="HATCH"&&e->kind==Kind::Polyline)++patternHatchPreviews;if(e->readOnly)e->sourceKey=r.key+"/preview";
                if(r.type=="SOLID"||r.type=="TRACE")d.sourceSolids.insert(e->sourceKey);
                d.load(*e);
                if(!e->readOnly)d.importedKeys.insert(r.key);
            }else skipped[r.type]++;
        }
    }
    if(!entitiesSection||!eof)fail("文件缺少 ENTITIES 或 EOF，无法作为完整 DXF 打开。");
    recordNumber=0;for(const auto& e:d.entities){if(++recordNumber%1024==0)checkCancelled(options);d.baseline.insert(e.sourceKey,e);if(!d.layers.contains(e.layer))d.layers.insert(e.layer,Layer{e.layer});
        if(e.kind==Kind::Polyline||e.kind==Kind::Rectangle){geo::TessellationStatus status;e.outline(e.maximumWidth()>0?0.001:0.01,&status);if(status.budgetExceeded)++complexOutlines;}
        else if(e.kind==Kind::Hatch)for(qsizetype i=0;i<e.hatchLoops.size();++i){auto begin=e.hatchLoops[i],end=i+1<e.hatchLoops.size()?e.hatchLoops[i+1]:e.points.size();if(begin<0||end<=begin||end>e.points.size())continue;Entity loop;loop.kind=Kind::Polyline;loop.closed=true;loop.points=e.points.mid(begin,end-begin);loop.bulges=e.bulges.mid(begin,end-begin);geo::TessellationStatus status;loop.outline(0.001,&status);if(status.budgetExceeded){++complexOutlines;break;}}}
    d.sourceLayers=d.layers;
    for(auto it=skipped.begin();it!=skipped.end();++it)d.warnings.append(QString("%1 × %2 暂不显示/编辑，保存时保留源记录。").arg(it.key()).arg(it.value()));
    if(badGeometry)d.warnings.append(QString("已跳过 %1 个几何数据非法的对象；保存时保留源记录。").arg(badGeometry));
    if(partialInserts)d.warnings.append(QString("%1 个块部分显示；编辑其中对象时会转为独立可编辑图元，保存时替换原块引用。").arg(partialInserts));
    if(splinePreviews)d.warnings.append(QString("SPLINE × %1 为近似预览，不参与捕捉、长度和工程间距计算；编辑时会转为可编辑折线，保存时替换原记录。").arg(splinePreviews));
    if(patternHatchPreviews)d.warnings.append(QString("图案 HATCH × %1 仅显示闭合边界，不显示填充线；不参与拼版或工程检查，编辑时会转为可编辑多段线，保存时替换原记录。").arg(patternHatchPreviews));
    if(complexOutlines)d.warnings.append(QString("%1 个复杂多段线或填充边界超出显示离散预算，可能仅显示外接范围或省略；PDF 和工程检查将拒绝超预算结果，请勿据此出图。").arg(complexOutlines));
    if(textPreviews)d.warnings.append(QString("文字 × %1 为可编辑预览：支持 MTEXT 段落、栏宽自动换行及 TEXT 对齐；字体和复杂格式可能不同，未编辑时保存保留原记录。").arg(textPreviews));
    if(dimensionPreviews)d.warnings.append(QString("DIMENSION × %1 按原始图形块预览，尺寸线和箭头不可改几何，但选中任意部分可删除整条标注；其中 %2 个支持双击编辑单行文字 / 公差（<> 保留原实测值）。").arg(dimensionPreviews).arg(dimensionTextEditors));
    if(paperEntities)d.warnings.append(QString("布局/图纸空间 × %1 条记录未显示；当前画布仅显示模型空间，保存时保留源记录。").arg(paperEntities));
    if(d.units==0)d.warnings.append("文件未声明单位，按图形坐标单位显示。");
    else if(!std::isfinite(Document::mmPerUnit(d.units)))d.warnings.append(QString("DXF 单位代码 %1 尚不支持换算；请确认实际单位并通过文件菜单设置后再进行工程计算。").arg(d.units));
    if(binaryDxf(bytes))d.warnings.prepend("二进制 DXF 已转为 ASCII 工作副本；不覆盖原文件，保存时须另存为新 DXF。请检查不支持的对象和编码。");
    if(binaryEscapedNewlines)d.warnings.append(QString("二进制 DXF 中 %1 个字符串含原始换行，已转为 DXF 段落转义；可能改变不支持对象的显示，须人工核对。").arg(binaryEscapedNewlines));
    for(const auto& l:d.layers)if(l.visible&&!l.locked){d.currentLayer=l.name;break;}
    d.markSaved();return d;
}
QByteArray DxfAdapter::serialize(const Document& d) {
    QSet<QString> effectiveDeleted=d.deletedSources;
    QHash<QString,Entity> current;QVector<Entity> additions;QSet<QString> layerNames;
    for(const auto& e:d.entities){if(e.sourceKey.isEmpty())additions.append(e);else current.insert(e.sourceKey,e);}
    QHash<QString,Entity> dimensionEdits;
    QHash<QString,Entity> textEdits;
    QHash<QString,Entity> solidEdits;
    for(auto it=d.baseline.cbegin();it!=d.baseline.cend();++it)if(it.value().readOnly) {
        if(effectiveDeleted.contains(it.key().section('/',0,0))) {
            if(current.contains(it.key()))fail("已删除的源实例仍有残留预览对象。");
            continue;
        }
        if(!current.contains(it.key())) {
            const auto root=it.key().section('/',0,0);bool remains=false;
            for(const auto& e:d.entities)if(!e.sourceKey.isEmpty()&&e.sourceKey.section('/',0,0)==root){remains=true;break;}
            if(!remains){effectiveDeleted.insert(root);continue;}
            fail("只读的 DXF 预览对象不能删除；原始记录已保留。");
        }
        auto e=current.value(it.key()),original=it.value();
        if(e==original)continue;
        const auto root=it.key().section('/',0,0);
        if(d.insertEdits.contains(root)&&d.sourceInserts.contains(root)){
            // Translation is applied to the source INSERT. No displayed children
            // are serialized as independent records.
            auto expected=original;expected.translate(d.insertEdits.value(root).offset);
            const auto actualPoints=e.points;
            e.points=expected.points;
            bool same=e==expected&&actualPoints.size()==expected.points.size();
            for(qsizetype i=0;same&&i<actualPoints.size();++i)
                same=geo::length(actualPoints[i],expected.points[i])<=1e-7;
            if(!same)fail("块引用仅支持整体移动和复制，请先撤销对子对象的修改。");
            continue;
        }
        if(d.sourceSolids.contains(it.key())){
            auto geometry=e;geometry.points=original.points;
            // Style changes and four-corner edits are representable in SOLID.
            geometry.layer=original.layer;geometry.color=original.color;
            geometry.lineType=original.lineType;geometry.lineWeight=original.lineWeight;geometry.lineTypeScale=original.lineTypeScale;
            geometry.rotation=original.rotation;geometry.height=original.height;
            if(geometry!=original||e.points.size()!=4||!saneGeometry(e,1e9))fail("SOLID 编辑后的几何无效。");
            solidEdits.insert(root,e);
            continue;
        }
        auto geometry=e;geometry.text=original.text;geometry.dimensionTextOverride=original.dimensionTextOverride;geometry.height=original.height;geometry.points=original.points;
        // Edited read-only TEXT/MTEXT previews are rewritten in place on save
        // (top-level record or the owning block's text record) instead of being
        // rejected or duplicated. Only text/height/position may differ.
        auto plainGeo=geometry;plainGeo.readOnly=original.readOnly;
        if((it.key().endsWith("/preview")||it.key().contains('/'))&&original.kind==Kind::Text&&e.kind==Kind::Text&&e.dimensionTextKey.isEmpty()&&!e.readOnly&&plainGeo==original
           &&e.points.size()==1&&e.height>0&&saneGeometry(e,1e9)&&!e.text.contains('\n')&&!e.text.contains('\r')){textEdits.insert(it.key(),e);continue;}
        if(original.dimensionTextKey.isEmpty()||geometry!=original||!singleLineDimensionText(e.dimensionTextOverride))
            fail("只读的 DXF 预览对象仅允许编辑受支持标注的文字、字高及位置；原始记录已保留。");
        if(e.points.size()!=1||!saneGeometry(e,1e9)||e.height<=0)fail("标注文字字高或位置无效。");
        auto expected=e.dimensionTextOverride;expected.replace("<>",original.dimensionAutoText);
        if(expected!=e.text)fail("标注文字与覆盖内容不一致。");
        dimensionEdits.insert(original.dimensionTextKey,e);
    }
    for(const auto& e:additions)if(e.readOnly)fail("只读预览对象不能另存为新图元。");
    bool legacy=false;
    QByteArray skeleton="0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1024\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n0\n0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nBLOCKS\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nENDSEC\n0\nEOF\n";
    // Parse the source once and reuse the tag stream for both version detection
    // and record reconstruction (the previous code parsed up to 256 MiB twice).
    auto sourceTags=parseTags(d.sourceDxf.isEmpty()?skeleton:d.sourceDxf);
    if(!d.sourceDxf.isEmpty()) {
        QString version;
        for(qsizetype i=0;i+1<sourceTags.size();++i)if(sourceTags[i].code==9&&string(sourceTags[i].raw)=="$ACADVER")version=string(sourceTags[i+1].raw);
        legacy=version.isEmpty()||version<"AC1015";
    }
    auto recs=records(sourceTags);
    // Explicit entity deletion must also remove its owned extension dictionary /
    // DIMASSOC objects, otherwise independent CAD readers repair dangling owners.
    QSet<QString> removedHandles;
    for(const auto& r:recs)if(model(r)) {
        bool deleted=effectiveDeleted.contains(r.key);
        if(d.importedKeys.contains(r.key)) {
            if(r.type=="INSERT") {
                if(!d.insertEdits.contains(r.key)){
                    bool survives=false;for(const auto& e:current)if(e.sourceKey.section('/',0,0)==r.key){survives=true;break;}
                    deleted|=!survives;
                }
            } else deleted|=!current.contains(r.key);
        }
        if(deleted&&!str(r.tags,5).isEmpty())removedHandles.insert(str(r.tags,5));
    }
    bool cascading=true;while(cascading){cascading=false;for(const auto& r:recs)if(r.section=="OBJECTS"&&removedHandles.contains(str(r.tags,330))) {
        auto handle=str(r.tags,5);if(!handle.isEmpty()&&!removedHandles.contains(handle)){removedHandles.insert(handle);cascading=true;}
    }}
    std::sort(additions.begin(),additions.end(),[](const Entity& a,const Entity& b){return a.id<b.id;});
    Tags extraEntities,extraBlocks,extraBlockRecords;
    QSet<QString> blockNames;for(const auto& r:recs)if(r.type=="BLOCK")blockNames.insert(str(r.tags,2));
    for(auto it=d.blocks.cbegin();it!=d.blocks.cend();++it){
        const QString name=it.key();if(blockNames.contains(name))continue;blockNames.insert(name);
        extraBlockRecords+={tag(0,"BLOCK_RECORD"),tag(100,"AcDbSymbolTableRecord"),tag(100,"AcDbBlockTableRecord"),tag(2,name),tag(70,0.),tag(280,1.),tag(281,0.)};
        Tags b{tag(0,"BLOCK"),tag(100,"AcDbEntity"),tag(8,"0"),tag(100,"AcDbBlockBegin"),tag(2,name),tag(70,0.),tag(10,0.),tag(20,0.),tag(30,0.),tag(3,name),tag(1,"")};
        for(const auto& e:it.value())b+=fresh(e);
        b+={tag(0,"ENDBLK"),tag(100,"AcDbEntity"),tag(8,"0"),tag(100,"AcDbBlockEnd")};
        extraBlocks+=b;
    }
    QHash<QString,QString> editedDimensionBlocks;
    for(auto it=dimensionEdits.cbegin();it!=dimensionEdits.cend();++it) {
        Record dimension;for(const auto& r:recs)if(r.key==it.key()&&model(r)&&r.type=="DIMENSION")dimension=r;
        if(dimension.type.isEmpty())fail("找不到标注源记录。");
        QString oldName=str(dimension.tags,2),name="*DCADTEXT"+QString::number(it->id);
        while(blockNames.contains(name))name+="_";
        blockNames.insert(name);editedDimensionBlocks.insert(it.key(),name);
        extraBlockRecords+={tag(0,"BLOCK_RECORD"),tag(100,"AcDbSymbolTableRecord"),tag(100,"AcDbBlockTableRecord"),tag(2,name),tag(70,0.),tag(280,1.),tag(281,0.)};
        bool inside=false,labelWritten=false;
        for(const auto& r:recs)if(r.section=="BLOCKS") {
            if(r.type=="BLOCK")inside=str(r.tags,2)==oldName;
            if(!inside)continue;
            Tags clone;bool applicationGroup=false,xdata=false;
            for(const auto& p:r.tags) {
                if(p.code==1001)xdata=true;
                if(!xdata&&p.code==102){applicationGroup=p.raw.trimmed()!="}";continue;}
                if(applicationGroup||(!xdata&&(p.code==5||p.code==330)))continue;
                clone.append(p);
            }
            if(r.type=="BLOCK"){set(clone,2,tag(2,name).raw);set(clone,3,tag(3,name).raw);}
            if(r.type=="TEXT"||r.type=="MTEXT") {
                if(labelWritten)fail("标注块含多个文字对象，不能安全编辑。");
                // Preserve the record type, attachment, font style, position and all geometry.
                clone.removeIf([](const Pair& p){return p.code==1||p.code==3;});
                auto content=tag(1,(r.type=="MTEXT"?QString("\\A1;"):QString())+it->text);
                qsizetype at=clone.size();for(qsizetype i=0;i<clone.size();++i)if(clone[i].code==1001){at=i;break;}
                clone.insert(at,content);labelWritten=true;
                const auto original=d.baseline.value(it->sourceKey);
                if(it->height!=original.height)set(clone,40,tag(40,it->height).raw);
                if(it->points!=original.points) {
                    auto delta=it->points.first()-original.points.first();
                    for(int code:r.type=="TEXT"?QVector<int>{10,11}:QVector<int>{10})if(!raw(clone,code).isEmpty()) {
                        auto p=point(clone,code)+delta;set(clone,code,tag(code,p.x()).raw);set(clone,code+10,tag(code+10,p.y()).raw);
                    }
                }
            }
            extraBlocks+=clone;
            if(r.type=="ENDBLK"){inside=false;break;}
        }
        if(!labelWritten)fail("找不到可编辑标注文字。");
    }
    QHash<QString,Entity> textEditByRecord;
    struct BlockTextEdit{QString originalText;double originalHeight=0;Entity edited;bool used=false;};
    QHash<QString,QVector<BlockTextEdit>> blockTextEdits;
    for(auto it=textEdits.cbegin();it!=textEdits.cend();++it){
        const QString key=it.key();
        if(key.endsWith("/preview")){textEditByRecord.insert(key.left(key.size()-8),it.value());continue;}
        const QString root=key.section('/',0,0);QString blockName;
        for(const auto& r:recs)if(r.key==root&&(r.type=="INSERT"||r.type=="DIMENSION")){blockName=str(r.tags,2);break;}
        if(blockName.isEmpty())fail("无法定位只读文字的所属块，原始记录已保留。");
        const auto original=d.baseline.value(key);
        blockTextEdits[blockName].append({original.text,original.height,it.value(),false});
    }
    auto add=[&](const Entity& e){if(e.kind==Kind::Dimension&&!legacy){QString name="*DCADWB"+QString::number(e.id)+"_"+QString::number(recs.size());
        while(blockNames.contains(name))name+="_";
        blockNames.insert(name);
        extraBlocks+=dimensionBlock(e,name,d.units);extraEntities+=fresh(e,name);}else extraEntities+=fresh(e,{},legacy);};
    for(const auto& e:additions)add(e);
    auto translatedInsert=[](const Record& record,QPointF offset){
        auto tags=record.tags;
        const auto position=point(tags)+offset;
        if(!geo::finite(position)||std::abs(position.x())>1e9||std::abs(position.y())>1e9)fail("块插入坐标超出范围。");
        set(tags,10,tag(10,position.x()).raw);set(tags,20,tag(20,position.y()).raw);
        return tags;
    };
    QHash<QString,const Record*> insertRecords;
    for(const auto& r:recs)if(model(r)&&r.type=="INSERT"&&d.sourceInserts.contains(r.key))insertRecords.insert(r.key,&r);
    auto editedRoots=d.insertEdits.keys();std::sort(editedRoots.begin(),editedRoots.end());
    for(const auto& root:editedRoots)if(root.startsWith("copy:")){
        const auto edit=d.insertEdits.value(root);
        const auto* original=insertRecords.value(edit.source);
        if(!original)fail("找不到复制块的源记录。");
        auto tags=translatedInsert(*original,edit.offset);
        // Keep the shared definition and INSERT settings, but never reuse an
        // entity handle, reactors, or an owned extension dictionary.
        bool applicationGroup=false;
        tags.removeIf([&](const Pair& p){
            if(p.code==102){applicationGroup=p.raw.trimmed()!="}";return true;}
            return applicationGroup||p.code==5||p.code==360;
        });
        extraEntities+=tags;
    }
    for(const auto& e:current)if(e.kind==Kind::Dimension&&e!=d.baseline.value(e.sourceKey))add(e);
    // Virtual block children share their root INSERT identity. Keep the original
    // reference verbatim until a child is edited/deleted, then emit that instance's
    // surviving geometry once. Other instances and BLOCK definitions stay intact.
    QHash<QString,QVector<QString>> insertChildren;
    for(auto it=d.baseline.begin();it!=d.baseline.end();++it)if(it.key().contains('/'))insertChildren[it.key().section('/',0,0)].append(it.key());
    Tags out;QString table;bool sawBlocks=false,layerTable=false,blockRecordTable=false,unitsWritten=false;
    QString currentBlock;
    for(auto r:recs) {
        if(model(r)&&effectiveDeleted.contains(r.key))continue;
        if(r.section=="OBJECTS"&&removedHandles.contains(str(r.tags,5)))continue;
        if(r.type=="TABLE")table=str(r.tags,2);
        if(r.type=="TABLE"&&table=="BLOCK_RECORD")blockRecordTable=true;
        if(r.section=="BLOCKS")sawBlocks=true;
        if(r.section=="HEADER") {
            for(qsizetype i=0;i<r.tags.size();++i)if(r.tags[i].code==9&&string(r.tags[i].raw)=="$INSUNITS"&&i+1<r.tags.size()) {r.tags[i+1]=tag(70,double(d.units));unitsWritten=true;}
            if(r.type=="ENDSEC"&&!unitsWritten)out+={tag(9,"$INSUNITS"),tag(70,double(d.units))};
        }
        if(r.section=="TABLES"&&r.type=="LAYER"&&table=="LAYER") {
            layerTable=true;QString name=str(r.tags,2);if(!d.layers.contains(name))continue;layerNames.insert(name);auto l=d.layers.value(name);
            const auto original=d.sourceLayers.value(name,l);
            if(l.locked!=original.locked||l.visible!=original.visible) {
                int flags=intNum(r.tags,70);
                if(l.locked!=original.locked)flags=(flags&~4)|(l.locked?4:0);
                if(l.visible!=original.visible&&l.visible)flags&=~1;
                set(r.tags,70,QByteArray::number(flags));
            }
            if(l.visible!=original.visible) {
                int aci=intNum(r.tags,62,7);if(aci==0)aci=7;
                set(r.tags,62,QByteArray::number(l.visible?std::abs(aci):-std::abs(aci)));
            }
            if(l.color!=original.color)set(r.tags,420,QByteArray::number(l.color.rgb()&0xffffff));
            if(l.lineweight!=original.lineweight)set(r.tags,370,QByteArray::number(lineweightEnum(l.lineweight*100)));
            if(l.lineType!=original.lineType)set(r.tags,6,tag(6,l.lineType.isEmpty()?"CONTINUOUS":l.lineType).raw);
        }
        if(r.type=="TABLE"&&table=="LAYER")layerTable=true;
        if(r.type=="ENDTAB"&&table=="LAYER")for(const auto& l:d.layers)if(!layerNames.contains(l.name))out+=newLayer(l);
        if(r.type=="ENDTAB"&&table=="BLOCK_RECORD")out+=extraBlockRecords;
        if(r.section=="TABLES"&&r.type=="ENDSEC"&&!blockRecordTable&&!extraBlockRecords.isEmpty())
            out+=Tags{tag(0,"TABLE"),tag(2,"BLOCK_RECORD"),tag(70,0.)}+extraBlockRecords+Tags{tag(0,"ENDTAB")};
        if(r.section=="TABLES"&&r.type=="ENDSEC"&&!layerTable){out+={tag(0,"TABLE"),tag(2,"LAYER"),tag(70,double(d.layers.size()))};for(const auto& l:d.layers)out+=newLayer(l);out.append(tag(0,"ENDTAB"));}
        if(model(r)&&editedDimensionBlocks.contains(r.key)) {
            set(r.tags,1,tag(1,dimensionEdits.value(r.key).dimensionTextOverride).raw);
            set(r.tags,2,tag(2,editedDimensionBlocks.value(r.key)).raw);
            const auto e=dimensionEdits.value(r.key),original=d.baseline.value(e.sourceKey);
            if(e.points!=original.points) {
                auto midpoint=raw(r.tags,11).isEmpty()?original.bounds().center():point(r.tags,11);
                midpoint+=e.points.first()-original.points.first();
                set(r.tags,11,tag(11,midpoint.x()).raw);set(r.tags,21,tag(21,midpoint.y()).raw);
                set(r.tags,70,tag(70,double(intNum(r.tags,70)|128)).raw);
            }
        }
        if(model(r)&&solidEdits.contains(r.key))r.tags=updated(r,solidEdits.value(r.key));
        if(model(r)&&d.importedKeys.contains(r.key)) {
            if(r.type=="INSERT") {
                if(d.insertEdits.contains(r.key)){
                    r.tags=translatedInsert(r,d.insertEdits.value(r.key).offset);
                    out+=r.tags;continue;
                }
                auto keys=insertChildren.value(r.key);bool changed=false;
                for(const auto& key:keys)if(!current.contains(key)||current.value(key)!=d.baseline.value(key)){changed=true;break;}
                if(changed){std::sort(keys.begin(),keys.end());for(const auto& key:keys)if(current.contains(key))add(current.value(key));continue;}
                out+=r.tags;continue;
            }
            if(!current.contains(r.key))continue;
            auto e=current.value(r.key);
            if(e!=d.baseline.value(r.key)){if(e.kind==Kind::Dimension)continue;r.tags=updated(r,e);}
        }
        if(r.section=="BLOCKS"&&r.type=="ENDSEC")out+=extraBlocks;
        if(r.section=="ENTITIES"&&r.type=="SECTION"&&!sawBlocks&&!extraBlocks.isEmpty()) {out+={tag(0,"SECTION"),tag(2,"BLOCKS")};out+=extraBlocks;out.append(tag(0,"ENDSEC"));sawBlocks=true;}
        if(r.section=="ENTITIES"&&r.type=="ENDSEC")out+=extraEntities;
        if(r.section=="BLOCKS"){
            if(r.type=="BLOCK")currentBlock=str(r.tags,2);
            else if(r.type=="ENDBLK")currentBlock.clear();
            else if((r.type=="TEXT"||r.type=="MTEXT")&&blockTextEdits.contains(currentBlock)){
                QString plain;
                if(r.type=="TEXT")plain=string(raw(r.tags,1));
                else {QByteArray content;for(const auto& p:r.tags)if(p.code==3||p.code==1)content+=p.raw;plain=plainMtext(string(content));}
                for(auto& be:blockTextEdits[currentBlock])if(!be.used&&be.originalText==plain){
                    if(r.type=="MTEXT"){
                        r.tags.removeIf([](const Pair&p){return p.code==1||p.code==3;});
                        auto c=tag(1,QString("\\A1;")+be.edited.text);
                        qsizetype at=r.tags.size();for(qsizetype i=0;i<r.tags.size();++i)if(r.tags[i].code==1001){at=i;break;}
                        r.tags.insert(at,c);
                    } else set(r.tags,1,tag(1,be.edited.text).raw);
                    if(std::abs(be.edited.height-be.originalHeight)>1e-9)set(r.tags,40,tag(40,be.edited.height).raw);
                    be.used=true;break;
                }
            }
        }
        if(model(r)&&textEditByRecord.contains(r.key)){
            const auto e=textEditByRecord.value(r.key);const auto original=d.baseline.value(e.sourceKey);
            if(r.type=="MTEXT"){
                r.tags.removeIf([](const Pair&p){return p.code==1||p.code==3;});
                auto content=tag(1,QString("\\A1;")+e.text);
                qsizetype at=r.tags.size();for(qsizetype i=0;i<r.tags.size();++i)if(r.tags[i].code==1001){at=i;break;}
                r.tags.insert(at,content);
            } else set(r.tags,1,tag(1,e.text).raw);
            if(e.height!=original.height)set(r.tags,40,tag(40,e.height).raw);
            if(e.points!=original.points){
                auto delta=e.points.first()-original.points.first();
                for(int code:r.type=="TEXT"?QVector<int>{10,11}:QVector<int>{10})if(!raw(r.tags,code).isEmpty()){
                    auto p=point(r.tags,code)+delta;set(r.tags,code,tag(code,p.x()).raw);set(r.tags,code+10,tag(code+10,p.y()).raw);
                }
            }
        }
        out+=r.tags;if(r.type=="ENDTAB")table.clear();
    }
    // CADWB XDATA requires an application registry entry. Insert before TABLES end.
    bool hasApp=false;for(const auto& r:recs)if(r.type=="APPID"&&str(r.tags,2)=="CADWB")hasApp=true;
    bool dimensions=false;for(const auto& e:d.entities)if(e.kind==Kind::Dimension)dimensions=true;
    // Parse the output stream once; the APPID and handle passes reuse these records.
    auto handled=records(out,{},false);
    if(dimensions&&!hasApp){
        QVector<Record> registered;bool inserted=false;QString registryTable;
        for(const auto& r:handled){
            if(r.type=="TABLE")registryTable=str(r.tags,2);
            if(!inserted&&r.type=="ENDTAB"&&registryTable=="APPID"){
                registered.append({r.section,"APPID",QString::number(registered.size()),{tag(0,"APPID"),tag(100,"AcDbSymbolTableRecord"),tag(100,"AcDbRegAppTableRecord"),tag(2,"CADWB"),tag(70,0.)}});inserted=true;
            }
            if(!inserted&&r.section=="TABLES"&&r.type=="ENDSEC"){
                registered.append({r.section,"TABLE",QString::number(registered.size()),{tag(0,"TABLE"),tag(2,"APPID"),tag(70,1.)}});
                registered.append({r.section,"APPID",QString::number(registered.size()),{tag(0,"APPID"),tag(100,"AcDbSymbolTableRecord"),tag(100,"AcDbRegAppTableRecord"),tag(2,"CADWB"),tag(70,0.)}});
                registered.append({r.section,"ENDTAB",QString::number(registered.size()),{tag(0,"ENDTAB")}});inserted=true;
            }registered.append(r);
            if(r.type=="ENDTAB")registryTable.clear();
        }handled=registered;
    }
    // Assign unique handles to newly created entities/table entries, and table owners.
    quint64 nextHandle=1;
    for(const auto& r:handled) {
        if(r.section=="HEADER") {
            // HANDSEED is already the next unused handle, not an allocated one.
            // Treating it as an entity handle changes every no-op save.
            for(qsizetype i=0;i+1<r.tags.size();++i)if(r.tags[i].code==9&&string(r.tags[i].raw)=="$HANDSEED") {
                bool ok=false;auto seed=r.tags[i+1].raw.toULongLong(&ok,16);if(ok)nextHandle=std::max(nextHandle,seed);
            }
        } else for(const auto& pair:r.tags)if(pair.code==5||pair.code==105) {
            // Legacy VERTEX/SEQEND handles and DIMSTYLE's code 105 also count.
            bool ok=false;auto handle=pair.raw.toULongLong(&ok,16);if(ok)nextHandle=std::max(nextHandle,handle+1);
        }
    }
    for(auto& r:handled){if(!legacy&&(r.type=="TABLE"||r.type=="LAYER"||r.type=="APPID"||r.section=="ENTITIES"||r.section=="BLOCKS")){
        if(r.type=="SECTION"||r.type=="ENDSEC"||r.type=="ENDTAB")continue;
        if(raw(r.tags,5).isEmpty())r.tags.insert(1,tag(5,QString::number(nextHandle++,16).toUpper()));
    }}
    for(auto& r:handled)if(!legacy&&r.type=="BLOCK_RECORD"&&raw(r.tags,5).isEmpty())r.tags.insert(1,tag(5,QString::number(nextHandle++,16).toUpper()));
    QHash<QString,QByteArray> blockOwners;
    for(const auto& r:handled)if(r.type=="BLOCK_RECORD")blockOwners.insert(str(r.tags,2),raw(r.tags,5));
    QByteArray blockOwner;
    for(auto& r:handled)if(r.section=="BLOCKS") {
        if(r.type=="BLOCK")blockOwner=blockOwners.value(str(r.tags,2));
        if(!blockOwner.isEmpty()&&raw(r.tags,330).isEmpty()&&r.type!="SECTION"&&r.type!="ENDSEC")r.tags.insert(2,{330,blockOwner});
        if(r.type=="ENDBLK")blockOwner.clear();
    }
    QByteArray owner;qsizetype tableStart=-1;int tableCount=0;out.clear();
    for(qsizetype index=0;index<handled.size();++index){
        auto& r=handled[index];
        if(r.type=="TABLE"){owner=raw(r.tags,5);tableStart=index;tableCount=0;}
        else if(r.type=="ENDTAB"){
            if(tableStart>=0)set(handled[tableStart].tags,70,QByteArray::number(tableCount));
            owner.clear();tableStart=-1;
        }else if(tableStart>=0){if(!legacy&&raw(r.tags,330).isEmpty())r.tags.insert(2,{330,owner});++tableCount;}
    }
    bool seedWritten=false;
    for(auto& r:handled) {
        if(r.section=="HEADER") {
            if(!legacy)for(qsizetype i=0;i+1<r.tags.size();++i)if(r.tags[i].code==9&&string(r.tags[i].raw)=="$HANDSEED") {
                r.tags[i+1]=tag(5,QString::number(nextHandle,16).toUpper());seedWritten=true;
            }
            if(!legacy&&r.type=="ENDSEC"&&!seedWritten)out+={tag(9,"$HANDSEED"),tag(5,QString::number(nextHandle,16).toUpper())};
        }
        out+=r.tags;
    }
    return encode(out);
}
void DxfAdapter::write(const Document& d,const QString& path,const std::function<void()>& beforeCommit) {
    protectSources(d,path);
    auto data=serialize(d);QSaveFile file(path);file.setDirectWriteFallback(false);
    if(!file.open(QIODevice::WriteOnly)||file.write(data)!=data.size())fail("DXF 保存失败："+file.errorString());
    protectSources(d,path);if(beforeCommit)beforeCommit();
    if(!file.commit())fail("DXF 保存失败："+file.errorString());
}
bool DxfAdapter::sourceLayerInUse(const Document& d,const QString& layer) {
    if(d.sourceDxf.isEmpty())return false;
    auto it=d.sourceLayerKeys.constFind(layer);
    if(it==d.sourceLayerKeys.constEnd())return false;
    for(const auto& key:*it)if(!d.importedKeys.contains(key))return true;
    return false;
}
}
