#ifndef RIGID_TERRAIN_H
#define RIGID_TERRAIN_H

#include <string>
#include <vector>

#include "motion/assets/Color.h"
#include "motion/geometry/TriangleMeshConnected.h"
#include "motion/geometry/TriangleMeshSoup.h"
#include "motion/physics/Body.h"
#include "motion/physics/System.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// Rigid terrain model.
/// This class implements a terrain modeled as a rigid shape which can interact
/// through contact and friction with any other bodies whose contact flag is
/// enabled. In particular, this type of terrain can be used in conjunction with
/// a MotionRigidTire.
class MOTION_VEHICLE_API RigidTerrain : public MotionTerrain {
  public:
    /// Patch type.
    enum class PatchType {
        BOX,        ///< rectangular box
        MESH,       ///< triangular mesh (from a Wavefront OBJ file)
        HEIGHT_MAP  ///< triangular mesh (generated from a gray-scale BMP height-map)
    };

    /// Definition of a patch in a rigid terrain model.
    class MOTION_VEHICLE_API Patch {
      public:
        virtual ~Patch() {}

        /// Set visualization color.
        void SetColor(const MotionColor& color);

        /// Set texture properties.
        void SetTexture(const std::string& filename,  ///< [in] texture filename
                        float scale_x = 1,            ///< [in] texture scale in X
                        float scale_y = 1             ///< [in] texture scale in Y
        );

        /// 返回一个 handle to the ground body.
        std::shared_ptr<MotionBody> GetGroundBody() const { return m_body; }

        virtual void Initialize() = 0;

      protected:
        Patch();

        virtual bool FindPoint(const MotionVector<>& loc, double& height, MotionVector<>& normal) const = 0;
        virtual void ExportMeshPovray(const std::string& out_dir, bool smoothed = false) {}
        virtual void ExportMeshWavefront(const std::string& out_dir) {}

        PatchType m_type;                ///< type of this patch
        std::shared_ptr<MotionBody> m_body;  ///< associated body
        float m_friction;                ///< coefficient of friction
        double m_radius;                 ///< bounding sphere radius

        bool m_visualize;
        std::shared_ptr<MotionVisualMaterial> m_vis_mat;

        friend class RigidTerrain;
    };

    /// Construct a default RigidTerrain.
    /// The user is responsible for calling various Set methods before Initialize.
    RigidTerrain(MotionSystem* system  ///< [in] pointer to the containing multibody system
    );

    /// Construct a RigidTerrain from a JSON specification file.
    RigidTerrain(MotionSystem* system,            ///< [in] pointer to the containing multibody system
                 const std::string& filename  ///< [in] name of the JSON specification file
    );

    ~RigidTerrain();

    /// Add a terrain patch represented by a rigid box.
    /// The patch is constructed such that the center of its top surface (the "driving" surface) is in the x-y plane of
    /// the specified coordinate system. If tiled = true, multiple side-by-side boxes are used.
    std::shared_ptr<Patch> AddPatch(
        std::shared_ptr<MotionMaterialSurface> material,  ///< [in] contact material
        const MotionCoordsys<>& position,                 ///< [in] patch location and orientation
        double length,                                ///< [in] patch length
        double width,                                 ///< [in] patch width
        double thickness = 1,                         ///< [in] box thickness
        bool tiled = false,                           ///< [in] terrain created from multiple tiled boxes
        double max_tile_size = 1,                     ///< [in] maximum tile size
        bool visualization = true                     ///< [in] enable/disable construction of visualization assets
    );

    /// Add a terrain patch represented by a triangular mesh.
    /// The mesh is specified through a Wavefront file and is used for both contact and visualization.
    std::shared_ptr<Patch> AddPatch(
        std::shared_ptr<MotionMaterialSurface> material,  ///< [in] contact material
        const MotionCoordsys<>& position,                 ///< [in] patch location and orientation
        const std::string& mesh_file,                 ///< [in] filename of the input mesh (OBJ)
        bool connected_mesh = true,                   ///< [in] use connected contact mesh?
        double sweep_sphere_radius = 0,               ///< [in] radius of sweep sphere
        bool visualization = true                     ///< [in] enable/disable construction of visualization assets
    );

    /// Add a terrain patch represented by a height-field map.
    /// The height map is specified through a BMP gray-scale image.
    std::shared_ptr<Patch> AddPatch(
        std::shared_ptr<MotionMaterialSurface> material,  ///< [in] contact material
        const MotionCoordsys<>& position,                 ///< [in] patch location and orientation
        const std::string& heightmap_file,            ///< [in] filename for the height map (BMP)
        double length,                                ///< [in] patch length
        double width,                                 ///< [in] patch width
        double hMin,                                  ///< [in] minimum height (black level)
        double hMax,                                  ///< [in] maximum height (white level)
        bool connected_mesh = true,                   ///< [in] use connected contact mesh?
        double sweep_sphere_radius = 0,               ///< [in] radius of sweep sphere
        bool visualization = true                     ///< [in] enable/disable construction of visualization assets
    );

    /// Initialize all defined terrain patches.
    void Initialize();

