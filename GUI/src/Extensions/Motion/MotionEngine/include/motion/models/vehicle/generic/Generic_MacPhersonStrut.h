#ifndef GENERIC_MACPHERSONSTRUT_H
#define GENERIC_MACPHERSONSTRUT_H

#include "motion/vehicle/wheeled_vehicle/suspension/MacPhersonStrutBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// MacPherson strut suspension for a generic vehicle.
class MOTION_MODELS_API Generic_MacPhersonStrut : public MotionMacPhersonStrut {
  public:
    // 构造函数 takes as argument the name of the subsystem instance.
    Generic_MacPhersonStrut(const std::string& name);

    // 析构函数
    ~Generic_MacPhersonStrut();

    // 实现： 虚方法s imposed by the base class MotionMacPhersonStrut

    virtual const MotionVector<> getLocation(PointId which) override;

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getStrutMass() const override { return m_strutMass; }
    virtual double getLCAMass() const override { return m_LCAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getStrutRadius() const override { return m_strutRadius; }
    virtual double getLCARadius() const override { return m_LCARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getStrutInertia() const override { return m_strutInertia; }
    virtual const MotionVector<>& getLCAInertia() const override { return m_LCAInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_uprightMass;
    static const double m_strutMass;
    static const double m_LCAMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_uprightRadius;
    static const double m_strutRadius;
    static const double m_LCARadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_strutInertia;
    static const MotionVector<> m_LCAInertia;
    static const MotionVector<> m_uprightInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
