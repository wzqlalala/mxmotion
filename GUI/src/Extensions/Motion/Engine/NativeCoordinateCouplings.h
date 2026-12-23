#pragma once
#include "RigidMotion.h"
#include <functional>

namespace MotionOcc {
class NativeMotionSystem;
struct NativeMotionDocument;

void installCoordinateCouplings(NativeMotionSystem& system,const NativeMotionDocument& doc);
void registerCoordinateCouplings(NativeMotionSystem& system,const NativeMotionDocument& doc,
    std::vector<ResultChannel>& channels,
    std::vector<std::function<void(std::vector<ResultChannel>&)>>& readers);
}
