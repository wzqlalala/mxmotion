#ifndef MOTION_COLLISION_MODEL_H
#define MOTION_COLLISION_MODEL_H

#include <vector>

#include "motion/Config.h"
#include "motion/core/ApiCE.h"
#include "motion/core/Coordsys.h"
#include "motion/core/Matrix33.h"
#include "motion/geometry/LinePath.h"
#include "motion/geometry/TriangleMesh.h"
#include "motion/physics/Contactable.h"
#include "motion/collision/CollisionShape.h"

namespace motion {

// forward references
class MotionPhysicsItem;

namespace collision {

/// @addtogroup motion_collision
/// @{

/// Collision engine type.
enum class MotionCollisionSystemType {
    BULLET,  ///< Bullet-based 碰撞检测 system
    MULTICORE,  ///< Motion multicore 碰撞检测 system
    OTHER    ///< other type (external)
};

/// Class defining the 几何模型 for collision detection.
/// A MotionCollisionModel contains all geometric shapes on a rigid body, for collision purposes.
class MotionApi MotionCollisionModel {
  public:
    MotionCollisionModel();
    virtual ~MotionCollisionModel() {}

    /// 返回 type of this 碰撞模型.
    virtual MotionCollisionSystemType GetType() const = 0;

    /// Delete all inserted geometries.
    /// Addition of 碰撞形状s must be done between calls to ClearModel() and BuildModel().
    /// This function must be invoked before adding geometric 碰撞形状s.
    virtual int ClearModel() = 0;

    /// Complete the construction of the 碰撞模型.
    /// Addition of 碰撞形状s must be done between calls to ClearModel() and BuildModel().
    /// This function must be invoked after all geometric 碰撞形状s have been added.
    virtual int BuildModel() = 0;

    //
    // GEOMETRY DESCRIPTION
    //
    // The following functions must be called in between calls to ClearModel() and BuildModel().
    // The class must implement automatic deletion of the created geometries at class destruction time and at
    // ClearModel(). Return value is true if the child class implements the corresponding type of geometry.
    // If created, the shape must be added to the model's list of shapes.

    /// Add a sphere shape to this 碰撞模型.
    virtual bool AddSphere(                           //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< sphere radius
        const MotionVector<>& pos = MotionVector<>()          ///< center position in model coordinates
        ) = 0;

