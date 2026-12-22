#pragma once
#include "NativeMeasurements.h"
#include "NativeKinematicChannels.h"

namespace MotionOcc {
// 迭代中可以多次读取测量；只在同一输出时刻的各通道都有效后，才向界面、延迟输入和最终结果提交。
class NativeMeasurementRecorder {
public:
    explicit NativeMeasurementRecorder(const NativeMotionDocument& doc);
    NativeMeasurementRecorder(const NativeMeasurementRecorder&)=delete;
    void append(NativeMotionSystem& system);
    std::size_t size() const {return count;}
    // Existing solver callbacks receive the original scalar/vector readings only.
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
    std::size_t count=0;
    std::vector<Source> sources;
    struct StateWatch {
        QString kind;
        int id;
        const KinematicField* field;
        bool second;
    };
    std::vector<StateWatch> states;
    std::map<int,double> jointAngles;
    std::vector<NativeMeasure> watched;
    motion::measure::View recorded;
};
}
