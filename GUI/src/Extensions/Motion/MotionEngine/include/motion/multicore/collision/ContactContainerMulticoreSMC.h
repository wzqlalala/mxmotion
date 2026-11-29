#pragma once

#include <list>

#include "motion/multicore/collision/ContactContainerMulticore.h"

namespace motion {

/// @addtogroup 多核_collision
/// @{

/// Specialization of the 多核 contact container for SMC contacts.
class MOTION_MULTICORE_API MotionContactContainerMulticoreSMC : public MotionContactContainerMulticore {
  public:
    MotionContactContainerMulticoreSMC(MotionMulticoreDataManager* dc);
    MotionContactContainerMulticoreSMC(const MotionContactContainerMulticoreSMC& other);

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionContactContainerMulticoreSMC* Clone() const override { return new MotionContactContainerMulticoreSMC(*this); }

    virtual void BeginAddContact() override;
    virtual void EndAddContact() override;

    /// 添加 contact between two collision shapes, storing it into this container.
    /// A compositecontact material is created from the two given materials.
    /// In this case, the collision info object may have null pointers to collision shapes.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo,
                            std::shared_ptr<MotionMaterialSurface> mat1,
                            std::shared_ptr<MotionMaterialSurface> mat2) override;

    /// 添加 contact between two collision shapes, storing it into this container.
    /// The collision info object is assumed to contain valid pointers to the two colliding shapes.
    /// A composite contact material is created from their material properties.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo) override;

    /// Process the contact between the two specified collision shapes on the two specified bodies
    /// (compute composite material properties and load in global data structure).
    virtual void AddContact(int index, int b1, int s1, int b2, int s2) override;
};

/// @} 多核_colision

}  // end namespace motion
