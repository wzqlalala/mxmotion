#pragma once
#include "Data/VehicleModelStore.h"
#include "MxPluginSdk/MxBodyLoadSdk.h"

#include <QJsonArray>
#include <QPointF>

namespace MxVehiclePlugin {
using LoadField=MxPluginSdk::BodyLoadField;

QJsonObject defaultTireParameters(bool detailed);
QJsonObject defaultRoadParameters();
bool readTireFile(const QString& path, VehicleEntity& tire, QString& error);
bool writeTireFile(const QString& path, const VehicleEntity& tire, QString& error);
bool readRoadFile(const QString& path,VehicleEntity& road,QString& error);
bool readTireCurve(const QString& path,const QString& sweep,const QString& output,QJsonArray& rows,QString& error);
bool inspectRoad(const VehicleEntity& road,QString& error);
struct RoadSample {
    double station=0,lateral=0,height=0;
    MxPluginSdk::Vec3 point{},normal{};
};
struct RoadSurface {
    int columns=0;
    bool reduced=false;
    QVector<RoadSample> nodes;
    bool exportCsv(const QString& path,QString& error) const;
};
// 预览和导出通过同一接地函数计算。文件模式导出原始节点，不按画布采样间隔取舍。
bool sampleRoad(const VehicleEntity& road,bool preview,RoadSurface& out,QString& error);

bool inspectTire(const VehicleEntity& tire,const QVector<VehicleEntity>& rows,QString& error);

// 当前草稿初始姿态的零速度响应。由轮胎载荷律直接填充，避免界面另算一套接触条件。
struct TireFootprint {
    double radiusMm=0,clearanceMm=0,normalN=0,camberDeg=0;
    double forwardCosine=1;
    MxPluginSdk::Vec3 contact{},normal{},forward{};
};
bool tireFootprint(const VehicleEntity& tire,const QVector<VehicleEntity>& rows,TireFootprint& result,QString& error);

struct TireTest {
    QString sweep="Compression"; // Compression / Steering / SlipAngle / Twist / SlipRatio
    double from=0,to=25;
    int samples=51;
    double deflectionMm=10,normalLoadN=0; // 大于零时由静态垂向曲线反求压缩量
    double speedKmh=30,camberDeg=0,stationMm=0,lateralMm=0;
    QString output="Fz";
    QJsonArray reference;
    double fitFrom=0,fitTo=10;
    QJsonObject json() const;
    static TireTest read(const QJsonObject& json);
};

struct TireTestResult {
    QVector<LoadField> fields;
    QVector<double> x;
    QVector<QVector<double>> samples;
    int outputIndex=-1,comparisonCount=0,fitCount=0;
    double rmse=0,maxError=0,slope=0,intercept=0;
    double referenceSlope=0;
    int referenceFitCount=0;
    QString description;
    bool exportCsv(const QString& file,const TireTest& test,QString& error) const;
};
QString tireCurveHeader(const QString& mode,const QString& variable);
QString tireSweepHeader(const QString& sweep);
const QVector<LoadField>& tireFields();
bool runTireTest(const VehicleEntity& tire,const QVector<VehicleEntity>& all,const TireTest& input,
                 TireTestResult& result,QString& error);
bool fitTireParameter(const TireTest& test,const TireTestResult& result,VehicleEntity& tire,QString& error);

class TireLoadProvider final :public MxPluginSdk::IBodyLoadProvider {
public:
    QString sectionKey() const override { return "vehicle"; }
    QJsonObject physicalInputs(const QJsonObject& section) const override;
    bool prepare(const QJsonObject&,bool,QVector<MxPluginSdk::BodyLoadDefinition>&,QString&) const override;
};
}
