#ifndef KRAZ_TRACTOR_REARSUSPENSION_H
#define KRAZ_TRACTOR_REARSUSPENSION_H

#include "motion/vehicle/wheeled_vehicle/suspension/LeafspringAxleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Leafspring rear axle subsystem for the Kraz tractor.
class MOTION_MODELS_API Kraz_tractor_RearSuspension : public MotionLeafspringAxle {
  public:
    Kraz_tractor_RearSuspension(const std::string& name);
    ~Kraz_tractor_RearSuspension() {}

  protected:
    virtual const MotionVector<> getLocation(PointId which) override;

    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }

    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }

    virtual const MotionVector<> getAxleTubeCOM() const override { return MotionVector<>(0, 0, 0); }

    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }

    virtual double getAxleInertia() const override { return m_axleShaftInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_axleShaftInertia;

    static const double m_axleTubeMass;
    static const double m_spindleMass;

    static const double m_axleTubeRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;

    static const MotionVector<> m_axleTubeInertia;
    static const MotionVector<> m_spindleInertia;

    static const double m_springCoefficient;
    static const double m_springRestLength;
    static const double m_springDesignLength;
    static const double m_springMinLength;
    static const double m_springMaxLength;

    static const double m_damperCoefficient;
    static const double m_damperDegressivityExpansion;
    static const double m_damperDegressivityCompression;

    static const double m_twin_tire_dist;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
