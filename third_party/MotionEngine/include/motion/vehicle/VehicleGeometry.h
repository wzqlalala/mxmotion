#ifndef MOTION_VEHICLE_GEOMETRY_H
#define MOTION_VEHICLE_GEOMETRY_H

#include <string>
#include <vector>

#include "motion/assets/Color.h"
#include "motion/utils/UtilsCreators.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// 工具函数 class defining geometry (visualization and collision) and contact materials for a rigid vehicle body.
/// Holds vectors of primitive shapes (any one of which may be empty) and a list of contact materials.
/// Each shape defines its position and orientation relative to the parent body, geometric dimensions, and an index into
/// the list of contact materials.
class MOTION_VEHICLE_API MotionVehicleGeometry {
  public:
    MotionVehicleGeometry();

    /// Box shape for visualization and/or collision.
    struct MOTION_VEHICLE_API BoxShape {
        BoxShape(const MotionVector<>& pos, const MotionQuaternion<>& rot, const MotionVector<>& dims, int matID = -1);
        MotionVector<> m_pos;      ///< position relative to body
        MotionQuaternion<> m_rot;  ///< orientation relative to body
        MotionVector<> m_dims;     ///< box dimensions
        int m_matID;           ///< index in contact material list
    };

    /// Sphere shape for visualization and/or collision.
    struct MOTION_VEHICLE_API SphereShape {
        SphereShape(const MotionVector<>& pos, double radius, int matID = -1);
        MotionVector<> m_pos;  ///< position relative to body
        double m_radius;   ///< sphere radius
        int m_matID;       ///< index in contact material list
    };

    /// Cylinder shape for visualization and/or collision.
    struct MOTION_VEHICLE_API CylinderShape {
        CylinderShape(const MotionVector<>& pos, const MotionQuaternion<>& rot, double radius, double length, int matID = -1);
        MotionVector<> m_pos;      ///< position relative to body
        MotionQuaternion<> m_rot;  ///< orientation relative to body
        double m_radius;       ///< cylinder radius
        double m_length;       ///< cylinder length
        int m_matID;           ///< index in contact material list
    };

    /// Line shape for visualization.
    struct MOTION_VEHICLE_API LineShape {
        LineShape(const MotionVector<>& pos, const MotionQuaternion<>& rot, std::shared_ptr<geometry::MotionLine> line);
        MotionVector<> m_pos;                          ///< position relative to body
        MotionQuaternion<> m_rot;                      ///< orientation relative to body
        std::shared_ptr<geometry::MotionLine> m_line;  ///< line data
    };

    /// Convex hulls shape for collision.
    struct MOTION_VEHICLE_API ConvexHullsShape {
        ConvexHullsShape(const std::string& filename, int matID = -1);
        std::vector<std::vector<MotionVector<>>> m_hulls;  ///< convex hulls in group
        int m_matID;                                   ///< index in contact material list
    };

    /// Tri-mesh shape for collision.
    struct MOTION_VEHICLE_API TrimeshShape {
        TrimeshShape(const MotionVector<>& pos, const std::string& filename, double radius, int matID = -1);
        TrimeshShape(const MotionVector<>& pos,
                     std::shared_ptr<geometry::MotionTriangleMeshConnected> trimesh,
                     double radius,
                     int matID = -1);
        std::shared_ptr<geometry::MotionTriangleMeshConnected> m_trimesh;  ///< triangular mesh
        double m_radius;                                               ///< radius of sweeping sphere
        MotionVector<> m_pos;                                              ///< position relative to body
        int m_matID;                                                   ///< index in contact material list
    };

    struct MOTION_VEHICLE_API AABB {
        AABB() {}
        AABB(const MotionVector<>& center, const MotionVector<>& dims) : m_center(center), m_dims(dims) {}
        MotionVector<> m_center;  ///< center of bounding box
        MotionVector<> m_dims;    ///< dimensions of bounding box
    };

    bool m_has_collision;                            ///< true if body has a collision model
    std::vector<MotionContactMaterialData> m_materials;  ///< list of contact materials
    std::vector<BoxShape> m_coll_boxes;              ///< list of collision boxes
    std::vector<SphereShape> m_coll_spheres;         ///< list of collision spheres
    std::vector<CylinderShape> m_coll_cylinders;     ///< list of collision cylinders
    std::vector<ConvexHullsShape> m_coll_hulls;      ///< list of collision convex hulls
    std::vector<TrimeshShape> m_coll_meshes;         ///< list of collision trimeshes

    bool m_has_primitives;                       ///< true if the body uses visualization primitives
    std::vector<BoxShape> m_vis_boxes;           ///< list of visualization boxes
    std::vector<SphereShape> m_vis_spheres;      ///< list of visualization spheres
    std::vector<CylinderShape> m_vis_cylinders;  ///< list of visualization cylinders
    std::vector<LineShape> m_vis_lines;          ///< list of visualization lines

    bool m_has_colors;          ///< true if primitive colors were provided
    MotionColor m_color_boxes;      ///< visualization color
    MotionColor m_color_spheres;    ///< visualization color
    MotionColor m_color_cylinders;  ///< visualization color

    bool m_has_obj;               ///< true if the body uses visualization from an OBJ
    bool m_has_mesh;              ///< true if the body uses a visualization mesh
    std::string m_vis_mesh_file;  ///< name of Wavefront OBJ file with visualization mesh

    /// Create visualization assets for the specified body.
    void CreateVisualizationAssets(std::shared_ptr<MotionBody> body,
                                   VisualizationType vis,
                                   bool visualize_collision = false);

    /// Create collision shapes for the specified body.
    void CreateCollisionShapes(std::shared_ptr<MotionBody> body, int collision_family, MotionContactMethod contact_method);

    /// Calculate axis-aligned bounding box of all collision shapes.
    AABB CalculateAABB();
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
