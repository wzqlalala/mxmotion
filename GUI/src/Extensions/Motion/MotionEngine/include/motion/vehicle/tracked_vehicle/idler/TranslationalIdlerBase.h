#ifndef MOTION_TRANSLATIONAL_IDLER_H
#define MOTION_TRANSLATIONAL_IDLER_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/Idler.h"

namespace motion {
namespace vehicle {

class MotionTrackAssembly;

/// @addtogroup vehicle_tracked_idler
/// @{

/// 基类 for an idler subsystem with a translational tensioner.
/// An idler consists of the idler wheel and a connecting body.  The idler wheel is connected
/// through a revolute joint to the connecting body which in turn is connected to the 底盘
/// through a translational joint. A linear actuator acts as a tensioner.
class MOTION_VEHICLE_API MotionTranslationalIdler : public MotionIdler {
  public:
    MotionTranslationalIdler(const std::string& name);
    virtual ~MotionTranslationalIdler();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TranslationalIdler"; }

    /// 返回一个 handle to the carrier body to which the idler wheel is connected.
    virtual std::shared_ptr<MotionBody> GetCarrierBody() const override { return m_carrier; }
        
    /// 获取 tensioner force element.
    std::shared_ptr<MotionLinkTSDA> GetTensioner() const { return m_tensioner; }

    /// Initialize this idler subsystem.
    /// The idler subsystem is initialized by attaching it to the specified 底盘 at the specified location (with
    /// respect to and expressed in the reference frame of the 底盘). It is assumed that the idler subsystem
    /// reference frame is always aligned with the 底盘 reference frame. A derived idler subsystem template class
    /// must extend this default implementation and specify contact geometry for the idler wheel.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
    ) override;

    /// Add visualization assets for the idler subsystem.
    /// This default implementation adds assets to the carrier body.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the idler subsystem.
    /// This default implementation removes the assets from the carrier body.
    virtual void RemoveVisualizationAssets() override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        CARRIER,          ///< carrier location
        CARRIER_WHEEL,    ///< carrier, connection to idler wheel
        CARRIER_CHASSIS,  ///< carrier, connection to 底盘 (translational)
        TSDA_CARRIER,     ///< TSDA connection to carrier
        TSDA_CHASSIS,     ///< TSDA connection to 底盘
        NUM_POINTS
    };

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the idler subsystem reference frame.
    virtual const MotionVector<> GetLocation(PointId which) = 0;

    /// 返回 mass of the carrier body.
    virtual double GetCarrierMass() const = 0;
    /// 返回 moments of inertia of the carrier body.
    virtual const MotionVector<>& GetCarrierInertia() = 0;
    /// 返回一个 visualization radius for the carrier body.
    virtual double GetCarrierVisRadius() const = 0;

    /// 返回 pitch angle of the prismatic joint.
    virtual double GetPrismaticPitchAngle() const = 0;

    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> GetTensionerForceCallback() const = 0;

    /// 返回 free length for the tensioner spring.
    virtual double GetTensionerFreeLength() const = 0;

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    std::shared_ptr<MotionBody> m_carrier;                 ///< carrier body
    std::shared_ptr<MotionLinkLockPrismatic> m_prismatic;  ///< carrier-底盘 translational joint
    std::shared_ptr<MotionLinkTSDA> m_tensioner;           ///< TSDA tensioner element

  private:
    // Points for carrier visualization
    MotionVector<> m_pW;
    MotionVector<> m_pC;
    MotionVector<> m_pT;
};

/// @} vehicle_tracked_idler

}  // end namespace vehicle
}  // end namespace motion

#endif
