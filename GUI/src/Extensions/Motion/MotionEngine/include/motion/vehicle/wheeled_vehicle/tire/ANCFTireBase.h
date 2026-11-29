#ifndef MOTION_ANCFTIRE_H
#define MOTION_ANCFTIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/DeformableTire.h"
#include "motion/fea/MaterialShellANCF.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// ANCF tire template.
/// This tire is modeled as a mesh composed of ANCF shell elements.
class MOTION_VEHICLE_API MotionANCFTire : public MotionDeformableTire {
  public:
    MotionANCFTire(const std::string& name);

    virtual ~MotionANCFTire() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ANCFTire"; }

  protected:
    /// Tire profile.
    struct Profile {
        std::vector<double> t;  ///< independent parameter
        std::vector<double> x;  ///< x coordinate (radial direction)
        std::vector<double> y;  ///< y coordinate (transversal direction)
    };

    /// Tire section.
    struct Section {
        int num_divs;                                                ///< number of section divisions
        int num_layers;                                              ///< number of layers
        std::vector<double> thickness;                               ///< layer thickness
        std::vector<double> angle;                                   ///< layer ply angle
        std::vector<std::shared_ptr<fea::MotionMaterialShellANCF>> mat;  ///< layer material
    };

    /// Create the MotionLoad for applying pressure to the tire.
    virtual void CreatePressureLoad() override final;

    /// Create the contact surface for the tire mesh.
    virtual void CreateContactSurface() override final;

    /// Create the tire-rim connections.
    virtual void CreateRimConnections(std::shared_ptr<MotionBody> wheel) override final;

    /// 工具函数 class to generate a tire mesh using 4-node ANCF shell elements (MotionElementShellANCF_3423).
    /// 返回一个 vector with the nodes that must be connected to the wheel rim.
    static std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> CreateMeshANCF4(
        const Profile& profile,             ///< tire profile
        const Section& bead,                ///< specification of bead section
        const Section& sidewall,            ///< specification of sidewall section
        const Section& tread,               ///< specification of tread section
        int div_circumference,              ///< number of divisions along circumference
        double rim_radius,                  ///< rim radius
        double damping,                     ///< structural damping
        std::shared_ptr<fea::MotionMesh> mesh,  ///< containing FEA mesh
        const MotionFrameMoving<>& wheel_frame  ///< associated wheel frame
    );

    /// 工具函数 class to generate a tire mesh using 8-node ANCF shell elements (MotionElementShellANCF_3833).
    /// 返回一个 vector with the nodes that must be connected to the wheel rim.
    static std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> CreateMeshANCF8(
        const Profile& profile,             ///< tire profile
        const Section& bead,                ///< specification of bead section
        const Section& sidewall,            ///< specification of sidewall section
        const Section& tread,               ///< specification of tread section
        int div_circumference,              ///< number of divisions along circumference
        double rim_radius,                  ///< rim radius
        double damping,                     ///< structural damping
        std::shared_ptr<fea::MotionMesh> mesh,  ///< containing FEA mesh
        const MotionFrameMoving<>& wheel_frame  ///< associated wheel frame
    );
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
