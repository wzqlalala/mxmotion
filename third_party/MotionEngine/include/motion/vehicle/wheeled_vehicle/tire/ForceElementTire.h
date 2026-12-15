#ifndef MOTION_FORCEELEMENT_TIRE_H
#define MOTION_FORCEELEMENT_TIRE_H

#include "motion/vehicle/wheeled_vehicle/Tire.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// 基类 for a force lement 轮胎模型.
class MOTION_VEHICLE_API MotionForceElementTire : public MotionTire {
  public:
    virtual ~MotionForceElementTire() {}

    /// Report the tire force and moment.
    virtual TerrainForce ReportTireForce(MotionTerrain* terrain) const override;

  protected:
    struct ContactData {
        bool in_contact;      // true if disc in contact with terrain
        MotionCoordsys<> frame;   // contact frame (x: long, y: lat, z: normal)
        MotionVector<> vel;       // relative velocity expressed in contact frame
        double normal_force;  // magnitude of normal contact force
        double depth;         // penetration depth
    };

    /// Construct a tire with the specified name.
    MotionForceElementTire(const std::string& name);

    /// 返回 vertical tire stiffness contribution to the normal force.
    virtual double GetNormalStiffnessForce(double depth) const = 0;

    /// 返回 vertical tire damping contribution to the normal force.
    virtual double GetNormalDampingForce(double depth, double velocity) const = 0;

    /// 获取 tire force and moment.
    /// This represents the output from this tire system that is passed to the 车辆系统.  Typically, the vehicle
    /// subsystem will pass the tire force to the appropriate 悬架 subsystem which applies it as an external force
    /// one the wheel body.
    virtual TerrainForce GetTireForce() const override;

    ContactData m_data;             ///< tire-terrain collision information
    TerrainForce m_tireforce;       ///< tire forces (in tire contact frame)
    MotionFunction_Recorder m_areaDep;  // lookup table for estimation of penetration depth from intersection area

  private:
    virtual void InitializeInertiaProperties() override final;
    virtual void UpdateInertiaProperties() override final;

    virtual double GetAddedMass() const override final;
    virtual MotionVector<> GetAddedInertia() const override final;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
