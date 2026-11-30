#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QThread>

// Contract stub only: this checks process arguments, not real DWG compatibility.
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);auto args=app.arguments();
    if(args.size()!=8||args[3]!="ACAD2018"||args[5]!="0"||args[6]!="1")return 10;
    if(args[7]!="drawing.dwg"&&args[7]!="drawing.dxf")return 11;
    QDir input(args[1]);auto files=input.entryList(QDir::Files);
    if(files.size()!=1||files.first()!=args[7])return 12;
    QFile file(input.filePath(args[7]));if(!file.open(QIODevice::ReadOnly))return 13;
    auto bytes=file.readAll();if(bytes.startsWith("AC1032\n"))bytes.remove(0,7);
    if(bytes=="FAIL"||bytes=="FAIL_ODA_OK_READER")return 17;
    if(bytes=="WAIT"){QThread::sleep(10);return 0;}
    QFile output(QDir(args[2]).filePath("drawing."+args[4].toLower()));
    if(!output.open(QIODevice::WriteOnly))return 14;
    if(bytes=="EMPTY")return 0;
    if(bytes=="BAD_DWG")return output.write("not-a-dwg")==9?0:15;
    if(args[4]=="DWG")bytes.prepend("AC1032\n");
    return output.write(bytes)==bytes.size()?0:15;
}
