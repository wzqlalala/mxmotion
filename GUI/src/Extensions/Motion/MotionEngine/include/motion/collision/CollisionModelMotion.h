#ifndef MOTION_COLLISION_MODEL_MOTION_H
#define MOTION_COLLISION_MODEL_MOTION_H

#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionShapeMotion.h"

#include "motion/math/MulticoreMath.h"

namespace motion {

// Forward references
class MotionBody;

namespace collision {

/// @addtogroup collision_mc
/// @{

/// Geometric model for the custom multicore Motion 碰撞系统.
class MotionApi MotionCollisionModelMotion : public MotionCollisionModel {
  public:
    MotionCollisionModelMotion();
    virtual ~MotionCollisionModelMotion();

    /// 返回 type of this 碰撞模型.
    virtual MotionCollisionSystemType GetType() const override { return MotionCollisionSystemType::MULTICORE; }

    /// Deletes all inserted geometries.
    /// Also, if you begin the definition of a model, AFTER adding
    /// the geometric description, remember to call the ClearModel().
    /// MUST be inherited by child classes! (ex for resetting also BV hierarchies)
    virtual int ClearModel() override;

    /// Builds the BV hierarchy.
    /// Call this function AFTER adding the geometric description.
    /// MUST be inherited by child classes! (ex for bulding BV hierarchies)
    virtual int BuildModel() override;

    /// 设置 position and orientation of the collision
    /// model as the rigid body current position.
    virtual void SyncPosition() override;

    /// 设置 pointer to the contactable object.
    virtual void SetContactable(MotionContactable* mc) override;

    //
    // GEOMETRY DESCRIPTION
    //
    //  The following functions must be called inbetween
    //  the ClearModel() BuildModel() pair.

    /// Add a sphere shape to this 碰撞模型.
    virtual bool AddSphere(                           //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< sphere radius
        const MotionVector<>& pos = MotionVector<>()          ///< center position in model coordinates
        ) override;

    /// Add an ellipsoid shape to this 碰撞模型.
    virtual bool AddEllipsoid(                        //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< x semi-axis
        double ry,                                    ///< y semi-axis
        double rz,                                    ///< z semi-axis
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a box shape to this 碰撞模型.
    virtual bool AddBox(                              //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double hx,                                    ///< x half-dimension
        double hy,                                    ///< y half-dimension
        double hz,                                    ///< z half-dimension
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a rounded box shape to this 碰撞模型.
    virtual bool AddRoundedBox(                       //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double hx,                                    ///< x half-dimension
        double hy,                                    ///< y half-dimension
        double hz,                                    ///< z half-dimension
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a triangle shape to this model, for collision purposes.
    virtual bool AddTriangle(                         //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        MotionVector<> A,                                 ///< triangle vertex A
        MotionVector<> B,                                 ///< triangle vertex B
        MotionVector<> C,                                 ///< triangle vertex C
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
    );

    /// Add a cylinder to this 碰撞模型 (default axis on Y direction).
    virtual bool AddCylinder(                         //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a cylindrical shell to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCylindricalShell(                 //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< cylinder radius
        double hlen,                                  ///< cylinder half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a rounded cylinder to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCylinder(                  //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddCone(                             //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a rounded cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCone(                      //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a capsule to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCapsule(                          //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< radius
        double hlen,                                  ///< half-length of capsule axis
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add a convex hull to this 碰撞模型. A convex hull is simply a point cloud that describe a convex
    /// polytope. Connectivity between the vertexes, as faces/edges in triangle meshes is not necessary.
    /// Points are passed as a list which is then copied into the model.
    virtual bool AddConvexHull(                          //
        std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
        const std::vector<MotionVector<double>>& pointlist,  ///< list of hull points
        const MotionVector<>& pos = MotionVector<>(),            ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)        ///< rotation in model coordinates
        ) override;

    /// Add a triangle mesh to this 碰撞模型.
    /// Note: if possible, for better performance, avoid triangle meshes and prefer simplified
    /// representations as compounds of primitive convex shapes (boxes, sphers, etc).
    virtual bool AddTriangleMesh(                           //
        std::shared_ptr<MotionMaterialSurface> material,        ///< surface contact material
        std::shared_ptr<geometry::MotionTriangleMesh> trimesh,  ///< the triangle mesh
        bool is_static,                                     ///< true if model doesn't move. May improve performance.
        bool is_convex,                                     ///< if true, a convex hull is used. May improve robustness.
        const MotionVector<>& pos = MotionVector<>(),               ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1),          ///< rotation in model coordinates
        double sphereswept_thickness = 0.0                  ///< outward sphere-swept layer (when supported)
        ) override;

    /// Add a barrel-like shape to this 碰撞模型 (main axis on Y direction).
    /// The barrel shape is made by lathing an arc of an ellipse around the vertical Y axis.
    /// The center of the ellipse is on Y=0 level, and it is offsetted by R_offset from
    /// the Y axis in radial direction. The two radii of the ellipse are R_vert (for the
    /// vertical direction, i.e. the axis parallel to Y) and R_hor (for the axis that
    /// is perpendicular to Y). Also, the solid is clamped with two discs on the top and
    /// the bottom, at levels Y_low and Y_high.
    virtual bool AddBarrel(                           //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double Y_low,                                 ///< bottom level
        double Y_high,                                ///< top level
        double R_vert,                                ///< ellipse semi-axis in vertical direction
        double R_hor,                                 ///< ellipse semi-axis in horizontal direction
        double R_offset,                              ///< lateral offset (radius at top and bottom)
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override;

    /// Add all shapes already contained in another model.
    virtual bool AddCopyOfAnotherModel(MotionCollisionModel* another) override;

    /// 返回 axis aligned 包围盒 for this collision model.
    virtual void GetAABB(MotionVector<>& bbmin, MotionVector<>& bbmax) const override;

    /// 返回 position and orientation of the 碰撞形状 with specified index, relative to the model frame.
    virtual MotionCoordsys<> GetShapePos(int index) const override;

    /// Return shape characteristic dimensions.
    /// The following 碰撞形状s are supported:
    /// <pre>
    /// SPHERE       radius
    /// BOX          x-halfdim y-halfdim z-halfdim
    /// ELLIPSOID    x-radius y-radius z-radius
    /// CYLINDER     x-radius z-radius halflength
    /// CYLSHELL     radius halflength
    /// CONE         x-radius z-radius halfheight
    /// CAPSULE      radius halflength
    /// ROUNDEDBOX   x-halfdim y-halfdim z-halfdim sphere_rad
    /// ROUNDEDCYL   x-radius z-radius halflength sphere_rad
    /// </pre>
    virtual std::vector<double> GetShapeDimensions(int index) const override;

    /// 返回一个 pointer to the associated body.
    MotionBody* GetBody() const { return mbody; }

    /// 设置 pointer to the owner rigid body.
    void SetBody(MotionBody* body) { mbody = body; }

    std::vector<real3> local_convex_data;

    MotionVector<> aabb_min;
    MotionVector<> aabb_max;

  protected:
    MotionBody* mbody;
};

/// @} collision_mc

}  // end namespace collision
}  // end namespace motion

#endif
