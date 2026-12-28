#pragma once
#include "engineering/Panelization.h"
#include <QJsonObject>

namespace cad::ui {
// Refactor item 3: canonical panel-process parameter model. The dialog binds its
// ~40 input widgets to this struct (readPanelParams / writePanelParams) instead of
// scattering widget reads across options()/applyMaterial. Serialisable for templates.
struct PanelParams {
    int rows=2,columns=2,rotation=0,precision=3;
    bool fixedPanel=false,fitCount=false,explicitPitch=false,alternateRows=false,alternateColumns=false;
    bool rails=true,railLeft=true,railRight=true,railTop=true,railBottom=true;
    bool mirrorX=false,mirrorY=false,automaticBridges=true,bridgeWaist=false,auxAutoAvoid=false;
    double panelWidth=200,panelHeight=150,gapX=2,gapY=2,pitchX=70,pitchY=25,rowOffset=0,minimumGap=0.2;
    double left=5,right=5,bottom=5,top=5,railWidth=3,railClearance=2,bridgeWidth=1,tolerance=0.001,frameRadius=0;

    void into(engineering::panel::Options& o)const{
        o.rows=rows;o.columns=columns;o.rotation=rotation;o.precision=precision;
        o.fixedPanel=fixedPanel;o.fitCount=fitCount;o.explicitPitch=explicitPitch;o.alternateRows=alternateRows;o.alternateColumns=alternateColumns;
        o.rails=rails;o.railLeft=railLeft;o.railRight=railRight;o.railTop=railTop;o.railBottom=railBottom;
        o.mirrorX=mirrorX;o.mirrorY=mirrorY;o.automaticBridges=automaticBridges;o.bridgeWaist=bridgeWaist;o.auxAutoAvoid=auxAutoAvoid;
        o.panelWidth=panelWidth;o.panelHeight=panelHeight;o.gapX=gapX;o.gapY=gapY;o.pitchX=pitchX;o.pitchY=pitchY;o.rowOffset=rowOffset;o.minimumGap=minimumGap;
        o.left=left;o.right=right;o.bottom=bottom;o.top=top;o.railWidth=railWidth;o.railClearance=railClearance;o.bridgeWidth=bridgeWidth;o.tolerance=tolerance;o.frameRadius=frameRadius;
    }
    static PanelParams fromOptions(const engineering::panel::Options& o){
        PanelParams p;
        p.rows=o.rows;p.columns=o.columns;p.rotation=o.rotation;p.precision=o.precision;
        p.fixedPanel=o.fixedPanel;p.fitCount=o.fitCount;p.explicitPitch=o.explicitPitch;p.alternateRows=o.alternateRows;p.alternateColumns=o.alternateColumns;
        p.rails=o.rails;p.railLeft=o.railLeft;p.railRight=o.railRight;p.railTop=o.railTop;p.railBottom=o.railBottom;
        p.mirrorX=o.mirrorX;p.mirrorY=o.mirrorY;p.automaticBridges=o.automaticBridges;p.bridgeWaist=o.bridgeWaist;p.auxAutoAvoid=o.auxAutoAvoid;
        p.panelWidth=o.panelWidth;p.panelHeight=o.panelHeight;p.gapX=o.gapX;p.gapY=o.gapY;p.pitchX=o.pitchX;p.pitchY=o.pitchY;p.rowOffset=o.rowOffset;p.minimumGap=o.minimumGap;
        p.left=o.left;p.right=o.right;p.bottom=o.bottom;p.top=o.top;p.railWidth=o.railWidth;p.railClearance=o.railClearance;p.bridgeWidth=o.bridgeWidth;p.tolerance=o.tolerance;p.frameRadius=o.frameRadius;
        return p;
    }
    QJsonObject toJson()const{
        QJsonObject j;
        j["rows"]=rows;j["columns"]=columns;j["rotation"]=rotation;j["precision"]=precision;
        j["fixedPanel"]=fixedPanel;j["fitCount"]=fitCount;j["explicitPitch"]=explicitPitch;j["alternateRows"]=alternateRows;j["alternateColumns"]=alternateColumns;
        j["rails"]=rails;j["railLeft"]=railLeft;j["railRight"]=railRight;j["railTop"]=railTop;j["railBottom"]=railBottom;
        j["mirrorX"]=mirrorX;j["mirrorY"]=mirrorY;j["automaticBridges"]=automaticBridges;j["bridgeWaist"]=bridgeWaist;j["auxAutoAvoid"]=auxAutoAvoid;
        j["panelWidth"]=panelWidth;j["panelHeight"]=panelHeight;j["gapX"]=gapX;j["gapY"]=gapY;j["pitchX"]=pitchX;j["pitchY"]=pitchY;j["rowOffset"]=rowOffset;j["minimumGap"]=minimumGap;
        j["left"]=left;j["right"]=right;j["bottom"]=bottom;j["top"]=top;j["railWidth"]=railWidth;j["railClearance"]=railClearance;j["bridgeWidth"]=bridgeWidth;j["tolerance"]=tolerance;j["frameRadius"]=frameRadius;
        return j;
    }
    static PanelParams fromJson(const QJsonObject& j){
        PanelParams p;
        p.rows=j["rows"].toInt(2);p.columns=j["columns"].toInt(2);p.rotation=j["rotation"].toInt(0);p.precision=j["precision"].toInt(3);
        p.fixedPanel=j["fixedPanel"].toBool();p.fitCount=j["fitCount"].toBool();p.explicitPitch=j["explicitPitch"].toBool();p.alternateRows=j["alternateRows"].toBool();p.alternateColumns=j["alternateColumns"].toBool();
        p.rails=j["rails"].toBool(true);p.railLeft=j["railLeft"].toBool(true);p.railRight=j["railRight"].toBool(true);p.railTop=j["railTop"].toBool(true);p.railBottom=j["railBottom"].toBool(true);
        p.mirrorX=j["mirrorX"].toBool();p.mirrorY=j["mirrorY"].toBool();p.automaticBridges=j["automaticBridges"].toBool(true);p.bridgeWaist=j["bridgeWaist"].toBool();p.auxAutoAvoid=j["auxAutoAvoid"].toBool();
        p.panelWidth=j["panelWidth"].toDouble(200);p.panelHeight=j["panelHeight"].toDouble(150);p.gapX=j["gapX"].toDouble(2);p.gapY=j["gapY"].toDouble(2);p.pitchX=j["pitchX"].toDouble(70);p.pitchY=j["pitchY"].toDouble(25);p.rowOffset=j["rowOffset"].toDouble(0);p.minimumGap=j["minimumGap"].toDouble(0.2);
        p.left=j["left"].toDouble(5);p.right=j["right"].toDouble(5);p.bottom=j["bottom"].toDouble(5);p.top=j["top"].toDouble(5);p.railWidth=j["railWidth"].toDouble(3);p.railClearance=j["railClearance"].toDouble(2);p.bridgeWidth=j["bridgeWidth"].toDouble(1);p.tolerance=j["tolerance"].toDouble(0.001);p.frameRadius=j["frameRadius"].toDouble(0);
        return p;
    }
};
}