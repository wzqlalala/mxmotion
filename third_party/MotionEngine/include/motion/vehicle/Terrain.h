#ifndef MOTION_TERRAIN_H
#define MOTION_TERRAIN_H

#include "motion/core/Vector.h"

#include "motion/vehicle/ApiVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// 基类 for a terrain system.
class MOTION_VEHICLE_API MotionTerrain {
  public:
    MotionTerrain();

    virtual ~MotionTerrain() {}

    /// Update the state of the terrain system at the specified time.
    virtual void Synchronize(double time) {}

    /// Advance the state of the terrain system by the specified duration.
    virtual void Advance(double step) {}

    /// 获取 terrain height below the specified location.
    virtual double GetHeight(const MotionVector<>& loc) const;

    /// 获取 terrain normal at the point below the specified location.
    virtual MotionVector<> GetNormal(const MotionVector<>& loc) const;

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// This coefficient of friction value may be used by certain 轮胎模型s to modify
    /// the tire characteristics, but it will have no effect on the interaction of the terrain
    /// with other objects (including 轮胎模型s that do not explicitly use it).
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const;

    /// 获取一个ll terrain characteristics at the point below the specified location.
    virtual void GetProperties(const MotionVector<>& loc, double& height, MotionVector<>& normal, float& friction) const;

    /// 类：用于 be used as a functor interface for location-dependent terrain height.
    class MOTION_VEHICLE_API HeightFunctor {
      public:
        virtual ~HeightFunctor() {}

        /// 返回 terrain height below the given location.
        virtual double operator()(const MotionVector<>& loc) = 0;
    };

    /// 类：用于 be used as a functor interface for location-dependent terrain normal.
    class MOTION_VEHICLE_API NormalFunctor {
      public:
        virtual ~NormalFunctor() {}

        /// 返回 terrain normal below the given location.
        virtual MotionVector<> operator()(const MotionVector<>& loc) = 0;
    };

    /// 类：用于 be used as a functor interface for location-dependent coefficient of friction.
    class MOTION_VEHICLE_API FrictionFunctor {
      public:
        virtual ~FrictionFunctor() {}

        /// 返回 coefficient of friction below the given location.
        virtual float operator()(const MotionVector<>& loc) = 0;
    };

    /// Specify the functor object to provide the terrain height at given locations.
    /// This is provided as a potential optimization mechanism (certain derived classes may choose to ignore it).
    void RegisterHeightFunctor(std::shared_ptr<HeightFunctor> functor) { m_height_fun = functor; }

    /// Specify the functor object to provide the terrain normal at given locations.
    /// This is provided as a potential optimization mechanism (certain derived classes may choose to ignore it).
    void RegisterNormalFunctor(std::shared_ptr<NormalFunctor> functor) { m_normal_fun = functor; }

    /// Specify the functor object to provide the coefficient of friction at given locations.
    void RegisterFrictionFunctor(std::shared_ptr<FrictionFunctor> functor) { m_friction_fun = functor; }

  protected:
    std::shared_ptr<HeightFunctor> m_height_fun;      ///< functor for location-dependent terrain height
    std::shared_ptr<NormalFunctor> m_normal_fun;      ///< functor for location-dependent terrain normal
    std::shared_ptr<FrictionFunctor> m_friction_fun;  ///< functor for location-dependent coefficient of friction
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
