#ifndef MOTION_MESH_FILE_LOADER_H
#define MOTION_MESH_FILE_LOADER_H

#include <map>

#include "motion/fea/ElementShellANCF_3423.h"
#include "motion/fea/ElementShellBST.h"
#include "motion/fea/Mesh.h"
#include "motion/core/Matrix.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{

/// Collection of mesh file loader utilities.
class MotionApi MotionMeshFileLoader {
  public:
    /// Load tetrahedrons from .node and .ele files as saved by TetGen.
    /// The file format for .node (with point# starting from 1) is:
    ///   [# of points] [dimension (only 3)] [# of attributes (only 0)] [markers (only 0)]
    ///   [node #] [x] [y] [z]
    ///   [node #] [x] [y] [z]   etc.
    /// The file format for .ele (with tet# starting from 1) is:
    ///   [# of tetrahedrons] [dimension (only 4 supported)] [# of attributes (only 0)]
    ///   [tet #] [node #] [node #] [node #] [node #]
    ///   [tet #] [node #] [node #] [node #] [node #]   etc.
    /// If you pass a material inherited by MotionContinuumElastic, nodes with 3D motion are used, and corotational
    /// elements.
    /// If you pass a material inherited by MotionContinuumPoisson3D, nodes with scalar field are used (ex. thermal,
    /// electrostatics, etc)
    static void FromTetGenFile(
        std::shared_ptr<MotionMesh> mesh,                      ///< destination mesh
        const char* filename_node,                         ///< name of the .node file
        const char* filename_ele,                          ///< name of the .ele  file
        std::shared_ptr<MotionContinuumMaterial> my_material,  ///< material for the created tetahedrons
        MotionVector<> pos_transform = VNULL,                  ///< optional displacement of imported mesh
        MotionMatrix33<> rot_transform = MotionMatrix33<>(1)       ///< optional rotation/scaling of imported mesh
    );

    /// Load tetrahedrons, if any, saved in a .inp file for Abaqus.
    static void FromAbaqusFile(
        std::shared_ptr<MotionMesh> mesh,                      ///< destination mesh
        const char* filename,                              ///< input file name
        std::shared_ptr<MotionContinuumMaterial> my_material,  ///< material for the created tetahedrons
        std::map<std::string, std::vector<std::shared_ptr<MotionNodeFEAbase> > >&
            node_sets,                                 ///< vect of vectors of 'marked'nodes
        MotionVector<> pos_transform = VNULL,              ///< optional displacement of imported mesh
        MotionMatrix33<> rot_transform = MotionMatrix33<>(1),  ///< optional rotation/scaling of imported mesh
        bool discard_unused_nodes =
            true  ///< if true, Abaqus nodes that are not used in elements or sets are not imported in C::E
    );

    static void ANCFShellFromGMFFile(
        std::shared_ptr<MotionMesh> mesh,                      ///< destination mesh
        const char* filename,                              ///< complete filename
        std::shared_ptr<MotionMaterialShellANCF> my_material,  ///< material to be given to the shell
        std::vector<double>& node_ave_area,                ///< output the average area of the nodes
        std::vector<int>& BC_nodes,                        ///< material to be given to the shell
        MotionVector<> pos_transform = VNULL,                  ///< optional displacement of imported mesh
        MotionMatrix33<> rot_transform = MotionMatrix33<>(1),      ///< optional rotation/scaling of imported mesh
        double scaleFactor = 1,                            ///< import scale factor
        bool printNodes = false,                           ///< display the imported nodes
        bool printElements = false                         ///< display the imported elements
    );

    /// Load a triangle mesh in Wavefront OBJ file format, and convert it into a mesh of 壳单元s of MotionElementShellBST type.
    static void BSTShellFromObjFile(
        std::shared_ptr<MotionMesh> mesh,                           ///< destination mesh
        const char* filename,                                   ///< .obj mesh complete filename
        std::shared_ptr<MotionMaterialShellKirchhoff> my_material,  ///< material to be given to the 壳单元s
        double my_thickness,                                    ///< thickness to be given to 壳单元s
        MotionVector<> pos_transform = VNULL,                       ///< optional displacement of imported mesh
        MotionMatrix33<> rot_transform = MotionMatrix33<>(1)            ///< optional rotation/scaling of imported mesh
    );
};

/// @} fea_utils

}  // end namespace fea
}  // end namespace motion

#endif
