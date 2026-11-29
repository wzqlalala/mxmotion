#ifndef MOTION_VEHCOSIM_WHEELED_VEHICLE_NODE_H
#define MOTION_VEHCOSIM_WHEELED_VEHICLE_NODE_H

#include "motion/vehicle/Powertrain.h"
#include "motion/vehicle/Terrain.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Tire.h"

#include "motion/vehicle/cosim/VehicleCosimWheeledMBSNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_mbs
/// @{

/// Wheeled vehicle co-simulation node.
/// The 车辆系统 is co-simulated with tire nodes and a terrain node.
class MOTION_VEHICLE_API MotionVehicleCosimWheeledVehicleNode : public MotionVehicleCosimWheeledMBSNode {
  public:
    /// Construct a wheeled vehicle node using the provided vehicle and 动力总成 JSON specification files.
    MotionVehicleCosimWheeledVehicleNode(const std::string& vehicle_json,    ///< vehicle JSON specification file
                                     const std::string& 动力总成_json  ///< 动力总成 JSON specification file
    );

    /// Construct a wheeled vehicle node using the provided vehicle and 动力总成 objects.
    /// Notes:
    /// - the provided 车辆系统 must be constructed with a null Motion system.
    /// - the vehicle and 动力总成 system should not be initialized.
    MotionVehicleCosimWheeledVehicleNode(std::shared_ptr<MotionWheeledVehicle> vehicle,  ///< 车辆系统
                                     std::shared_ptr<MotionPowertrain> 动力总成    ///< 动力总成 system
    );

    ~MotionVehicleCosimWheeledVehicleNode();

    /// Get the underlying 车辆系统.
    std::shared_ptr<MotionWheeledVehicle> GetVehicle() const { return m_vehicle; }

    /// Get the underlying 动力总成 system.
    std::shared_ptr<MotionPowertrain> GetPowertrain() const { return m_powertrain; }

    /// 设置 initial vehicle position, relative to the center of the terrain top-surface.
    void SetInitialLocation(const MotionVector<>& init_loc) { m_init_loc = init_loc; }

    /// 设置 initial vehicle yaw angle (in radians).
    void SetInitialYaw(double init_yaw) { m_init_yaw = init_yaw; }

    /// Attach a vehicle driver system.
    void SetDriver(std::shared_ptr<MotionDriver> driver) { m_driver = driver; }

    /// Fix vehicle 底盘 to ground.
    void SetChassisFixed(bool val) { m_chassis_fixed = val; }

  private:
    /// Initialize the vehicle MBS and any associated subsystems.
    virtual void InitializeMBS(const std::vector<MotionVector<>>& tire_info,  ///< mass, radius, width for each tire
                               const MotionVector2<>& terrain_size,           ///< terrain length x width
                               double terrain_height                      ///< initial terrain height
                               ) override;

    // Output vehicle data.
    virtual void OnOutputData(int frame) override;

    /// Perform 车辆系统 synchronization before advancing the dynamics.
    virtual void PreAdvance() override;

    /// Process the provided spindle force (received from the corresponding tire node).
    virtual void ApplySpindleForce(unsigned int i, const TerrainForce& spindle_force) override;

    /// 返回 number of spindles in the 车辆系统.
    virtual int GetNumSpindles() const override;

    /// 返回 i-th spindle body in the 车辆系统.
    virtual std::shared_ptr<MotionBody> GetSpindleBody(unsigned int i) const override;

    /// 返回 vertical mass load on the i-th spindle.
    virtual double GetSpindleLoad(unsigned int i) const override;

    /// 获取 body state of the spindle body to which the i-th wheel/tire is attached.
    virtual BodyState GetSpindleState(unsigned int i) const override;

    /// Get the "底盘" body.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const override;

    /// Impose spindle angular speed as dictated by an attached DBP rig.
    virtual void OnInitializeDBPRig(std::shared_ptr<MotionFunction> func) override;

    void WriteBodyInformation(utils::CSV_writer& csv);

  private:
    /// MotionTire subsystem, needed to pass the terrain contact forces back to the vehicle wheels.
    class DummyTire : public MotionTire {
      public:
        DummyTire(int index, double mass, double radius, double width)
            : MotionTire("dummy_tire"), m_index(index), m_mass(mass), m_radius(radius), m_width(width) {}
        virtual std::string GetTemplateName() const override { return "dummy_tire"; }
        virtual double GetRadius() const override { return m_radius; }
        virtual double GetWidth() const override { return m_width; }
        virtual double GetTireMass() const override { return m_mass; }
        virtual double GetAddedMass() const override { return m_mass; }
        virtual MotionVector<> GetTireInertia() const override { return MotionVector<>(0.1, 0.1, 0.1); }
        virtual MotionVector<> GetAddedInertia() const override { return MotionVector<>(0.1, 0.1, 0.1); }
        virtual TerrainForce ReportTireForce(MotionTerrain* terrain) const override { return m_force; }
        virtual TerrainForce GetTireForce() const override { return m_force; }
        virtual void InitializeInertiaProperties() override {}
        virtual void UpdateInertiaProperties() override {}

        int m_index;
        double m_mass;
        double m_radius;
        double m_width;
        TerrainForce m_force;
    };

    std::shared_ptr<MotionWheeledVehicle> m_vehicle;      ///< vehicle MBS
    std::shared_ptr<MotionPowertrain> m_动力总成;       ///< vehicle 动力总成
    std::shared_ptr<MotionDriver> m_driver;               ///< vehicle driver
    std::shared_ptr<MotionTerrain> m_terrain;             ///< dummy terrain (for vehicle synchronization)
    std::vector<std::shared_ptr<DummyTire>> m_tires;  ///< dummy tires (for applying spindle forces)

    MotionVector<> m_init_loc;  ///< initial vehicle location (relative to center of terrain top surface)
    double m_init_yaw;      ///< initial vehicle yaw
    bool m_底盘_fixed;   ///< fix 底盘 to ground

    int m_num_spindles;                   ///< number of spindles/wheels of the 轮式车辆
    std::vector<double> m_spindle_loads;  ///< vertical loads on each spindle
};

/// @} vehicle_cosim_mbs

}  // end namespace vehicle
}  // end namespace motion

#endif
