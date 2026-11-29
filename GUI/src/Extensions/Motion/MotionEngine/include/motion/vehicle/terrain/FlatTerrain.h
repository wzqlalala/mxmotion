#ifndef FLATTERRAIN_H
#define FLATTERRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// Concrete class for a flat horizontal terrain.
/// This class implements a terrain modeled as an infinite horizontal plane at a specified height.
/// This type of terrain can be used in conjunction with 轮胎模型s that perform their own collision detection
/// (e.g., MotionTMeasy MotionPac89, MotionPac02, MotionFiala).
class MOTION_VEHICLE_API FlatTerrain : public MotionTerrain {
  public:
    FlatTerrain(double height,         ///< [in] terrain height
                float friction = 0.8f  ///< [in] terrain coefficient of friction
                );

    ~FlatTerrain() {}

    /// 获取 terrain height below the specified location.
    /// 返回 constant value passed at construction.
    virtual double GetHeight(const MotionVector<>& loc) const override;

    /// 获取 terrain normal at the point below the specified location.
    /// 返回一个 constant unit vector along the vertical axis.
    virtual MotionVector<> GetNormal(const MotionVector<>& loc) const override;

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// This coefficient of friction value may be used by certain 轮胎模型s to modify
    /// the tire characteristics, but it will have no effect on the interaction of the terrain
    /// with other objects (including 轮胎模型s that do not explicitly use it).
    /// For FlatTerrain, this function defers to the user-provided functor object
    /// of type MotionTerrain::FrictionFunctor, if one was specified.
    /// Otherwise, it returns the constant value specified at construction.
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const override;

  private:
    double m_height;   ///< terrain height
    float m_friction;  ///< contact coefficient of friction
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
