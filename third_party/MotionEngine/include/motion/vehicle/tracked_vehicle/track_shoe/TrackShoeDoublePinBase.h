#ifndef MOTION_TRACK_SHOE_DOUBLE_PIN_H
#define MOTION_TRACK_SHOE_DOUBLE_PIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeSegmented.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// 基类 for a double-pin track shoe (template definition).
class MOTION_VEHICLE_API MotionTrackShoeDoublePin : public MotionTrackShoeSegmented {
  public:
    MotionTrackShoeDoublePin(const std::string& name,         ///< [in] name of the subsystem
                         DoublePinTrackShoeType topology  ///< [in] topology of the mechanism
    );

    virtual ~MotionTrackShoeDoublePin();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackShoeDoublePin"; }

    /// 返回 pitch length of the track shoe.
    /// This quantity must agree with the pitch of the sprocket gear.
    virtual double GetPitch() const override;

    /// Get track tension at this track shoe.
    /// Return is the force due to the connections of this track shoe, expressed in the track shoe reference frame.
    /// For a double-pin track shoe, this function returns the force between the track shoe body and connector(s).
    virtual MotionVector<> GetTension() const override;

    /// Initialize this track shoe subsystem.
    /// The track shoe is created within the specified system and initialized
    /// at the specified location and orientation (expressed in the global frame).
    /// This version initializes the bodies of a double-pin track shoe such that
    /// the center of the track shoe subsystem is at the specified location and all
    /// bodies have the specified orientation.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] 底盘 body
                            const MotionVector<>& location,             ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation          ///< [in] orientation relative to the 底盘 frame
                            ) override;

    /// Add visualization assets for the track shoe subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the track shoe subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 mass of the shoe body.
    virtual double GetShoeMass() const = 0;
    /// 返回 moments of inertia of the shoe body.
    virtual const MotionVector<>& GetShoeInertia() const = 0;
    /// Return shoe length (distance between pins).
    virtual double GetShoeLength() const = 0;
    /// Return shoe width (separation between connectors).
    virtual double GetShoeWidth() const = 0;

    /// 返回 mass of a connector body.
    virtual double GetConnectorMass() const = 0;
    /// 返回 moments of inertia of a connector body.
    virtual const MotionVector<>& GetConnectorInertia() const = 0;
    /// 返回 length of a connector body (distance between pins).
    virtual double GetConnectorLength() const = 0;
    /// 返回 width of a connector body (for visualization only).
    virtual double GetConnectorWidth() const = 0;
    /// 返回 radius of a connector body.
    virtual double GetConnectorRadius() const = 0;

    /// Initialize this two-connector double-pin track shoe system.
    /// For a one-connector double-pin, the location of the connector body is assumed to be at the midpoint between the
    /// provided left and right locations.
    void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] 底盘 body
                    const MotionVector<>& loc_shoe,             ///< [in] location of shoe body
                    const MotionQuaternion<>& rot_shoe,         ///< [in] orientation of shoe body
                    const MotionVector<>& loc_connector_L,      ///< [in] location of left connector body
                    const MotionVector<>& loc_connector_R,      ///< [in] location of right connector body
                    const MotionQuaternion<>& rot_connector     ///< [in] orientation of connector bodies
    );

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    // Note: the one-connector, reduced model uses only the bodies, joints, and RSDA from the left side.

    DoublePinTrackShoeType m_topology;  ///< topology of the track shoe (one or two connectors)

    std::shared_ptr<MotionBody> m_connector_L;  ///< left connector body
    std::shared_ptr<MotionBody> m_connector_R;  ///< right connector body

    std::shared_ptr<MotionVehicleJoint> m_joint_L;  ///< shoe - left connector joint
    std::shared_ptr<MotionVehicleJoint> m_joint_R;  ///< shoe - right connector joint
    std::shared_ptr<MotionLinkRSDA> m_rsda_L;       ///< optional RSDA on left revolute
    std::shared_ptr<MotionLinkRSDA> m_rsda_R;       ///< optional RSDA on right revolute

    std::shared_ptr<MotionVehicleJoint> m_connection_joint_L;  ///< connection to neighboring track shoe
    std::shared_ptr<MotionVehicleJoint> m_connection_joint_R;  ///< connection to neighboring track shoe
    std::shared_ptr<MotionLinkRSDA> m_connection_rsda_L;       ///< optional RSDA on connection
    std::shared_ptr<MotionLinkRSDA> m_connection_rsda_R;       ///< optional RSDA on connection

  private:
    /// Connect this track shoe to the specified neighbor.
    /// This function must be called only after both track shoes have been initialized.
    virtual void Connect(std::shared_ptr<MotionTrackShoe> next,  ///< [in] neighbor track shoe
                         MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                         MotionChassis* 底盘,                 ///< [in] associated 底盘
                         bool ccw                            ///< [in] track assembled in counter clockwise direction
                         ) override final;

    void Connect2(std::shared_ptr<MotionTrackShoe> next,  ///< [in] neighbor track shoe
                  MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                  MotionChassis* 底盘,                 ///< [in] associated 底盘
                  bool ccw                            ///< [in] track assembled in counter clockwise direction
    );

    void Connect1(std::shared_ptr<MotionTrackShoe> next,  ///< [in] neighbor track shoe
                  MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                  MotionChassis* 底盘,                 ///< [in] associated 底盘
                  bool ccw                            ///< [in] track assembled in counter clockwise direction
    );

    /// Add visualization of a connector body based on primitives corresponding to the contact shapes.
    /// This version used with the two-conector topology.
    void AddConnectorVisualization2(std::shared_ptr<MotionBody> connector, VisualizationType vis);

    /// Add visualization of a connector body based on primitives corresponding to the contact shapes.
    /// This version used with the one-conector topology.
    void AddConnectorVisualization1(std::shared_ptr<MotionBody> connector, VisualizationType vis);

    virtual void EnableTrackBendingStiffness(bool val) override final;

    friend class MotionSprocketDoublePin;
    friend class SprocketDoublePinContactCB;
    friend class MotionTrackAssemblyDoublePin;
};

/// Vector of double-pin track shoe subsystems.
typedef std::vector<std::shared_ptr<MotionTrackShoeDoublePin> > MotionTrackShoeDoublePinList;

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
