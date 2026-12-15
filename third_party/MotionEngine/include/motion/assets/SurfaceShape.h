#ifndef MOTION_SURFACESHAPE_H
#define MOTION_SURFACESHAPE_H

#include "motion/assets/VisualShape.h"
#include "motion/geometry/Surface.h"

namespace motion {

/// 类： referencing a MotionSurface u,v, parametric surface that can be visualized in some way.
class MotionApi MotionSurfaceShape : public MotionVisualShape {
  public:
    MotionSurfaceShape() : wireframe(false), resolution_U(5), resolution_V(5) {}

    MotionSurfaceShape(std::shared_ptr<geometry::MotionSurface> msurf)
        : gsurface(msurf), wireframe(false), resolution_U(5), resolution_V(5) {}

    ~MotionSurfaceShape() {}

    /// 获取 surface  geometry.
    std::shared_ptr<geometry::MotionSurface> GetSurfaceGeometry() { return gsurface; }

    /// 设置 surface geometry.
    void SetSurfaceGeometry(std::shared_ptr<geometry::MotionSurface> ms) { gsurface = ms; }

    /// Tell if showing only UV isolines.
    bool IsWireframe() const { return wireframe; }

    /// Set if using only isolines.
    void SetWireframe(bool mw) { wireframe = mw; }

    /// Subdivision density for tesselation.
    int GetResolutionU() { return resolution_U; }

    /// Subdivision density for tesselation.
    int GetResolutionV() { return resolution_V; }

    /// Set u- subdivision density for tesselation.
    void SetResolutionU(int mr) { resolution_U = mr; }

    /// Set v- subdivision density for tesselation.
    void SetResolutionV(int mr) { resolution_V = mr; }

    /// Set subdivision density for tesselation (both for u and v).
    void SetResolution(int mr) {
        resolution_U = mr;
        resolution_V = mr;
    }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::shared_ptr<geometry::MotionSurface> gsurface;

    bool wireframe;
    int resolution_U;
    int resolution_V;
};

MOTION_CLASS_VERSION(MotionSurfaceShape, 0)

}  // end namespace motion

#endif
