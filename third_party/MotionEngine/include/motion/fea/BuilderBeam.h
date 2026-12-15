#ifndef MOTION_BUILDERBEAM_H
#define MOTION_BUILDERBEAM_H

#include "motion/fea/Mesh.h"
#include "motion/fea/ElementBeamEuler.h"
#include "motion/fea/ElementBeamIGA.h"
#include "motion/fea/ElementCableANCF.h"
#include "motion/fea/ElementBeamANCF_3333.h"
#include "motion/fea/ElementBeamTaperedTimoshenko.h"
#include "motion/fea/ElementBeamTaperedTimoshenkoFPM.h"
#include "motion/fea/ContactSurfaceNodeCloud.h"

#include "motion/physics/Body.h"
#include "motion/physics/LinkMate.h"
#include "motion/physics/LinkMotorLinearSpeed.h"
#include "motion/physics/MaterialSurfaceSMC.h"

#include "motion/geometry/LineBspline.h"

namespace motion {
namespace fea {

/// @addtogroup fea_utils
/// @{

/// 工具函数 class for creating complex beams using MotionElementBeamEuler elements, for example subdivides a segment in
/// multiple 有限元s.
class MotionApi MotionBuilderBeamEuler {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamEuler>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;

  public:
    /// Add beam FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementBeamEuler
    /// type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,                 ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionEuler> sect,     ///< section material for 梁单元s
                   const int N,                                  ///< number of elements in the segment
                   const MotionVector<> A,                           ///< starting point
                   const MotionVector<> B,                           ///< ending point
                   const MotionVector<> Ydir                         ///< the 'up' Y direction of the beam
    );

    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to another existing node,
    /// using MotionElementBeamEuler type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,                 ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionEuler> sect,     ///< section material for 梁单元s
                   const int N,                                  ///< number of elements in the segment
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeA,       ///< starting point
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeB,       ///< ending point
                   const MotionVector<> Ydir                         ///< the 'up' Y direction of the beam
    );

    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to a point B, using
    /// MotionElementBeamEuler type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,                 ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionEuler> sect,     ///< section material for 梁单元s
                   const int N,                                  ///< number of elements in the segment
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeA,       ///< starting point
                   const MotionVector<> B,                           ///< ending point
                   const MotionVector<> Ydir                         ///< the 'up' Y direction of the beam
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionElementBeamEuler>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 工具函数 class for creating complex beams using MotionElementCableANCF elements, for example subdivides a segment in
/// multiple 有限元s.
class MotionApi MotionBuilderCableANCF {
  protected:
    std::vector<std::shared_ptr<MotionElementCableANCF>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzD>> beam_nodes;

  public:
    /// Adds cable FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementCableANCF
    /// type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,              ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionCable> sect,  ///< section material for cable elements
                   const int N,                               ///< number of elements in the segment
                   const MotionVector<> A,                        ///< starting point
                   const MotionVector<> B                         ///< ending point
    );

    /// Adds cable FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementCableANCF
    /// type elements. Before running, each time resets lists of beam_elems and beam_nodes. This version also returns
    /// connectivity information.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,              ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionCable> sect,  ///< section material for cable elements
                   const int N,                               ///< number of elements in the segment
                   const MotionVector<> A,                        ///< starting point
                   const MotionVector<> B,                        ///< ending point
                   std::vector<std::vector<int>>& nodes,      ///< node indices for all elements
                   std::vector<std::vector<int>>& node_nbrs   ///< neighbor node indices (connectivity)
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildCable function is called.
    std::vector<std::shared_ptr<MotionElementCableANCF>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildCable function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzD>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 工具函数 class for creating complex beams using MotionElementBeamANCF_3333 elements, for example subdivides a segment in
/// multiple 有限元s.
class MotionApi MotionBuilderBeamANCF {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamANCF_3333>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzDD>> beam_nodes;

  public:
    /// Add beam FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementCableANCF
    /// type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,             ///< mesh to store the resulting elements
                   std::shared_ptr<MotionMaterialBeamANCF> mat,  ///<  material for 梁单元s
                   const int N,                              ///< number of elements in the segment
                   const MotionVector<> A,                       ///< starting point
                   const MotionVector<> B,                       ///< ending point
                   const double h,                           ///< height
                   const double w,                           ///< width
                   const MotionVector<> DIR,                     ///< initial nodal direction
                   const MotionVector<> CUR,                     ///< initial nodal curvature
                   const bool grav = false,                  ///< set true to apply gravity force
                   const double damp = 0                     ///< damping
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionElementBeamANCF_3333>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzDD>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 工具函数 class for creating complex beams using MotionElementBeamIGA elements, for example subdivides a segment in
/// multiple 有限元s.
class MotionApi MotionBuilderBeamIGA {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamIGA>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;

