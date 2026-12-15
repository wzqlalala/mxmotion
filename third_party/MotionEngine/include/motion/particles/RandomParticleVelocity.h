#ifndef MOTION_RANDOMPARTICLEVELOCITY_H
#define MOTION_RANDOMPARTICLEVELOCITY_H

#include <memory>

#include "motion/core/Mathematics.h"
#include "motion/core/Vector.h"
#include "motion/core/Matrix.h"
#include "motion/core/Distribution.h"

namespace motion {
namespace particlefactory {

/// BASE class for generators of random 粒子 velocities.
/// By default it simply always returns Vxyz={0,0,0}, so it
/// it is up to sub-classes to implement more sophisticated randomizations.
class MotionRandomParticleVelocity {
  public:
    MotionRandomParticleVelocity() {}
    virtual ~MotionRandomParticleVelocity() {}

    /// Function that creates a random velocity each
    /// time it is called.
    /// This base behavior simply uses zero velocity by default.
    /// Children classes implement more advanced velocity randomizations.
    virtual MotionVector<> RandomVelocity() { return VNULL; }
};

/// Generator of random 粒子 velocities with constant direction.
/// Modulus is constant by default, too, but it can be set as
/// randomized via a statistical distribution.
class MotionRandomParticleVelocityConstantDirection : public MotionRandomParticleVelocity {
  public:
    MotionRandomParticleVelocityConstantDirection() {
        direction = VECT_X;
        modulus = motion_types::make_shared<MotionConstantDistribution>(0.1);
    }

    /// Function that creates a random velocity each
    /// time it is called.
    virtual MotionVector<> RandomVelocity() override { return direction * modulus->GetRandom(); }

    /// 设置 direction for all the randomized velocities
    void SetDirection(MotionVector<> mdir) { direction = mdir.GetNormalized(); }

    /// 设置 statistical distribution for the modulus of velocities
    void SetModulusDistribution(std::shared_ptr<MotionDistribution> mdistr) { modulus = mdistr; }
    /// 设置 modulus of velocities as a constant value
    void SetModulusDistribution(double mval) {
        modulus = motion_types::make_shared<MotionConstantDistribution>(mval);
    }

  private:
    MotionVector<> direction;
    std::shared_ptr<MotionDistribution> modulus;
};

/// Generator of random 粒子 velocities with any direction.
/// Modulus is constant by default, too, but it can be set as
/// randomized via a statistical distribution.
class MotionRandomParticleVelocityAnyDirection : public MotionRandomParticleVelocity {
  public:
    MotionRandomParticleVelocityAnyDirection() {
        modulus = motion_types::make_shared<MotionConstantDistribution>(0.1);
    }

    /// Function that creates a random velocity each
    /// time it is called.
    virtual MotionVector<> RandomVelocity() override {
        MotionVector<> random_direction(MotionRandom() - 0.5, MotionRandom() - 0.5, MotionRandom() - 0.5);
        random_direction.Normalize();

        return random_direction * modulus->GetRandom();
    }

    /// 设置 statistical distribution for the modulus of velocities
    void SetModulusDistribution(std::shared_ptr<MotionDistribution> mdistr) { modulus = mdistr; }
    /// 设置 modulus of velocities as a constant value
    void SetModulusDistribution(double mval) {
        modulus = motion_types::make_shared<MotionConstantDistribution>(mval);
    }

  private:
    std::shared_ptr<MotionDistribution> modulus;
};

}  // end of namespace particlefactory
}  // end of namespace motion

#endif
