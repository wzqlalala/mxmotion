#ifndef MOTION_COLLISION_MODEL_BULLET_H
#define MOTION_COLLISION_MODEL_BULLET_H

#include <memory>
#include <vector>

#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionShapeBullet.h"
#include "motion/geometry/LinePath.h"
#include "motion/collision/bullet/BulletCollision/CollisionShapes/cbtCompoundShape.h"

// forward references
class cbtCollisionObject;
// class cbtCollisionShape;

namespace motion {

// forward references
class MotionBody;

namespace collision {

class MotionConvexDecomposition;
class MotionUnionPrismFilter;
struct MotionSteppedZPartition;

/// @addtogroup collision_bullet
/// @{

/// Class defining the Bullet 几何模型 for collision detection.
class MotionApi MotionCollisionModelBullet : public MotionCollisionModel {
  protected:
    std::unique_ptr<cbtCollisionObject> bt_collision_object;  ///< Bullet collision object containing Bullet geometries
    std::shared_ptr<cbtCompoundShape> bt_compound_shape;  ///< Compound for models with more than one 碰撞形状

  public:
    MotionCollisionModelBullet();
    virtual ~MotionCollisionModelBullet();

    /// 返回 type of this 碰撞模型.
    virtual MotionCollisionSystemType GetType() const override { return MotionCollisionSystemType::BULLET; }

    /// Delete all inserted geometries.
    /// Addition of 碰撞形状s must be done between calls to ClearModel() and BuildModel().
    /// This function must be invoked before adding geometric 碰撞形状s.
    virtual int ClearModel() override;

    /// Complete the construction of the 碰撞模型 (build the BV hierarchy).
    /// Addition of 碰撞形状s must be done between calls to ClearModel() and BuildModel().
    /// This function must be invoked after all geometric 碰撞形状s have been added.
    virtual int BuildModel() override;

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

    /// Add a cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddCone(                             //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override {
        return false;
    }

    /// Add a capsule to this 碰撞模型 (default axis in Y direction).
    virtual bool AddCapsule(                          //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius,                                ///< radius
        double hlen,                                  ///< half-length of capsule axis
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
        ) override {
        return false;
    }

    /// Add a rounded cylinder to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCylinder(                  //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override {
        return false;
    }

    /// Add a rounded cone to this 碰撞模型 (default axis on Y direction).
    virtual bool AddRoundedCone(                      //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double rx,                                    ///< radius (X direction)
        double rz,                                    ///< radius (Z direction)
        double hy,                                    ///< half length
        double sphere_r,                              ///< radius of sweeping sphere
        const MotionVector<>& pos = MotionVector<>(),         ///< center position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)     ///< rotation in model coordinates
        ) override {
        return false;
    }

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

