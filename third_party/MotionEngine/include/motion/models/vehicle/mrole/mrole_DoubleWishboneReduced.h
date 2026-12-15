#ifndef MROLE_DOUBLEWISHBONE_REDUCED_H
#define MROLE_DOUBLEWISHBONE_REDUCED_H

#include "motion/vehicle/wheeled_vehicle/suspension/DoubleWishboneReducedBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Reduced double wishbone front suspension for the mrole vehicle.
/// The control arms are 模型ed using distance constraints.
class MOTION_MODELS_API mrole_DoubleWishboneReducedFront : public MotionDoubleWishboneReduced {
  public:
    mrole_DoubleWishboneReducedFront(const std::string& name);
    ~mrole_DoubleWishboneReducedFront();

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_uprightMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_uprightRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_uprightInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

// -----------------------------------------------------------------------------

/// Reduced double wishbone rear suspension for the mrole vehicle.
/// The control arms are 模型ed using distance constraints.
class MOTION_MODELS_API mrole_DoubleWishboneReducedRear : public MotionDoubleWishboneReduced {
  public:
    mrole_DoubleWishboneReducedRear(const std::string& name);
    ~mrole_DoubleWishboneReducedRear();

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_uprightMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_uprightRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_uprightInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
