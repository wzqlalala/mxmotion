#ifndef MOTION_VEHCOSIM_TERRAIN_NODE_MOTION_H
#define MOTION_VEHCOSIM_TERRAIN_NODE_MOTION_H

#include "motion/Config.h"

#include "motion/physics/System.h"
#include "motion/physics/SystemSMC.h"

#include "motion/vehicle/cosim/VehicleCosimTerrainNode.h"

namespace motion {
namespace vehicle {

/** @addtogroup vehicle_cosim_motion
 *
 * This module defines concrete terrain nodes using Motion physics:
 * - MotionVehicleCosimTerrainNodeMotion is a base class (itself derived from MotionVehicleCosimTerrainNode).
 * - MotionVehicleCosimTerrainNodeRigid wraps a rigid terrain rectangular patch which interacts with objects through friction
 * and contact.
 * - MotionVehicleCosimTerrainNodeSCM wraps an SCM deformable terrain rectangular patch.
 * - MotionVehicleCosimTerrainNodeGranularOMP wraps a deformable terrain rectangular patch modeled with granular material
 * (using the Motion::Multicore module).
 * - MotionVehicleCosimTerrainNodeGranularGPU wraps a deformable terrain rectangular patch modeled with granular material
 * (using the Motion::GPU module).
 * - MotionVehicleCosimTerrainNodeGranularSPH wraps a deformable terrain rectangular patch modeled with granular material
 * (using the Motion::FSI module).
 * - MotionVehicleCosimTerrainNodeGranularMPI wraps a deformable terrain rectangular patch modeled with granular material
 * (using the Motion::Distributed module).
 */

/// @addtogroup vehicle_cosim_motion
/// @{

/// 基类 for terrain nodes that use one of the Motion terrain formulations.
class MOTION_VEHICLE_API MotionVehicleCosimTerrainNodeMotion : public MotionVehicleCosimTerrainNode {
  public:
    /// Type of Motion terrain
    enum class Type {
        RIGID,         ///< rigid terrain
        SCM,           ///< Soil Contact Model
        GRANULAR_OMP,  ///< granular terrain (Motion::Multicore)
        GRANULAR_GPU,  ///< granular terrain (Motion::Gpu)
        GRANULAR_MPI,  ///< granular terrain (Motion::Distributed)
        GRANULAR_SPH,  ///< continuous representation of granular terrain (Motion::FSI)
        UNKNOWN        ///< unknown terrain type
    };

    /// Specification of a rigid obstacle.
    struct RigidObstacle {
        std::string m_mesh_filename;  ///< OBJ file with mesh specification
        double m_density;             ///< material density
        MotionVector<> m_init_pos;        ///< initial position of obstacle
        MotionQuaternion<> m_init_rot;    ///< initial orientation of obstacle
        MotionVector<> m_oobb_center;     ///< center of bounding box
        MotionVector<> m_oobb_dims;       ///< dimensions of bounding box
        MotionContactMaterialData m_contact_mat;   ///< contact material parameters
    };

    virtual ~MotionVehicleCosimTerrainNodeMotion() {}

    /// 返回 type of this terrain node.
    Type GetType() const { return m_type; }

    /// 返回一个 string describing the type of this terrain node.
    static std::string GetTypeAsString(Type type);

    /// Infer the terrain node type from the given string.
    static Type GetTypeFromString(const std::string& type);

    /// Read a JSON specification file for a Motion terrain node.
    static bool ReadSpecfile(const std::string& specfile, rapidjson::Document& d);

    /// 获取 terrain type from the given JSON specification file.
    static Type GetTypeFromSpecfile(const std::string& specfile);

    /// 获取 terrain dimensions (length and width) from the given JSON specification file.
    static MotionVector2<> GetSizeFromSpecfile(const std::string& specfile);

    /// 设置 proxy bodies as fixed to ground.
    void SetProxyFixed(bool fixed) { m_fixed_proxies = fixed; }

    /// 返回 terrain initial height.
    virtual double GetInitHeight() const override final { return m_init_height; }

    /// Add a rigid obstacle.
    void AddRigidObstacle(const RigidObstacle& obstacle);

  protected:
    /// Construct a base class terrain node.
    MotionVehicleCosimTerrainNodeMotion(Type type,              ///< terrain type
                                    double length,          ///< terrain patch length
                                    double width,           ///< terain patch width
                                    MotionContactMethod method  ///< contact method (SMC or NSC)
    );

    /// Initialize this Motion terrain node.
    /// Construct the terrain system and the proxy bodies.
    virtual void OnInitialize(unsigned int num_objects) override;

    /// Advance simulation.
    /// This function is called after a synchronization to allow the node to advance
    /// its state by the specified time step.  A node is allowed to take as many internal
    /// integration steps as required, but no inter-node communication should occur.
    virtual void OnAdvance(double step_size) override;

    /// 返回一个 pointer to the underlying Motion system.
    virtual MotionSystem* GetSystem() = 0;

    /// Construct the terrain (independent of the 车辆系统).
    virtual void Construct() = 0;

    /// Create the i-th proxy rigid.
    /// Use information in the m_geometry struct (collision geometry expressed in local frame).
    virtual void CreateRigidProxy(unsigned int i) = 0;

    /// Create the i-th proxy mesh.
    /// Use information in the m_geometry struct (collision geometry expressed in local frame).
    virtual void CreateMeshProxy(unsigned int i) {
        if (SupportsMeshInterface()) {
            throw MotionException("Current terrain type does not support the MESH communication interface!");
        }
    }

  protected:
    /// Association between a proxy body and a mesh index.
    /// The body can be associated with either a mesh vertex or a mesh triangle.
    struct ProxyBody {
        ProxyBody(std::shared_ptr<MotionBody> body, int index) : m_body(body), m_index(index) {}
        std::shared_ptr<MotionBody> m_body;
        int m_index;
    };

    typedef std::vector<ProxyBody> Proxies;

    Type m_type;  ///< terrain type

    MotionContactMethod m_method;                               ///< contact method (SMC or NSC)
    std::shared_ptr<MotionMaterialSurface> m_material_terrain;  ///< material properties for terrain bodies

    double m_init_height;  ///< terrain initial height

    std::vector<Proxies> m_proxies;  ///< proxy bodies for each object
    bool m_fixed_proxies;            ///< are proxy bodies fixed to ground?

    std::vector<RigidObstacle> m_obstacles;  ///< list of rigid obstacles
};

/// @} vehicle_cosim_motion

}  // end namespace vehicle
}  // end namespace motion

#endif
