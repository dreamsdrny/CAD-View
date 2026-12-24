#include "core/Document.h"
#include "core/Editing.h"
#include "core/Measure.h"
#include "core/ContourOperations.h"
#include "core/SpatialIndex.h"
#include "core/Styles.h"
#include "core/DimensionLayout.h"
#include "io/DxfAdapter.h"
#include "io/DwgAdapter.h"
#include "io/DrawingFormat.h"
#include "io/FileSafety.h"
#include "engineering/Analysis.h"
#include <QtTest>
#include <QTemporaryDir>
#include <QFile>
#include <QProcess>
#include <cmath>
#include <limits>
#include "GenesisFixture.h"
#include "MarkFixture.h"
#include "TextDimensionFixture.h"
#include "ConverterFixture.h"
#include <QDir>
#include <cstring>

using namespace cad;
class CoreTests : public QObject {
    Q_OBJECT
    QByteArray binaryFixture(bool r12) const {
        QByteArray out("AutoCAD Binary DXF\r\n\x1a\0",22);
        auto integer=[&](quint64 n,int bytes){for(int i=0;i<bytes;++i)out.append(char((n>>(8*i))&255));};
        auto tag=[&](int code,QByteArray value){if(r12&&code>=255){integer(255,1);integer(code,2);}else integer(code,r12?1:2);out+=value;};
        auto text=[&](int code,QByteArray value){value.append('\0');tag(code,value);};
        auto real=[&](int code,double n){quint64 bits;std::memcpy(&bits,&n,8);QByteArray raw;for(int i=0;i<8;++i)raw.append(char((bits>>(8*i))&255));tag(code,raw);};
        text(0,"SECTION");text(2,"HEADER");text(9,"$ACADVER");text(1,r12?"AC1009":"AC1024");text(0,"ENDSEC");
        text(0,"SECTION");text(2,"ENTITIES");text(0,"LINE");text(8,"0");real(10,1.25);real(20,-2.5);real(11,7.5);real(21,3.25);
        text(0,"CIRCLE");text(8,"0");real(10,10);real(20,11);real(40,2.5);text(0,"ENDSEC");text(0,"EOF");return out;
    }
private slots:
    void drawingFormatDetection() {
        QTemporaryDir temp;
        auto make=[&](QString name,QByteArray bytes){auto path=temp.filePath(name);QFile f(path);if(!f.open(QIODevice::WriteOnly)||f.write(bytes)!=bytes.size())return QString{};return path;};
        auto ascii=make("中文.DXF","\xEF\xBB\xBF" "999\ncomment\n0\nSECTION\n2\nENTITIES\n0\nENDSEC\n0\nEOF\n");
        auto binary=make("binary.dxf",binaryFixture(false));auto dwg=make("part.DWG","AC1032\nfixture");
        auto stp=make("3d.StP","ISO-10303-21;\nHEADER;\n");auto step=make("3d.STEP","\xEF\xBB\xBF" "\nISO-10303-21;\nHEADER;\n");
        QCOMPARE(io::detectDrawingFormat(ascii).format,io::DrawingFormat::AsciiDxf);QCOMPARE(io::detectDrawingFormat(binary).format,io::DrawingFormat::BinaryDxf);
        QCOMPARE(io::detectDrawingFormat(dwg).format,io::DrawingFormat::Dwg);QCOMPARE(io::detectDrawingFormat(stp).format,io::DrawingFormat::Step);QCOMPARE(io::detectDrawingFormat(step).format,io::DrawingFormat::Step);
        auto mismatch=make("wrong.dxf","AC1032\nfixture");auto mismatch2=make("wrong.step","0\nSECTION\n2\nENTITIES\n");auto empty=make("empty.dwg",{});auto unknown=make("invalid.stp","hello");auto ext=make("sample.txt","ISO-10303-21;");
        QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(mismatch),std::runtime_error);QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(mismatch2),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(empty),std::runtime_error);QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(unknown),std::runtime_error);QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(ext),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(io::detectDrawingFormat(temp.filePath("missing.dxf")),std::runtime_error);
        QByteArray longComments;for(int i=0;i<2000;++i)longComments+="999\ncomment\n";
        longComments+="0\nSECTION\n2\nENTITIES\n0\nENDSEC\n0\nEOF\n";
        auto longDxf=make("long-comments.dxf",longComments);
        QCOMPARE(io::detectDrawingFormat(longDxf).format,io::DrawingFormat::AsciiDxf);
        QCOMPARE(io::DwgAdapter::open(longDxf,{}).entities.size(),0);
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(mismatch,{}),std::runtime_error);
        auto overBudget=make("leading-comments.dxf",QByteArray(4*1024*1024+1,' '));
        try{io::detectDrawingFormat(overBudget);QFAIL("oversized prefix must be rejected");}catch(const std::exception& e){QVERIFY(QString::fromUtf8(e.what()).contains("4 MiB"));}
    }
    void binaryDxfOpenAndSafeConversion() {
        for(bool r12:{false,true}){
            auto bytes=binaryFixture(r12);auto document=io::DxfAdapter::parse(bytes);QCOMPARE(document.entities.size(),2);QVERIFY(document.warnings.first().contains("二进制 DXF"));
            bool line=false,circle=false;for(const auto& e:document.entities){if(e.kind==Kind::Line){line=true;QCOMPARE(e.points[0],QPointF(1.25,-2.5));QCOMPARE(e.points[1],QPointF(7.5,3.25));}if(e.kind==Kind::Circle){circle=true;QCOMPARE(e.radius,2.5);}}QVERIFY(line&&circle);
            auto ascii=io::DxfAdapter::serialize(document);QVERIFY(!ascii.startsWith("AutoCAD Binary DXF"));QCOMPARE(io::DxfAdapter::parse(ascii).entities.size(),2);
            auto truncated=bytes.left(bytes.size()-8);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(truncated),std::runtime_error);
            io::DxfReadOptions limited;limited.maxTags=2;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(bytes,limited),std::runtime_error);
            limited={};limited.cancelled=[] {return true;};QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(bytes,limited),std::runtime_error);
            QTemporaryDir tmp;auto path=tmp.filePath("binary.dxf");QFile original(path);QVERIFY(original.open(QIODevice::WriteOnly));QCOMPARE(original.write(bytes),bytes.size());original.close();
            auto opened=io::DxfAdapter::read(path);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(opened,path),std::runtime_error);io::DxfAdapter::write(opened,tmp.filePath("copy.dxf"));
            QVERIFY(original.open(QIODevice::ReadOnly));QCOMPARE(original.readAll(),bytes);
        }
        auto bom=QByteArray("\xEF\xBB\xBF")+QByteArray("0\nSECTION\n2\nENTITIES\n0\nENDSEC\n0\nEOF\n");auto d=io::DxfAdapter::parse(bom);QVERIFY(d.entities.isEmpty());QVERIFY(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.isEmpty());
    }
    void saveRejectsExternalModificationBeforeCommit() {
        QTemporaryDir temp;auto path=temp.filePath("drawing.dxf");
        auto original=io::DxfAdapter::serialize(Document::demo());QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(original),original.size());file.close();
        auto document=io::DxfAdapter::read(path);const QByteArray external("external modification");
        bool checked=false;
        auto conflict=[&]{checked=true;QFile change(path);if(!change.open(QIODevice::WriteOnly)||change.write(external)!=external.size())throw std::runtime_error("test setup failed");change.close();throw std::runtime_error("external conflict");};
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(document,path,conflict),std::runtime_error);QVERIFY(checked);
        QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),external);
    }
    void patternedHatchShowsBoundaryWithoutEngineeringUse() {
        QByteArray input="0\nSECTION\n2\nENTITIES\n0\nHATCH\n8\n0\n70\n0\n75\n1\n91\n1\n92\n7\n72\n0\n73\n1\n93\n4\n10\n0\n20\n0\n10\n10\n20\n0\n10\n10\n20\n10\n10\n0\n20\n10\n97\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(input);QCOMPARE(d.entities.size(),1);auto e=d.entities.begin().value();QVERIFY(e.readOnly);QCOMPARE(e.kind,Kind::Polyline);QVERIFY(e.closed);QCOMPARE(e.points.size(),4);
        bool warning=false;for(const auto& text:d.warnings)if(text.contains("仅显示闭合边界"))warning=true;QVERIFY(warning);
        QVERIFY(engineering::pads({e},20,20).isEmpty());QVERIFY(engineering::duplicates({e,e}).isEmpty());QVERIFY(io::DxfAdapter::serialize(d).contains("0\nHATCH\n"));
    }
    void dwgFallsBackToReaderWithoutCompanion() {
        ConverterEnvironment environment;QTemporaryDir temp;auto converter=QCoreApplication::applicationDirPath()+"/fake_oda_converter.exe";
        qputenv("CAD_LIBREDWG_READER",(QCoreApplication::applicationDirPath()+"/fake_dwg_reader.exe").toUtf8());
        auto path=temp.filePath("fallback.dwg");QFile file(path);QVERIFY(file.open(QIODevice::WriteOnly));file.write("AC1032\nFAIL_ODA_OK_READER");file.close();
        auto d=io::DwgAdapter::open(path,converter);QCOMPARE(d.entities.size(),1);QVERIFY(d.warnings.first().contains("LibreDWG"));
        bool reported=false;for(const auto& warning:d.warnings)if(warning.contains("ODA")&&warning.contains("失败"))reported=true;QVERIFY(reported);
        QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("AC1032\nFAIL_ODA_OK_READER"));
        file.close();QVERIFY(file.open(QIODevice::WriteOnly));file.write("AC1032\nFAIL");file.close();
        try{io::DwgAdapter::open(path,converter);QFAIL("Both readers must fail explicitly");}catch(const std::exception& e){auto error=QString::fromUtf8(e.what());QVERIFY(error.contains("ODA"));QVERIFY(error.contains("LibreDWG"));}
    }
    void stableAreaEllipseAndProtectedFiles() {
        Entity square;square.kind=Kind::Polyline;square.closed=true;square.points={{1e9,1e9},{1e9+1,1e9},{1e9+1,1e9+1},{1e9,1e9+1}};
        QCOMPARE(square.area(),1.);
        Entity circle;circle.kind=Kind::Circle;circle.points={{0,100}};circle.radius=1;
        Entity ellipse;ellipse.kind=Kind::Ellipse;ellipse.closed=true;ellipse.points={{0,0},{10,0}};ellipse.ratio=0.5;
        auto gap=measure::gap(circle,ellipse);QVERIFY(gap);QVERIFY(std::abs(gap->edgeDistance-94.)<0.02);
        Entity inner;inner.kind=Kind::Circle;inner.points={{0,0}};inner.radius=10;inner.start=123;
        QCOMPARE(inner.outline().first(),QPointF(10,0));
        Entity wide;wide.kind=Kind::Polyline;wide.points={{0,0},{10,0}};wide.constantWidth=5;
        QVERIFY_EXCEPTION_THROWN(edit::explode(wide),std::runtime_error);
        QCOMPARE(Document::mmPerUnit(2),304.8);QVERIFY(!std::isfinite(Document::mmPerUnit(999)));
        QTemporaryDir temp;auto source=temp.filePath("original.dxf");QFile file(source);QVERIFY(file.open(QIODevice::WriteOnly));file.write("original");file.close();
        Document generated;generated.protectedSourcePaths={source};QVERIFY(io::sameFile(source,source));
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(generated,source),std::runtime_error);
        QVERIFY(file.open(QIODevice::ReadOnly));QCOMPARE(file.readAll(),QByteArray("original"));
#ifdef Q_OS_WIN
        auto alias=temp.filePath("alias-hardlink.dxf");QProcess link;link.start("cmd.exe",{"/c","mklink","/H",QDir::toNativeSeparators(alias),QDir::toNativeSeparators(source)});QVERIFY(link.waitForFinished(5000));QCOMPARE(link.exitCode(),0);
#else
        auto alias=temp.filePath("alias.dxf");QVERIFY(QFile::link(source,alias));
