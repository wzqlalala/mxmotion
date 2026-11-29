#ifndef MAN_5T_BELLCRANK_SOLID3LINK_AXLE_H
#define MAN_5T_BELLCRANK_SOLID3LINK_AXLE_H

#include "motion/vehicle/wheeled_vehicle/suspension/SolidBellcrankThreeLinkAxleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

class MOTION_MODELS_API MAN_5t_BellcrankSolid3LinkAxle : public MotionSolidBellcrankThreeLinkAxle {
  public:
    MAN_5t_BellcrankSolid3LinkAxle(const std::string& name);
    ~MAN_5t_BellcrankSolid3LinkAxle();

  protected:
    virtual const MotionVector<> getLocation(PointId which) override;

    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getBellcrankMass() const override { return m_knuckleMass; }
    virtual double getDraglinkMass() const override { return m_draglinkMass; }
    virtual double getTriangleMass() const override { return m_triangleMass; }
    virtual double getLinkMass() const override { return m_linkMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }

    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }

    virtual const MotionVector<> getAxleTubeCOM() const override { return MotionVector<>(0, 0, 0); }

    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getBellcrankInertia() const override { return m_bellcrankInertia; }
    virtual const MotionVector<>& getDraglinkInertia() const override { return m_draglinkInertia; }
    virtual const MotionVector<>& getTriangleInertia() const override { return m_triangleInertia; }
    virtual const MotionVector<>& getLinkInertia() const override { return m_linkInertia; }
    virtual const MotionVector<>& getTierodInertia() const override { return m_tierodInertia; }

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
    static const double m_knuckleMass;
    static const double m_bellcrankMass;
    static const double m_draglinkMass;
    static const double m_triangleMass;
    static const double m_linkMass;
    static const double m_tierodMass;

    static const double m_axleTubeRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;

    static const MotionVector<> m_axleTubeInertia;
    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_knuckleInertia;
    static const MotionVector<> m_bellcrankInertia;
    static const MotionVector<> m_draglinkInertia;
    static const MotionVector<> m_triangleInertia;
    static const MotionVector<> m_linkInertia;
    static const MotionVector<> m_tierodInertia;

    static const double m_springCoefficient1;
    static const double m_springCoefficient2;
    static const double m_springRestLength;
    static const double m_springDesignLength;
    static const double m_springMinLength;
    static const double m_springMaxLength;

    static const double m_damperCoefCompression;
    static const double m_damperDegresCompression;
    static const double m_damperDegresExpansion;
    static const double m_damperCoefExpansion;

    static const double m_twin_tire_dist;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