    /// 获取 terrain patches currently added to the rigid terrain system.
    const std::vector<std::shared_ptr<Patch>>& GetPatches() const { return m_patches; }

    /// 获取 terrain height below the specified location.
    /// If a user-provided functor object of type MotionTerrain::HeightFunctor is provided, that will take precedence over
    /// the internal mechanism for calculating terrain height based on the specified geometry.  It is the user's
    /// responsibility to ensure consistency.
    virtual double GetHeight(const MotionVector<>& loc) const override;

    /// 获取 terrain normal at the point below the specified location.
    /// If a user-provided functor object of type MotionTerrain::NormalFunctor is provided, that will take precedence over
    /// the internal mechanism for calculating terrain normal based on the specified geometry.  It is the user's
    /// responsibility to ensure consistency.
    virtual MotionVector<> GetNormal(const MotionVector<>& loc) const override;

    /// Enable use of location-dependent coefficient of friction in terrain-solid contacts.
    /// This assumes that a non-trivial functor (of type MotionTerrain::FrictionFunctor) was defined
    /// and registered with the terrain subsystem. Enable this only if simulating a system that
    /// has contacts with the terrain that must be resolved using the underlying Motion contact
    /// mechanism (e.g., for rigid tires, FEA tires, 履带式车辆s). Note that this feature
    /// requires a relatively expensive traversal of all contacts at each simulation step.
    /// By default, this option is disabled.  This function must be called before Initialize.
    void UseLocationDependentFriction(bool val) { m_use_friction_functor = val; }

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// For RigidTerrain, this function defers to the user-provided functor object of type
    /// MotionTerrain::FrictionFunctor, if one was specified. Otherwise, it returns the constant
    /// value from the appropriate patch, as specified through SetContactFrictionCoefficient.
    /// Note that this function may be used by 轮胎模型s to appropriately modify the tire
    /// characteristics, but it will have no effect on the interaction of the terrain with
    /// other objects (including 轮胎模型s that do not explicitly use it).
    /// See UseLocationDependentFriction.
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const override;

    /// 获取一个ll terrain characteristics at the point below the specified location.
    /// This is more efficient than calling GetHeight, GetNormal, and GetCoefficientFriction separately as it performs a
    /// single ray-casting operation (if needed at all).
    virtual void GetProperties(const MotionVector<>& loc, double& height, MotionVector<>& normal, float& friction) const;

    /// Export all patch meshes as macros in PovRay include files.
    void ExportMeshPovray(const std::string& out_dir, bool smoothed = false);

    /// Export all patch meshes as Wavefront files.
    void ExportMeshWavefront(const std::string& out_dir);

    /// Find the terrain height, normal, and coefficient of friction at the point below the specified location.
    /// The point on the terrain surface is obtained through ray casting into the terrain contact model.
    /// The return value is 'true' if the ray intersection succeeded and 'false' otherwise (in which case
    /// the output is set to heigh=0, normal=[0,0,1], and friction=0.8).
    bool FindPoint(const MotionVector<> loc, double& height, MotionVector<>& normal, float& friction) const;

    /// Set common collision family for patches. Default: 14.
    /// Collision is disabled with all other objects in this family (to prevent generating contact forces between patches, if more than one is defined).
    void SetCollisionFamily(int family) { m_collision_family = family; }

  private:
    /// Patch represented as a box domain.
    struct MOTION_VEHICLE_API BoxPatch : public Patch {
        MotionVector<> m_location;  ///< center of top surface
        MotionVector<> m_normal;    ///< outward normal of the top surface
        double m_hlength;       ///< patch half-length
        double m_hwidth;        ///< patch half-width
        double m_hthickness;    ///< patch half-thickness
        virtual void Initialize() override;
        virtual bool FindPoint(const MotionVector<>& loc, double& height, MotionVector<>& normal) const override;
    };

    /// Patch represented as a mesh.
    struct MOTION_VEHICLE_API MeshPatch : public Patch {
        std::shared_ptr<geometry::MotionTriangleMeshConnected> m_trimesh;  ///< associated mesh (contact and visualization)
        std::shared_ptr<geometry::MotionTriangleMeshSoup> m_trimesh_s;     ///< associated contact mesh soup
        std::string m_mesh_name;                                       ///< name of associated mesh
        virtual void Initialize() override;
        virtual bool FindPoint(const MotionVector<>& loc, double& height, MotionVector<>& normal) const override;
        virtual void ExportMeshPovray(const std::string& out_dir, bool smoothed = false) override;
        virtual void ExportMeshWavefront(const std::string& out_dir) override;
    };

    MotionSystem* m_system;
    int m_num_patches;
    std::vector<std::shared_ptr<Patch>> m_patches;
    bool m_use_friction_functor;
    std::shared_ptr<MotionContactContainer::AddContactCallback> m_contact_callback;

    void AddPatch(std::shared_ptr<Patch> patch,
                  const MotionCoordsys<>& position,
                  std::shared_ptr<MotionMaterialSurface> material);
    void LoadPatch(const rapidjson::Value& a);

    int m_collision_family;
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
