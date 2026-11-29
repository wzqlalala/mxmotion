#ifndef GATOR_SINGLEWISHBONE_H
#define GATOR_SINGLEWISHBONE_H

#include "motion/vehicle/wheeled_vehicle/suspension/SingleWishboneBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Single wishbone suspension 模型 for the Gator vehicle (front).
class MOTION_MODELS_API Gator_SingleWishbone : public MotionSingleWishbone {
  public:
    Gator_SingleWishbone(const std::string& name);

    // 析构函数
    ~Gator_SingleWishbone();

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getCAMass() const override { return m_CAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getCARadius() const override { return m_CARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getCAInertiaMoments() const override { return m_CAInertiaMoments; }
    virtual const MotionVector<>& getCAInertiaProducts() const override { return m_CAInertiaProducts; }
    virtual const MotionVector<>& getUprightInertiaMoments() const override { return m_uprightInertiaMoments; }
    virtual const MotionVector<>& getUprightInertiaProducts() const override { return m_uprightInertiaProducts; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_uprightMass;
    static const double m_CAMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_uprightRadius;
    static const double m_CARadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_CAInertiaMoments;
    static const MotionVector<> m_CAInertiaProducts;
    static const MotionVector<> m_uprightInertiaMoments;
    static const MotionVector<> m_uprightInertiaProducts;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