#endif
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::write(generated,alias),std::runtime_error);
    }
    void outlinePointBudgetIsCheckedBeforeExpansion() {
        Entity curve;curve.kind=Kind::Polyline;
        for(int i=0;i<60000;++i){curve.points.append({double(i),double(i%2)});curve.bulges.append(1.);}
        geo::TessellationStatus status;auto outline=curve.outline(0.001,&status,20001);QVERIFY(outline.isEmpty());QVERIFY(status.budgetExceeded);
        auto bounds=curve.bounds();QVERIFY(bounds.width()>50000);QVERIFY(bounds.height()>0);
    }
    void legacyMifTextDecodingForSelectionBounds() {
        auto source=QByteArray("0\nSECTION\n2\nENTITIES\n0\nMTEXT\n10\n0\n20\n0\n40\n3\n1\n\\M+19356\\M+192C3\\M+19056\n0\nENDSEC\n0\nEOF\n");
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);auto text=d.entities.begin().value().text;
        QVERIFY2(!text.contains("\\M+"),qPrintable(text));QCOMPARE(text.size(),3);
        QVERIFY(io::DxfAdapter::serialize(d).contains("\\M+19356")); // untouched source remains verbatim
    }
    void dimensionHeightPositionAndMoveRoundTrip() {
        Document d;Entity e;e.kind=Kind::Dimension;e.points={{0,0},{30,0},{15,8}};e.text="<>";d.load(e);auto original=d.entities.begin().value();
        QVERIFY(d.editText(original.id,"<>%%P0.1",1.25,{5,12}));auto changed=d.entities.value(original.id);
        QCOMPARE(changed.height,1.25);QCOMPARE(changed.points[3],QPointF(5,12));
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));auto read=saved.entities.begin().value();QCOMPARE(read.height,1.25);QCOMPARE(read.points,changed.points);
        QVERIFY(d.undo());QCOMPARE(d.entities.value(original.id),original);QVERIFY(d.redo());
        auto external=io::DxfAdapter::parse(editableDimensionFixture());Entity label;
        for(const auto& t:external.entities)if(!t.dimensionTextKey.isEmpty()){label=t;break;}
        QVERIFY(label.id);QVERIFY(external.editText(label.id,"<>%%P0.05",1.5,label.points.first()+QPointF(7,9)));
        auto edited=io::DxfAdapter::parse(io::DxfAdapter::serialize(external));int moved=0,unchanged=0;
        for(const auto& t:edited.entities)if(!t.dimensionTextKey.isEmpty()) {if(t.height==1.5){++moved;QCOMPARE(t.points.first(),label.points.first()+QPointF(7,9));}else{++unchanged;QCOMPARE(t.height,label.height);}}
        QCOMPARE(moved,1);QCOMPARE(unchanged,1);QVERIFY(external.moveEntities({label.id},{3,4}));
        QVERIFY(external.undo());QVERIFY(external.undo());QCOMPARE(external.entities.value(label.id),label);
        // Locked labels must reject both size edits and Move.
        auto layers=external.layers;layers[label.layer].locked=true;external.changeLayers("lock",layers);
        QVERIFY(!external.moveEntities({label.id},{1,0}));QVERIFY(!external.editText(label.id,"<>",2,{0,0}));
    }
    void deleteReadOnlySourceInstancesAndUndo() {
        auto d=io::DxfAdapter::parse(editableDimensionFixture());Entity label;
        for(const auto& e:d.entities)if(!e.dimensionTextKey.isEmpty()){label=e;break;}
        QVERIFY(label.id);auto root=label.sourceKey.section('/',0,0);auto targets=d.deletionTargets({label.id});QVERIFY(targets.size()>=2);
        QVERIFY(d.deleteEntities({label.id}));QVERIFY(d.deletedSources.contains(root));auto saved=io::DxfAdapter::serialize(d);QCOMPARE(saved.count("0\nDIMENSION\n"),1);
        auto opened=io::DxfAdapter::parse(saved);QCOMPARE(opened.entities.size(),d.entities.size());QCOMPARE(saved.count("0\nBLOCK\n"),1);
        QVERIFY(d.undo());QVERIFY(d.deletedSources.isEmpty());QCOMPARE(io::DxfAdapter::serialize(d).count("0\nDIMENSION\n"),2);QVERIFY(!d.modified());
        QVERIFY(d.redo());QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),opened.entities.size());
        auto preview=io::DxfAdapter::parse(textDimensionFixture());QSet<EntityId> ids;for(const auto& e:preview.entities)ids.insert(e.id);
        QVERIFY(preview.deleteEntities(ids));QVERIFY(preview.entities.isEmpty());QVERIFY(io::DxfAdapter::parse(io::DxfAdapter::serialize(preview)).entities.isEmpty());
        QVERIFY(preview.undo());auto layers=preview.layers;for(auto& layer:layers)layer.locked=true;preview.changeLayers("lock",layers);QVERIFY(!preview.deleteEntities(ids));
    }
    void deleteDimensionOwnedAssociationObjects() {
        auto source=editableDimensionFixture();
        source.replace("0\nEOF\n","0\nSECTION\n2\nOBJECTS\n0\nDICTIONARY\n5\n20\n330\n11\n100\nAcDbDictionary\n280\n1\n281\n1\n3\nACAD_DIMASSOC\n360\n21\n0\nDIMASSOC\n5\n21\n330\n20\n100\nAcDbDimAssoc\n330\n11\n0\nENDSEC\n0\nEOF\n");
        auto d=io::DxfAdapter::parse(source);Entity label;
        auto ids=d.entities.keys();std::sort(ids.begin(),ids.end());for(auto id:ids)if(!d.entities[id].dimensionTextKey.isEmpty()){label=d.entities[id];break;}
        QVERIFY(d.deleteEntities({label.id}));auto bytes=io::DxfAdapter::serialize(d);QVERIFY(!bytes.contains("0\nDIMASSOC\n"));QVERIFY(!bytes.contains("5\n20\n"));
        QVERIFY(d.undo());QVERIFY(io::DxfAdapter::serialize(d).contains("0\nDIMASSOC\n"));
    }
    void bulgeMetrics() {
        Entity e;e.kind=Kind::Polyline;e.points={{-5,0},{5,0}};e.closed=true;e.bulges={1,1};
        QVERIFY(std::abs(e.area()-geo::pi*25)<1e-8);QVERIFY(std::abs(e.length()-geo::pi*10)<1e-8);
        e.mirror({0,0},{0,1});QCOMPARE(e.bulges,QVector<double>({-1,-1}));QVERIFY(std::abs(e.area()-geo::pi*25)<1e-8);
        auto pieces=edit::explode(e);QCOMPARE(pieces.size(),2);QCOMPARE(pieces[0].kind,Kind::Arc);
    }
    void history() {
        Document d;Entity e;e.points={{0,0},{10,0}};auto ids=d.commit("画线",{},{e});QCOMPARE(ids.size(),1);QVERIFY(ids.first());QVERIFY(d.entities.contains(ids.first()));QVERIFY(d.modified());QCOMPARE(d.entities.size(),1);
        d.markSaved();auto before=d.entities.values().toVector();auto after=before;after[0].translate({3,4});d.commit("移动",before,after);
        QVERIFY(d.undo());QVERIFY(!d.modified());QVERIFY(d.redo());QVERIFY(d.modified());QCOMPARE(d.entities.begin()->points[0],QPointF(3,4));
        QVERIFY(d.undo());d.commit("删除",before,{});QVERIFY(!d.canRedo());QVERIFY(d.modified());
    }
    void historyTrimKeepsSavedCursorConsistent() {
        Document d;Entity e;e.points={{0,0},{10,0}};
        for(int i=0;i<120;++i){Entity line;line.points={{0,0},{double(i+1),0}};d.commit("draw",{},{line});}
        d.markSaved();QVERIFY(!d.modified());
        QVERIFY(d.undo());QVERIFY(d.modified());QVERIFY(d.redo());QVERIFY(!d.modified());
        // Adding a branch at the saved cursor trims the oldest history entry and
        // must move the saved cursor with it so undo returns to "saved".
        d.commit("branch",{},{e});QVERIFY(d.modified());QVERIFY(d.undo());QVERIFY(!d.modified());
    }
    void dxfTextBackslashRoundTrip() {
        Document d;Entity text;text.kind=Kind::Text;text.points={{0,0}};text.text="literal \\U+0041 and C:\\temp";d.load(text);
        auto loaded=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));
        QCOMPARE(loaded.entities.size(),1);
        QCOMPARE(loaded.entities.begin()->text,text.text);
    }
    void editing() {
        Entity e;e.kind=Kind::Rectangle;e.closed=true;e.points={{0,0},{10,0},{10,6},{0,6}};
        auto outer=edit::offset(e,1);QVERIFY(std::abs(outer.area()-96)<1e-8);QVERIFY_EXCEPTION_THROWN(edit::offset(e,-4),std::runtime_error);
        auto joined=edit::join(edit::explode(e));QVERIFY(joined.closed);QCOMPARE(joined.area(),60.);
        Entity target;target.points={{0,0},{10,0}};Entity boundary;boundary.points={{5,-5},{5,5}};
        QCOMPARE(edit::trimExtend(target,boundary,1,false).points[1],QPointF(5,0));
        e.rotate({0,0},45);QVERIFY(std::abs(e.area()-60)<1e-8);
        Entity arc;arc.kind=Kind::Arc;arc.points={{0,0}};arc.radius=5;arc.start=15;arc.sweep=90;
        arc.rotate({0,0},-7210);QVERIFY(std::abs(arc.start-5)<1e-8);
    }
    void scalingFilletChamferAndConcaveOffset() {
        Entity rectangle;rectangle.kind=Kind::Rectangle;rectangle.closed=true;rectangle.points={{0,0},{10,0},{10,6},{0,6}};
        auto scaled=edit::scale(rectangle,{0,0},2);
        QVERIFY(std::abs(scaled.area()-240.)<1e-9);
        QCOMPARE(scaled.points[2],QPointF(20,12));
        Entity text;text.kind=Kind::Text;text.points={{1,2}};text.text="A";text.height=2.5;
        QCOMPARE(edit::scale(text,{0,0},0.5).height,1.25);
        QVERIFY_EXCEPTION_THROWN(edit::scale(rectangle,{0,0},0),std::runtime_error);

        Entity horizontal;horizontal.points={{0,0},{10,0}};
        Entity vertical;vertical.points={{0,0},{0,10}};
        auto fillet=edit::fillet(horizontal,vertical,2);
        QCOMPARE(fillet.arc.kind,Kind::Arc);
        QVERIFY(std::abs(fillet.arc.radius-2)<1e-9);
        QCOMPARE(fillet.arc.points[0],QPointF(2,2));
        QCOMPARE(fillet.first.points[0],QPointF(2,0));
        QCOMPARE(fillet.first.points[1],QPointF(10,0));
        QCOMPARE(fillet.second.points[0],QPointF(0,2));
        QVERIFY(std::abs(std::abs(fillet.arc.sweep)-90)<1e-9);
        QVERIFY_EXCEPTION_THROWN(edit::fillet(horizontal,vertical,20),std::runtime_error);

        auto chamfer=edit::chamfer(horizontal,vertical,2,2);
        QCOMPARE(chamfer.first.points[0],QPointF(2,0));
        QCOMPARE(chamfer.second.points[0],QPointF(0,2));
        QVERIFY(std::abs(chamfer.connector.length()-std::sqrt(8.))<1e-9);

        Entity concave;concave.kind=Kind::Polyline;concave.closed=true;
        concave.points={{0,0},{10,0},{10,4},{4,4},{4,10},{0,10}};
        auto outward=edit::offset(concave,1);
        QCOMPARE(outward.points.size(),concave.points.size());
        QVERIFY(outward.area()>concave.area());
        auto inward=edit::offset(concave,-1);
        QVERIFY(inward.area()<concave.area()&&inward.area()>0);
    }
    void trimExtendAgainstCircleAndArc() {
        Entity target;target.points={{0,0},{10,0}};
        Entity circle;circle.kind=Kind::Circle;circle.points={{5,0}};circle.radius=2;
        auto trimmed=edit::trimExtend(target,circle,1,false);
        QCOMPARE(trimmed.points[1],QPointF(7,0));
        Entity shortLine;shortLine.points={{0,0},{1,0}};
        auto extended=edit::trimExtend(shortLine,circle,1,true);
        QCOMPARE(extended.points[1],QPointF(3,0));
        Entity arc;arc.kind=Kind::Arc;arc.points={{5,0}};arc.radius=2;arc.start=90;arc.sweep=180;
        auto arcTrim=edit::trimExtend(target,arc,1,false);
        QCOMPARE(arcTrim.points[1],QPointF(3,0)); // (7,0) is outside the upper-left semicircle
        Entity poly;poly.kind=Kind::Polyline;poly.points={{5,-5},{5,5}};
        QCOMPARE(edit::trimExtend(target,poly,1,false).points[1],QPointF(5,0));
        Entity rect;rect.kind=Kind::Rectangle;rect.closed=true;rect.points={{3,-5},{7,-5},{7,5},{3,5}};
        QCOMPARE(edit::trimExtend(target,rect,1,false).points[1],QPointF(7,0));
    }
    void dimensionTypesRenderAndRoundTrip() {
        Document d;d.units=4;
        auto load=[&](int type,QVector<QPointF> points){Entity e;e.kind=Kind::Dimension;e.dimensionType=type;e.points=points;e.text="<>";e.height=2;e.id=d.allocateId();d.load(e);return e.id;};
        auto aligned=load(0,{{0,0},{10,0},{5,4}});
        auto horizontal=load(1,{{0,0},{10,5},{0,8}});
        auto vertical=load(2,{{0,0},{10,5},{12,0}});
        auto radius=load(3,{{0,0},{5,0}});
        auto diameter=load(4,{{0,0},{5,0}});
        auto angular=load(5,{{0,0},{10,0},{0,10}});
        QCOMPARE(dimension::measurement(d.entities.value(aligned)),10.);
        QCOMPARE(dimension::measurement(d.entities.value(horizontal)),10.);
        QCOMPARE(dimension::measurement(d.entities.value(vertical)),5.);
        QCOMPARE(dimension::measurement(d.entities.value(radius)),5.);
        QCOMPARE(dimension::measurement(d.entities.value(diameter)),5.);
        QCOMPARE(dimension::measurement(d.entities.value(angular)),90.);
        QVERIFY(dimension::label(d.entities.value(radius),4).startsWith("R"));
        QVERIFY(dimension::label(d.entities.value(diameter),4).startsWith("Ø"));
        QVERIFY(dimension::label(d.entities.value(angular),4).endsWith("°"));
        for(auto id:{aligned,horizontal,vertical,radius,diameter,angular}) {
            auto parts=dimension::graphics(d.entities.value(id),4);
            QVERIFY(!parts.isEmpty());
            QCOMPARE(parts.last().kind,Kind::Text);
        }
        QVERIFY(d.editText(radius,"R<>",2.5,{8,8}));
        QCOMPARE(d.entities.value(radius).points.value(2),QPointF(8,8));
        QVERIFY(d.editText(angular,"<>°",2.5,{3,3}));
        QCOMPARE(d.entities.value(angular).points.value(4),QPointF(3,3));
        auto bytes=io::DxfAdapter::serialize(d);
        for(const auto& subtype:{"horizontal","vertical","radius","diameter","angular"})QVERIFY2(bytes.contains(QByteArray("1000\n")+subtype),subtype);
        auto loaded=io::DxfAdapter::parse(bytes);
        QCOMPARE(loaded.entities.size(),d.entities.size());
        QSet<int> types;for(const auto& e:loaded.entities)if(e.kind==Kind::Dimension)types.insert(e.dimensionType);
        QCOMPARE(types,QSet<int>({0,1,2,3,4,5}));
        bool radiusFound=false,angularFound=false;
        for(const auto& e:loaded.entities)if(e.kind==Kind::Dimension) {
            if(e.dimensionType==3){radiusFound=true;QCOMPARE(e.points.value(0),QPointF(0,0));QCOMPARE(e.points.value(1),QPointF(5,0));QCOMPARE(e.points.value(2),QPointF(8,8));}
            if(e.dimensionType==5){angularFound=true;QCOMPARE(e.points.value(0),QPointF(0,0));QCOMPARE(e.points.value(4),QPointF(3,3));}
        }
        QVERIFY(radiusFound&&angularFound);
        auto output=qEnvironmentVariable("CAD_TEST_DIMENSION_TYPES_OUTPUT");
        if(!output.isEmpty())io::DxfAdapter::write(d,output);
    }
    void linetypeAndLineweightRoundTrip() {
        QByteArray source="0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1024\n0\nENDSEC\n0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n1\n0\nLAYER\n2\nA\n70\n0\n62\n7\n6\nCENTER\n370\n30\n0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nLINE\n5\nAB\n8\nA\n6\nDASHED\n48\n2\n370\n50\n10\n0\n20\n0\n11\n10\n21\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);
        QCOMPARE(d.entities.size(),1);
        auto entity=d.entities.begin().value();
        QCOMPARE(entity.lineType,QString("DASHED"));
        QCOMPARE(entity.lineTypeScale,2.);
        QCOMPARE(entity.lineWeight,0.5);
        QCOMPARE(d.layers.value("A").lineType,QString("CENTER"));
        QCOMPARE(d.layers.value("A").lineweight,0.3);
        auto saved=io::DxfAdapter::serialize(d);
        QVERIFY(saved.contains("6\nDASHED"));QVERIFY(saved.contains("48\n2"));QVERIFY(saved.contains("370\n50"));
        auto changed=entity;changed.lineType="DOT";changed.lineTypeScale=1.5;changed.lineWeight=0.25;
        d.commit("style",{entity},{changed});
        saved=io::DxfAdapter::serialize(d);
        QVERIFY(saved.contains("6\nDOT"));QVERIFY(saved.contains("48\n1.5"));QVERIFY(saved.contains("370\n25"));
        Entity added;added.points={{0,0},{1,1}};added.lineType="CENTER";added.lineWeight=0.3;
        d.commit("add",{}, {added});
        saved=io::DxfAdapter::serialize(d);
        QVERIFY(saved.contains("6\nCENTER"));QVERIFY(saved.contains("370\n30"));
        auto reopened=io::DxfAdapter::parse(saved);
        int styled=0;for(const auto& e:reopened.entities)if(e.lineType=="CENTER"&&std::abs(e.lineWeight-0.3)<1e-9)++styled;
        QCOMPARE(styled,1);
        QCOMPARE(style::penStyle("DASHED"),Qt::DashLine);
        QCOMPARE(style::penStyle("ACAD_ISO02W100"),Qt::DashLine);
        QCOMPARE(style::penStyle("BYLAYER"),Qt::SolidLine);
    }
    void dimensionLabelMoveKeepsVisualDelta() {
        Document d;d.units=4;
        Entity aligned;aligned.kind=Kind::Dimension;aligned.points={{0,0},{30,0},{15,8},{20,20}};aligned.text="<>";aligned.height=2;
        aligned.id=d.allocateId();d.load(aligned);
        auto before=dimension::graphics(d.entities.value(aligned.id),4).last();
        QCOMPARE(before.points.value(0),QPointF(20,20));
        QPointF delta{5,-3};
        QVERIFY(d.editText(aligned.id,"<>",2,before.points.value(0)+delta));
        auto after=dimension::graphics(d.entities.value(aligned.id),4).last();
        QCOMPARE(after.points.value(0),QPointF(25,17));
        QVERIFY(geo::length({},after.bounds().center()-before.bounds().center()-delta)<1e-9);
        QVERIFY(d.moveEntities({aligned.id},{2,3}));
        auto moved=dimension::graphics(d.entities.value(aligned.id),4).last();
        QVERIFY(geo::length({},moved.bounds().center()-(after.bounds().center()+QPointF(2,3)))<1e-9);

        Entity radius;radius.kind=Kind::Dimension;radius.dimensionType=3;radius.points={{0,0},{10,0},{5,5}};radius.text="<>";radius.height=2;
        radius.id=d.allocateId();d.load(radius);
        QCOMPARE(dimension::graphics(d.entities.value(radius.id),4).last().points.value(0),QPointF(5,5));
        Entity angular;angular.kind=Kind::Dimension;angular.dimensionType=5;angular.points={{0,0},{10,0},{0,10},{0,7},{5,8}};angular.text="<>";angular.height=2;
        angular.id=d.allocateId();d.load(angular);
        QCOMPARE(dimension::graphics(d.entities.value(angular.id),4).last().points.value(0),QPointF(5,8));
        // Automatic label placement must move by the same visual delta when the
        // user drags it; this is the case that previously jumped by half a glyph.
        Entity automatic;automatic.kind=Kind::Dimension;automatic.points={{0,0},{10,0},{5,4}};automatic.text="<>";automatic.height=2;
        automatic.id=d.allocateId();d.load(automatic);
        auto automaticBefore=dimension::graphics(d.entities.value(automatic.id),4).last();
        QVERIFY(d.editText(automatic.id,"<>",2,automaticBefore.points.value(0)+delta));
        auto automaticAfter=dimension::graphics(d.entities.value(automatic.id),4).last();
        QVERIFY(geo::length({},automaticAfter.bounds().center()-automaticBefore.bounds().center()-delta)<1e-9);
    }
    void indexAndAnalysis() {
        auto d=Document::demo();SpatialIndex index;index.rebuild(d);QVERIFY(!index.query(QRectF(4,4,2,2)).isEmpty());
        QVector<Entity> drill,pads;for(const auto& e:d.entities){if(e.layer=="DRILL")drill.append(e);if(e.layer=="PAD")pads.append(e);}
        auto stats=engineering::holes(drill);QCOMPARE(stats.size(),1);QCOMPARE(stats[0].ids.size(),4);QCOMPARE(stats[0].value,3.2);
        QVERIFY(engineering::clearances(pads,1).isEmpty());QVERIFY(!engineering::pads(pads,2.1,3).isEmpty());
        Entity a;a.kind=Kind::Circle;a.points={{0,0}};a.radius=1;auto b=a;b.points={{3,0}};QCOMPARE(engineering::clearance(a,b),1.);
        b.radius=4;b.points={{0,0}};QCOMPARE(engineering::clearance(a,b),0.);QCOMPARE(engineering::boundaryGap(a,b),3.);
    }
    void dualUnitsAndClosestGeometry() {
        Document d;d.units=4;QCOMPARE(d.dualLength(1.),QString("1.000 mm / 39.4 mil"));
        d.units=9;QCOMPARE(d.dualLength(100.),QString("2.540 mm / 100.0 mil"));
        d.units=1;QCOMPARE(d.dualLength(1.),QString("25.400 mm / 1000.0 mil"));
        QCOMPARE(Document::dualLengthInUnits(0.0254,4),QString("0.025 mm / 1.0 mil"));
        QVERIFY(std::abs(Document::mmPerUnit(6)-1000.)<1e-9);
        auto seg=geo::closestSegments({0,0},{10,0},{0,10},{10,10});
        QVERIFY(seg);QVERIFY(std::abs(seg->distance-10.)<1e-9);
        auto cross=geo::closestSegments({0,0},{10,10},{0,10},{10,0});
        QVERIFY(cross);QVERIFY(cross->distance<geo::epsilon);
        QVERIFY(geo::angleOnArc(45,0,90));QVERIFY(!geo::angleOnArc(135,0,90));QVERIFY(geo::angleOnArc(350,270,180));
        auto arcs=geo::closestArcs({{0,0},5,0,360},{{20,0},5,180,90});
        QVERIFY(arcs);QVERIFY(std::abs(arcs->distance-10.)<1e-9);QCOMPARE(arcs->a,QPointF(5,0));QCOMPARE(arcs->b,QPointF(15,0));
        arcs=geo::closestArcs({{0,0},10,0,360},{{0,0},3,0,360});
        QVERIFY(arcs);QVERIFY(std::abs(arcs->distance-7.)<1e-9);
        arcs=geo::closestArcs({{0,0},5,90,90},{{20,0},5,180,90});
        QVERIFY(arcs);QVERIFY(std::abs(arcs->distance-std::sqrt(250.))<1e-9);
        auto arcSeg=geo::closestArcSegment({{0,0},5,0,360},{3,2},{6,2});
        QVERIFY(arcSeg);QVERIFY(arcSeg->distance<geo::epsilon);
        arcSeg=geo::closestArcSegment({{0,0},5,0,360},{30,2},{34,2});
        QVERIFY(arcSeg);QVERIFY(std::abs(arcSeg->distance-(std::hypot(30.,2.)-5))<1e-9);
    }
    void measureEntityGaps() {
        Entity a,b;a.points={{0,0},{10,0}};b.points={{0,10},{10,10}};
        auto g=measure::gap(a,b);
        QVERIFY(g);QVERIFY(std::abs(g->centerDistance-10.)<1e-9);QVERIFY(std::abs(g->edgeDistance-10.)<1e-9);
        b.points={{2,0},{8,0}};g=measure::gap(a,b);QVERIFY(g);QVERIFY(g->edgeDistance<geo::epsilon);
        Entity t1,t2;t1.kind=Kind::Polyline;t1.points={{0,0},{10,0}};t1.constantWidth=2;
        t2=t1;t2.points={{0,10},{10,10}};
        g=measure::gap(t1,t2);
        QVERIFY(g);QVERIFY(std::abs(g->centerDistance-10.)<1e-9);QVERIFY(std::abs(g->edgeDistance-8.)<1e-9);
        Entity c1,c2;c1.kind=Kind::Circle;c1.points={{0,0}};c1.radius=5;
        c2.kind=Kind::Circle;c2.points={{20,0}};c2.radius=5;
        g=measure::gap(c1,c2);
        QVERIFY(g);QVERIFY(std::abs(g->edgeDistance-10.)<1e-9);QVERIFY(std::abs(g->centerDistance-20.)<1e-9);QCOMPARE(g->a,QPointF(5,0));QCOMPARE(g->b,QPointF(15,0));
        Entity trace;trace.kind=Kind::Polyline;trace.points={{0,15},{30,15}};trace.constantWidth=2;
        g=measure::gap(c1,trace);
        QVERIFY(g);QVERIFY(std::abs(g->edgeDistance-9.)<1e-9);QCOMPARE(g->a,QPointF(0,5));QCOMPARE(g->b,QPointF(0,14));
        Entity text;text.kind=Kind::Text;text.points={{0,0}};text.text="x";
        QVERIFY(!measure::gap(text,a));
    }
    void pointToObjectDistance() {
        Entity line;line.kind=Kind::Line;line.points={{0,0},{10,0}};
        auto g=measure::pointGap({3,4},line);QVERIFY(g);
        QVERIFY(std::abs(g->edgeDistance-4.)<1e-9);QCOMPARE(g->b,QPointF(3,0));
        Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=1;
        g=measure::pointGap({3,4},circle);QVERIFY(g);
        QVERIFY(std::abs(g->edgeDistance-4.)<1e-9);
        QVERIFY(geo::length(g->b,QPointF(0.6,0.8))<1e-9);
        Entity wide;wide.kind=Kind::Polyline;wide.points={{0,0},{10,0}};wide.constantWidth=2;
        g=measure::pointGap({3,4},wide);QVERIFY(g);
        QVERIFY(std::abs(g->edgeDistance-3.)<1e-9);QVERIFY(g->edgeFromCenter);
        Entity arc;arc.kind=Kind::Arc;arc.points={{0,0}};arc.radius=5;arc.start=0;arc.sweep=90;
        g=measure::pointGap({10,0},arc);QVERIFY(g);
        QVERIFY(std::abs(g->edgeDistance-5.)<1e-9);QCOMPARE(g->b,QPointF(5,0));
        QVERIFY(!measure::pointGap({0,0},Entity{}));
    }
    void tinyBulgeAreaKeepsSegmentContribution() {
        // t-sin(t) used to cancel to ~0 for tiny bulges, losing the whole circular bow.
        Entity e;e.kind=Kind::Polyline;e.closed=true;e.points={{0,0},{1e9,0}};e.bulges={1e-9,0};
        QVERIFY(std::abs(e.area()-3.333333e8)<1e5); // r^2*t^3/12 with r=2.5e17, t=4e-9
        Entity moderate;moderate.kind=Kind::Polyline;moderate.closed=true;
        moderate.points={{0,0},{10,0},{10,10},{0,10}};moderate.bulges={0.5,0,0,0};
        QVERIFY(moderate.area()>100);
    }
    void flatEllipseTessellationHonorsErrorBound() {
        // The chord step must be sized by max curvature radius a^2/b, not a.
        Entity e;e.kind=Kind::Ellipse;e.closed=true;e.points={{0,0},{10,0}};e.ratio=0.1;
        geo::TessellationStatus status;auto pts=e.outline(0.005,&status);
        QVERIFY(!status.budgetExceeded);QVERIFY(pts.size()>100);
        double maxDev=0;
        for(qsizetype i=1;i<pts.size();++i) {
            double t0=2*geo::pi*(i-1)/(pts.size()-1),t1=2*geo::pi*i/(pts.size()-1),tm=(t0+t1)/2;
            QPointF truePoint(10*std::cos(tm),std::sin(tm));
            maxDev=std::max(maxDev,geo::length(truePoint,geo::project(truePoint,pts[i-1],pts[i],false)));
        }
        QVERIFY(maxDev<=0.005*(1+1e-9));
        QVERIFY(maxDev<=status.maxError*(1+1e-9));
    }
    void obliqueTraceWidthIsConservative() {
        Entity t1,t2;t1.kind=Kind::Polyline;t1.points={{0,0},{10,0}};t1.constantWidth=2;
        t2.kind=Kind::Polyline;t2.points={{12,2},{20,10}};t2.constantWidth=2;
        auto g=measure::gap(t1,t2);QVERIFY(g);
        double center=std::sqrt(8.);
        QVERIFY(std::abs(g->centerDistance-center)<1e-9);
        QVERIFY(std::abs(g->edgeDistance-(center-2))<1e-9); // lower bound, never bare centerline
        // DFM: parallel wide traces whose centerlines pass but copper edges are closer.
        Entity w1,w2;w1.kind=Kind::Polyline;w1.points={{0,0},{10,0}};w1.constantWidth=2;
        w2=w1;w2.points={{0,2.5},{10,2.5}};
        QCOMPARE(engineering::clearance(w1,w2),0.5);
        QVERIFY(!engineering::clearances({w1,w2},1.0).isEmpty());
    }
    void mirroredExtrusionArcAndCircleImport() {
        // PCB CAD often writes bottom-side outlines with extrusion (0,0,-1).
        // These must import as usable 2D geometry, not be silently dropped.
        const QByteArray source="0\nSECTION\n2\nENTITIES\n0\nARC\n8\n0\n10\n5\n20\n0\n40\n2\n50\n0\n51\n90\n210\n0\n220\n0\n230\n-1\n0\nCIRCLE\n8\n0\n10\n3\n20\n4\n40\n1\n230\n-1\n0\nLINE\n8\n0\n10\n0\n20\n0\n11\n10\n21\n0\n230\n-1\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);
        int arcs=0,circles=0,lines=0;
        for(const auto& e:d.entities){
            QVERIFY(!e.readOnly);
            if(e.kind==Kind::Arc){++arcs;QCOMPARE(e.points[0],QPointF(-5,0));QCOMPARE(e.radius,2.);QCOMPARE(e.start,180.);QCOMPARE(e.sweep,-90.);QVERIFY(measure::measurable(e));}
            if(e.kind==Kind::Circle){++circles;QCOMPARE(e.points[0],QPointF(-3,4));}
            if(e.kind==Kind::Line){++lines;QCOMPARE(e.points[1],QPointF(-10,0));}
        }
        QCOMPARE(arcs,1);QCOMPARE(circles,1);QCOMPARE(lines,1);
    }
    void blockPreviewTextEditPersistsInBlockRecord() {
        // A partially-expanded INSERT makes its children read-only previews. Editing
        // a preview text must rewrite the owning block's TEXT record on save.
        const QByteArray source="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n8\n0\n2\nBLK\n70\n0\n10\n0\n20\n0\n30\n0\n0\nTEXT\n8\n0\n10\n0\n20\n0\n40\n2.5\n1\n13.5\n0\n3DFACE\n8\n0\n10\n0\n20\n0\n11\n1\n21\n0\n12\n1\n22\n1\n13\n0\n23\n1\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n8\n0\n2\nBLK\n10\n0\n20\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);
        Entity label;for(const auto& e:d.entities)if(e.kind==Kind::Text){label=e;break;}
        QVERIFY(label.id);QVERIFY(label.readOnly);QVERIFY(label.sourceKey.contains('/'));
        QVERIFY(d.textEditable(label.id));
        QVERIFY(d.editText(label.id,"14.1"));
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));
        bool found=false;for(const auto& e:saved.entities)if(e.kind==Kind::Text&&e.text=="14.1")found=true;
        QVERIFY(found);
    }
    void readOnlyPreviewGeometryTransformsAndSaves() {
        // A SOLID moves and rotates in place, retaining its source identity.
        const QByteArray source="0\nSECTION\n2\nENTITIES\n0\nSOLID\n8\n0\n10\n0\n20\n0\n11\n10\n21\n0\n12\n10\n22\n5\n13\n0\n23\n5\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);
        Entity h;for(const auto& e:d.entities)if(e.kind==Kind::Hatch)h=e;
        QVERIFY(h.id);QVERIFY(h.readOnly);QVERIFY(h.sourceKey.endsWith("/preview"));
        QVERIFY(d.transformable(h.id));QVERIFY(d.editable(h.id));
        QVERIFY(d.moveEntities({h.id},{5,7}));
        auto moved=d.entities.value(h.id),rotated=moved;
        rotated.rotate({5,7},90);d.commit("rotate",{moved},{rotated});
        QCOMPARE(d.entities.value(h.id).sourceKey,h.sourceKey);
        QVERIFY(d.deletedSources.isEmpty());
        auto saved=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));
        int solids=0;for(const auto& e:saved.entities)if(e.kind==Kind::Hatch){++solids;QVERIFY(e.points.contains(QPointF(5,7)));QVERIFY(geo::length(e.points[1],{5,17})<1e-9);}
        QCOMPARE(solids,1);
        QCOMPARE(d.copyEntities({h.id},{30,0}).size(),1);
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),2);
    }
    void editedPreviewTextDeletionAndSaveRoundtrip() {
        // Regression: editing a preview clears readOnly; deleting it must still
        // remove the top-level source record instead of failing on save.
        QByteArray source="0\nSECTION\n2\nENTITIES\n0\nMTEXT\n8\n0\n10\n0\n20\n0\n40\n2.5\n1\nOLD\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);
        auto e=d.entities.begin().value();QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));
        QVERIFY(d.editText(e.id,"NEW"));QVERIFY(!d.entities.value(e.id).readOnly);
        QVERIFY(d.deleteEntities({e.id}));QVERIFY(d.entities.isEmpty());
        auto saved=io::DxfAdapter::serialize(d);
        QVERIFY(!saved.contains("OLD"));QVERIFY(io::DxfAdapter::parse(saved).entities.isEmpty());
        QVERIFY(d.undo());QVERIFY(d.undo());
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),1);
    }
    void previewGeometryEditsMaterializeAndSave() {
        QByteArray hatch="0\nSECTION\n2\nENTITIES\n0\nHATCH\n8\n0\n70\n0\n75\n1\n91\n1\n92\n7\n72\n0\n73\n1\n93\n4\n10\n0\n20\n0\n10\n10\n20\n0\n10\n10\n20\n10\n10\n0\n20\n10\n97\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(hatch);QCOMPARE(d.entities.size(),1);
        auto e=d.entities.begin().value();QVERIFY(e.readOnly);
        QVERIFY(d.moveEntities({e.id},{5,0}));
        auto moved=d.entities.value(e.id);QVERIFY(!moved.readOnly);QVERIFY(moved.sourceKey.isEmpty());
        auto saved=io::DxfAdapter::serialize(d);QVERIFY(!saved.contains("0\nHATCH\n"));
        auto reread=io::DxfAdapter::parse(saved);QCOMPARE(reread.entities.size(),1);
        QVERIFY(reread.entities.begin()->points.contains(QPointF(5,0)));
        QByteArray spline="0\nSECTION\n2\nENTITIES\n0\nSPLINE\n70\n8\n71\n2\n72\n6\n73\n3\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n41\n1\n41\n0.5\n41\n1\n10\n0\n20\n0\n30\n0\n10\n1\n20\n2\n30\n0\n10\n2\n20\n0\n30\n0\n0\nENDSEC\n0\nEOF\n";
        auto s=io::DxfAdapter::parse(spline);auto se=s.entities.begin().value();QVERIFY(se.readOnly);
        auto before=se,after=se;after.rotate({0,0},90);s.commit("rotate spline",{before},{after});
        auto ssaved=io::DxfAdapter::serialize(s);QVERIFY(!ssaved.contains("0\nSPLINE\n"));
        auto sreread=io::DxfAdapter::parse(ssaved);QCOMPARE(sreread.entities.size(),1);
        auto se2=sreread.entities.begin().value();QCOMPARE(se2.kind,Kind::Polyline);QVERIFY(!se2.readOnly);
        auto h=io::DxfAdapter::parse(hatch);auto he=h.entities.begin().value();
        auto copies=h.copyEntities({he.id},{20,0});QCOMPARE(copies.size(),1);
        auto hh=io::DxfAdapter::parse(io::DxfAdapter::serialize(h));QCOMPARE(hh.entities.size(),2);
        QByteArray mtext="0\nSECTION\n2\nENTITIES\n0\nMTEXT\n8\n0\n10\n0\n20\n0\n40\n2.5\n1\nFirst\\PSecond\n0\nENDSEC\n0\nEOF\n";
        auto m=io::DxfAdapter::parse(mtext);auto me=m.entities.begin().value();QVERIFY(me.readOnly);
        auto mb=me,ma=me;ma.rotate({0,0},10);m.commit("rotate mtext",{mb},{ma});
        auto msaved=io::DxfAdapter::serialize(m);QVERIFY(!msaved.contains("0\nMTEXT\n"));
        QCOMPARE(io::DxfAdapter::parse(msaved).entities.size(),2);
    }
    void partialBlockGeometryEditMaterializesInstance() {
        QByteArray source="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n"
            "0\nLINE\n8\n0\n10\n0\n20\n0\n11\n10\n21\n0\n"
            "0\nLINE\n8\n0\n10\n0\n20\n5\n11\n10\n21\n5\n"
            "0\n3DFACE\n8\n0\n10\n0\n20\n0\n11\n1\n21\n0\n12\n1\n22\n1\n13\n0\n23\n1\n"
            "0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n8\n0\n2\nB\n10\n20\n20\n30\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),2);
        for(const auto& e:d.entities){QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));}
        QVector<Entity> before=d.entities.values().toVector(),after=before;
        for(auto& e:after)e.translate({3,4});
        d.commit("move partial block",before,after);
        for(const auto& e:d.entities){QVERIFY(!e.readOnly);QVERIFY(e.sourceKey.isEmpty());}
        auto saved=io::DxfAdapter::serialize(d);QVERIFY(!saved.contains("0\nINSERT\n"));
        auto reread=io::DxfAdapter::parse(saved);QCOMPARE(reread.entities.size(),2);
        for(const auto& e:reread.entities)QVERIFY(!e.readOnly);
        QVERIFY(d.undo());QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),2);
    }
    void malformedGeometryFailsExplicitly() {
        Entity arc;arc.kind=Kind::Arc;arc.radius=5;arc.start=0;arc.sweep=90; // no center point
        QVERIFY_EXCEPTION_THROWN(contour::assemble({arc},0.001),std::runtime_error);
        Entity line;line.kind=Kind::Line;line.points={{0,0}};
        QVERIFY_EXCEPTION_THROWN(edit::offset(line,1),std::runtime_error);
        Entity good;good.kind=Kind::Line;good.points={{0,0},{1,0}};
        QVERIFY_EXCEPTION_THROWN(edit::join({good,line},0.001),std::runtime_error);
        int count=0;
        auto status=geo::tessellationStatus(std::numeric_limits<double>::quiet_NaN(),1,0.005,2,8192,count);
        QVERIFY(status.budgetExceeded);
    }
    void detectRecordsRejectedCandidates() {
        Entity square;square.kind=Kind::Polyline;square.closed=true;square.points={{0,0},{10,0},{10,10},{0,10}};
        Entity bowtie;bowtie.kind=Kind::Polyline;bowtie.closed=true;bowtie.points={{20,0},{30,10},{20,10},{30,0}};
        contour::Repair repair;
        auto found=contour::detect({square,bowtie},0.001,0,&repair);
        QVERIFY(!found.isEmpty());
        QVERIFY(repair.rejected>=1);
        QVERIFY(!repair.rejectionReasons.isEmpty());
    }
    void dxfRoundtrip() {
        auto d=Document::demo();auto bytes=io::DxfAdapter::serialize(d);auto loaded=io::DxfAdapter::parse(bytes);
        QCOMPARE(loaded.entities.size(),d.entities.size());QCOMPARE(loaded.units,4);QCOMPARE(engineering::holes(loaded.entities.values().toVector())[0].ids.size(),4);
        auto second=io::DxfAdapter::parse(io::DxfAdapter::serialize(loaded));QCOMPARE(second.entities.size(),loaded.entities.size());
        QTemporaryDir temp;io::DxfAdapter::write(d,temp.filePath("demo.dxf"));QCOMPARE(io::DxfAdapter::read(temp.filePath("demo.dxf")).entities.size(),26);
    }
    void markHatchNestedMirroredAndSafe() {
        auto source=markFixture();auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),4);
        int hatches=0,circles=0;
        for(const auto& e:d.entities) {
            QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));
            if(e.kind==Kind::Hatch){++hatches;QCOMPARE(e.hatchLoops.size(),4);QCOMPARE(e.points.size(),12);QVERIFY(std::abs(e.bulges[2]+0.4142135623730951)<1e-12);}
            if(e.kind==Kind::Circle){++circles;QVERIFY(geo::length(e.points[0],{18,33})<1e-9||geo::length(e.points[0],{18,26})<1e-9);}
        }
        QCOMPARE(hatches,2);QCOMPARE(circles,2);QVERIFY(d.warnings.join(' ').contains("可编辑"));
        auto saved=io::DxfAdapter::serialize(d);QCOMPARE(io::DxfAdapter::parse(saved).entities.size(),4);
        QCOMPARE(saved.count("0\nINSERT\n"),source.count("0\nINSERT\n"));QCOMPARE(saved.count("0\nHATCH\n"),1);
        const auto id=d.entities.cbegin().key();
        const auto group=d.expandInsertSelection({id});QCOMPARE(group.size(),4);
        const auto before=d.entities;
        QVERIFY(d.moveEntities({id},{1,2}));
        for(const auto& e:d.entities)QCOMPARE(e.points.first(),before.value(e.id).points.first()+QPointF(1,2));
        const auto copies=d.copyEntities({id},{10,0});QCOMPARE(copies.size(),4);
        auto bytes=io::DxfAdapter::serialize(d);
        QCOMPARE(bytes.count("0\nINSERT\n"),saved.count("0\nINSERT\n")+1);
        QCOMPARE(bytes.count("0\nHATCH\n"),1);
        QCOMPARE(io::DxfAdapter::parse(bytes).entities.size(),8);
        QVERIFY(d.deleteEntities({copies.first()}));
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),4);
        QVERIFY(d.undo());QVERIFY(d.undo());QVERIFY(d.undo());QCOMPARE(d.entities,before);
        QVERIFY(d.redo());QVERIFY(d.redo());QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),8);
        auto limited=io::DxfReadOptions{};limited.maxVerticesPerEntity=3;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,limited),std::runtime_error);
    }
    void incompleteBlockPreview() {
        QByteArray source="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n0\nLINE\n10\n0\n20\n0\n11\n1\n21\n0\n0\nSPLINE\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n2\nB\n10\n2\n20\n3\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);auto e=d.entities.begin().value();
        QCOMPARE(e.points[0],QPointF(2,3));QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));
        auto saved=io::DxfAdapter::serialize(d);QVERIFY(saved.contains("0\nSPLINE\n"));QVERIFY(saved.contains("0\nINSERT\n"));
        d.commit("delete",{e},{});QVERIFY(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.isEmpty());
    }
    void solidAndSplinePreviews() {
        QByteArray source="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n"
            "0\nSOLID\n10\n0\n20\n0\n11\n2\n21\n0\n12\n0\n22\n1\n13\n2\n23\n1\n"
            "0\nSPLINE\n70\n8\n71\n2\n72\n6\n73\n3\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n"
            "41\n1\n41\n0.5\n41\n1\n10\n0\n20\n0\n30\n0\n10\n1\n20\n2\n30\n0\n10\n2\n20\n0\n30\n0\n"
            "0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n2\nB\n10\n10\n20\n20\n41\n-1\n42\n1\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),2);
        for(const auto& e:d.entities){QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));
            if(e.kind==Kind::Hatch){QCOMPARE(e.points,QVector<QPointF>({{10,20},{8,20},{8,21},{10,21}}));}
            else {QCOMPARE(e.kind,Kind::SplinePreview);QCOMPARE(e.points.size(),13);QVERIFY(geo::length(e.points[6],{9,20+2./3})<1e-9);QCOMPARE(e.length(),0.);QVERIFY(e.snapPoints().isEmpty());}}
        auto saved=io::DxfAdapter::serialize(d);QVERIFY(saved.contains("0\nSPLINE\n"));QVERIFY(saved.contains("0\nSOLID\n"));QCOMPARE(io::DxfAdapter::parse(saved).entities.size(),2);
        auto incomplete=source;incomplete.replace("73\n3\n40\n0", "73\n4\n40\n0");auto partial=io::DxfAdapter::parse(incomplete);QCOMPARE(partial.entities.size(),1);
        auto periodic=source;periodic.replace("70\n8\n71\n2", "70\n10\n71\n2");QCOMPARE(io::DxfAdapter::parse(periodic).entities.size(),1);
        auto options=io::DxfReadOptions{};options.maxVerticesPerEntity=4;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,options),std::runtime_error);
    }
    void localProductionMarkDrawing() {
        auto path=qEnvironmentVariable("CAD_TEST_MARK_DXF");if(path.isEmpty())QSKIP("Set CAD_TEST_MARK_DXF to check the production mark drawing.");
        auto d=io::DxfAdapter::read(path);int hatchCount=0,matchCount=0;
        for(const auto& e:d.entities) {
            if(e.kind==Kind::Hatch)++hatchCount;
            if(e.kind==Kind::Circle&&std::abs(e.radius-0.5)<1e-8)
                for(auto expected:{QPointF(20598.43415426411,1860.133153980833),QPointF(20797.52668689134,1860.133153980833)})
                    if(geo::length(e.points[0],expected)<1e-6)++matchCount;
        }
        QVERIFY(hatchCount>=30);QCOMPARE(matchCount,2);
        auto saved=io::DxfAdapter::serialize(d);auto reread=io::DxfAdapter::parse(saved);
        QCOMPARE(reread.entities.size(),d.entities.size());
        qInfo()<<"Production mark drawing:"<<d.entities.size()<<"entities,"<<hatchCount<<"solid hatches";
        for(const auto& warning:d.warnings)qInfo().noquote()<<warning;
    }
    void gapBoundsPruningMatchesExhaustiveArcs() {
        // Compare the acceleration against the same exact arc/segment routines
        // without pruning, including negative bulges and curved extrema.
        quint32 seed=1234567;auto random=[&](){seed=1664525u*seed+1013904223u;return double(seed%20001)/1000.-10.;};
        for(int iteration=0;iteration<100;++iteration){
            Entity a,b;a.kind=b.kind=Kind::Polyline;a.closed=b.closed=true;
            for(int i=0;i<8;++i){a.points.append({random(),random()});b.points.append({random()+15,random()+5});a.bulges.append(i%3==0?random()/10:0);b.bulges.append(i%2==0?random()/10:0);}
            double exhaustive=std::numeric_limits<double>::infinity();
            for(int i=0;i<8;++i)for(int j=0;j<8;++j){auto a0=a.points[i],a1=a.points[(i+1)%8],b0=b.points[j],b1=b.points[(j+1)%8];
                auto aa=geo::bulgeArc(a0,a1,a.bulges[i]),bb=geo::bulgeArc(b0,b1,b.bulges[j]);std::optional<geo::Closest> c;
                if(aa&&bb)c=geo::closestArcs(*aa,*bb);else if(aa)c=geo::closestArcSegment(*aa,b0,b1);else if(bb)c=geo::closestArcSegment(*bb,a0,a1);else c=geo::closestSegments(a0,a1,b0,b1);
                if(c)exhaustive=std::min(exhaustive,c->distance);
            }
            auto actual=measure::gap(a,b);QVERIFY(actual);QVERIFY(std::abs(actual->edgeDistance-exhaustive)<1e-8);
        }
    }
    void boundedSplinePanelApproximationIsExplicit() {
        QByteArray source="0\nSECTION\n2\nENTITIES\n0\nSPLINE\n70\n8\n71\n2\n72\n6\n73\n3\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n"
            "41\n1\n41\n0.5\n41\n1\n10\n0\n20\n0\n30\n0\n10\n1\n20\n2\n30\n0\n10\n2\n20\n0\n30\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);auto preview=d.entities.values();QCOMPARE(preview.size(),1);QVERIFY(preview.first().readOnly);
        auto edges=io::DxfAdapter::panelSplineEdges(d,preview,0.0005);QCOMPARE(edges.size(),1);QCOMPARE(edges.first().kind,Kind::Polyline);QVERIFY(!edges.first().readOnly);QVERIFY(!edges.first().closed);
        QCOMPARE(edges.first().points.first(),QPointF(0,0));QCOMPARE(edges.first().points.last(),QPointF(2,0));
        for(int i=0;i<=1000;++i){double t=i/1000.,a=(1-t)*(1-t),b=t*(1-t),c=t*t,w=a+b+c;QPointF p((b+2*c)/w,2*b/w);double best=1e9;
            for(int j=1;j<edges.first().points.size();++j)best=std::min(best,geo::length(p,geo::project(p,edges.first().points[j-1],edges.first().points[j])));
            QVERIFY(best<=0.000501);}
        QCOMPARE(d.entities.values(),preview);QVERIFY(io::DxfAdapter::serialize(d).contains("0\nSPLINE\n"));
        auto changed=preview;changed.first().points[0]+=QPointF(1,0);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::panelSplineEdges(d,changed,0.0005),std::runtime_error);
        auto nested=preview;nested.first().sourceKey="12/0";QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::panelSplineEdges(d,nested,0.0005),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::panelSplineEdges(d,preview,0),std::runtime_error);
        auto closed=source;closed.replace("70\n8\n71\n2","70\n9\n71\n2");auto closedDoc=io::DxfAdapter::parse(closed);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::panelSplineEdges(closedDoc,closedDoc.entities.values(),0.0005),std::runtime_error);
    }
    void importedTextAndDimensionPreviews() {
        auto source=textDimensionFixture();auto d=io::DxfAdapter::parse(source);
        QCOMPARE(d.entities.size(),4);int texts=0,lines=0;
        for(const auto& e:d.entities) {
            QVERIFY(e.readOnly);QVERIFY(d.editable(e.id));
            if(e.kind==Kind::Text){++texts;
                if(e.points[0]==QPointF(50,60)){QCOMPARE(e.text,QString::fromUtf8("First\nSecond 1/2 中"));QCOMPARE(e.textVertical,3);}
                if(e.points[0]==QPointF(40,50)){QCOMPARE(e.textHorizontal,2);QCOMPARE(e.textVertical,3);QCOMPARE(e.textWidthFactor,0.8);}
            } else {++lines;QCOMPARE(e.points,QVector<QPointF>({{10,20},{30,20}}));QCOMPARE(e.layer,QString("DIMS"));}
        }
        QCOMPARE(texts,3);QCOMPARE(lines,1);
        auto saved=io::DxfAdapter::serialize(d);
        QVERIFY(saved.contains("0\nDIMENSION\n"));QVERIFY(saved.contains("3\n{\\C1;First\\P\n"));
        QCOMPARE(io::DxfAdapter::parse(saved).entities.size(),4);
        // Pick the single-line read-only TEXT preview explicitly; QHash iteration
        // order is seed-randomised.
        Entity e;for(auto it=d.entities.cbegin();it!=d.entities.cend();++it)
            if(it.value().readOnly&&it.value().kind==Kind::Text&&it.value().dimensionTextKey.isEmpty()&&it.value().points.value(0)==QPointF(40,50))e=it.value();
        QVERIFY(!e.points.isEmpty());
        auto changed=e;changed.translate({1,0});d.commit("move preview",{e},{changed});
        auto edited=io::DxfAdapter::serialize(d);
        auto reread=io::DxfAdapter::parse(edited);QCOMPARE(reread.entities.size(),4);
        bool moved=false;for(const auto& t:reread.entities)
            if(t.kind==Kind::Text&&t.points.value(0)==e.points.value(0)+QPointF(1,0))moved=true;
        QVERIFY(moved);
        io::DxfReadOptions options;options.maxExpandedEntities=1;
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,options),std::runtime_error);
    }
    void externalDimensionTextEditingRoundtrip() {
        auto source=editableDimensionFixture();auto d=io::DxfAdapter::parse(source);
        QCOMPARE(d.entities.size(),4);Entity label;
        for(const auto& e:d.entities)if(!e.dimensionTextKey.isEmpty()){label=e;break;}
        QVERIFY(label.id);QVERIFY(label.readOnly);QVERIFY(d.editable(label.id));QVERIFY(d.textEditable(label.id));
        QCOMPARE(label.dimensionAutoText,QString("120.000"));
        QVERIFY(!d.editText(label.id,"bad\ntext"));QVERIFY(!d.editText(label.id,"\\H2;unsafe"));QVERIFY(!d.modified());
        auto layers=d.layers;layers[label.layer].locked=true;d.changeLayers("lock",layers);
        QVERIFY(!d.textEditable(label.id));QVERIFY(!d.editText(label.id,"121"));QVERIFY(d.undo());
        QVERIFY(d.editText(label.id,"<>%%P0.1"));QCOMPARE(d.entities[label.id].text,QString("120.000%%P0.1"));
        auto bytes=io::DxfAdapter::serialize(d);QVERIFY(bytes.contains("KEEP-DSTYLE"));QCOMPARE(bytes.count("0\nDIMENSION\n"),2);
        QCOMPARE(bytes.count("0\nMTEXT\n"),2);QCOMPARE(bytes.count("0\nPOINT\n"),2);QCOMPARE(bytes.count("0\nBLOCK_RECORD\n"),2);
        auto reread=io::DxfAdapter::parse(bytes);QCOMPARE(reread.entities.size(),4);int changed=0,unchanged=0;
        for(const auto& e:reread.entities)if(e.kind==Kind::Text){
            QCOMPARE(e.points,label.points);QCOMPARE(e.height,label.height);QCOMPARE(e.textHorizontal,label.textHorizontal);QCOMPARE(e.textVertical,label.textVertical);
            if(e.text=="120.000%%P0.1")++changed;else if(e.text=="120.000%%P0.2")++unchanged;
            QVERIFY(reread.textEditable(e.id));
        }
        QCOMPARE(changed,1);QCOMPARE(unchanged,1);
        QVERIFY(d.undo());QVERIFY(!d.modified());QVERIFY(!io::DxfAdapter::serialize(d).contains("*DCADTEXT"));
        QVERIFY(d.redo());QVERIFY(d.editText(label.id,QString::fromUtf8("119.80±0.15")));
        reread=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));bool found=false;
        for(const auto& e:reread.entities)if(e.text==QString::fromUtf8("119.80±0.15")){found=true;QVERIFY(reread.editText(e.id,"<>%%P0.05"));}
        QVERIFY(found);
        auto before=d.entities.value(label.id),after=before;after.rotation+=15;d.commit("rotate preview",{before},{after});
        auto edited=io::DxfAdapter::serialize(d);auto rereadEdited=io::DxfAdapter::parse(edited);
        QCOMPARE(rereadEdited.entities.size(),4);QCOMPARE(edited.count("0\nDIMENSION\n"),1);
        bool rotated=false;for(const auto& e:rereadEdited.entities)
            if(e.kind==Kind::Text&&std::abs(e.rotation-15)<1e-6)rotated=true;
        QVERIFY(rotated);
    }
    void repeatedSaveKeepsHandseedStable() {
        auto bytes=io::DxfAdapter::serialize(Document::demo());
        for(int i=0;i<3;++i){auto next=io::DxfAdapter::serialize(io::DxfAdapter::parse(bytes));QCOMPARE(next,bytes);bytes=next;}
        auto source=editableDimensionFixture();
        source.replace("1\nAC1024\n", "1\nAC1024\n9\n$HANDSEED\n5\nFFFF\n");
        auto document=io::DxfAdapter::parse(source);auto ids=document.entities.keys();std::sort(ids.begin(),ids.end());
        for(auto id:ids)if(!document.entities[id].dimensionTextKey.isEmpty()){QVERIFY(document.editText(id,"<>%%P0.05"));break;}
        bytes=io::DxfAdapter::serialize(document);QVERIFY(bytes.contains("9\n$HANDSEED\n5\n100"));
        QCOMPARE(io::DxfAdapter::serialize(io::DxfAdapter::parse(bytes)),bytes);
    }
    void localRedBoardDimensionEditing() {
        auto path=qEnvironmentVariable("CAD_TEST_DIMENSION_DXF");if(path.isEmpty())QSKIP("Set CAD_TEST_DIMENSION_DXF for the red-board regression.");
        auto d=io::DxfAdapter::read(path);Entity label;
        int supported=0;for(const auto& e:d.entities)if(!e.dimensionTextKey.isEmpty()){
            ++supported;if(e.text=="120.000%%P0.2")label=e;
        }
        QVERIFY2(label.id,"120.000%%P0.2 dimension must support text editing");
        QVERIFY(d.editText(label.id,QString::fromUtf8("120.00±0.1")));
        QTemporaryDir temp;auto output=qEnvironmentVariable("CAD_TEST_DIMENSION_OUTPUT",temp.filePath("edited.dxf"));io::DxfAdapter::write(d,output);
        auto reread=io::DxfAdapter::read(output);QCOMPARE(reread.entities.size(),d.entities.size());bool found=false;
        for(const auto& e:reread.entities)if(e.text==QString::fromUtf8("120.00±0.1")){
            found=true;QCOMPARE(e.points,label.points);QVERIFY(reread.textEditable(e.id));
        }
        QVERIFY(found);qInfo()<<"Red board:"<<d.entities.size()<<"entities,"<<supported<<"editable dimension labels";
    }
    void mtextControlsChunksWidthAndNoise() {
        QByteArray source="0\nSECTION\n2\nENTITIES\n0\nMTEXT\n10\n0\n20\n0\n30\n8.526512829121202e-14\n40\n2\n41\n12\n44\n1.2\n3\n\\U+62\n1\n80^J1) ABC^M^J2) DEF\\P3) GHI^ foo\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);auto e=d.entities.begin().value();
        QCOMPARE(e.text,QString::fromUtf8("技\n1) ABC\n2) DEF\n3) GHI^foo"));
        QCOMPARE(e.textBoxWidth,12.);QCOMPARE(e.textLineSpacing,1.2);QVERIFY(e.readOnly);
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.begin()->text,e.text);
        auto genuine3d=source;genuine3d.replace("8.526512829121202e-14","20");QVERIFY(io::DxfAdapter::parse(genuine3d).entities.isEmpty());
        auto invalid=source;invalid.replace("41\n12","41\n-1");QVERIFY(io::DxfAdapter::parse(invalid).entities.isEmpty());
    }
    void wrappedTextNestedScale() {
        QByteArray source="0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n0\nMTEXT\n10\n0\n20\n0\n40\n2\n41\n12\n1\nFirst^JSecond\n0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nINSERT\n2\nB\n10\n10\n20\n20\n41\n3\n42\n3\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);auto e=d.entities.begin().value();
        QCOMPARE(e.height,6.);QCOMPARE(e.textBoxWidth,36.);QCOMPARE(e.points[0],QPointF(10,20));
        QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.begin()->textBoxWidth,36.);
    }
    void dimensionInsideBlockAndLayoutWarning() {
        auto source=textDimensionFixture();source.replace("0\nENDBLK\n0\nENDSEC", "0\nENDBLK\n0\nBLOCK\n2\nOUTER\n10\n0\n20\n0\n0\nDIMENSION\n2\n*D1\n0\nENDBLK\n0\nENDSEC");
        source.replace("0\nENDSEC\n0\nEOF", "0\nINSERT\n2\nOUTER\n10\n5\n20\n6\n0\nLINE\n67\n1\n10\n0\n20\n0\n11\n1\n21\n0\n0\nENDSEC\n0\nEOF");
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),6);
        QVERIFY(d.warnings.join(' ').contains("布局/图纸空间"));
        bool found=false;for(const auto& e:d.entities)if(e.kind==Kind::Line&&e.points[0]==QPointF(15,26)){found=true;QVERIFY(e.readOnly);}
        QVERIFY(found);QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),6);
    }
    void dimensionGraphicsAreNotInsertCoordinates() {
        auto source=textDimensionFixture();source.replace("2\n*D1\n10\n0\n20\n0", "2\n*D1\n10\n7\n20\n9");
        auto d=io::DxfAdapter::parse(source);
        bool found=false;for(const auto& e:d.entities)if(e.kind==Kind::Line){found=true;QCOMPARE(e.points,QVector<QPointF>({{10,20},{30,20}}));}
        QVERIFY(found);
    }
    void preserveSourceAndDelete() {
        QByteArray source="0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n70\n4\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nLINE\n5\nAB\n8\n0\n6\nDASHED\n10\n0\n20\n0\n11\n10\n21\n0\n1001\nCUSTOM\n1000\nKEEPDATA\n0\nHATCH\n8\nKEEP\n62\n3\n0\nTEXT\n67\n1\n8\nPAPER\n1\nPAPER SPACE\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),1);QVERIFY(io::DxfAdapter::sourceLayerInUse(d,"KEEP"));
        auto before=d.entities.values().toVector(),after=before;after[0].translate({2,3});d.commit("移动",before,after);auto bytes=io::DxfAdapter::serialize(d);
        QVERIFY(bytes.contains("DASHED"));QVERIFY(bytes.contains("KEEPDATA"));QVERIFY(bytes.contains("HATCH"));QVERIFY(bytes.contains("PAPER SPACE"));
        auto reread=io::DxfAdapter::parse(bytes);QCOMPARE(reread.entities.begin()->points[0],QPointF(2,3));
        d.commit("删除",after,{});QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),0);
    }
    void invalidDxf() {QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse("AutoCAD Binary DXF"),std::runtime_error);QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse("0\nEOF\n"),std::runtime_error);}
    void legacyPolylinesAndBlocks() {
        auto d=io::DxfAdapter::parse(genesisFixture());QCOMPARE(d.entities.size(),3);
        QCOMPARE(d.warnings.size(),1);QVERIFY(d.layers["PCB"].visible);QVERIFY(!d.layers["PCB"].locked);
        int blocks=0;
        for(const auto& e:d.entities) {
            QCOMPARE(e.kind,Kind::Polyline);QCOMPARE(e.layer,QString("PCB"));
            if(!e.sourceKey.contains('/')) {QCOMPARE(e.widths[0],qMakePair(0.1,0.1));QCOMPARE(e.widths[1],qMakePair(0.2,0.3));}
            else {
                ++blocks;
                if(e.closed){QCOMPARE(e.bulges,QVector<double>({1,1}));QCOMPARE(e.points[0],QPointF(20.5,20));QCOMPARE(e.maximumWidth(),1.);}
                else {QVERIFY(geo::length(e.points[0],{30,19})<1e-9);QVERIFY(geo::length(e.points[1],{30,21})<1e-9);QCOMPARE(e.maximumWidth(),2.);}
            }
        }
        QCOMPARE(blocks,2);
        auto unedited=io::DxfAdapter::serialize(d);QCOMPARE(unedited.count("0\nINSERT\n"),2);
        QCOMPARE(io::DxfAdapter::parse(unedited).entities.size(),3);
        auto before=d.entities.values().toVector(),after=before;for(auto& e:after)e.translate({2,3});d.commit("move",before,after);
        auto edited=io::DxfAdapter::serialize(d);QVERIFY(!edited.contains("0\nINSERT\n"));QVERIFY(edited.contains("KEEP_VERTEX"));QVERIFY(!edited.contains("LWPOLYLINE"));
        auto reopened=io::DxfAdapter::parse(edited);QCOMPARE(reopened.entities.size(),3);
        for(const auto& e:after){bool found=false;for(const auto& r:reopened.entities)if(r.points==e.points&&r.widths==e.widths&&r.bulges==e.bulges)found=true;QVERIFY(found);}
        d.commit("delete",after,{});auto deleted=io::DxfAdapter::serialize(d);QCOMPARE(io::DxfAdapter::parse(deleted).entities.size(),0);
        // Exactly the two uninstantiated block definitions remain; no orphan vertices.
        QCOMPARE(deleted.count("0\nPOLYLINE\n"),2);QCOMPARE(deleted.count("0\nVERTEX\n"),4);
    }
    void insertEditsLimitsAndRecursion() {
        auto source=genesisFixture();auto d=io::DxfAdapter::parse(source);
        Entity selected;for(const auto& e:d.entities)if(e.closed)selected=e;
        auto moved=selected;moved.translate({1,0});d.commit("one pad",{selected},{moved});
        auto saved=io::DxfAdapter::serialize(d);QCOMPARE(saved.count("0\nINSERT\n"),1);QCOMPARE(io::DxfAdapter::parse(saved).entities.size(),3);
        io::DxfReadOptions opt;opt.maxVerticesPerEntity=1;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,opt),std::runtime_error);
        opt={};opt.maxExpandedEntities=1;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,opt),std::runtime_error);
        source.replace("0\nENDBLK\n0\nENDSEC", "0\nINSERT\n2\nPAD_S1\n0\nENDBLK\n0\nENDSEC");
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source),std::runtime_error);
        source=genesisFixture();source.replace("41\n2\n42\n2\n10\n20", "41\n-2\n42\n2\n10\n20");
        d=io::DxfAdapter::parse(source);for(const auto& e:d.entities)if(e.closed){QCOMPARE(e.points[0],QPointF(19.5,20));QCOMPARE(e.bulges,QVector<double>({-1,-1}));}
        source=genesisFixture();source.replace("41\n2\n42\n2\n10\n20", "41\n2\n42\n3\n10\n20");
        d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),2);QVERIFY(io::DxfAdapter::serialize(d).contains("0\nINSERT\n"));
    }
    void nestedInsertArrayAndPartialDeletion() {
        auto source=genesisFixture();
        source.replace("0\nENDBLK\n0\nENDSEC", "0\nENDBLK\n0\nBLOCK\n2\nPAIR\n10\n1\n20\n2\n0\nINSERT\n2\nPAD_R1\n10\n1\n20\n2\n0\nINSERT\n2\nPAD_R1\n10\n3\n20\n2\n0\nENDBLK\n0\nENDSEC");
        source.replace("0\nENDSEC\n0\nEOF", "0\nINSERT\n2\nPAIR\n8\nPCB\n10\n40\n20\n50\n41\n2\n42\n2\n50\n90\n70\n2\n44\n10\n0\nENDSEC\n0\nEOF");
        auto d=io::DxfAdapter::parse(source);QCOMPARE(d.entities.size(),7);
        QVector<Entity> array;
        for(const auto& e:d.entities)if(e.points[0].x()>35)array.append(e);
        QCOMPARE(array.size(),4);
        for(double y:{50.5,54.5,60.5,64.5}) {bool found=false;for(const auto& e:array)if(geo::length(e.points[0],{40,y})<1e-9)found=true;QVERIFY(found);}
        d.commit("delete one child",{array.first()},{});
        auto saved=io::DxfAdapter::serialize(d);QCOMPARE(io::DxfAdapter::parse(saved).entities.size(),6);
        QVERIFY(d.undo());QCOMPARE(io::DxfAdapter::parse(io::DxfAdapter::serialize(d)).entities.size(),7);
        io::DxfReadOptions opt;opt.maxBlockDepth=1;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(source,opt),std::runtime_error);
    }
    void lineTextAndLayerRoundtrip() {
        Document d;Entity text;text.kind=Kind::Text;text.points={{0,0}};text.text="first\nsecond";d.load(text);
        QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::serialize(d),std::runtime_error);
        QByteArray source="0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n1\n0\nLAYER\n2\nFROZEN\n70\n5\n62\n-3\n370\n-3\n6\nDASHED\n0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nENDSEC\n0\nEOF\n";
        auto loaded=io::DxfAdapter::parse(source);auto saved=io::DxfAdapter::serialize(loaded);
        QVERIFY(saved.contains("70\n5\n62\n-3\n370\n-3\n6\nDASHED\n"));
        auto layers=loaded.layers;layers["FROZEN"].locked=false;loaded.changeLayers("unlock",layers);saved=io::DxfAdapter::serialize(loaded);
        QVERIFY(saved.contains("70\n1\n62\n-3\n370\n-3\n6\nDASHED\n"));
    }
    void duplicateSafety() {
        QByteArray src="0\nSECTION\n2\nENTITIES\n0\nLINE\n5\n1\n8\n0\n6\nDASHED\n10\n0\n20\n0\n11\n1\n21\n0\n0\nLINE\n5\n2\n8\n0\n6\nCONTINUOUS\n10\n0\n20\n0\n11\n1\n21\n0\n0\nENDSEC\n0\nEOF\n";
        auto d=io::DxfAdapter::parse(src);QVERIFY(engineering::duplicates(d.entities.values().toVector()).isEmpty());
        Entity a;a.id=1;a.points={{0,0},{1,0}};auto b=a;b.id=2;b.points[1].setX(1.0000001);QVERIFY(engineering::duplicates({a,b}).isEmpty());
        b=a;b.id=2;QCOMPARE(engineering::duplicates({a,b}).size(),1);
        Entity p;p.id=3;p.kind=Kind::Polyline;p.closed=true;p.points={{0,0},{1,0},{1,1}};p.widths={{1,2},{2,1},{0,0}};
        auto shifted=p;shifted.id=4;shifted.points={{1,0},{1,1},{0,0}};QVERIFY(engineering::duplicates({p,shifted}).isEmpty());
    }
    void geometryScaleAndCollinear() {
        for(double scale:{1e-12,1.0,1e12}) {
            auto p=geo::project({scale/2,scale},{0,0},{scale,0});QVERIFY(std::abs(p.x()-scale/2)<scale*1e-12);
            auto hit=geo::intersection({0,0},{scale,0},{scale/2,-scale},{scale/2,scale});QVERIFY(hit);QVERIFY(std::abs(hit->x()-scale/2)<scale*1e-12);
            QCOMPARE(geo::segmentGap({0,0},{scale,0},{scale/2,0},{scale*2,0}),0.0);
            QVERIFY(!geo::intersection({0,0},{scale,0},{0,scale},{scale,scale*(1+1e-12)}));
        }
        Entity a;a.points={{0,0},{1,0}};Entity circle;circle.kind=Kind::Circle;circle.points={{0,0}};circle.radius=1;
        QVERIFY_EXCEPTION_THROWN(edit::trimExtend(a,circle,0,false),std::runtime_error);
    }
    void inputLimitsAndCancellation() {
        QByteArray src="0\nSECTION\n2\nENTITIES\n0\nLWPOLYLINE\n10\n0\n20\n0\n10\n1\n20\n1\n0\nENDSEC\n0\nEOF\n";
        io::DxfReadOptions opt;opt.maxBytes=src.size()-1;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(src,opt),std::runtime_error);
        opt.maxBytes=src.size();opt.maxRecords=2;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(src,opt),std::runtime_error);
        opt.maxRecords=100;opt.maxTags=2;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(src,opt),std::runtime_error);opt.maxTags=100;
        opt.maxRecords=100;opt.maxVerticesPerEntity=1;QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(src,opt),std::runtime_error);
        opt.maxVerticesPerEntity=100;opt.cancelled=[] {return true;};QVERIFY_EXCEPTION_THROWN(io::DxfAdapter::parse(src,opt),std::runtime_error);
    }
    void tessellationBudget() {
        geo::TessellationStatus status;geo::arcPoints({{0,0},100,0,360},0.005,&status);QVERIFY(!status.budgetExceeded);QVERIFY(status.maxError<=0.005);
        geo::arcPoints({{0,0},1000000,0,360},0.005,&status);QVERIFY(status.budgetExceeded);QVERIFY(status.maxError>0.07);
    }
    void dwgOpenUnlocksLayersForEditing() {
        ConverterEnvironment env;
        QTemporaryDir temp;
        const auto reader=QCoreApplication::applicationDirPath()+"/fake_dwg_reader.exe";
        qputenv("CAD_LIBREDWG_READER",reader.toUtf8());
        const auto path=temp.filePath("locked.dwg");
        const QByteArray dxf="0\nSECTION\n2\nTABLES\n0\nTABLE\n2\nLAYER\n70\n1\n0\nLAYER\n2\nL1\n70\n4\n62\n7\n0\nENDTAB\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n0\nLINE\n8\nL1\n10\n0\n20\n0\n11\n10\n21\n5\n0\nENDSEC\n0\nEOF\n";
        QFile f(path);QVERIFY(f.open(QIODevice::WriteOnly));f.write("AC1015X"+dxf);f.close();
        auto d=io::DwgAdapter::open(path,{});
        QCOMPARE(d.entities.size(),1);
        const auto id=d.entities.keys().first();
        QVERIFY(!d.layers.value("L1").locked);
        QVERIFY(d.editable(id));
        QVERIFY(d.warnings.join(' ').contains("解锁"));
    }
    void dwgFailureMessages() {
        ConverterEnvironment environment;
        QTemporaryDir temp;QFile input(temp.filePath("invalid.dwg"));QVERIFY(input.open(QIODevice::WriteOnly));input.write("not a DWG");input.close();
        try {io::DwgAdapter::open(input.fileName(),temp.filePath("missing-converter.exe"));QFAIL("missing converter should fail");}
        catch(const std::runtime_error& e){QVERIFY(QString::fromUtf8(e.what()).contains("文件头"));}
    }
    void converterDiscovery() {
        ConverterEnvironment environment;QTemporaryDir temp;
        auto stub=QCoreApplication::applicationDirPath()+"/fake_oda_converter.exe";
        auto configured=temp.filePath("configured.exe");QVERIFY(QFile::copy(stub,configured));
        QCOMPARE(io::DwgAdapter::findConverter(configured),configured);
        qputenv("CAD_ODA_CONVERTER",configured.toUtf8());
        QCOMPARE(io::DwgAdapter::findConverter(temp.filePath("missing.exe")),configured);
        qputenv("CAD_ODA_CONVERTER","");
        auto installed=temp.filePath("ODA/ODAFileConverter 26.0/ODAFileConverter.exe");
        QVERIFY(QDir().mkpath(QFileInfo(installed).absolutePath()));QVERIFY(QFile::copy(stub,installed));
        qputenv("ProgramFiles",temp.path().toUtf8());
        QCOMPARE(io::DwgAdapter::findConverter(temp.path()),installed);
        qputenv("ProgramFiles","");qputenv("PATH",QFileInfo(installed).absolutePath().toUtf8());
        QCOMPARE(io::DwgAdapter::findConverter(),installed);
    }
    void noSilentCompanion() {
        ConverterEnvironment environment;QTemporaryDir temp;
        auto dwg=temp.filePath("中文图纸[版本02.dwg"),dxf=temp.filePath("中文图纸[版本02.DXF");
        QFile source(dwg);QVERIFY(source.open(QIODevice::WriteOnly));source.write("AC1032\noriginal DWG bytes");source.close();
        io::DxfAdapter::write(Document::demo(),dxf);
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(dwg,{}),std::runtime_error);
        auto d=Document::demo();
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::save(d,dwg,{}),std::runtime_error);
        QVERIFY(source.open(QIODevice::ReadOnly));QCOMPARE(source.readAll(),QByteArray("AC1032\noriginal DWG bytes"));source.close();
        io::DxfReadOptions options;options.cancelled=[] {return true;};
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(dwg,{},options),std::runtime_error);
        options={};options.maxBytes=1;QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(dwg,{},options),std::runtime_error);
        QVERIFY(QFile::remove(dwg));
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(dwg,{}),std::runtime_error);
    }
    void converterSafeFilenameAndFailures() {
        auto stub=QCoreApplication::applicationDirPath()+"/fake_oda_converter.exe";QTemporaryDir temp;
        auto input=temp.filePath("中文图纸[版本02.dwg"),output=temp.filePath("roundtrip.dwg");
        // DXF bytes stand in for DWG only in the contract stub.
        QFile fixture(input);QVERIFY(fixture.open(QIODevice::WriteOnly));fixture.write("AC1032\n"+io::DxfAdapter::serialize(Document::demo()));fixture.close();
        auto d=io::DwgAdapter::open(input,stub);QCOMPARE(d.entities.size(),26);QCOMPARE(d.path,input);
        QVERIFY(!d.title.contains("副本"));io::DwgAdapter::save(d,output,stub);
        QCOMPARE(io::DwgAdapter::open(output,stub).entities.size(),26);
        QFile prior(output);QVERIFY(prior.open(QIODevice::ReadOnly));auto priorBytes=prior.readAll();prior.close();bool checked=false;
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::save(d,output,stub,[&]{checked=true;throw std::runtime_error("external conflict");}),std::runtime_error);
        QVERIFY(checked);QVERIFY(prior.open(QIODevice::ReadOnly));QCOMPARE(prior.readAll(),priorBytes);prior.close();
        QFile source(input);QVERIFY(source.open(QIODevice::WriteOnly));source.write("AC1032\nFAIL");source.close();
        io::DxfAdapter::write(Document::demo(),temp.filePath("中文图纸[版本02.dxf"));
        try {io::DwgAdapter::open(input,stub);QFAIL("converter failure must not silently open companion");}
        catch(const std::runtime_error& e){QVERIFY(QString::fromUtf8(e.what()).contains("17"));}
        QVERIFY(source.open(QIODevice::WriteOnly));source.write("EMPTY");source.close();
        auto protectedOutput=temp.filePath("protected.dxf");QFile protectedFile(protectedOutput);
        QVERIFY(protectedFile.open(QIODevice::WriteOnly));protectedFile.write("keep");protectedFile.close();
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::convert(input,protectedOutput,stub),std::runtime_error);
        QVERIFY(protectedFile.open(QIODevice::ReadOnly));QCOMPARE(protectedFile.readAll(),QByteArray("keep"));
    }
    void dwgVersionsAndReaderContract() {
        ConverterEnvironment environment;QTemporaryDir temp;
        qputenv("CAD_LIBREDWG_READER",(QCoreApplication::applicationDirPath()+"/fake_dwg_reader.exe").toUtf8());
        auto path=temp.filePath("中文[图纸.dwg");QFile source(path);
        auto write=[&](QByteArray bytes){QVERIFY(source.open(QIODevice::WriteOnly));source.write(bytes);source.close();};
        for(const auto* header:{"AC1009","AC1012","AC1014","AC1015","AC1018","AC1021","AC1024","AC1027","AC1032"}) {
            write(QByteArray(header)+"\n"+io::DxfAdapter::serialize(Document::demo()));
            QVERIFY(io::DwgAdapter::version(path).contains(header));
            auto d=io::DwgAdapter::open(path,{});QCOMPARE(d.entities.size(),26);QCOMPARE(d.path,path);
            QVERIFY(d.warnings.first().contains("LibreDWG"));QVERIFY(!d.title.contains("副本"));
        }
        write("AC1032\nWARN\n"+io::DxfAdapter::serialize(Document::demo()));
        QVERIFY(io::DwgAdapter::open(path,{}).warnings.last().contains("skipped proxy"));
        write("AC1032\n"+io::DxfAdapter::serialize(Document{}));
        auto empty=io::DwgAdapter::open(path,{});QVERIFY(empty.entities.isEmpty());
        QVERIFY(empty.warnings.last().contains("没有可显示"));
        io::DxfReadOptions limited;limited.maxBytes=6;
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(path,{},limited),std::runtime_error);
        for(const auto* payload:{"FAIL","EMPTY","not a DXF"}) {
            write(QByteArray("AC1032\n")+payload);
            QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(path,{}),std::runtime_error);
        }
        write("AC1032\nWAIT");QElapsedTimer timer;timer.start();io::DxfReadOptions options;
        options.cancelled=[&]{return timer.elapsed()>250;};
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::open(path,{},options),std::runtime_error);
        QVERIFY(timer.elapsed()<3000);
        write("AC9999\n");QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::version(path),std::runtime_error);
    }
    void dwgInspectionAndConversionSafety() {
        ConverterEnvironment environment;QTemporaryDir temp;auto converter=QCoreApplication::applicationDirPath()+"/fake_oda_converter.exe";
        auto input=temp.filePath("input.dwg"),output=temp.filePath("output.dxf");QFile file(input);
        auto put=[&](const QByteArray& bytes){QVERIFY(file.open(QIODevice::WriteOnly));QCOMPARE(file.write(bytes),bytes.size());file.close();};
        put("AC1032\n"+io::DxfAdapter::serialize(Document::demo()));
        auto report=io::DwgAdapter::inspect(input,converter);QVERIFY(report.contains("AC1032"));QVERIFY(report.contains("ODA"));QVERIFY(report.contains("不等于"));
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::inspect(temp.filePath("missing.dwg"),converter),std::runtime_error);
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::convert(input,input,converter),std::runtime_error);
        QFile target(output);QVERIFY(target.open(QIODevice::WriteOnly));target.write("keep");target.close();
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::convert(input,output,converter,{},20),std::runtime_error);
        QVERIFY(target.open(QIODevice::ReadOnly));QCOMPARE(target.readAll(),QByteArray("keep"));target.close();
        put("AC1032\nWAIT");QElapsedTimer timer;timer.start();QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::convert(input,output,converter,[&]{return timer.elapsed()>200;}),std::runtime_error);QVERIFY(timer.elapsed()<3000);
        QVERIFY(target.open(QIODevice::ReadOnly));QCOMPARE(target.readAll(),QByteArray("keep"));target.close();
        auto sourceDxf=temp.filePath("bad.dxf"),targetDwg=temp.filePath("protected.dwg");QFile bad(sourceDxf);QVERIFY(bad.open(QIODevice::WriteOnly));bad.write("BAD_DWG");bad.close();
        QFile existing(targetDwg);QVERIFY(existing.open(QIODevice::WriteOnly));existing.write("preserve");existing.close();
        QVERIFY_EXCEPTION_THROWN(io::DwgAdapter::convert(sourceDxf,targetDwg,converter),std::runtime_error);
        QVERIFY(existing.open(QIODevice::ReadOnly));QCOMPARE(existing.readAll(),QByteArray("preserve"));
    }
    void largeDocument() {
        QElapsedTimer timer;timer.start();Document d;
        for(int i=0;i<50000;++i){Entity e;e.points={{double(i%500)*10,double(i/500)*10},{double(i%500)*10+2,double(i/500)*10+2}};d.load(e);}
        SpatialIndex index;index.rebuild(d);QCOMPARE(index.query(QRectF(0,0,3,3)).size(),1);
        auto bytes=io::DxfAdapter::serialize(d);auto loaded=io::DxfAdapter::parse(bytes);QCOMPARE(loaded.entities.size(),50000);
        qInfo()<<"50k lines: generation + BVH + DXF write/read"<<timer.elapsed()<<"ms";
    }
    void unicodeAndWidths() {
        Document d;Entity e;e.kind=Kind::Text;e.points={{1,2}};e.text="  中文测试  ";e.layer="中文图层";d.layers.insert(e.layer,Layer{e.layer});d.load(e);
        Entity poly;poly.kind=Kind::Polyline;poly.points={{0,0},{10,0}};poly.widths={{1,2},{3,4}};poly.constantWidth=0.5;d.load(poly);
        auto loaded=io::DxfAdapter::parse(io::DxfAdapter::serialize(d));
        for(const auto& item:loaded.entities)if(item.kind==Kind::Text){QCOMPARE(item.text,e.text);QCOMPARE(item.layer,e.layer);}
        auto before=loaded.entities.values().toVector(),after=before;for(auto& item:after)item.translate({3,4});loaded.commit("移动",before,after);
        auto reread=io::DxfAdapter::parse(io::DxfAdapter::serialize(loaded));
        for(const auto& item:reread.entities)if(item.kind==Kind::Polyline){QCOMPARE(item.widths,poly.widths);QCOMPARE(item.constantWidth,0.5);}
    }
};
QTEST_GUILESS_MAIN(CoreTests)
#include "CoreTests.moc"
