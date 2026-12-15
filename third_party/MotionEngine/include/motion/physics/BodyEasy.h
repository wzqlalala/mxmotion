#ifndef MOTION_BODYEASY_H
#define MOTION_BODYEASY_H

#include "motion/core/ApiCE.h"
#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/collision/CollisionModelBullet.h"
#include "motion/geometry/TriangleMeshConnected.h"

namespace motion {

/// 类： quick creation of rigid bodies with a spherical shape.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasySphere : public MotionBody {
  public:
    /// Create a MotionBody with optional sphere visualization and/or collision shape. The sphere is created centered at the
    /// center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasySphere(double radius,                                          ///< radius of the sphere
                     double density,                                         ///< density of the body
                     bool visualize = true,                                  ///< create visualization asset
                     bool collide = false,                                   ///< enable collision
                     std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                     std::shared_ptr<collision::MotionCollisionModel> collision_model =
                         motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with a sphere visualization and collision shape using the specified 碰撞模型 type. The
    /// sphere is created centered at the center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasySphere(double radius,                                   ///< radius of the sphere
                     double density,                                  ///< density of the body
                     std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                     collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(double radius,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);
};

/// 类： quick creation of rigid bodies with an ellipsoid shape.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyEllipsoid : public MotionBody {
  public:
    /// Create a MotionBody with optional ellipsoid visualization and/or collision shape. The ellipsoid is created centered
    /// at the center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasyEllipsoid(MotionVector<> radius,                                      ///< radii of the ellipsoid
                        double density,                                         ///< density of the body
                        bool visualize = true,                                  ///< create visualization asset
                        bool collide = false,                                   ///< enable collision
                        std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                        std::shared_ptr<collision::MotionCollisionModel> collision_model =
                            motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with an ellipsoid visualization and collision shape using the specified 碰撞模型 type.
    /// The ellipsoid is created centered at the center of mass. Mass and inertia are set automatically depending on
    /// density.
    MotionBodyEasyEllipsoid(MotionVector<> radius,                               ///< radii of the ellipsoid
                        double density,                                  ///< density of the body
                        std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                        collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(MotionVector<> radius,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);
};

/// 类： quick creation of rigid bodies with a cylinder shape.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyCylinder : public MotionBody {
  public:
    /// Create a MotionBody with optional cylinder visualization and/or collision shape. The cylinder is created along the Y
    /// axis and centered at the center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasyCylinder(double radius,                                          ///< radius of the cylinder
                       double height,                                          ///< height of the cylinder
                       double density,                                         ///< density of the body
                       bool visualize = true,                                  ///< create visualization asset
                       bool collide = false,                                   ///< enable collision
                       std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                       std::shared_ptr<collision::MotionCollisionModel> collision_model =
                           motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with a cylinder visualization and collision shape using the specified 碰撞模型 type. The
    /// cylinder is created along the Y axis and centered at the center of mass. Mass and inertia are set automatically
    /// depending on density.
    MotionBodyEasyCylinder(double radius,                                   ///< radius of the cylinder
                       double height,                                   ///< height of the cylinder
                       double density,                                  ///< density of the body
                       std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                       collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(double radius,
                   double height,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);
};

/// 类： quick creation of rigid bodies with a box shape.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyBox : public MotionBody {
  public:
    /// Create a MotionBody with optional box visualization and/or collision shape. The box is created centered at the
    /// center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasyBox(double Xsize,                                           ///< size along the X dimension
                  double Ysize,                                           ///< size along the Y dimension
                  double Zsize,                                           ///< size along the Z dimension
                  double density,                                         ///< density of the body
                  bool visualize = true,                                  ///< create visualization asset
                  bool collide = false,                                   ///< enable collision
                  std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                  std::shared_ptr<collision::MotionCollisionModel> collision_model =
                      motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with a box visualization and collision shape using the specified 碰撞模型 type. The box
    /// is created centered at the center of mass. Mass and inertia are set automatically depending on density.
    MotionBodyEasyBox(double Xsize,                                    ///< size along the X dimension
                  double Ysize,                                    ///< size along the Y dimension
                  double Zsize,                                    ///< size along the Z dimension
                  double density,                                  ///< density of the body
                  std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                  collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(double Xsize,
                   double Ysize,
                   double Zsize,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);
};

