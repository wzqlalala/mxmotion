#ifndef MOTION_PARTICLEPROCESSOR_H
#define MOTION_PARTICLEPROCESSOR_H

#include "motion/particles/ParticleEventTrigger.h"
#include "motion/particles/ParticleProcessEvent.h"

namespace motion {
namespace particlefactory {

/// @addtogroup motion_粒子s
/// @{

/// Class that can be used to process 粒子s.
/// It uses two 'tools' that can be plugged in:
/// 1) an object inherited from MotionParticleEventTrigger,
/// that decides IF an event must be triggered (there are ready-to-use triggers
/// such as trigger if inside a box, if older than X, etc., or you can implement your own)
/// 2) an object inherited from MotionParticleProcessEvent,
/// the performs an action if the event is triggered (there are ready-to-use event
/// processors such as remove 粒子, etc.)
/// Note: by default, the default trigger is MotionParticleEventTriggerNever and
/// the default 粒子 event processor is MotionParticleProcessEventDoNothing, so
/// the default behavior is 'do nothing', so you must plug in more sophisticated ones
/// after you create the MotionParticleProcessor and before you use it.
class MotionParticleProcessor {
  public:
    MotionParticleProcessor() {
        // default trigger: trigger never
        trigger = motion_types::make_shared<MotionParticleEventTriggerNever>();
        // default event processor: do nothing
        particle_processor = motion_types::make_shared<MotionParticleProcessEventDoNothing>();
    }

    virtual ~MotionParticleProcessor() {}

    /// This function process 粒子s according to some rule, defined by plugging appropriate MotionParticleEventTrigger
    /// and MotionParticleProcessEvent.
    /// 返回 number of processed 粒子s (those that triggered events.)
    virtual int ProcessParticles(MotionSystem& msystem) {
        this->trigger->SetupPreProcess(msystem);
        this->particle_processor->SetupPreProcess(msystem);

        int nprocessed = 0;

        for (auto body : msystem.Get_bodylist()) {
            if (this->trigger->TriggerEvent(body, msystem)) {
                this->particle_processor->ParticleProcessEvent(body, msystem, this->trigger);
                ++nprocessed;
            }
        }

        this->particle_processor->SetupPostProcess(msystem);
        this->trigger->SetupPostProcess(msystem);

        return nprocessed;
    }

    /// Use this function to plug in an event trigger.
    void SetEventTrigger(std::shared_ptr<MotionParticleEventTrigger> mtrigger) { trigger = mtrigger; }

    /// Use this function to plug in a 粒子 event processor.
    void SetParticleEventProcessor(std::shared_ptr<MotionParticleProcessEvent> mproc) { particle_processor = mproc; }

  protected:
    std::shared_ptr<MotionParticleEventTrigger> trigger;
    std::shared_ptr<MotionParticleProcessEvent> particle_processor;
};

/// @} motion_粒子s

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
