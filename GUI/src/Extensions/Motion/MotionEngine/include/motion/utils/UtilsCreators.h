#ifndef MOTION_UTILS_CREATORS_H
#define MOTION_UTILS_CREATORS_H

#include <cmath>
#include <string>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Quaternion.h"
#include "motion/core/Vector.h"

#include "motion/physics/Body.h"
#include "motion/physics/MaterialSurfaceNSC.h"
#include "motion/physics/MaterialSurfaceSMC.h"
#include "motion/physics/System.h"

#include "motion/geometry/TriangleMeshConnected.h"

#include "motion/collision/ConvexDecomposition.h"

namespace motion {
namespace utils {

/// @addtogroup motion_utils
/// @{

/// 添加 sphere collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddSphereGeometry(MotionBody* body,
                             std::shared_ptr<MotionMaterialSurface> material,
                             double radius,
                             const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                             const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                             bool visualization = true,
                             std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加n ellipsoid collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddEllipsoidGeometry(MotionBody* body,
                                std::shared_ptr<MotionMaterialSurface> material,
                                const MotionVector<>& size,
                                const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                bool visualization = true,
                                std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 box collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddBoxGeometry(MotionBody* body,
                          std::shared_ptr<MotionMaterialSurface> material,
                          const MotionVector<>& size,
                          const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                          const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                          bool visualization = true,
                          std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 bisphere collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddBiSphereGeometry(MotionBody* body,
                               std::shared_ptr<MotionMaterialSurface> material,
                               double radius,
                               double cDist,
                               const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                               const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                               bool visualization = true,
                               std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 box capsule shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddCapsuleGeometry(MotionBody* body,
                              std::shared_ptr<MotionMaterialSurface> material,
                              double radius,
                              double hlen,
                              const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                              const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                              bool visualization = true,
                              std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 box cylinder shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddCylinderGeometry(MotionBody* body,
                               std::shared_ptr<MotionMaterialSurface> material,
                               double radius,
                               double hlen,
                               const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                               const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                               bool visualization = true,
                               std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 box cone shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddConeGeometry(MotionBody* body,
                           std::shared_ptr<MotionMaterialSurface> material,
                           double radius,
                           double height,
                           const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                           const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                           bool visualization = true,
                           std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 triangular mesh collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi bool AddTriangleMeshGeometry(MotionBody* body,
                                   std::shared_ptr<MotionMaterialSurface> material,
                                   const std::string& obj_filename,
                                   const std::string& name,
                                   const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                   const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                   bool visualization = true,
                                   std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// Add convex hull collision shapes and optionally a corresponding visualization asset to the specified body.
MotionApi bool AddTriangleMeshConvexDecomposition(
    MotionBody* body,
    std::shared_ptr<MotionMaterialSurface> material,
    const std::string& obj_filename,
    const std::string& name,
    const MotionVector<>& pos = MotionVector<>(0, 0, 0),
    const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
    float skin_thickness = 0.0f,
    bool use_original_asset = true,
    std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// Add convex hull collision shapes and optionally a corresponding visualization asset to the specified body.
MotionApi bool AddTriangleMeshConvexDecompositionV2(
    MotionBody* body,
    std::shared_ptr<MotionMaterialSurface> material,
    const std::string& obj_filename,
    const std::string& name,
    const MotionVector<>& pos = MotionVector<>(0, 0, 0),
    const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
    bool use_original_asset = true,
    std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// Add convex hull collision shapes and optionally a corresponding visualization asset to the specified body.
MotionApi bool AddTriangleMeshConvexDecompositionSplit(MotionSystem* system,
                                                   std::shared_ptr<MotionMaterialSurface> material,
                                                   const std::string& obj_filename,
                                                   const std::string& name,
                                                   const MotionVector<>& pos,
                                                   const MotionQuaternion<>& rot,
                                                   double total_mass);

/// 添加 triangle collision shape and optionally a corresponding visualization asset to the specified body.
MotionApi void AddTriangleGeometry(MotionBody* body,
                               std::shared_ptr<MotionMaterialSurface> material,
                               const MotionVector<>& vertA,
                               const MotionVector<>& vertB,
                               const MotionVector<>& vertC,
                               const std::string& name,
                               const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                               const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                               bool visualization = true,
                               std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 rounded box (sphere-swept box) collision shape and optionally a corresponding visualization asset to the
/// specified body.
MotionApi void AddRoundedBoxGeometry(MotionBody* body,
                                 std::shared_ptr<MotionMaterialSurface> material,
                                 const MotionVector<>& size,
                                 double srad,
                                 const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                 const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                 bool visualization = true,
                                 std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 rounded cylinder (sphere-swept cylinder) collision shape and optionally a corresponding visualization asset
/// to the specified body.
MotionApi void AddRoundedCylinderGeometry(MotionBody* body,
                                      std::shared_ptr<MotionMaterialSurface> material,
                                      double radius,
                                      double hlen,
                                      double srad,
                                      const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                      const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                      bool visualization = true,
                                      std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 torus collision shape (compound object created with capsules) and optionally a corresponding visualization
/// asset to the specified body.
MotionApi void AddTorusGeometry(MotionBody* body,
                            std::shared_ptr<MotionMaterialSurface> material,
                            double radius,
                            double thickness,
                            int segments = 20,
                            int angle = 360,
                            const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                            const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                            bool visualization = true,
                            std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// Add collision shapes representing a box container of specified dimensions to the given body.
/// The center of the container bottom face is at the origin of the given frame and the the container is aligned
/// with the frame axes. The container walls are constructed with specified thickness
/// 
/// The 'faces' input vector specifies which faces of the container are to be created: for each
/// direction, a value of -1 indicates the face in the negative direction, a value of +1 indicates the face in the
/// positive direction, and a value of 2 indicates both faces. Setting a value of 0 does not create container faces
/// in that direction.
MotionApi void AddBoxContainer(std::shared_ptr<MotionBody> body,
                           std::shared_ptr<MotionMaterialSurface> material,
                           const MotionFrame<>& frame,
                           const MotionVector<>& size,
                           double thickness,
                           const MotionVector<int> faces,
                           bool visualization = true,
                           std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// Create a fixed body with contact and asset geometry representing a box with 5 walls (no top).
MotionApi std::shared_ptr<MotionBody> CreateBoxContainer(MotionSystem* system,
                                                 int id,
                                                 std::shared_ptr<MotionMaterialSurface> mat,
                                                 const MotionVector<>& hdim,
                                                 double hthick,
                                                 const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                                 const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                                 bool collide = true,
                                                 bool y_up = false,
                                                 bool overlap = true,
                                                 bool closed = false);

/// Create a cylindrical container body with contact and asset geometry representing a cylindrical container 模型ed
/// with boxes. The container is aligned with the z direction. The position refers to the center of the bottom inner
/// circle. Only half of the cylinder is visualized.
MotionApi std::shared_ptr<MotionBody> CreateCylindricalContainerFromBoxes(
    MotionSystem* system,
    int id,
    std::shared_ptr<MotionMaterialSurface> mat,
    const MotionVector<>& hdim,
    double hthick,
    int numBoxes,
    const MotionVector<>& pos = MotionVector<>(0, 0, 0),
    const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
    bool collide = true,
    bool overlap = true,
    bool closed = false,
    bool isBoxBase = true,
    bool partialVisualization = true);

/// Load an object from a Wavefront OBJ file and generate its convex decomposition.
MotionApi bool LoadConvexMesh(const std::string& file_name,
                          geometry::MotionTriangleMeshConnected& convex_mesh,
                          collision::MotionConvexDecompositionHACDv2& convex_shape,
                          const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                          const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                          int hacd_maxhullcount = 1024,
                          int hacd_maxhullmerge = 256,
                          int hacd_maxhullvertexes = 64,
                          float hacd_concavity = 0.01f,
                          float hacd_smallclusterthreshold = 0.0f,
                          float hacd_fusetolerance = 1e-6f);

/// Given a path to an obj file, loads the obj assuming that the individual objects in the obj are convex hulls, useful
/// when loading a precomputed set of convex hulls. The output of this function is used with AddConvexCollisionModel
MotionApi bool LoadConvexHulls(const std::string& file_name,
                           geometry::MotionTriangleMeshConnected& convex_mesh,
                           std::vector<std::vector<MotionVector<double>>>& convex_hulls);

/// Given a convex mesh and its decomposition add it to a MotionBody use_original_asset can be used to specify if the mesh
/// or the convex decomp should be used for visualization
MotionApi void AddConvexCollisionModel(std::shared_ptr<MotionBody> body,
                                   std::shared_ptr<MotionMaterialSurface> material,
                                   std::shared_ptr<geometry::MotionTriangleMeshConnected> convex_mesh,
                                   collision::MotionConvexDecompositionHACDv2& convex_shape,
                                   const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                   const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                   bool use_original_asset = true,
                                   std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// 添加 convex mesh to an object based on a set of points.
/// This version will use the triangle mesh to set the visualization geometry.
MotionApi void AddConvexCollisionModel(std::shared_ptr<MotionBody> body,
                                   std::shared_ptr<MotionMaterialSurface> material,
                                   std::shared_ptr<geometry::MotionTriangleMeshConnected> convex_mesh,
                                   std::vector<std::vector<MotionVector<double>>>& convex_hulls,
                                   const MotionVector<>& pos = MotionVector<>(0, 0, 0),
                                   const MotionQuaternion<>& rot = MotionQuaternion<>(1, 0, 0, 0),
                                   std::shared_ptr<MotionVisualMaterial> vis_material = MotionVisualMaterial::Default());

/// @} motion_utils

}  // end namespace utils
}  // end namespace motion

#endif