  public:
    /// Add beam FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementBeamIGA type
    /// elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,                 ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionCosserat> sect,  ///< section property for 梁单元s
                   const int N,                                  ///< number of elements in the segment
                   const MotionVector<> A,                           ///< starting point
                   const MotionVector<> B,                           ///< ending point
                   const MotionVector<> Ydir,                        ///< the 'up' Y direction of the beam
                   const int order = 3                           ///< the order of spline (default=3,cubic)
    );

    /// Add beam FEM elements to the mesh to create a spline beam using MotionElementBeamIGA type elements, given a B-spline
    /// line in 3D space. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,                 ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionCosserat> sect,  ///< section material for 梁单元s
                   geometry::MotionLineBspline& spline,              ///< the B-spline to be used as the centerline
                   const MotionVector<> Ydirn                        ///< the 'up' Y direction of the beam
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionElementBeamIGA>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 工具函数 class for creating complex beams using MotionElementBeamTaperedTimoshenko elements, for example subdivides a segment in
/// multiple 有限元s.
class MotionApi MotionBuilderBeamTaperedTimoshenko {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamTaperedTimoshenko>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;

  public:
    /// Add beam FEM elements to the mesh to create a segment beam from point A to point B, using MotionElementBeamTaperedTimoshenko
    /// type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,              ///< mesh to store the resulting elements
                   std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGeneric> sect,  ///< section material for 梁单元s
                   const int N,                               ///< number of elements in the segment
                   const MotionVector<> A,                        ///< starting point
                   const MotionVector<> B,                        ///< ending point
                   const MotionVector<> Ydir                      ///< the 'up' Y direction of the beam
    );

    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to another existing node,
    /// using MotionElementBeamTaperedTimoshenko type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,              ///< mesh to store the resulting elements
        std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGeneric> sect,  ///< section material for 梁单元s
                   const int N,                               ///< number of elements in the segment
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeA,    ///< starting point
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeB,    ///< ending point
                   const MotionVector<> Ydir                      ///< the 'up' Y direction of the beam
    );

    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to a point B, using
    /// MotionElementBeamTaperedTimoshenko type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(std::shared_ptr<MotionMesh> mesh,              ///< mesh to store the resulting elements
        std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGeneric> sect,  ///< section material for 梁单元s
                   const int N,                               ///< number of elements in the segment
                   std::shared_ptr<MotionNodeFEAxyzrot> nodeA,    ///< starting point
                   const MotionVector<> B,                        ///< ending point
                   const MotionVector<> Ydir                      ///< the 'up' Y direction of the beam
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionElementBeamTaperedTimoshenko>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 工具函数 class for creating complex beams using MotionElementBeamTaperedTimoshenkoFPM elements, for example subdivides a
/// segment in multiple 有限元s.
class MotionApi MotionBuilderBeamTaperedTimoshenkoFPM {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamTaperedTimoshenkoFPM>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;

  public:
    /// Add beam FEM elements to the mesh to create a segment beam from point A to point B, using
    /// MotionElementBeamTaperedTimoshenkoFPM type elements. Before running, each time resets lists of beam_elems and
    /// beam_nodes.
    void BuildBeam(
        std::shared_ptr<MotionMesh> mesh,                                         ///< mesh to store the resulting elements
        std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGenericFPM> sect,  ///< section material for 梁单元s
        const int N,                                                          ///< number of elements in the segment
        const MotionVector<> A,                                                   ///< starting point
        const MotionVector<> B,                                                   ///< ending point
        const MotionVector<> Ydir                                                 ///< the 'up' Y direction of the beam
    );
    
    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to another existing node,
    /// using MotionElementBeamTaperedTimoshenkoFPM type elements. Before running, each time resets lists of beam_elems and
    /// beam_nodes.
    void BuildBeam(
        std::shared_ptr<MotionMesh> mesh,                                         ///< mesh to store the resulting elements
        std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGenericFPM> sect,  ///< section material for 梁单元s
        const int N,                                                          ///< number of elements in the segment
        std::shared_ptr<MotionNodeFEAxyzrot> nodeA,                               ///< starting point
        std::shared_ptr<MotionNodeFEAxyzrot> nodeB,                               ///< ending point
        const MotionVector<> Ydir                                                 ///< the 'up' Y direction of the beam
    );

    /// Add beam FEM elements to the mesh to create a segment beam from one existing node to a point B, using
    /// MotionElementBeamTaperedTimoshenkoFPM type elements. Before running, each time resets lists of beam_elems and beam_nodes.
    void BuildBeam(
        std::shared_ptr<MotionMesh> mesh,                                         ///< mesh to store the resulting elements
        std::shared_ptr<MotionBeamSectionTaperedTimoshenkoAdvancedGenericFPM> sect,  ///< section material for 梁单元s
        const int N,                                                          ///< number of elements in the segment
        std::shared_ptr<MotionNodeFEAxyzrot> nodeA,                               ///< starting point
        const MotionVector<> B,                                                   ///< ending point
        const MotionVector<> Ydir                                                 ///< the 'up' Y direction of the beam
    );

