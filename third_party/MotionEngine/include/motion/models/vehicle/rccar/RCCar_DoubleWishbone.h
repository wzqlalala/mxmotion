#ifndef RCCAR_DOUBLEWISHBONE_H
#define RCCAR_DOUBLEWISHBONE_H

#include "motion/vehicle/wheeled_vehicle/suspension/DoubleWishboneBase.h"

#include "motion/models/ApiModels.h"

using namespace motion::vehicle;
using namespace motion;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Full double wishbone front suspension for the RCCar vehicle.
/// The control arms are 模型ed using rigid bodies.
class MOTION_MODELS_API RCCar_DoubleWishboneFront : public motion::vehicle::MotionDoubleWishbone {
  public:
    RCCar_DoubleWishboneFront(const std::string& name);
    ~RCCar_DoubleWishboneFront();

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUCAMass() const override { return m_UCAMass; }
    virtual double getLCAMass() const override { return m_LCAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUCARadius() const override { return m_UCARadius; }
    virtual double getLCARadius() const override { return m_LCARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUCAInertiaMoments() const override { return m_UCAInertiaMoments; }
    virtual const MotionVector<>& getUCAInertiaProducts() const override { return m_UCAInertiaProducts; }
    virtual const MotionVector<>& getLCAInertiaMoments() const override { return m_LCAInertiaMoments; }
    virtual const MotionVector<>& getLCAInertiaProducts() const override { return m_LCAInertiaProducts; }
    virtual const MotionVector<>& getUprightInertiaMoments() const override { return m_uprightInertiaMoments; }
    virtual const MotionVector<>& getUprightInertiaProducts() const override { return m_uprightInertiaProducts; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_UCAMass;
    static const double m_LCAMass;
    static const double m_uprightMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_UCARadius;
    static const double m_LCARadius;
    static const double m_uprightRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_UCAInertiaMoments;
    static const MotionVector<> m_UCAInertiaProducts;
    static const MotionVector<> m_LCAInertiaMoments;
    static const MotionVector<> m_LCAInertiaProducts;
    static const MotionVector<> m_uprightInertiaMoments;
    static const MotionVector<> m_uprightInertiaProducts;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

// -----------------------------------------------------------------------------

/// Full double wishbone rear suspension for the RCCar vehicle.
/// The control arms are 模型ed using rigid bodies.
class MOTION_MODELS_API RCCar_DoubleWishboneRear : public motion::vehicle::MotionDoubleWishbone {
  public:
    RCCar_DoubleWishboneRear(const std::string& name);
    ~RCCar_DoubleWishboneRear();

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUCAMass() const override { return m_UCAMass; }
    virtual double getLCAMass() const override { return m_LCAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUCARadius() const override { return m_UCARadius; }
    virtual double getLCARadius() const override { return m_LCARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUCAInertiaMoments() const override { return m_UCAInertiaMoments; }
    virtual const MotionVector<>& getUCAInertiaProducts() const override { return m_UCAInertiaProducts; }
    virtual const MotionVector<>& getLCAInertiaMoments() const override { return m_LCAInertiaMoments; }
    virtual const MotionVector<>& getLCAInertiaProducts() const override { return m_LCAInertiaProducts; }
    virtual const MotionVector<>& getUprightInertiaMoments() const override { return m_uprightInertiaMoments; }
    virtual const MotionVector<>& getUprightInertiaProducts() const override { return m_uprightInertiaProducts; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_UCAMass;
    static const double m_LCAMass;
    static const double m_uprightMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_UCARadius;
    static const double m_LCARadius;
    static const double m_uprightRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_UCAInertiaMoments;
    static const MotionVector<> m_UCAInertiaProducts;
    static const MotionVector<> m_LCAInertiaMoments;
    static const MotionVector<> m_LCAInertiaProducts;
    static const MotionVector<> m_uprightInertiaMoments;
    static const MotionVector<> m_uprightInertiaProducts;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// @} vehicle_模型s_rccar

}  // namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
