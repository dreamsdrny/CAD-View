#include "io/DxfAdapter.h"
#include <QCoreApplication>
#include <cstdio>
#include <exception>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    if(app.arguments().size()!=3)return 2;
    try {
        auto document=cad::io::DxfAdapter::read(app.arguments()[1]);
        cad::io::DxfAdapter::write(document,app.arguments()[2]);
        return 0;
    } catch(const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
}
