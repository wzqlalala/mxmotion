#ifndef MOTION_COMPOSITE_INERTIA_H
#define MOTION_COMPOSITE_INERTIA_H

#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"
#include "motion/core/Matrix33.h"
#include "motion/core/Frame.h"

namespace motion {
namespace utils {

/// 工具函数 class for calculating inertia properties of a composite body.
/// A composite body is a collection of sub-components, each specified through
/// its mass, a centroidal frame, and its inertia tensor (w.r.t. the centroidal frame).
/// New sub-components can be included in the composite body and optionally
/// marked as "voids" (holes), by specifying:
/// - the mass of the sub-component
/// - a sub-component centroidal frame, relative to the composite reference frame;
///   the location of this frame represents the sub-component COM location
/// - the sub-component inertia tensor w.r.t. its centroidal frame

class MotionApi CompositeInertia {
  public:
    CompositeInertia();

    /// 获取 composite mass.
    double GetMass() const { return m_mass; }

    /// 获取 location of the COM.
    const MotionVector<>& GetCOM() const { return m_com; }

    /// 获取 inertia tensor w.r.t. a centroidal frame.
    /// The return 3x3 symmetric matrix represents the inertia tensor with respect to a
    /// centroidal frame of the composite, aligned with the axes of the reference frame.
    MotionMatrix33<> GetInertia() const;

    /// 获取 inertia tensor w.r.t. the reference frame.
    const MotionMatrix33<>& GetInertiaReference() const { return m_inertia; }

    /// Include sub-component inertia properties.
    /// Update the inertia properties of the composite object with the specified
    /// mass and inertia of a sub-component. A sub-component is
    void AddComponent(const MotionFrame<>& frame,       ///< centroidal frame of sub-component (relative to reference frame)
                      double mass,                  ///< mass of sub-component
                      const MotionMatrix33<>& inertia,  ///< sub-component inertia tensor w.r.t. its centroidal frame
                      bool is_void = false          ///< indicate if sub-component represents a material void
                      );

    /// 工具函数 function for calculating an inertia shift matrix from a given vector.
    /// This matrix is used when applying the parallel axis theorem.
    static MotionMatrix33<> InertiaShiftMatrix(const MotionVector<>& v);

  private:
    MotionMatrix33<> m_inertia;  ///< inertia tensor w.r.t reference frame
    MotionVector<> m_com;        ///< location of COM (relative to reference frame)
    double m_mass;           ///< mass of composite body
};

}  // end namespace utils
}  // end namespace motion

#endif
