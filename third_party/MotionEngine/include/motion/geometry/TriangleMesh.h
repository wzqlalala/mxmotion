#ifndef MOTION_C_TRIANGLEMESH_H
#define MOTION_C_TRIANGLEMESH_H

#include "motion/geometry/Triangle.h"

namespace motion {
namespace geometry {

/// 基类 for triangle meshes.
class MotionApi MotionTriangleMesh : public MotionGeometry {
  public:
    MotionTriangleMesh() {}
    virtual ~MotionTriangleMesh() {}

    /// Add a triangle to this triangle mesh, by specifying the three coordinates
    virtual void addTriangle(const MotionVector<>& vertex0, const MotionVector<>& vertex1, const MotionVector<>& vertex2) = 0;

    /// Add a triangle to this triangle mesh, by specifying a MotionTriangle
    virtual void addTriangle(const MotionTriangle& atriangle) = 0;

    /// 获取 number of triangles already added to this mesh
    virtual int getNumTriangles() const = 0;

    /// 获取 n-th triangle in mesh
    virtual MotionTriangle getTriangle(int index) const = 0;

    /// Clear all data
    virtual void Clear() = 0;

    /// Transform all vertexes, by displacing and rotating (rotation  via matrix, so also scaling if needed)
    virtual void Transform(const MotionVector<> displ, const MotionMatrix33<> rotscale) = 0;

    /// Transform all vertexes, by displacing and rotating (rotation  via matrix, so also scaling if needed)
    virtual void Transform(const MotionVector<> displ, const MotionQuaternion<> mquat = MotionQuaternion<>(1, 0, 0, 0));

    virtual GeometryType GetClassType() const override { return TRIANGLEMESH; }

    /// Compute bounding box along the directions defined by the given rotation matrix.
    virtual void GetBoundingBox(MotionVector<>& cmin, MotionVector<>& cmax, const MotionMatrix33<>& rot) const override;

    //// TODO
    //// virtual MotionVector<> Baricenter() const override;

    /// This is a surface
    virtual int GetManifoldDimension() const override { return 2; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionTriangleMesh, 0)

}  // end namespace motion

#endif
