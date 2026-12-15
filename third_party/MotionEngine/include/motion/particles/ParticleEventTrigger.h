#ifndef MOTION_PARTICLEEVENTTRIGGER_H
#define MOTION_PARTICLEEVENTTRIGGER_H

#include <unordered_map>

#include "motion/physics/System.h"
#include "motion/geometry/Box.h"

namespace motion {
namespace particlefactory {

/// BASE class for event triggers for the MotionParticleProcessor
/// You can directly use the ready-to-use triggers for common
/// triggering (粒子 collides with some object, 粒子 inside
/// a box, etc.), or inherit your own class with custom triggering.
class MotionParticleEventTrigger {
  public:
    virtual ~MotionParticleEventTrigger() {}

    /// Children classes MUST implement this.
    /// Return true means that a MotionParticleProcessEvent must
    /// be done, return false means that no MotionParticleProcessEvent must be done.
    virtual bool TriggerEvent(std::shared_ptr<MotionBody> mbody, MotionSystem& msystem) = 0;

    /// Children classes might optionally implement this.
    /// The MotionParticleProcessor will call this once, before each ProcessParticles()
    virtual void SetupPreProcess(MotionSystem& msystem){};
    /// Children classes might optionally implement this.
    /// The MotionParticleProcessor will call this once, after each ProcessParticles()
    virtual void SetupPostProcess(MotionSystem& msystem){};
};

/// Simplest case: never trigger
class MotionParticleEventTriggerNever : public MotionParticleEventTrigger {
  public:
    /// Never trig events
    virtual bool TriggerEvent(std::shared_ptr<MotionBody> mbody, MotionSystem& msystem) { return false; }
};

/// Event trigger for 粒子s inside a box volume.
/// The event is triggered every time that the 粒子 processor is run, not only the 1st time that 粒子 enters the volume.
/// Only the center of gravity of 粒子 is taken into consideration, regardless of its size.
class MotionParticleEventTriggerBox : public MotionParticleEventTrigger {
  public:
    MotionParticleEventTriggerBox() { invert_volume = false; }

    /// This function triggers the a 粒子 event according to the fact the the 粒子 is inside a box.
    /// If SetTriggerOutside(true), viceversa triggers event outside the box.
    virtual bool TriggerEvent(std::shared_ptr<MotionBody> mbody, MotionSystem& msystem) {
        MotionVector<> particle_pos = mbody->GetPos();

        MotionVector<> pos = m_frame.TransformPointParentToLocal(particle_pos);

        if (((fabs(pos.x()) < m_box.Size.x()) && (fabs(pos.y()) < m_box.Size.y()) && (fabs(pos.z()) < m_box.Size.z())) ^
            invert_volume)
            return true;
        else
            return false;
    }

    void SetTriggerOutside(bool minvert) { invert_volume = minvert; }

    geometry::MotionBox m_box;  ///< box volume
    MotionFrame<> m_frame;      ///< box position and orientation

  protected:
    bool invert_volume;
};

class _particle_last_pos {
  public:
    _particle_last_pos() {}
    _particle_last_pos(const _particle_last_pos& source) { mbody = source.mbody, mpos = source.mpos; }
    _particle_last_pos(std::shared_ptr<MotionBody> mb, MotionVector<> mp) : mbody(mb), mpos(mp){};

    std::shared_ptr<MotionBody> mbody;
    MotionVector<> mpos;
};

/// Trigger an event each time a 粒子 flows into a rectangle.
/// Rectangle is defined with a coordinate system, in the center, and two X Y sizes.
/// This is triggered only if the 粒子 is flowing from positive Z to negative Z.
/// Note! there is a 'margin' parameter that must be greater than zero: only 粒子s that
/// in the neighborhood of the rectangle (less distant than the margin) are considered, to
/// save computational time. Too small margin might miss some fast-travelin 粒子s, so
/// margin should be at least 'max 粒子 speed' * dt.
class MotionParticleEventFlowInRectangle : public MotionParticleEventTrigger {
  public:
    MotionParticleEventFlowInRectangle(double mXsize = 1, double mYsize = 1) {
        Xsize = mXsize;
        Ysize = mYsize;
        margin = 0.1 * MotionMin(Xsize, Ysize);
    }

    /// This function triggers the a 粒子 event according to the fact
    /// the the 粒子 is crossing a rectangle.
    virtual bool TriggerEvent(std::shared_ptr<MotionBody> mbody, MotionSystem& msystem) {
        MotionVector<> localpos = rectangle_csys.TransformParentToLocal(mbody->GetPos());

        // Is in lower part of rectangle?
        if ((localpos.z() <= 0) && (-localpos.z() < margin) && (fabs(localpos.x()) < 0.5 * Xsize + margin) &&
            (fabs(localpos.y()) < 0.5 * Ysize + margin)) {
            // Was it in the upper part, at last iteration?
            std::unordered_map<size_t, _particle_last_pos>::iterator mcached = last_positions.find((size_t)mbody.get());
            if (mcached != last_positions.end()) {
                MotionVector<> pA = (*mcached).second.mpos;
                MotionVector<> pB = localpos;
                MotionVector<> pColl;
                double tb = pA.z() / (pA.z() - pB.z());
                double ta = -pB.z() / (pA.z() - pB.z());
                if ((pA.z() == 0) && (pB.z() == 0))
                    pColl = pA;
                else
                    pColl = pA * ta + pB * tb;

                if ((fabs(pColl.x()) < 0.5 * Xsize) && (fabs(pColl.y()) < 0.5 * Ysize)) {
                    last_intersectionUV.x() = (pColl.x() + 0.5 * Xsize) / Xsize;
                    last_intersectionUV.y() = (pColl.y() + 0.5 * Ysize) / Ysize;
                    last_intersectionUV.z() = 0;
                    return true;
                }
            }
        }

        return false;
    }

    virtual void SetupPostProcess(MotionSystem& msystem) {
        last_positions.clear();

        for (auto body : msystem.Get_bodylist()) {
            MotionVector<> localpos = rectangle_csys.TransformParentToLocal(body->GetPos());
            if ((localpos.z() > 0) && (localpos.z() < margin) && (fabs(localpos.x()) < 0.5 * Xsize + margin) &&
                (fabs(localpos.y()) < 0.5 * Ysize + margin)) {
                // ok, was in the upper part Z>0 of the triangle.. store in hash table for next
                // run, so that one will know if the 粒子 crossed the rectangle into Z<0
                _particle_last_pos mlastpos(body, localpos);
                last_positions.insert({(size_t)body.get(), mlastpos});
            }
        }
    };

    double Xsize;
    double Ysize;
    double margin;
    MotionCoordsys<> rectangle_csys;

    MotionVector<> last_intersectionUV;  // .x and .y in range 0..1

  protected:
    std::unordered_map<size_t, _particle_last_pos> last_positions;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
