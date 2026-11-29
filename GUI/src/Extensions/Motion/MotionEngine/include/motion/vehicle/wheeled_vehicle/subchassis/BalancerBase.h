#ifndef MOTION_BALANCER_H
#define MOTION_BALANCER_H

#include "motion/physics/LinkLock.h"

#include "motion/vehicle/wheeled_vehicle/Subchassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_sub底盘
/// @{

/// Template for a balancer sub底盘 system.
class MOTION_VEHICLE_API MotionBalancer : public MotionSubchassis {
  public:
    virtual ~MotionBalancer();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "Balancer"; }

    /// Initialize this sub底盘 subsystem.
    /// The sub底盘 is initialized by attaching it to the specified 底盘 at the specified location (with respect
    /// to and expressed in the reference frame of the 底盘). It is assumed that the sub底盘 reference frame is
    /// always aligned with the 底盘 reference frame.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] 底盘
                            const MotionVector<>& location           ///< [in] location relative to the 底盘 frame
                            ) override;

    /// Add visualization assets for the balancer subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the balancer subsystem.
    virtual void RemoveVisualizationAssets() override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        BEAM,      ///< beam location
        REVOLUTE,  ///< location of revolute joint
        NUM_POINTS
    };

    MotionBalancer(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the sub底盘 reference frame.
    virtual const MotionVector<> GetLocation(PointId which) = 0;

    /// 获取 balancer mass.
    virtual double GetBalancerBeamMass() const = 0;

    /// Get the inertia tensor of the 底盘 body.
    virtual const MotionVector<>& GetBalancerBeamInertia() const = 0;

    /// 获取 rear balancer min/max pitch.
    /// Used only if using a kinematic joint.
    virtual const double GetBalancerMaxPitch() const = 0;

    ///  Get balancer dimensions (for visualization).
    virtual const MotionVector<>& GetBalancerBeamDimensions() const = 0;

    /// Return stiffness and damping data for the balancer bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> GetBushingData() const { return nullptr; }

    std::shared_ptr<MotionVehicleJoint> m_balancer_joint[2];  ///< balancer pivot joints

  private:
    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;
};

/// @} vehicle_wheeled_sub底盘

}  // end namespace vehicle
}  // end namespace motion

#endif