    /// Add an ellipsoid shape to this 碰撞模型.
    virtual bool AddEllipsoid(                        //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< x semi-axis
        double ry,                                    ///< y semi-axis
        double rz,                                    ///< z semi-axis
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a box shape to this 碰撞模型.
    virtual bool AddBox(                              //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double hx,                                    ///< x half-dimension
        double hy,                                    ///< y half-dimension
        double hz,                                    ///< z half-dimension
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a cylinder to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCylinder(                         //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a cylindrical shell to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCylindricalShell(                 //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< cylinder radius
        double hlen,                                  ///< cylinder half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddCone(                             //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a capsule to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCapsule(                          //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< radius
        double hlen,                                  ///< half-length of capsule axis
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a rounded box shape to this 碰撞模型.
    virtual bool AddRoundedBox(                       //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double hx,                                    ///< x half-dimension
        double hy,                                    ///< y half-dimension
        double hz,                                    ///< z half-dimension
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a rounded cylinder to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCylinder(                  //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a rounded cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCone(                      //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) = 0;

    /// Add a convex hull to this 碰撞模型. A convex hull is simply a point cloud that describe a convex
    /// polytope. Connectivity between the vertexes, as faces/edges in triangle meshes is not necessary.
    /// Points are passed as a list which is then copied into the model.
    virtual bool AddConvexHull(                          //
        std::shared_ptr<MotionMaterialSurface> material,     ///< surface contact material
        const std::vector<MotionVector<double>>& pointlist,  ///< list of hull points
        const MotionVector<>& pos = MotionVector<>(),            ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)        ///< rotation in model coordinates
        ) = 0;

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
        ) = 0;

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
        ) = 0;

    /// Add a 2D closed line, defined on the XY plane passing by pos and aligned as rot,
    /// that defines a 2D 碰撞形状 that will collide with another 2D line of the same type
    /// if aligned on the same plane. This is useful for mechanisms that work on a plane, and that
    /// require more precise collision that is not possible with current 3D shapes. For example,
    /// the line can contain concave or convex round fillets.
    /// Requirements:
    /// - the line must be clockwise for inner material, (counterclockwise=hollow, material outside)
    /// - the line must contain only MotionLineSegment and MotionLineArc sub-lines
    /// - the sublines must follow in the proper order, with coincident corners, and must be closed.
    virtual bool Add2Dpath(                           //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        std::shared_ptr<geometry::MotionLinePath> mpath,  ///< 2D curve path
        const MotionVector<>& pos = MotionVector<>(),         ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1),    ///< rotation in model coordinates
        const double thickness = 0.001                ///< line thickness
    ) {
        return true;
    }

    /// Add a point-like sphere, that will collide with other geometries, but won't ever create contacts between them.
    virtual bool AddPoint(                            //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius = 0,                            ///< node radius
        const MotionVector<>& pos = MotionVector<>()          ///< center position in model coordinates
    ) {
        this->AddSphere(material, radius, pos);
        return true;
    }

    /// Add all shapes already contained in another model. If possible, derived classes should implement this so that
    /// underlying shapes are shared (not copied) among the models.
    virtual bool AddCopyOfAnotherModel(MotionCollisionModel* another) = 0;

    /// Add a cluster of convex hulls specified in a '.chulls' file description. The file is an ascii text that contains
    /// lines with "[x] [y] [z]" coordinates of the convex hulls. Hulls are separated by lines with "hull". Inherited
    /// classes should not need to implement/overload this, because this base implementation basically calls
    /// AddConvexHull() n times while parsing the file, that is enough.
    virtual bool AddConvexHullsFromFile(              //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        MotionStreamInAscii& mstream,                     ///< input data file
        const MotionVector<>& pos = MotionVector<>(),         ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
    );

    // OTHER FUNCTIONS

    /// 获取 pointer to the contactable object.
    MotionContactable* GetContactable() { return mcontactable; }

    /// 设置 pointer to the contactable object.
    /// A derived class may override this, but should always invoke this base class implementation.
    virtual void SetContactable(MotionContactable* mc) { mcontactable = mc; }

    /// 获取 pointer to the client owner MotionPhysicsItem.
    /// Default: just casts GetContactable(). Just for backward compatibility.
    /// It might return null if contactable not inherited by  MotionPhysicsItem.
    /// ***TODO*** remove the need of MotionPhysicsItem*, just use MotionContactable* in all code
    virtual MotionPhysicsItem* GetPhysicsItem();

    /// Synchronize the position and orientation of the 碰撞模型 to the associated contactable.
    virtual void SyncPosition() = 0;

    /// By default, all collision objects belong to family n.0,
    /// but you can set family in range 0..15. This is used when
    /// the objects collided with another: the contact is created
    /// only if the family is within the 'family mask' of the other,
    /// and viceversa.
    /// These default implementations use the family group.
    virtual void SetFamily(int mfamily);
    virtual int GetFamily();

    /// By default, family mask is all turned on, so all families
    /// can collide with this object, but you can turn on-off some bytes
    /// of this mask so that some families do not collide.
    /// When two objects collide, the contact is created
    /// only if the family is within the 'family mask' of the other,
    /// and viceversa.
    /// These default implementations use the family mask.
    virtual void SetFamilyMaskNoCollisionWithFamily(int mfamily);
    virtual void SetFamilyMaskDoCollisionWithFamily(int mfamily);

    /// Tells if the family mask of this collision object allows
    /// for the collision with another collision object belonging to
    /// a given family.
    /// This default implementation uses the family mask.
    virtual bool GetFamilyMaskDoesCollisionWithFamily(int mfamily);

    /// 返回 collision family group of this model.
    /// The collision family of this model is the position of the single set bit in the return value.
    virtual short int GetFamilyGroup() const { return family_group; }

    /// 设置 collision family group of this model.
    /// This is an alternative way of specifying the collision family for this
    /// object.  The value family_group must have a single bit set (i.e. it must
    /// be a power of 2). The corresponding family is then the bit position.
    virtual void SetFamilyGroup(short int group);

    /// 返回 collision mask for this model.
    /// Each bit of the return value indicates whether this model collides with
    /// the corresponding family (bit set) or not (bit unset).
    virtual short int GetFamilyMask() const { return family_mask; }

    /// 设置 collision mask for this model.
    /// Any set bit in the specified mask indicates that this model collides with
    /// all objects whose family is equal to the bit position.
    virtual void SetFamilyMask(short int mask);

    // TOLERANCES, ENVELOPES, THRESHOLDS

    /// 设置 suggested collision 'inward safe margin' for the
    /// shapes to be added from now on, using the AddBox,
    /// AddCylinder etc (where, if this margin is too high for some
    /// thin or small shapes, it may be clamped).
    /// If dist\<0 and interpretation occurs (ex.for numerical errors) within
    /// this 'safe margin' inward range, 碰撞检测 is still fast
    /// and reliable (beyond this, for deep penetrations, CD still works,
    /// but might be slower and less reliable)
    /// Call this BEFORE adding the shapes into the model.
    /// Side effect: think at the margin as a radius of a 'smoothing' fillet
    /// on all corners of the shapes - that's why you cannot exceed with this.
    virtual void SetSafeMargin(double amargin) { model_safe_margin = (float)amargin; }
    /// 返回 inward safe margin (see SetSafeMargin() )
    virtual float GetSafeMargin() { return model_safe_margin; }

    /// 设置 suggested collision outward 'envelope' (used from shapes
    /// added, from now on, to this 碰撞模型).  This 'envelope' is a
    /// surrounding invisible volume which extends outward from the
    /// surface, and it is used to detect contacts a bit before shapes
    /// come into contact, i.e. when dist\>0. However contact points will stay
    /// on the true surface of the geometry, not on the external surface of the
    /// envelope.
    /// Call this BEFORE adding the shapes into the model.
    /// Side effect: AABB are 'expanded' outward by this amount, so if you
    /// exaggerate with this value, CD might be slower and too sensible.
    /// On the other hand, if you set this value to 0, contacts are detected
    /// only for dist<=0, thus causing unstable simulation.
    virtual void SetEnvelope(double amargin) { model_envelope = (float)amargin; }

    /// 返回 outward safe margin (see SetEnvelope() )
    virtual float GetEnvelope() { return model_envelope; }

    /// Using this function BEFORE you start creating 碰撞形状s,
    /// it will make all following 碰撞形状s to take this collision
    /// envelope (safe outward layer) as default.
    /// Easier than calling SetEnvelope() all the times.
    static void SetDefaultSuggestedEnvelope(double menv);

    /// Using this function BEFORE you start creating 碰撞形状s,
    /// it will make all following 碰撞形状s to take this collision
    /// margin (inward penetration layer) as default. If you call it again later, it will have no effect,
    /// except for shapes created later.
    /// Easier than calling SetMargin() all the times.
    static void SetDefaultSuggestedMargin(double mmargin);

    static double GetDefaultSuggestedEnvelope();
    static double GetDefaultSuggestedMargin();

    /// 返回 axis aligned 包围盒 (AABB) of the collision model,
    /// i.e. max-min along the x,y,z world axes. Remember that SyncPosition()
    /// should be invoked before calling this.
    virtual void GetAABB(MotionVector<>& bbmin, MotionVector<>& bbmax) const = 0;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    /// 返回 number of 碰撞形状s in this model.
    int GetNumShapes() const { return (int)m_shapes.size(); }

    /// Get the list of 碰撞形状s in this model.
    const std::vector<std::shared_ptr<MotionCollisionShape>>& GetShapes() const { return m_shapes; }

    /// Get the 碰撞形状 with specified index.
    std::shared_ptr<MotionCollisionShape> GetShape(int index) { return m_shapes[index]; }

    /// 返回 position and orientation of the 碰撞形状 with specified index, relative to the model frame.
    virtual MotionCoordsys<> GetShapePos(int index) const = 0;

    /// Return shape characteristic dimensions.
    /// A derived class should implement this function for as many of the following shapes as possible.
    /// <pre>
    /// SPHERE       radius
    /// BOX          x-halfdim y-halfdim z-halfdim
    /// ELLIPSOID    x-radius y-radius z-radius
    /// CYLINDER     x-radius z-radius halflength
    /// CONE         x-radius z-radius halfheight
    /// CAPSULE      radius halflength
    /// ROUNDEDBOX   x-halfdim y-halfdim z-halfdim sphere_rad
    /// ROUNDEDCYL   x-radius z-radius halflength sphere_rad
    /// </pre>
    virtual std::vector<double> GetShapeDimensions(int index) const = 0;

    /// Set the contact material for the 碰撞形状 with specified index.
    void SetShapeMaterial(int index, std::shared_ptr<MotionMaterialSurface> mat);

    /// Set the contact material for all 碰撞形状s in the model (all shapes will share the material).
    /// This function is useful in adjusting contact material properties for objects imported from outside (e.g., from SolidWorks).
    void SetAllShapesMaterial(std::shared_ptr<MotionMaterialSurface> mat);

  protected:
    /// Copy the 碰撞形状s from another model.
    void CopyShapes(MotionCollisionModel* other);

    virtual float GetSuggestedFullMargin() { return model_envelope + model_safe_margin; }

    float model_envelope;         ///< Maximum envelope: surrounding volume from surface to the exterior
    float model_safe_margin;      ///< Maximum margin value to be used for fast penetration contact detection
    MotionContactable* mcontactable;  ///< Pointer to the contactable object

    short int family_group;  ///< Collision family group
    short int family_mask;   ///< Collision family mask

    std::vector<std::shared_ptr<MotionCollisionShape>> m_shapes;  ///< list of 碰撞形状s in model
};

/// @} motion_collision

}  // end namespace collision

MOTION_CLASS_VERSION(collision::MotionCollisionModel, 0)

}  // end namespace motion

#endif
