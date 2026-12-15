#ifndef UAZBUS_TOEBARLEAFSPRING_AXLE_H
#define UAZBUS_TOEBARLEAFSPRING_AXLE_H

#include "motion/vehicle/wheeled_vehicle/suspension/ToeBarLeafspringAxleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// Leafspring axle subsystem for the uaz vehicle.
class MOTION_MODELS_API UAZBUS_ToeBarLeafspringAxle : public MotionToeBarLeafspringAxle {
  public:
    UAZBUS_ToeBarLeafspringAxle(const std::string& name);
    ~UAZBUS_ToeBarLeafspringAxle();

  
  protected:
    virtual const MotionVector<> getLocation(PointId which) override;

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }
    virtual double getDraglinkMass() const override { return m_draglinkMass; }
 
    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getKnuckleRadius() const override { return m_knuckleRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }
    virtual double getDraglinkRadius() const override { return m_draglinkRadius; }
    
    virtual const MotionVector<> getAxleTubeCOM() const override { return MotionVector<>(0,0,0); }

    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getTierodInertia() const override { return m_tierodInertia; }
    virtual const MotionVector<>& getDraglinkInertia() const override { return m_draglinkInertia; }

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
    static const double m_tierodMass;
    static const double m_draglinkMass;

    static const double m_axleTubeRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_knuckleRadius;
    static const double m_tierodRadius;
    static const double m_draglinkRadius;

    static const MotionVector<> m_axleTubeInertia;
    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_knuckleInertia;
    static const MotionVector<> m_tierodInertia;
    static const MotionVector<> m_draglinkInertia;
    
    static const double m_springCoefficient;
    static const double m_springRestLength;
    static const double m_springDesignLength;
    static const double m_springMinLength;
    static const double m_springMaxLength;

    static const double m_damperCoefficient;
    static const double m_damperDegressivityExpansion;
    static const double m_damperDegressivityCompression;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
