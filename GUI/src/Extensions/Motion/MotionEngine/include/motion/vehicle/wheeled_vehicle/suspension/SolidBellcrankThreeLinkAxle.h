#ifndef SOLID_BELLCRANK_THREE_LINK_AXLE_H
#define SOLID_BELLCRANK_THREE_LINK_AXLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/SolidBellcrankThreeLinkAxleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// solid axle 悬架 constructed with data from file.
class MOTION_VEHICLE_API SolidBellcrankThreeLinkAxle : public MotionSolidBellcrankThreeLinkAxle {
  public:
    SolidBellcrankThreeLinkAxle(const std::string& filename);
    SolidBellcrankThreeLinkAxle(const rapidjson::Document& d);
    ~SolidBellcrankThreeLinkAxle();

  protected:
    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

    /// 返回 center of mass of the axle tube.
    virtual const MotionVector<> getAxleTubeCOM() const override { return m_axleTubeCOM; }

    /// 返回 radius of the spindle body (visualization only).
    virtual double getSpindleRadius() const override { return m_spindleRadius; }

    /// 返回 width of the spindle body (visualization only).
    virtual double getSpindleWidth() const override { return m_spindleWidth; }

    /// 返回 mass of the axle tube body.
    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const override { return m_spindleMass; }
    /// 返回 mass of the knuckle body.
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    /// 返回 mass of the draglink body.
    virtual double getDraglinkMass() const override { return m_draglinkMass; }
    /// 返回 mass of the bellcrank body.
    virtual double getBellcrankMass() const override { return m_bellcrankMass; }
    /// 返回 mass of the triangle body.
    virtual double getTriangleMass() const override { return m_trangleMass; }
    /// 返回 mass of the link body.
    virtual double getLinkMass() const override { return m_linkMass; }
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const override { return m_tierodMass; }

    /// 返回 radius of the axle tube body (visualization only).
    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }

    /// 返回 moments of inertia of the axle tube body.
    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    /// 返回 moments of inertia of the knuckle body.
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    /// 返回 moments of inertia of the bellcrank body.
    virtual const MotionVector<>& getBellcrankInertia() const override { return m_bellcrankInertia; }

    /// 返回 moments of inertia of the draglink body.
    virtual const MotionVector<>& getDraglinkInertia() const override { return m_draglinkInertia; }

    /// 返回 moments of inertia of the triangle body.
    virtual const MotionVector<>& getTriangleInertia() const override { return m_triangleInertia; }
    /// 返回 moments of inertia of the link body.
    virtual const MotionVector<>& getLinkInertia() const override { return m_linkInertia; }
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<>& getTierodInertia() const override { return m_tierodInertia; }

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const override { return m_axleInertia; }

    /// 返回 free (rest) length of the spring element.
    virtual double getSpringRestLength() const override { return m_springRestLength; }

    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];

    ////double m_damperDegressivityCompression;
    ////double m_damperDegressivityExpansion;

    double m_camber_angle;
    double m_toe_angle;

    double m_spindleMass;
    double m_axleTubeMass;
    double m_knuckleMass;
    double m_bellcrankMass;
    double m_draglinkMass;
    double m_trangleMass;
    double m_linkMass;
    double m_tierodMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_axleTubeRadius;

    double m_springRestLength;
    double m_axleInertia;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_axleTubeInertia;
    MotionVector<> m_axleTubeCOM;
    MotionVector<> m_knuckleInertia;
    MotionVector<> m_bellcrankInertia;
    MotionVector<> m_draglinkInertia;

    MotionVector<> m_triangleInertia;
    MotionVector<> m_linkInertia;
    MotionVector<> m_tierodInertia;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
