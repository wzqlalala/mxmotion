#pragma once
#include "NativeMotionDocument.h"
#include "RigidMotion.h"

namespace MotionOcc {
// 任意刚体点用相对质心的随体坐标。标记点和铰点优先使用已记录的位置，保留柔性体接口的实际运动。
struct PointTrack {
    int body=-1;
    Vector3d localMm{};
    int marker=-1;
    int joint=-1;
    int relativeTo=-1;
};
struct PathSample {
    double seconds=0;
    Vector3d positionMm{};
};
bool samplePointPath(const RigidResult& result,const PointTrack& request,
                     std::vector<PathSample>& path,QString& error);

struct StudyActuator {
    QString kind;
    int id=-1;
    bool rotational=false;
    double range=0;           // 平移 mm，转动 °
    double peakEffort=0;      // 平移 N，转动 N·m
    double peakPowerW=0;
};
struct StudyRequest {
    int jointA=-1,jointB=-1,jointO4=-1;
    bool transmission=false;
    double minAngleDeg=0,minSigma=0;
    PointTrack tracked;
    bool track=false;
    std::vector<PathSample> target; // seconds 存放归一化进度 [0,1]
    double maxRmseMm=-1;
    std::vector<StudyActuator> actuators;
    int sensor=-1;
    double sensorMin=0,sensorMax=0;
    bool boundSensor=false;
    bool avoidSphere=false;
    Vector3d obstacleCenterMm{};
    double exclusionRadiusMm=0;
};
struct StudyMetrics {
    double peakReactionN=0,peakReactionNmm=0,peakAccelMmS2=0;
    bool hasForce=false,hasTorque=false,hasAccel=false;
    double minTransmissionDeg=0,minSigma=0,minTime=0,rmseMm=0;
    std::vector<double> transmissionDeg;
    std::vector<PathSample> path;
    // Full-precision interpolation at each requested progress, also used for the reported residuals.
    std::vector<PathSample> atTarget;
    std::vector<StudyActuator> actuators;
    double sensorMin=0,sensorMax=0,minClearanceMm=0;
    QString sensorUnit;
    QStringList violations;
    double violation=0;
    bool feasible() const {return violations.isEmpty();}
};
// 已完成的候选才可参加比较。若越界，保留具体指标与原因供搜索和诊断使用。
bool analyzeKinematicStudy(const NativeMotionDocument& doc,const RigidResult& result,
                           const StudyRequest& request,StudyMetrics& output,QString& error);
// 原生九列点轨迹仅接受世界系。保留此标记可防止重新打开设置后误用随体参考系。
bool parseStudyTargets(const QByteArray& csv,std::vector<PathSample>& target,QString& error,bool* worldOnly=nullptr);
}
