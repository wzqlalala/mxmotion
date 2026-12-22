#pragma once
#include "Engine/NativeKinematicStudy.h"
#include <TopoDS_Shape.hxx>
#include <functional>
#include <array>
#include <cstdint>
#include <QStringList>

namespace MxGeo {class MxAssemblyDocument;}
namespace MxMotionCore {
struct PathOptions {
    size_t first=0,last=size_t(-1);
    int stride=1;
    bool fitArcs=true;
    double fitToleranceMm=.01;
};
struct PathGeometry {
    TopoDS_Shape shape;
    std::vector<MotionOcc::PathSample> points;
    std::vector<size_t> frames;
    int arcs=0,segments=0;
    double maxFitErrorMm=0;
    QString runId,source,reference;
    bool partial=false;
};
bool buildMotionPath(const MotionOcc::RigidResult& result,const MotionOcc::PointTrack& track,
                     const PathOptions& options,PathGeometry& out,QString& error);
bool refitMotionPath(PathGeometry& out,const PathOptions& options,QString& error);
bool exportPathCsv(const PathGeometry& path,const QString& file,QString& error);
bool writeMotionStep(const TopoDS_Shape& shape,const QString& file,QString& error);
bool readMotionStep(const QString& file,TopoDS_Shape& shape,QString& error,bool checkAssembly=true);

// 从装配的初始姿态取几何，扣除参考质心。包络、距离与测点共用随体坐标。
bool bodyLocalShape(const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& doc,
                    int body,MotionOcc::Vector3d centerMm,TopoDS_Shape& local,QString& error);
struct SweepOptions {
    int body=-1,reference=-1;
    size_t first=0,last=size_t(-1);
    double cellMm=5.,safetyMm=0.;
    // 仅在整段运动上界不超过一格时合并相邻帧。干涉复核始终保留原始结果帧。
    int maxStride=1;
    bool skipStationary=false,closeContacts=false;
    TopoDS_Shape obstacle;
    // 零表示使用指定边长，否则按实际参与包络的刚体最大边长换算。
    double cellRatio=0.;
};
struct SweepSource {
    int body=-1;
    TopoDS_Shape local;
    QString name;
};
struct SweepPose {
    int body=-1;
    size_t first=0,last=0;
    double seconds=0;
    MotionOcc::Vector3d centerMm{};
    std::array<double,4> rotationWxyz{};
    bool interpolated=false;
};
// 线缆在采样时刻的真实截面中心。不可给变形体套用一个刚体姿态。
struct CableSweepSample {
    size_t first=0,last=0;
    double seconds=0.,paddingMm=0.;
    std::vector<MotionOcc::Vector3d> nodes;
};
struct SweepResult {
    TopoDS_Shape shape;
    size_t poses=0,boxes=0,voxels=0,skippedFrames=0;
    double firstTime=0,lastTime=0,chordMm=0,stepBoundMm=0,volumeMm3=0,cellMm=0,safetyMm=0;
    size_t edgeContacts=0,cornerContacts=0,filledCells=0;
    int reference=-1,witnessBody=-1;
    bool partial=false,checked=false,possible=false,intersection=false;
    double witnessTime=0;
    QString notes,runId;
    QStringList included,skipped;
    std::vector<SweepPose> samples;
    int cableId=-1;
    double cableDiameterMm=0.;
    double cableVisualDiameterMm=0.; // 指定检查外径时，同时保存网格显示尺寸。
    bool cableCircumscribed=false;
    std::vector<CableSweepSample> cableSamples;
    // 非重叠整数网格块。辅助几何可独立还原，不必在工程中嵌入三角网格或内核对象。
    std::vector<std::array<int,6>> blocks;
    // 外边界，不含相邻实体的内部贴合面。每片四边形从实体外侧观察逆时针。
    std::vector<MotionOcc::Vector3d> vertices;
    std::vector<std::array<uint32_t,4>> quads;
    // 直接使用网格判定出的接触位置。axis 为共棱的正方向，-1 表示仅角点接触。
    struct Contact {uint32_t vertex;int axis;};
    std::vector<Contact> contacts;
};
using GeometryProgress=std::function<bool(int)>;
bool restoreMotionSweep(SweepResult& out,bool makeSolid,QString& error,const GeometryProgress& progress={});
// 线缆按求解时的截面尺寸确定，cellRatio 为截面直径的分数。
bool buildCableSweep(const MotionOcc::RigidResult& result,const MotionOcc::NativeMotionDocument& document,
                     int cable,const SweepOptions& options,SweepResult& out,QString& error,
                     const GeometryProgress& progress={});
enum class SweepFile { Stl,SurfaceCsv,PoseCsv,ContactCsv };
bool exportSweepFile(const SweepResult& sweep,const QString& file,SweepFile format,QString& error,
                     const GeometryProgress& progress={});
bool buildMotionSweep(const std::vector<SweepSource>& sources,const MotionOcc::RigidResult& result,
                      const SweepOptions& options,SweepResult& out,QString& error,
                      const GeometryProgress& progress={});
bool buildMotionSweep(const TopoDS_Shape& bodyLocal,const MotionOcc::RigidResult& result,
                      const SweepOptions& options,SweepResult& out,QString& error,
                      const GeometryProgress& progress={});
}
