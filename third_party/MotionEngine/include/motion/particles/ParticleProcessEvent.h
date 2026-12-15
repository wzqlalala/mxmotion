#ifndef MOTION_PARTICLEPROCESSEVENT_H
#define MOTION_PARTICLEPROCESSEVENT_H

#include "motion/physics/System.h"
#include "motion/particles/ParticleEventTrigger.h"

namespace motion {
namespace particlefactory {

/// BASE class for all event processors of single 粒子s
/// You can directly use the ready-to-use processor for basic
/// behaviors (remove 粒子, count 粒子, etc.),
/// or inherit your own class with custom event processing.
class MotionParticleProcessEvent {
  public:
    virtual ~MotionParticleProcessEvent() {}

    /// Children class MUST implement this function according to their
    /// desired behavior. For example, one class might be used to delete the
    /// 粒子s when event is triggered, so here it will remove the 粒子, etc.
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) = 0;

    /// Children classes might optionally implement this.
    /// The MotionParticleProcessor will call this once, before each ProcessParticles()
    virtual void SetupPreProcess(MotionSystem& msystem) {}

    /// Children classes might optionally implement this.
    /// The MotionParticleProcessor will call this once, after each ProcessParticles()
    virtual void SetupPostProcess(MotionSystem& msystem) {}
};

/// Simplest case: no event processing
/// Just an example.
class MotionParticleProcessEventDoNothing : public MotionParticleProcessEvent {
  public:
    /// Do nothing on process
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) override {}
};

/// Processed 粒子 will be removed.
/// Note that this does not necessarily means also deletion of the 粒子,
/// because they are handled with shared pointers; however if they were
/// referenced only by the MotionSystem, this also leads to deletion.
class MotionParticleProcessEventRemove : public MotionParticleProcessEvent {
  private:
    std::list<std::shared_ptr<MotionBody> > to_delete;

  public:
    /// Remove the 粒子 from the system.
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) override {
        // msystem.Remove(mbody);
        to_delete.push_back(mbody);
    }

    virtual void SetupPreProcess(MotionSystem& msystem) override { to_delete.clear(); }

    virtual void SetupPostProcess(MotionSystem& msystem) override {
        std::list<std::shared_ptr<MotionBody> >::iterator ibody = to_delete.begin();
        while (ibody != to_delete.end()) {
            msystem.Remove((*ibody));
            ++ibody;
        }
    }
};

/// Processed 粒子 will be counted.
/// Note that you have to use this processor with triggers that
/// make some sense, such as MotionParticleEventFlowInRectangle, because
/// with others like MotionParticleEventTriggerBox you'll get a trigger per
/// each timestep, not only after the 粒子 entered the box.
class MotionParticleProcessEventCount : public MotionParticleProcessEvent {
  public:
    MotionParticleProcessEventCount() { counter = 0; }

    /// Remove the 粒子 from the system.
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) override {
        ++counter;
    }

    int counter;
};

/// Processed 粒子 will increment a mass counter .
/// Note that you have to use this processor with triggers that
/// make some sense, such as MotionParticleEventFlowInRectangle, because
/// with others like MotionParticleEventTriggerBox you'll get a trigger per
/// each timestep, not only after the 粒子 entered the box.
class MotionParticleProcessEventMassCount : public MotionParticleProcessEvent {
  public:
    MotionParticleProcessEventMassCount() { counted_mass = 0; }

    /// Remove the 粒子 from the system.
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) override {
        counted_mass += mbody->GetMass();
    }

    double counted_mass;
};

/// Processed 粒子 will increment a NxM matrix mass counter,
/// so that a statistical distribution of flow over a uv surface
/// can be obtained. Note that the matrix maps the 0...1 of the u (matrix rows)
/// and the 0..1 of the v (matrix columns) of the uv surface.
/// Note: For the moment, this supports only the case of trigger of type
/// MotionParticleEventFlowInRectangle.
class MotionParticleProcessEventMassDistribution : public MotionParticleProcessEvent {
  public:
    MotionParticleProcessEventMassDistribution(int u_sects = 10, int v_sects = 10) { mmass.setZero(u_sects, v_sects); }

    /// Remove the 粒子 from the system.
    virtual void ParticleProcessEvent(std::shared_ptr<MotionBody> mbody,
                                      MotionSystem& msystem,
                                      std::shared_ptr<MotionParticleEventTrigger> mprocessor) override {
        assert(std::dynamic_pointer_cast<MotionParticleEventFlowInRectangle>(mprocessor));

        if (auto mrectangleprocessor = std::dynamic_pointer_cast<MotionParticleEventFlowInRectangle>(mprocessor)) {
            int irow = (int)floor(mmass.rows() * mrectangleprocessor->last_intersectionUV.x());
            if (irow >= mmass.rows())
                irow = (int)mmass.rows() - 1;
            int icol = (int)floor(mmass.cols() * mrectangleprocessor->last_intersectionUV.y());
            if (icol >= mmass.cols())
                icol = (int)mmass.cols() - 1;

            mmass(irow, icol) += mbody->GetMass();
        }
    }

    MotionMatrixDynamic<> mmass;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
