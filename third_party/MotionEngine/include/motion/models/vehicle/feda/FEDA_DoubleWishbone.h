#ifndef FEDA_DOUBLEWISHBONE_H
#define FEDA_DOUBLEWISHBONE_H

#include "motion/vehicle/wheeled_vehicle/suspension/DoubleWishboneBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// Full double wishbone front suspension for the FEDA vehicle.
/// The control arms are 模型ed using rigid bodies.
class MOTION_MODELS_API FEDA_DoubleWishboneFront : public MotionDoubleWishbone {
  public:
    FEDA_DoubleWishboneFront(const std::string& name, int rideHeightMode = 2, int damperMode = 1);
    ~FEDA_DoubleWishboneFront();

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

    virtual void Initialize(
        std::shared_ptr<MotionChassis> chassis,        ///< [in] associated chassis subsystem
        std::shared_ptr<MotionSubchassis> subchassis,  ///< [in] associated subchassis subsystem (may be null)
        std::shared_ptr<MotionSteering> steering,      ///< [in] associated steering subsystem (may be null)
        const MotionVector<>& location,                ///< [in] location relative to the chassis frame
        double left_ang_vel = 0,                   ///< [in] initial angular velocity of left wheel
        double right_ang_vel = 0                   ///< [in] initial angular velocity of right wheel
        ) override;

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionLinkTSDA::ODE* m_shockODE;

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
    static const double m_springRestLength;
    static const double m_springF0;

    static const double m_bumpstop_clearance;
    static const double m_reboundstop_clearance;

    static const double m_air_pressure[3];

    int m_ride_height_mode;
    int m_damper_mode;
};

// -----------------------------------------------------------------------------

/// Full double wishbone rear suspension for the FEDA vehicle.
/// The control arms are 模型ed using rigid bodies.
class MOTION_MODELS_API FEDA_DoubleWishboneRear : public MotionDoubleWishbone {
  public:
    FEDA_DoubleWishboneRear(const std::string& name, int rideHeightMode = 2, int damperMode = 2);
    ~FEDA_DoubleWishboneRear();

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

    virtual void Initialize(
        std::shared_ptr<MotionChassis> chassis,        ///< [in] associated chassis subsystem
        std::shared_ptr<MotionSubchassis> subchassis,  ///< [in] associated subchassis subsystem (may be null)
        std::shared_ptr<MotionSteering> steering,      ///< [in] associated steering subsystem (may be null)
        const MotionVector<>& location,                ///< [in] location relative to the chassis frame
        double left_ang_vel = 0,                   ///< [in] initial angular velocity of left wheel
        double right_ang_vel = 0                   ///< [in] initial angular velocity of right wheel
        ) override;

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionLinkTSDA::ODE* m_shockODE;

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
    static const double m_springRestLength;
    static const double m_springF0;

    static const double m_bumpstop_clearance;
    static const double m_reboundstop_clearance;

    static const double m_air_pressure[3];

    int m_ride_height_mode;
    int m_damper_mode;
};

/// @} vehicle_模型s_feda

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
