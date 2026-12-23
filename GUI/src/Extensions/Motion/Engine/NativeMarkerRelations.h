#pragma once
#include "RigidMotion.h"
#include <functional>
namespace MotionOcc {
class NativeMotionSystem;
struct NativeMotionDocument;

class MarkerRelationHistory {
public:
    MarkerRelationHistory(NativeMotionSystem& system,const NativeMotionDocument& doc);
    void sample();
    void finish(RigidResult& result);
private:
    std::vector<ResultChannel> channels;
    std::vector<std::function<void(std::vector<ResultChannel>&)>> readers;
};

// 场力随普通力元装配。定长约束需要先取得已经装配的刚体和两端标记点。
void prepareMarkerFields(NativeMotionSystem& system,const NativeMotionDocument& document);
void installDistanceConstraints(NativeMotionSystem& system,const NativeMotionDocument& document);
}
