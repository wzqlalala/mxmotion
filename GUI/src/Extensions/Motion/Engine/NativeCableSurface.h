#pragma once

#include "NativeMotionGeometry.h"
#include "motion/fea/CableContactSurface.h"

namespace MotionOcc {
struct NativeCableSurface : motion::fea::CableContactSurface {
    explicit NativeCableSurface(const NativeTriangleMesh& mesh) : CableContactSurface(mesh.nodes,mesh.triangles) {}
};
} // namespace MotionOcc
