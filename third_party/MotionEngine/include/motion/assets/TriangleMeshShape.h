#ifndef MOTION_TRIANGLEMESHSHAPE_H
#define MOTION_TRIANGLEMESHSHAPE_H

#include <vector>

#include "motion/assets/VisualShape.h"
#include "motion/geometry/TriangleMeshConnected.h"

namespace motion {

/// 类： referencing a triangle mesh shape that can be visualized in some way.
/// A MotionTriangleMeshShape can be attached to a physics object.
/// Provides various rendering options (e.g., drawing as wireframe, performing backface culling, etc.) which may not be
/// supported by a particular 可视化 system.
class MotionApi MotionTriangleMeshShape : public MotionVisualShape {
  public:
    MotionTriangleMeshShape();
    ~MotionTriangleMeshShape() {}

    std::shared_ptr<geometry::MotionTriangleMeshConnected> GetMesh() { return trimesh; }

    /// Associate the mesh asset with a triangle mesh geometry.  
    /// Optionally, if `load_materials` is set to `true` and if the provided trimesh was loaded from a Wavefront OBJ file, 
    /// associated material files are searched for and 可视化 materials loaded.
    void SetMesh(std::shared_ptr<geometry::MotionTriangleMeshConnected> mesh, bool load_materials = true);

    bool IsWireframe() const { return wireframe; }
    void SetWireframe(bool mw) { wireframe = mw; }

    bool IsBackfaceCull() const { return backface_cull; }
    void SetBackfaceCull(bool mbc) { backface_cull = mbc; }

    const std::string& GetName() const { return name; }
    void SetName(const std::string& mname) { name = mname; }

    const MotionVector<>& GetScale() const { return scale; }
    void SetScale(const MotionVector<>& mscale) { scale = mscale; }

    void SetFixedConnectivity() { fixed_connectivity = true; }
    bool FixedConnectivity() const { return fixed_connectivity; }
    void SetModifiedVertices(std::vector<int> vertices) { modified_vertices = vertices; }
    const std::vector<int>& GetModifiedVertices() const { return modified_vertices; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::shared_ptr<geometry::MotionTriangleMeshConnected> trimesh;

    bool wireframe;
    bool backface_cull;

    std::string name;
    MotionVector<> scale;

    bool fixed_connectivity;
    std::vector<int> modified_vertices;
};

MOTION_CLASS_VERSION(MotionTriangleMeshShape, 0)

}  // end namespace motion

#endif
