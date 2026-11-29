#ifndef MOTION_PARTICLEREMOVER_H
#define MOTION_PARTICLEREMOVER_H

#include "motion/particles/ParticleProcessor.h"

namespace motion {
namespace particlefactory {

/// 工具函数 class: shortcut for creating a MotionParticleProcessor
/// that already contains a MotionParticleEventTriggerBox and
/// a MotionParticleProcessEventRemove. Keeps things easier.
class MotionParticleRemoverBox : public MotionParticleProcessor {
  public:
    MotionParticleRemoverBox() {
        this->SetEventTrigger(std::shared_ptr<MotionParticleEventTriggerBox>(new MotionParticleEventTriggerBox));
        this->SetParticleEventProcessor(std::shared_ptr<MotionParticleProcessEventRemove>(new MotionParticleProcessEventRemove));
    }

    /// 设置 dimensions and position of the trigger box.
    void SetBox(const MotionVector<>& lengths, const MotionFrame<>& frame) {
        auto trigbox = std::dynamic_pointer_cast<MotionParticleEventTriggerBox>(trigger);
        if (!trigbox)
            throw MotionException("MotionParticleRemoverBox had trigger replaced to non-box type");
        trigbox->m_box.SetLengths(lengths);
        trigbox->m_frame = frame;
    }

    geometry::MotionBox& GetBox() {
        auto trigbox = std::dynamic_pointer_cast<MotionParticleEventTriggerBox>(trigger);
        if (!trigbox)
            throw MotionException("MotionParticleRemoverBox had trigger replaced to non-box type");
        return trigbox->m_box;
    }

    /// Toggle inside/outside trigger.
    void SetRemoveOutside(bool invert) {
        auto trigbox = std::dynamic_pointer_cast<MotionParticleEventTriggerBox>(trigger);
        if (!trigbox)
            throw MotionException("MotionParticleRemoverBox had trigger replaced to non-box type");
        trigbox->SetTriggerOutside(invert);
    }
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
