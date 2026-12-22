#pragma once
#include "NativeMeasurements.h"
#include <QSet>
#include <map>

namespace MotionOcc {
// 迭代中可以多次读取测量；只在同一输出时刻的各通道都有效后，才向界面、延迟输入和最终结果提交。
class NativeMeasurementRecorder {
public:
    explicit NativeMeasurementRecorder(const NativeMotionDocument& doc);
    NativeMeasurementRecorder(const NativeMeasurementRecorder&)=delete;
    void append(NativeMotionSystem& system);
    std::size_t size() const {return count;}
    // 既有回调只接收原有标量和矢量读数。
    std::vector<ResultChannel> channels;
    std::vector<ResultChannel> rulers;
    MeasurementFrame snapshot(const NativeMotionInput& input,const NativeMotionSystem& system,double time) const;
private:
    struct Source {
        NativeMeasure spec;
        int ruler=-1;
        motion::measure::DistanceSegment segment;
        QString name;
        bool angle=false;
        NativeMeasureFormula formula;
        std::vector<std::string> live;
        std::vector<double> staged;
    };
    // 仅在界面需要刷新时，从刚提交的历史记录读取关注的运动学分量。
    bool trackKinematic(const QString& source,int id,const QString& field);
    void appendKinematics(const NativeMotionSystem& system,MeasurementFrame& frame,bool anchors) const;
    std::map<std::pair<QString,int>,QSet<QString>> motionFields;
    std::size_t count=0;
    std::vector<Source> sources;
    std::vector<NativeMeasure> watched;
    std::map<int,double> acceptedAngles;
    motion::measure::View recorded;
};
}
