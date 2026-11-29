#ifndef MOTION_MESH_EXPORTER_H
#define MOTION_MESH_EXPORTER_H

#include "motion/fea/ElementHexaANCF_3813.h"
#include "motion/fea/ElementCableANCF.h"
#include "motion/fea/ElementShellANCF_3423.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyz.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{

/// Collection of mesh file writer utilities.

class MotionApi MotionMeshExporter {
  public:
    /// Write FEA mesh connectivity to specified output file.
    /// This connectivity is usually constant throughout the simulation. Hence, it may be called once at the beginning
    /// of the simulation (or as many times as it is needed), and should be used in the later stage when the
    /// nodal/elemental informations are updated.
    static void WriteMesh(std::shared_ptr<MotionMesh> mesh,     ///< destination mesh
                          const std::string& mesh_filename  ///< output file name
    );

    /// Write current FEA mesh information in VTK format.
    /// The vtk files may be opened with external 可视化 software such as Paraview, Visit, etc.
    /// This function requires the mesh connectivity file, which may be written by MotionMeshExporter::writeMesh function.
    /// Note that this function writes the current state of the mesh when is called. It writes some nodal
    /// and elemental information at the "element center". The elemental information may be converted to nodal
    /// information later on in the post-processing stage with a 可视化 software like Paraview.
    static void WriteFrame(std::shared_ptr<MotionMesh> mesh,      ///< destination mesh
                           const std::string& mesh_filename,  ///< name of the mesh file with connectivity information
                           const std::string& vtk_filename    ///< output file name
    );
};

/// @} fea_utils

}  // namespace fea
}  // namespace motion

#endif
