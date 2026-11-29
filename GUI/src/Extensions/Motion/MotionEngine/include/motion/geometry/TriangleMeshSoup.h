#ifndef MOTION_C_TRIANGLEMESHSOUP_H
#define MOTION_C_TRIANGLEMESHSOUP_H

#include <cmath>

#include "motion/geometry/TriangleMesh.h"

namespace motion {
namespace geometry {

/// A basic triangle mesh: just a list of triangles (no edge connectivity info).
class MotionApi MotionTriangleMeshSoup : public MotionTriangleMesh {
  private:
    std::vector<MotionTriangle> m_triangles;  ///< triangle list

  public:
    MotionTriangleMeshSoup() {}
    MotionTriangleMeshSoup(const MotionTriangleMeshSoup& source);

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionTriangleMeshSoup* Clone() const override { return new MotionTriangleMeshSoup(*this); }

    /// Create and return a MotionTriangleMeshConnected from a Wavefront OBJ file.
    /// If an error occurrs during loading, an empty shared pointer is returned.
    static std::shared_ptr<MotionTriangleMeshSoup> CreateFromWavefrontFile(const std::string& filename);

    /// Load from the given Wavefront .obj file
    bool LoadWavefrontMesh(std::string filename);

    /// Access the n-th triangle in mesh
    ////virtual MotionTriangle& Triangle(int index) { return m_triangles[index]; }

    /// Add a triangle to this triangle mesh, by specifying the three coordinates
    virtual void addTriangle(const MotionVector<>& vertex0, const MotionVector<>& vertex1, const MotionVector<>& vertex2) override;

    /// Add a triangle to this triangle mesh, by specifying a MotionTriangle
    virtual void addTriangle(const MotionTriangle& atriangle) override { m_triangles.push_back(atriangle); }

    /// 获取 number of triangles already added to this mesh
    virtual int getNumTriangles() const override { return (int)m_triangles.size(); }

    /// Access the n-th triangle in mesh
    virtual MotionTriangle getTriangle(int index) const override { return m_triangles[index]; }

    /// 获取 list of triangles.
    std::vector<MotionTriangle>& getTriangles() { return m_triangles; }

    /// Clear all data
    virtual void Clear() override { this->m_triangles.clear(); }

    /// Transform all vertexes, by displacing and rotating (rotation  via matrix, so also scaling if needed)
    virtual void Transform(const MotionVector<> displ, const MotionMatrix33<> rotscale) override;

    virtual GeometryType GetClassType() const override { return TRIANGLEMESH_SOUP; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace geometry

MOTION_CLASS_VERSION(geometry::MotionTriangleMeshSoup, 0)

}  // end namespace motion

#endif
