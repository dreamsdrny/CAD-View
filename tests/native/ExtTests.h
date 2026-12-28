#pragma once
#include <QtTest>

class ExtTests : public QObject {
    Q_OBJECT
private slots:
    void selfTestAllPass();
    void booleanUnionDifferenceIntersection();
    void breakLengthenAlign();
    void aiHelpersOffline();
    void pluginRegistryAndScript();
    void stretchWindowAndMatchProp();
    void blockDefineInsertAndDxf();
    void xrefLayerLockAndDetach();
};