/// 类： quick creation of rigid bodies with a convex hull shape.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyConvexHull : public MotionBody {
  public:
    /// Create a MotionBody with optional convex hull visualization and/or collision shape.
    /// The convex hull is defined with a set of points, expressed in a local frame.
    /// Mass and inertia are set automatically depending on density. The convex hull vertices are translated so that the
    /// barycenter coincides with the center of mass.
    MotionBodyEasyConvexHull(std::vector<MotionVector<>>& points,                        ///< points of the convex hull
                         double density,                                         ///< density of the body
                         bool visualize = true,                                  ///< create visualization asset
                         bool collide = false,                                   ///< enable collision
                         std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                         std::shared_ptr<collision::MotionCollisionModel> collision_model =
                             motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with a convex hull visualization and collision shape using the specified 碰撞模型 type.
    /// The convex hull is defined with a set of points, expressed in a local frame.
    /// Mass and inertia are set automatically depending on density. The convex hull vertices are translated so that the
    /// barycenter coincides with the center of mass.
    MotionBodyEasyConvexHull(std::vector<MotionVector<>>& points,                 ///< points of the convex hull
                         double density,                                  ///< density of the body
                         std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                         collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

    std::shared_ptr<geometry::MotionTriangleMeshConnected> GetMesh() const { return m_mesh; }

  private:
    void SetupBody(std::vector<MotionVector<>>& points,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);

    std::shared_ptr<geometry::MotionTriangleMeshConnected> m_mesh;
};

/// 类： quick creation of rigid bodies with a convex hull shape, with a reference frame distinct from the
/// centroidal frame. In addition to the base class, this optionally sets the visualization and/or collision shape and
/// automatically calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyConvexHullAuxRef : public MotionBodyAuxRef {
  public:
    /// Create a MotionBodyAuxRef with optional convex hull visualization and/or collision shape. The convex hull is defined
    /// with a set of points, expressed in a local frame. Mass and inertia are set automatically depending on density.
    /// The center of mass is set at the barycenter.
    MotionBodyEasyConvexHullAuxRef(std::vector<MotionVector<>>& points,                        ///< convex hull points
                               double density,                                         ///< density of the body
                               bool visualize = true,                                  ///< create visualization asset
                               bool collide = false,                                   ///< enable collision
                               std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                               std::shared_ptr<collision::MotionCollisionModel> collision_model =
                                   motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBodyAuxRef with a convex hull visualization and collision shape using the specified 碰撞模型
    /// type. The convex hull is defined with a set of points, expressed in a local frame. Mass and inertia are set
    /// automatically depending on density. The center of mass is set at the barycenter.
    MotionBodyEasyConvexHullAuxRef(std::vector<MotionVector<>>& points,                 ///< convex hull points
                               double density,                                  ///< density of the body
                               std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                               collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

    std::shared_ptr<geometry::MotionTriangleMeshConnected> GetMesh() const { return m_mesh; }

  private:
    void SetupBody(std::vector<MotionVector<>>& points,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);

    std::shared_ptr<geometry::MotionTriangleMeshConnected> m_mesh;
};

/// 类： quick creation of rigid bodies with a mesh shape, with a reference frame distinct from the
/// centroidal frame. In addition to the base class, this optionally sets the visualization and/or collision shape and
/// automatically calculates intertia properties based on the geometry.
class MotionApi MotionBodyEasyMesh : public MotionBodyAuxRef {
  public:
    /// Create a MotionBodyAuxRef with optional mesh visualization and/or collision shape. The mesh is assumed to be
    /// provided in a Wavefront OBJ file and defined with respect to the body reference frame. Mass and inertia are set
    /// automatically depending on density.
    MotionBodyEasyMesh(const std::string& filename,  ///< name of the Wavefront OBJ file
                   double density,               ///< density of the body
                   bool compute_mass = true,     ///< automatic evaluation of inertia properties
                   bool visualize = true,        ///< create visualization asset
                   bool collide = false,         ///< enable collision
                   std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                   double sphere_swept = 0.001,  ///< thickness (碰撞检测 robustness)
                   std::shared_ptr<collision::MotionCollisionModel> collision_model =
                       motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBodyAuxRef with optional mesh visualization and/or collision shape. The mesh is defined with respect
    /// to the body reference frame. Mass and inertia are set automatically depending on density.
    MotionBodyEasyMesh(std::shared_ptr<geometry::MotionTriangleMeshConnected> mesh,  ///< triangular mesh
                   double density,                                           ///< density of the body
                   bool compute_mass = true,  ///< automatic evaluation of inertia properties
                   bool visualize = true,     ///< create visualization asset
                   bool collide = false,      ///< enable collision
                   std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                   double sphere_swept = 0.001,  ///< thickness (碰撞检测 robustness)
                   std::shared_ptr<collision::MotionCollisionModel> collision_model =
                       motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBodyAuxRef with a mesh visualization and collision shape using the specified 碰撞模型 type.
    /// The mesh is assumed to be provided in a Wavefront OBJ file and defined with respect to the body reference
    /// frame. Mass and inertia are set automatically depending on density.
    MotionBodyEasyMesh(const std::string& filename,                     ///< name of the Wavefront OBJ file
                   double density,                                  ///< density of the body
                   std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                   double sphere_swept,                             ///< thickness (碰撞检测 robustness)
                   collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

    /// Create a MotionBodyAuxRef with a convex hull visualization and collision shape using the specified 碰撞模型
    /// type. The mesh is defined with respect to the body reference frame. Mass and inertia are set automatically
    /// depending on density.
    MotionBodyEasyMesh(std::shared_ptr<geometry::MotionTriangleMeshConnected> mesh,  ///< triangular mesh
                   double density,                                           ///< density of the body
                   std::shared_ptr<MotionMaterialSurface> material,              ///< surface contact material
                   double sphere_swept,                             ///< thickness (碰撞检测 robustness)
                   collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(std::shared_ptr<geometry::MotionTriangleMeshConnected> trimesh,
                   const std::string& name,
                   double density,
                   bool compute_mass,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material,
                   double sphere_swept);
};

/// 类： quick creation of rigid bodies with a shape made of a cluster of spheres.
/// In addition to the base class, this optionally sets the visualization and/or collision shape and automatically
/// calculates intertia properties based on the geometry. Note that the mass and inertia are computed as if spheres are
/// not intersecting! If a more precise mass/inertia estimation is needed when spheres are intersecting, change mass and
/// inertia after creation using more advanced formulas.
class MotionApi MotionBodyEasyClusterOfSpheres : public MotionBody {
  public:
    /// Create a MotionBody with optional sphere cluster mesh visualization and/or collision shapes. The cluster of spheres
    /// will be displaced so that their center of mass corresponds to the origin of the MotionBody. Mass and inertia are set
    /// automatically depending on density.
    MotionBodyEasyClusterOfSpheres(std::vector<MotionVector<>>& positions,                     ///< position of the spheres
                               std::vector<double>& radii,                             ///< sphere radius
                               double density,                                         ///< density of the body
                               bool visualize = true,                                  ///< create visualization asset
                               bool collide = false,                                   ///< enable collision
                               std::shared_ptr<MotionMaterialSurface> material = nullptr,  ///< surface contact material
                               std::shared_ptr<collision::MotionCollisionModel> collision_model =
                                   motion_types::make_shared<collision::MotionCollisionModelBullet>()  ///< 碰撞模型
    );

    /// Create a MotionBody with a sphere cluster mesh visualization and collision shapes using the specified collision
    /// model type. The cluster of spheres will be displaced so that their center of mass corresponds to the origin of
    /// the MotionBody. Mass and inertia are set automatically depending on density.
    MotionBodyEasyClusterOfSpheres(std::vector<MotionVector<>>& positions,              ///< position of the spheres
                               std::vector<double>& radii,                      ///< sphere radius
                               double density,                                  ///< density of the body
                               std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
                               collision::MotionCollisionSystemType collision_type  ///< 碰撞模型 type
    );

  private:
    void SetupBody(std::vector<MotionVector<>>& positions,
                   std::vector<double>& radii,
                   double density,
                   bool visualize,
                   bool collide,
                   std::shared_ptr<MotionMaterialSurface> material);
};

}  // end namespace motion

#endif
