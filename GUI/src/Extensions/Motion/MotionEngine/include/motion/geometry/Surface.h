#ifndef MOTION_C_SURFACE_H
#define MOTION_C_SURFACE_H

#include <cmath>

#include "motion/core/FilePS.h"
#include "motion/geometry/Geometry.h"

namespace motion {
namespace geometry {

/// 基类 for all geometric objects representing bi-parametric surfaces in 3D space.
/// This is the base for all U,V-parametric object, implementing Evaluate()
/// that returns a point as a function of two U,V parameters.
class MotionApi MotionSurface : public MotionGeometry {
  protected:
    // bool closed_U;
    bool wireframe;

  public:
    MotionSurface() : wireframe(false) {}
    MotionSurface(const MotionSurface& source);
    virtual ~MotionSurface() {}

    /// "Virtual" copy constructor (covariant return type).
    // virtual MotionSurface* Clone() const override { }

    /// Evaluates a point on the surface, given parametric coordinates U,V.
    /// Parameters U and V always work in 0..1 range.
    /// Computed value goes into the 'pos' reference.
    /// It must be implemented by inherited classes.
    virtual void Evaluate(MotionVector<>& pos, const double parU, const double parV) const = 0;

    /// Evaluates a normal versor, given parametric coordinates U,V.
    /// Parameters U,V always work in 0..1 range.
    /// Computed value (normalized) goes into the 'pos' reference.
    /// It could be overridden by inherited classes if a precise solution is
    /// known (otherwise it defaults to 数值 BDF using the Evaluate()
    /// function).
    virtual void Normal(MotionVector<>& dir, const double parU, const double parV) const;

    /// Tell if the surface is closed (periodic) on U
    virtual bool Get_closed_U() const { return false; }

    /// Tell if the surface is closed (periodic) on V
    virtual bool Get_closed_V() const { return false; }

    /// This is a surface, so manifold dimension=2
    virtual int GetManifoldDimension() const override { return 2; }

    /// Tell if the 可视化 is done only as UV isolines
    bool IsWireframe() { return wireframe; }
    /// Set if the 可视化 is done only as UV isolines
    void SetWireframe(bool mw) { wireframe = mw; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionSurface, 0)

}  // end namespace motion

#endif
