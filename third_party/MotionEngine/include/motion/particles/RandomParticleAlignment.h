#ifndef MOTION_RANDOMPARTICLEALIGNMENT_H
#define MOTION_RANDOMPARTICLEALIGNMENT_H

#include "motion/core/Quaternion.h"

namespace motion {
namespace particlefactory {

/// BASE class for generators of random 粒子 alignment.
/// By default it simply always returns quaternion {1,0,0,0} (no rotation) so it
/// it is up to sub-classes to implement more sophisticated randomizations.
class MotionRandomParticleAlignment {
  public:
    MotionRandomParticleAlignment() {}

    virtual ~MotionRandomParticleAlignment() {}

    /// Function that creates a random alignment (as a rotation quaternion) each
    /// time it is called.
    /// Note: it must be implemented by children classes!
    virtual MotionQuaternion<> RandomAlignment() { return QUNIT; }
};

/// Class for generator of random 粒子 alignment.
/// The S3 space is not uniformly sampled - this is a quick approximation anyway.
class MotionRandomParticleAlignmentUniform : public MotionRandomParticleAlignment {
  public:
    MotionRandomParticleAlignmentUniform() {}

    /// Function that creates a random alignment (as a rotation quaternion) each
    /// time it is called. The alignment is a random polar rotation.
    virtual MotionQuaternion<> RandomAlignment() override {
        MotionQuaternion<> mq(1. - MotionRandom() * 2., 1. - MotionRandom() * 2., 1. - MotionRandom() * 2., 1. - MotionRandom() * 2.);
        return mq.GetNormalized();
    }
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
