#include "MainWindow.h"
#include <QApplication>
#include <QTimer>
#include "io/DxfAdapter.h"
#include "io/DwgAdapter.h"
#include "io/StepAdapter.h"
#include "io/FileSafety.h"
#include "branding/AppBrand.h"
#include <QTextStream>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QFileInfo>

int main(int argc,char** argv) {
    QApplication app(argc,argv);cad::branding::AppBrand::apply(app);
    auto arguments=app.arguments();
    if(arguments.size()==3&&arguments[1]=="--export-demo") {
        try {cad::io::DxfAdapter::write(cad::Document::demo(),arguments[2]);return 0;}
        catch(const std::exception& e){QTextStream(stderr)<<"导出演示板失败："<<QString::fromUtf8(e.what())<<Qt::endl;return 1;}
    }
    if(arguments.size()==4&&arguments[1]=="--roundtrip-test") {
        try {
            if(cad::io::sameFile(arguments[2],arguments[3]))throw std::runtime_error("禁止覆盖输入图纸。");
            auto d=cad::io::DxfAdapter::read(arguments[2]);
            QVector<cad::Entity> before;for(const auto& entity:d.entities)if(d.editable(entity.id))before.append(entity);
            auto after=before;
            for(auto& entity:after)entity.translate({2,3});
            d.commit("测试平移",before,after);cad::io::DxfAdapter::write(d,arguments[3]);return 0;
        }catch(const std::exception& e){QTextStream(stderr)<<"DXF roundtrip failed: "<<QString::fromUtf8(e.what())<<Qt::endl;return 1;}
    }
    if(arguments.size()==5&&arguments[1]=="--dwg-roundtrip-test") {
        try {
            if(cad::io::sameFile(arguments[3],arguments[4]))throw std::runtime_error("禁止覆盖输入图纸。");
            auto d=cad::io::DwgAdapter::open(arguments[3],arguments[2]);
            cad::io::DwgAdapter::save(d,arguments[4],arguments[2]);
            auto reopened=cad::io::DwgAdapter::open(arguments[4],arguments[2]);
            if(reopened.entities.size()!=d.entities.size())throw std::runtime_error("DWG roundtrip entity count mismatch");
            return 0;
        }catch(const std::exception& e){QTextStream(stderr)<<"DWG roundtrip failed: "<<QString::fromUtf8(e.what())<<Qt::endl;return 1;}
    }
    // CLI output paths must never alias the input, even via hard links. Check
    // before any window, parser or external helper is started.
    if(arguments.size()>=2&&(arguments[1]=="--check-open"||arguments[1]=="--check-step")) {
        bool valid=arguments[1]=="--check-step"?arguments.size()==4:(arguments.size()==4||arguments.size()==5);
        if(!valid){QTextStream(stderr)<<"检查命令参数无效。"<<Qt::endl;return 1;}
        if(cad::io::sameFile(arguments[2],arguments[3])||(arguments.size()==5&&(cad::io::sameFile(arguments[2],arguments[4])||cad::io::sameFile(arguments[3],arguments[4])))) {
            QTextStream(stderr)<<"检查输出不能与输入图纸或其他输出指向同一文件。"<<Qt::endl;return 1;
        }
    }
    if(arguments.size()==4&&arguments[1]=="--check-step"){
        try{auto model=cad::io::StepAdapter::read(arguments[2]);QJsonObject report{{"success",true},{"path",model.path},{"height_mm",model.bounds[5]-model.bounds[2]},{"faces",model.faces},{"solids",model.solids},{"valid",model.valid},{"triangles",model.triangles.size()},{"missingFaces",model.missingFaces}};
            if(cad::io::sameFile(arguments[2],arguments[3]))throw std::runtime_error("禁止覆盖输入图纸。");
            QSaveFile file(arguments[3]);file.setDirectWriteFallback(false);auto bytes=QJsonDocument(report).toJson();if(!file.open(QIODevice::WriteOnly)||file.write(bytes)!=bytes.size()||cad::io::sameFile(arguments[2],arguments[3])||!file.commit())return 1;return 0;}
        catch(const std::exception& e){QTextStream(stderr)<<QString::fromUtf8(e.what())<<Qt::endl;return 1;}
    }
    if(arguments.size()>1&&arguments[1].startsWith("--")&&arguments[1]!="--check-open"&&arguments[1]!="--screenshot"&&arguments[1]!="--smoke-test"){
        QTextStream(stderr)<<"未知或参数无效的命令："<<arguments[1]<<Qt::endl;return 1;
    }
    cad::ui::MainWindow window(false);window.show();
    if((arguments.size()==4||arguments.size()==5)&&arguments[1]=="--check-open"&&(QFileInfo(arguments[2]).suffix().compare("stp",Qt::CaseInsensitive)==0||QFileInfo(arguments[2]).suffix().compare("step",Qt::CaseInsensitive)==0)){
        QTextStream(stderr)<<"STEP 不是二维图纸，请使用 --check-step 获取高度报告。"<<Qt::endl;return 1;
    }
    if((arguments.size()==4||arguments.size()==5)&&arguments[1]=="--check-open") {
        window.setProperty("checkOpen",true);
        bool finished=false;
        auto report=[&](QString error) {
            if(finished)return;
            finished=true;
            const auto& d=*window.canvas()->document;auto bounds=d.bounds();
            int visibleEntities=0;for(const auto& e:d.entities)if(d.layers.value(e.layer).visible)++visibleEntities;
            QJsonObject result{{"success",error.isEmpty()},{"requestedPath",arguments[2]},{"loadedPath",d.path},
                {"title",d.title},{"entities",int(d.entities.size())},{"layers",int(d.layers.size())},
                {"warnings",QJsonArray::fromStringList(d.warnings)},{"error",error},
                {"hasDisplayableEntities",error.isEmpty()&&visibleEntities>0},{"visibleEntities",visibleEntities},
                {"displayStatus",!error.isEmpty()?"failed":d.entities.isEmpty()?"no-supported-model-entities":visibleEntities==0?"all-layers-hidden":"displayable"},
                {"bounds",QJsonArray{bounds.x(),bounds.y(),bounds.width(),bounds.height()}}};
            if(error.isEmpty()&&arguments.size()==5) {
                window.canvas()->fitDrawing();
                QSaveFile screenshot(arguments[4]);screenshot.setDirectWriteFallback(false);
                auto format=QFileInfo(arguments[4]).suffix().toLatin1();
                bool safe=!cad::io::sameFile(arguments[2],arguments[4])&&!cad::io::sameFile(arguments[3],arguments[4])&&!format.isEmpty()
                    &&screenshot.open(QIODevice::WriteOnly)&&window.grab().save(&screenshot,format.constData())
                    &&!cad::io::sameFile(arguments[2],arguments[4])&&!cad::io::sameFile(arguments[3],arguments[4])&&screenshot.commit();
                if(!safe){error="无法安全保存检查截图。";result["success"]=false;result["error"]=error;}
            }
            QSaveFile file(arguments[3]);file.setDirectWriteFallback(false);auto bytes=QJsonDocument(result).toJson();
            bool saved=!cad::io::sameFile(arguments[2],arguments[3])&&file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size()&&!cad::io::sameFile(arguments[2],arguments[3])&&file.commit();
            app.exit(error.isEmpty()&&saved?0:1);
        };
        QObject::connect(&window,&cad::ui::MainWindow::fileOpened,&app,[&](QString){QTimer::singleShot(200,&app,[&]{report({});});});
        QObject::connect(&window,&cad::ui::MainWindow::fileOpenFailed,&app,[&](QString error){report(error);});
        QTimer::singleShot(150000,&app,[&]{report("打开检查超时。");});
        // Run after the event loop starts so synchronous failures can exit it.
        QTimer::singleShot(0,&window,[&window,&arguments]{window.openPath(arguments[2]);});
        return app.exec();
    }
    if(arguments.size()==3&&arguments[1]=="--screenshot")QTimer::singleShot(300,&app,[&]{
        if(!window.grab().save(arguments[2])){QTextStream(stderr)<<"无法保存截图："<<arguments[2]<<Qt::endl;app.exit(1);}
        else app.quit();
    });
    else if(arguments.contains("--smoke-test"))QTimer::singleShot(800,&app,&QApplication::quit);
    else if(arguments.size()>1)window.openPath(arguments[1]);
    if(!arguments.contains("--smoke-test")&&!arguments.contains("--screenshot")) {
        window.showRecoveryDialog(true);
        window.showStartupTutorial(true);
    }
    return app.exec();
}
