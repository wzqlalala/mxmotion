#pragma once
namespace MotionOcc {
class NativeMotionSystem;
struct NativeMotionDocument;
struct RigidResult;
void appendPlantOutputs(const NativeMotionSystem& system,const NativeMotionDocument& document,RigidResult& result);
}
