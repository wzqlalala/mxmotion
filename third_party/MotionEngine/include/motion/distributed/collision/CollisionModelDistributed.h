#pragma once

#include "motion/distributed/ApiDistributed.h"

#include "motion/collision/CollisionModelMotion.h"

namespace motion {
namespace collision {

/// @addtogroup distributed_collision
/// @{

/// This class adds the ability to track the axis-aligned bounding box for the entire model
/// so that an entire body can be classified by which sub-domains it intersects.
class MOTION_DISTR_API MotionCollisionModelDistributed : public MotionCollisionModelMotion {
  public:
    MotionCollisionModelDistributed();
    virtual ~MotionCollisionModelDistributed();

    /// Delete all inserted geometry.
    virtual int ClearModel() override;

    /// Adds a box collision shape to the model and calculates the model's new AABB
    virtual bool AddBox(std::shared_ptr<MotionMaterialSurface> material,  ///< Contact material
                        double hx,                                    ///< Half-dimension in X direction
                        double hy,                                    ///< Half-dimension in Y direction
                        double hz,                                    ///< Half-dimension in Z direction
                        const MotionVector<>& pos = MotionVector<>(),         ///< Box center location
                        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< Box orientation
                        ) override;

    /// Adds a sphere collision shape to the model and calculates the model's new AABB
    virtual bool AddSphere(std::shared_ptr<MotionMaterialSurface> material,  ///< Contact material
                           double radius,                                ///< Sphere radius
                           const MotionVector<>& pos = MotionVector<>()          ///< Sphere center location
                           ) override;

    /// Adds a triangle collision shape to the model
    virtual bool AddTriangle(std::shared_ptr<MotionMaterialSurface> material,  ///< Contact material
                             MotionVector<> A,                                 ///< Vertex of triangle
                             MotionVector<> B,                                 ///< Vertex of triangle
                             MotionVector<> C,                                 ///< Vertex of triangle
                             const MotionVector<>& pos = MotionVector<>(),         ///< Triangle position
                             const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< Triangle orientation
                             ) override;

    /// 获取 axis-aligned bounding box for the entire model
    /// Only valid at beginning of simulation
    virtual void GetAABB(MotionVector<>& bbmin, MotionVector<>& bbmax) const override;

    std::vector<real3> shape_aabb_max;  ///< Upper AABB corners for each shape in model
    std::vector<real3> shape_aabb_min;  ///< Lower AABB corners for each shape in model

  protected:
    MotionVector<double> aabb_max;  ///< Upper corner of model AABB
    MotionVector<double> aabb_min;  ///< Lower corner of model AABB

    bool aabb_valid;  ///< Indicates that the bounding box has been computed
};

/// @} distributed_collision

}  // namespace collision
}  // namespace motion
