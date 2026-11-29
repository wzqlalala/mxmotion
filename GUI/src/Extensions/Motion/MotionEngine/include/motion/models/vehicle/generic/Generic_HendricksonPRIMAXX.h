#ifndef GENERIC_HENDRICKSON_PRIMAXX_H
#define GENERIC_HENDRICKSON_PRIMAXX_H

#include "motion/vehicle/wheeled_vehicle/suspension/HendricksonPRIMAXXBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Hendrickson PRIMAXX suspension for a generic vehicle.
class MOTION_MODELS_API Generic_HendricksonPRIMAXX : public MotionHendricksonPRIMAXX {
  public:
    Generic_HendricksonPRIMAXX(const std::string& name);
    ~Generic_HendricksonPRIMAXX();

    virtual const MotionVector<> getAxlehousingCOM() const override { return m_axlehousingCOM; }
    virtual const MotionVector<> getTransversebeamCOM() const override { return m_transversebeamCOM; }

    virtual double getAxlehousingMass() const override { return m_axlehousingMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getTorquerodMass() const override { return m_torquerodMass; }
    virtual double getLowerbeamMass() const override { return m_lowerbeamMass; }
    virtual double getTransversebeamMass() const override { return m_transversebeamMass; }

    virtual double getAxlehousingRadius() const override { return m_axlehousingRadius; }
    virtual double getKnuckleRadius() const override { return m_knuckleRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getTorquerodRadius() const override { return m_torquerodRadius; }
    virtual double getLowerbeamRadius() const override { return m_lowerbeamRadius; }
    virtual double getTransversebeamRadius() const override { return m_transversebeamRadius; }

    virtual const MotionVector<>& getAxlehousingInertia() const override { return m_axlehousingInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getTorquerodInertia() const override { return m_torquerodInertia; }
    virtual const MotionVector<>& getLowerbeamInertia() const override { return m_lowerbeamInertia; }
    virtual const MotionVector<>& getTransversebeamInertia() const override { return m_transversebeamInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getShockAHRestLength() const override { return m_shockAH_restLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockAHForceCallback() const override {
        return m_shockAHForceCB;
    }

    virtual double getShockLBRestLength() const override { return m_shockLB_restLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockLBForceCallback() const override {
        return m_shockLBForceCB;
    }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;
    virtual const MotionVector<> getDirection(DirectionId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockAHForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockLBForceCB;

    static const double m_axlehousingMass;
    static const double m_knuckleMass;
    static const double m_spindleMass;
    static const double m_torquerodMass;
    static const double m_lowerbeamMass;
    static const double m_transversebeamMass;

    static const double m_axlehousingRadius;
    static const double m_knuckleRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_torquerodRadius;
    static const double m_lowerbeamRadius;
    static const double m_transversebeamRadius;

    static const MotionVector<> m_axlehousingCOM;
    static const MotionVector<> m_transversebeamCOM;

    static const MotionVector<> m_axlehousingInertia;
    static const MotionVector<> m_knuckleInertia;
    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_torquerodInertia;
    static const MotionVector<> m_lowerbeamInertia;
    static const MotionVector<> m_transversebeamInertia;

    static const double m_axleInertia;

    static const double m_shockAH_springCoefficient;
    static const double m_shockAH_dampingCoefficient;
    static const double m_shockAH_restLength;

    static const double m_shockLB_springCoefficient;
    static const double m_shockLB_dampingCoefficient;
    static const double m_shockLB_restLength;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
