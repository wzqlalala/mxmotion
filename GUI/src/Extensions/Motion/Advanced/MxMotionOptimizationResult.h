#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QVector3D>
#include <QVector>
#include <QPointF>
#include <vector>
#include <array>

class QWidget;

namespace MxMotionUi {
struct OptEvalMetrics
{
    bool feasible = false,calculated=false,rotation=false,hasTransmission=false,hasActuator=false,hasPathError=false;
    QString issue,measurementRange;
    double objective = 1.0e100,searchCost=1.e100;
    double timeMin=0,peakTorqueNmm=0,peakPowerW=0;
    double peakReactionForce = 0.0;
    double peakComAccelMmS2 = 0.0;
    double actuatorRange = 0.0;
    double minTransmissionDeg = 0.0;
    double minSingularValue = 0.0;
    double trajectoryRmseMm = 0.0;
    double peakActuatorEffort = 0.0;
    double effortMarginPct = 0.0;
    double powerMarginPct = 0.0;
    double strokeMarginPct = 0.0;
    bool hasVibration = false;
    double vibBandPeakDb = -6.0;
    double vibPeakFreqHz = 0.0;
    double vibFirstNatFreqHz = 0.0;
    std::vector<double> vibFreqHz;
    std::vector<double> vibMagDb;
    QVector<QVector3D> simulatedPathMm;
    QString sensorUnit;
    double sensorMin=0.,sensorMax=0.,minClearanceMm=0.;
    bool clearance=false,hasSensor=false;
    QVector<QPointF> samples;
    // 进度、时间、实测三坐标、目标三坐标，按双精度保留。
    std::vector<std::array<double,8>> matchedPath;
    std::vector<std::array<double,4>> timedPath;
};

struct OptIterRecord
{
    int iteration = 0;
    int evalCount = 1;
    double objectiveValue = 0.0;
    double minTransmissionDeg = 60.0;
    double minSingularValue = 0.4;
    double trajectoryRmseMm = 0.0;
};

// 写回前必须核对当前模型和寻优设置，并全程复算候选。
struct OptimizationResult {
    OptEvalMetrics baseline,candidate;
    QVector<double> initialValues,values;
    QVector<OptIterRecord> history;
    QJsonArray variables,trials;
    QString title,modelHash,settingsHash,assemblyHash,curveTitle;
    int evaluations=0;
    bool cancelled=false,applied=false;
    QJsonObject toJson() const;
    bool load(const QJsonObject& json);
    QString summary() const;
    bool writeCsv(const QString& path,QString& error) const;
};

QString optimizationModelHash(const QJsonObject& document);
QString optimizationSettingsHash(QJsonObject settings);
QWidget* optimizationTrials(const OptimizationResult& result,QWidget* parent);
QWidget* optimizationComparison(const OptimizationResult& result,QWidget* parent,
    const QJsonObject& settings={},bool historical=false,bool initialOnly=false);
} // namespace MxMotionUi
