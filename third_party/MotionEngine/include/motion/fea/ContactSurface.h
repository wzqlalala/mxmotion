#ifndef MOTION_CONTACTSURFACE_H
#define MOTION_CONTACTSURFACE_H

#include "motion/fea/ElementBase.h"
#include "motion/physics/Contactable.h"
#include "motion/physics/MaterialSurfaceSMC.h"
#include "motion/physics/MaterialSurfaceNSC.h"

namespace motion {
namespace fea {

/// @addtogroup fea_contact
/// @{

/// 基类 for contact surfaces in FEA meshes.
/// Use children classes like MotionContactSurfaceNodeCloud or MotionContactSurfaceMesh that implement practical
/// functionalities.
class MotionApi MotionContactSurface {
  public:
    MotionContactSurface(std::shared_ptr<MotionMaterialSurface> material, MotionMesh* mesh = nullptr);

    virtual ~MotionContactSurface() {}

    /// Get owner mesh
    MotionMesh* GetMesh() { return m_mesh; }

    /// Set owner mesh
    void SetMesh(MotionMesh* mesh) { m_mesh = mesh; }

    /// 获取 surface contact material
    std::shared_ptr<MotionMaterialSurface>& GetMaterialSurface() { return m_material; }

    /// Functions to interface this with MotionPhysicsItem container
    virtual void SurfaceSyncCollisionModels() = 0;
    virtual void SurfaceAddCollisionModelsToSystem(MotionSystem* msys) = 0;
    virtual void SurfaceRemoveCollisionModelsFromSystem(MotionSystem* msys) = 0;

  protected:
    std::shared_ptr<MotionMaterialSurface> m_material;  ///< contact material properties
    MotionMesh* m_mesh;                                 ///< associated mesh
};

/// @} fea_contact

}  // end namespace fea
}  // end namespace motion

#endif
