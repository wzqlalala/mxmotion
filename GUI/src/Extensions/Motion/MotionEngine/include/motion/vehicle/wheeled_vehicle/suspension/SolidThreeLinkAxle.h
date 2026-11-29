#ifndef SOLID_THREE_LINK_AXLE_H
#define SOLID_THREE_LINK_AXLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/SolidThreeLinkAxleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Leaf-spring solid axle 悬架 constructed with data from file.
class MOTION_VEHICLE_API SolidThreeLinkAxle : public MotionSolidThreeLinkAxle {
  public:
    SolidThreeLinkAxle(const std::string& filename);
    SolidThreeLinkAxle(const rapidjson::Document& d);
    ~SolidThreeLinkAxle();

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
    /// 返回 mass of the triangle body.
    virtual double getTriangleMass() const override { return m_triangleMass; }
    /// 返回 mass of the link body.
    virtual double getLinkMass() const override { return m_linkMass; }

    /// 返回 radius of the axle tube body (visualization only).
    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }

    /// 返回 moments of inertia of the axle tube body.
    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    /// 返回 moments of inertia of the triangle body.
    virtual const MotionVector<>& getTriangleInertia() const override { return m_triangleInertia; }
    /// 返回 moments of inertia of the link body.
    virtual const MotionVector<>& getLinkInertia() const override { return m_linkInertia; }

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
    double m_triangleMass;
    double m_linkMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_axleTubeRadius;

    double m_springRestLength;
    double m_axleInertia;

    MotionVector<> m_triangleInertia;
    MotionVector<> m_linkInertia;
    MotionVector<> m_spindleInertia;
    MotionVector<> m_axleTubeInertia;
    MotionVector<> m_axleTubeCOM;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
