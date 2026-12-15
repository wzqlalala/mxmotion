#pragma once

#include <vector>

#include "motion/physics/Body.h"
#include "motion/assets/BoxShape.h"

#include "motion/distributed/ApiDistributed.h"
#include "motion/collision/CollisionModelMotion.h"
#include "motion/multicore/physics/SystemMulticore.h"

namespace motion {

/// @addtogroup distributed_collision
/// @{

/// 工具函数 class for specifying a collision boundary composed of multiple semi-planes.
class MOTION_DISTR_API MotionBoundary : public MotionSystem::CustomCollisionCallback {
  public:
    MotionBoundary(std::shared_ptr<MotionBody> body, std::shared_ptr<MotionMaterialSurfaceSMC> material);
    ~MotionBoundary() {}

    /// Add a collision plane with finite extent and return the plane ID.
    /// The plane normal is in the Z-direction of the given frame.
    void AddPlane(const MotionFrame<>& frame,     ///< plane reference frame, relative to associated body
                  const MotionVector2<>& lengths  ///< X-Y extent
    );

    /// Update all collision planes.  
    /// This function should be called if the position of the associated body is modified.
    void Update();

    /// Override the position of the specified collision plane.
    void UpdatePlane(size_t id,              ///< plane index
                     const MotionFrame<>& frame  ///< plane reference frame, relative to associated body
    );

    /// Override the X-Y extent of the specified collision plane.
    void UpdatePlane(size_t id,                  ///< plane index
                     const MotionVector2<>& lengths  ///< X-Y extent
    );

    /// Add 可视化 for the specified plane.
    void AddVisualization(size_t id,        ///< plane indes
                          double thickness  ///< 可视化 thickness
    );

    /// Add 可视化 for all existing planes.
    void AddVisualization(double thickness  ///< 可视化 thickness
    );

    /// 返回 current number of collisions.
    int GetNContacts() const { return m_crt_count; }

    /// 返回 associated body.
    std::shared_ptr<MotionBody> GetBody() const { return m_body; }

  private:
    struct Plane {
        Plane(const MotionFrame<>& frame_loc, const MotionFrame<>& frame, const MotionVector2<>& lengths);
        MotionFrame<> m_frame_loc;                  ///< plane coordinate frame, relative to associated body
        MotionFrame<> m_frame;                      ///< plane coordinate frame, expressed in global (Z axis defines normal)
        MotionVector2<> m_hlen;                     ///< half-extents in X and Y directions
        MotionVector<> m_normal;                    ///< cached plane normal, expressed in global
        std::shared_ptr<MotionBoxShape> m_vis_box;  ///< 可视化 box
    };

    virtual void OnCustomCollision(MotionSystem* system) override;

    void CheckSphere(collision::MotionCollisionModel* model,
                     std::shared_ptr<MotionMaterialSurface> material,
                     const MotionVector<>& center,
                     double radius);
    void CheckSpherePlane(collision::MotionCollisionModel* model,
                          std::shared_ptr<MotionMaterialSurface> material,
                          const MotionVector<>& center,
                          double radius,
                          const Plane& plane);

    void CheckBox(collision::MotionCollisionModel* model,
                  std::shared_ptr<MotionMaterialSurface> material,
                  const MotionFrame<>& frame,
                  const MotionVector<>& size);
    void CheckBoxPlane(collision::MotionCollisionModel* model,
                       std::shared_ptr<MotionMaterialSurface> material,
                       const MotionFrame<>& frame,
                       const MotionVector<>& size,
                       const Plane& plane);

    std::shared_ptr<MotionBody> m_body;                    ///< body to which boundary is attached
    std::shared_ptr<MotionMaterialSurfaceSMC> m_material;  ///< contact material for the boundary planes
    std::vector<Plane> m_planes;                       ///< list of boundary planes

    int m_crt_count;
};
/// @} distributed_collision

}  // end namespace motion