    /// Access the list of elements used by the last built beam.
    /// It can be useful for changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionElementBeamTaperedTimoshenkoFPM>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of nodes used by the last built beam.
    /// It can be useful for adding constraints or changing properties afterwards.
    /// This list is reset all times a BuildBeam function is called.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};


/// 类： an object that continuously extrude a beam (composed of MotionElementBeamEuler elements) with prescribed
/// velocity.
class MotionApi MotionExtruderBeamEuler {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamEuler>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;

    std::shared_ptr<MotionBody> ground;
    std::shared_ptr<MotionLinkMotorLinearSpeed> actuator;
    std::shared_ptr<MotionLinkMateGeneric> guide;

    MotionSystem* mysystem;
    std::shared_ptr<MotionMesh> mesh;

    std::shared_ptr<MotionBeamSectionEuler> beam_section;
    double h;
    MotionCoordsys<> outlet;
    double mytime;
    double speed;

    std::shared_ptr<MotionMaterialSurfaceSMC> contact_material;

    std::shared_ptr<MotionContactSurfaceNodeCloud> contactcloud;
    double contact_radius;

  public:
    /// Initialize and add required constraints to system
    MotionExtruderBeamEuler(MotionSystem* msystem,                            ///< system to store the constraints
                        std::shared_ptr<MotionMesh> mmesh,                ///< mesh to store the resulting elements
                        std::shared_ptr<MotionBeamSectionEuler> sect,     ///< section material for 梁单元s
                        double mh,                                    ///< element length
                        const MotionCoordsys<> moutlet,  ///< outlet pos & orientation (x is extrusion direction)
                        double mspeed                ///< speed
    );

    ~MotionExtruderBeamEuler();

    /// 设置 material for the beam, and enables collision detection for the beam nodes.
    /// By default, collision not enabled.
    void SetContact(
        std::shared_ptr<MotionMaterialSurfaceSMC> mcontact_material,  ///< material to use for surface
        double mcontact_radius  ///< radius of colliding spheres at each node (usually = to avg.beam thickness)
    );

    /// Create 梁单元s, if needed, and update the constraint that imposes the extrusion speed.
    void Update();

    /// Access the list of created elements.
    std::vector<std::shared_ptr<MotionElementBeamEuler>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of created nodes.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};

/// 类： an object that continuously extrude a beam (composed of MotionElementBeamIGA elements) with prescribed
/// velocity.
class MotionApi MotionExtruderBeamIGA {
  protected:
    std::vector<std::shared_ptr<MotionElementBeamIGA>> beam_elems;
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> beam_nodes;
    std::vector<double> beam_knots;
    int beam_order;

    std::shared_ptr<MotionBody> ground;
    std::shared_ptr<MotionLinkMotorLinearSpeed> actuator;
    std::shared_ptr<MotionLinkMateGeneric> guide;

    MotionSystem* mysystem;
    std::shared_ptr<MotionMesh> mesh;

    std::shared_ptr<MotionBeamSectionCosserat> beam_section;
    double h;
    MotionCoordsys<> outlet;
    double mytime;
    double speed;

    std::shared_ptr<MotionMaterialSurfaceSMC> contact_material;

    std::shared_ptr<MotionContactSurfaceNodeCloud> contactcloud;
    double contact_radius;

  public:
    /// Initialize and add required constraints to system
    MotionExtruderBeamIGA(MotionSystem* msystem,                            ///< system to store the constraints
                      std::shared_ptr<MotionMesh> mmesh,                ///< mesh to store the resulting elements
                      std::shared_ptr<MotionBeamSectionCosserat> sect,  ///< section material for 梁单元s
                      double mh,                                    ///< element length
                      const MotionCoordsys<> moutlet,  ///< outlet pos & orientation (x is extrusion direction)
                      double mspeed,               ///< speed
                      int morder                   ///< element order, default =3 (cubic)
    );

    ~MotionExtruderBeamIGA();

    /// 设置 material for the beam, and enables collision detection for the beam nodes.
    /// By default, collision not enabled.
    void SetContact(
        std::shared_ptr<MotionMaterialSurfaceSMC> mcontact_material,  ///< material to use for surface
        double mcontact_radius  ///< radius of colliding spheres at each node (usually = to avg.beam thickness)
    );

    /// Create 梁单元s, as needed, and update the constraint that  imposes the extrusion speed.
    /// Return 'true' if any new nodes/elements were created (hence a system change) and 'false' otherwise.
    bool Update();

    /// Access the list of created elements.
    std::vector<std::shared_ptr<MotionElementBeamIGA>>& GetLastBeamElements() { return beam_elems; }

    /// Access the list of created nodes.
    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>>& GetLastBeamNodes() { return beam_nodes; }
};

/// @} fea_utils

}  // end namespace fea
}  // end namespace motion

#endif