    /// CUSTOM for this class only: add a concave triangle mesh that will be managed
    /// by GImpact mesh-mesh algorithm. Note that, despite this can work with
    /// arbitrary meshes, there could be issues of robustness and precision, so
    /// when possible, prefer simplified representations as compounds of convex
    /// shapes of boxes/spheres/etc.. type.
    virtual bool AddTriangleMeshConcave(                    //
        std::shared_ptr<MotionMaterialSurface> material,        ///< surface contact material
        std::shared_ptr<geometry::MotionTriangleMesh> trimesh,  ///< the triangle mesh
        const MotionVector<>& pos = MotionVector<>(),               ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)           ///< rotation in model coordinates
    );

    /// CUSTOM for this class only: add a concave triangle mesh that will be decomposed
    /// into a compound of convex shapes. Decomposition could be more efficient than
    /// AddTriangleMeshConcave(), but preprocessing decomposition might take a while, and
    /// decomposition result is often approximate. Therefore, despite this can work with
    /// arbitrary meshes, there could be issues of robustness and precision, so
    /// when possible, prefer simplified representations as compounds of convex
    /// shapes of boxes/spheres/etc.. type.
    virtual bool AddTriangleMeshConcaveDecomposed(               //
        std::shared_ptr<MotionMaterialSurface> material,             ///< surface contact material
        std::shared_ptr<MotionConvexDecomposition> mydecomposition,  ///< convex mesh decomposition
        const MotionVector<>& pos = MotionVector<>(),                    ///< origin position in model coordinates
        const MotionMatrix33<>& rot = MotionMatrix33<>(1)                ///< rotation in model coordinates
    );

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
        ) override;

    /// Add a point-like sphere, that will collide with other geometries, but won't ever create contacts between them.
    virtual bool AddPoint(                            //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        double radius = 0,                            ///< node radius
        const MotionVector<>& pos = MotionVector<>()          ///< center position in model coordinates
        ) override;

    /// Add a triangle from  mesh.
    /// For efficiency, points are stored as pointers. Thus, the user must
    /// take care of memory management and of dangling pointers.
    virtual bool AddTriangleProxy(                    //
        std::shared_ptr<MotionMaterialSurface> material,  ///< surface contact material
        MotionVector<>* p1,                               ///< points to vertex1 coords
        MotionVector<>* p2,                               ///< points to vertex2 coords
        MotionVector<>* p3,                               ///< points to vertex3 coords
        MotionVector<>* ep1,                              ///< points to neighbouring vertex at edge1 if any
        MotionVector<>* ep2,                              ///< points to neighbouring vertex at edge1 if any
        MotionVector<>* ep3,                              ///< points to neighbouring vertex at edge1 if any
        bool mowns_vertex_1,         ///< vertex is owned by this triangle (otherwise, owned by neighbour)
        bool mowns_vertex_2,         ///< vertex is owned by this triangle (otherwise, owned by neighbour)
        bool mowns_vertex_3,         ///< vertex is owned by this triangle (otherwise, owned by neighbour)
        bool mowns_edge_1,           ///< edge is owned by this triangle (otherwise, owned by neighbour)
        bool mowns_edge_2,           ///< edge is owned by this triangle (otherwise, owned by neighbour)
        bool mowns_edge_3,           ///< edge is owned by this triangle (otherwise, owned by neighbour)
        double msphereswept_rad = 0  ///< sphere swept triangle ('fat' triangle, improves robustness)
    );

    /// Add all shapes already contained in another model.
    /// The 'another' model must be of MotionCollisionModelBullet subclass.
    virtual bool AddCopyOfAnotherModel(MotionCollisionModel* another) override;

    virtual void SetFamily(int mfamily) override;
    virtual int GetFamily() override;
    virtual void SetFamilyMaskNoCollisionWithFamily(int mfamily) override;
    virtual void SetFamilyMaskDoCollisionWithFamily(int mfamily) override;
    virtual bool GetFamilyMaskDoesCollisionWithFamily(int mfamily) override;

    /// 设置 collision family group of this model.
    /// This is an alternative way of specifying the collision family for this
    /// object.  The value family_group must have a single bit set (i.e. it must
    /// be a power of 2). The corresponding family is then the bit position.
    virtual void SetFamilyGroup(short int group) override;

    /// 设置 collision mask for this model.
    /// Any set bit in the specified mask indicates that this model collides with
    /// all objects whose family is equal to the bit position.
    virtual void SetFamilyMask(short int mask) override;

    /// 返回 axis aligned 包围盒 (AABB) of the collision model,
    /// i.e. max-min along the x,y,z world axes. Remember that SyncPosition()
    /// should be invoked before calling this.
    virtual void GetAABB(MotionVector<>& bbmin, MotionVector<>& bbmax) const override;

    /// 设置 position and orientation of the collision
    /// model as the current position of the corresponding MotionContactable
    virtual void SyncPosition() override;

    /// Set or clear the Bullet CF_STATIC_OBJECT flag on the underlying
    /// collision object. This must match the body's fixed/dynamic state.
    void SetBulletStaticFlag(bool is_static);

    /// If the 碰撞形状 is a sphere, resize it and return true (if no
    /// sphere is found in this 碰撞形状, return false).
    /// It can also change the outward envelope; the inward margin is automatically the radius of the sphere.
    bool SetSphereRadius(double coll_radius, double out_envelope);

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
    /// </pre>
    virtual std::vector<double> GetShapeDimensions(int index) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    /// HACD hull 穿透修正：是否缓存了参考网格（body 局部系原始三角网格）。
    /// 非凸动态网格走 HACD 凸分解时，hull 是原网格的凸包近似，表面外凸
    /// （贴面配合处可达毫米级），hull 距离会把真实间隙虚报为大穿透。
    bool HasReferenceMeshes() const { return !m_refmeshes_local.empty(); }

    /// 参考网格查询：body 局部系点 p 到缓存网格的最近距离。
    /// dist_out：无符号最近距离；signed_out：最近三角形平面有符号距离（外正内负）。
    /// 返回 false 表示无参考网格或查询退化。
    bool ReferenceMeshQuery(const MotionVector<>& p_local, double& dist_out, double& signed_out) const;

    /// 分层凸棱柱路由（Codex 文档 §3/§4）：把直拉伸网格的分层凸棱柱分片作为
    /// 凸包加入本模型（每片以质心居中、子形状位姿补回），分片并集登记到外表面
    /// 过滤器（模型局部系），供 ReportContacts 拒绝分片人工内接缝接触。
    bool AddTriangleMeshSteppedZPrisms(std::shared_ptr<MotionMaterialSurface> material,
                                       const MotionSteppedZPartition& partition,
                                       const MotionVector<>& pos,
                                       const MotionMatrix33<>& rot);

    /// 是否启用了分层凸棱柱路由（登记了并集外表面过滤器）。
    bool HasUnionPrismFilter() const { return m_prism_filter != nullptr; }

    /// 返回分层凸棱柱并集外表面过滤器（无则 nullptr）。
    const MotionUnionPrismFilter* GetUnionPrismFilter() const { return m_prism_filter.get(); }
    std::shared_ptr<const MotionUnionPrismFilter> GetUnionPrismFilterSnapshot() const { return m_prism_filter; }

  private:
    void injectShape(const MotionVector<>& pos, const MotionMatrix33<>& rot, MotionCollisionShapeBullet* shape);

    void onFamilyChange();

    cbtCollisionObject* GetBulletModel() { return bt_collision_object.get(); }

    std::vector<std::shared_ptr<geometry::MotionTriangleMesh>> m_trimeshes;

    /// HACD hull 穿透修正用的参考网格（顶点已变换到 body 局部系；每个
    /// AddTriangleMesh 的非凸动态分解网格一份）。
    std::vector<std::shared_ptr<geometry::MotionTriangleMesh>> m_refmeshes_local;

    /// 分层凸棱柱路由的并集外表面过滤器（模型局部系；跨多次 AddTriangleMesh
    /// 累加，并集语义）。为空表示未启用该路由。
    std::shared_ptr<MotionUnionPrismFilter> m_prism_filter;

    friend class MotionCollisionSystemBullet;
    friend class MotionCollisionSystemBulletMulticore;
};

/// @} collision_bullet

}  // end namespace collision

MOTION_CLASS_VERSION(collision::MotionCollisionModelBullet, 0)

}  // end namespace motion

#endif
