#ifndef MOTION_MESHSURFACE_H
#define MOTION_MESHSURFACE_H

#include "motion/physics/Loadable.h"
#include "motion/fea/ElementBase.h"

namespace motion {
namespace fea {

/// @addtogroup motion_fea
/// @{

// Forward references (for parent hierarchy pointer)
class MotionMesh;

/// Class which defines a surface for a mesh FEA elements.
/// The contact surface is a collection of pointers to  MotionLoadableUV objects, which can be shells in the mesh or proxies
/// to faces of solid elements (such as MotionTetrahedronFace or MotionHexahedronFace).
class MotionApi MotionMeshSurface {
  public:
    MotionMeshSurface(MotionMesh* parentmesh = nullptr) : mmesh(parentmesh) {}
    virtual ~MotionMeshSurface() {}

    /// Get owner mesh.
    MotionMesh* GetMesh() { return mmesh; }

    /// Set owner mesh.
    void SetMesh(MotionMesh* mm) { mmesh = mm; }

    /// Direct access to the list of faces.
    std::vector<std::shared_ptr<MotionLoadableUV> >& GetFacesList() { return faces; }

    /// Add a single mesh face.
    /// Note that this function does not check for double insertion of the same face.
    virtual void AddFace(std::shared_ptr<MotionLoadableUV> mface) { faces.push_back(mface); }

    /// Add multiple faces of FEM elements given a set of nodes at vertexes.
    /// Scan all the 有限元s already added in the parent MotionMesh, and check if any has a face whose vertexes are
    /// all in the given node set; if so, add it to this mesh surface, with these rules:
    /// - surface elements inherited from MotionLoadableUV: the element is added
    /// - face of MotionElementTetrahedron : a MotionTetrahedronFace proxy is created and added
    /// - face of MotionElementHexahedron : a MotionHexahedronFace proxy is created and added
    virtual void AddFacesFromNodeSet(std::vector<std::shared_ptr<MotionNodeFEAbase> >& node_set);

    /// Find faces on the outer boundary of a solid mesh.
    /// Scan all the 有限元s already added in the parent MotionMesh and add the faces that are not shared.
    virtual void AddFacesFromBoundary();

  private:
    std::vector<std::shared_ptr<MotionLoadableUV> > faces;  ///< mesh faces
    std::shared_ptr<MotionMaterialSurface> matsurface;      ///< contact material
    MotionMesh* mmesh;                                      ///< parent mesh
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
