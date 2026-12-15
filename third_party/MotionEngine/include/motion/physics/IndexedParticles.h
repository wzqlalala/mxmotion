#ifndef MOTION_INDEXEDPARTICLES_H
#define MOTION_INDEXEDPARTICLES_H

#include <cmath>

#include "motion/core/FrameMoving.h"
#include "motion/physics/PhysicsItem.h"

namespace motion {

// Forward references (for parent hierarchy pointer)

class MotionSystem;

/// 基类 for a single particle to be used in MotionIndexedParticles containers.
/// It is an item that has 6 degrees of freedom, like a moving frame.

class MotionApi MotionParticleBase : public MotionFrameMoving<double> {
  public:
    MotionParticleBase() {}
    MotionParticleBase(const MotionParticleBase& other) : MotionFrameMoving<double>(other) {}
    virtual ~MotionParticleBase() {}

    MotionParticleBase& operator=(const MotionParticleBase& other);

    // Access the variables of the node
    virtual MotionVariables& Variables() = 0;
};

/// Interface class for clusters of particles that can
/// be accessed with an index.
/// Must be inherited by children classes.

class MotionApi MotionIndexedParticles : public MotionPhysicsItem {

  public:
    MotionIndexedParticles() {}
    MotionIndexedParticles(const MotionIndexedParticles& other) : MotionPhysicsItem(other) {}
    virtual ~MotionIndexedParticles() {}

    /// 获取 number of particles
    virtual size_t GetNparticles() const = 0;

    /// Access the N-th particle
    virtual MotionParticleBase& GetParticle(unsigned int n) = 0;

    /// Resize the particle cluster. Also clear the state of
    /// previously created particles, if any.
    virtual void ResizeNparticles(int newsize) = 0;

    /// 添加 new particle to the particle cluster, passing a
    /// coordinate system as initial state.
    virtual void AddParticle(MotionCoordsys<double> initial_state = CSYSNORM) = 0;

    /// Number of coordinates of the particle cluster, x7 because with quaternions for rotation
    virtual int GetDOF() override { return 7 * (int)GetNparticles(); }
    /// Number of coordinates of the particle cluster, x6 because derivatives es. angular vel.
    virtual int GetDOF_w() override { return 6 * (int)GetNparticles(); }

    /// 获取 reference frame (expressed in and relative to the absolute frame) of the visual model.
    /// For a MotionIndexedParticles, this returns the frame of the corresponding particle.
    virtual MotionFrame<> GetVisualModelFrame(unsigned int nclone = 0) override;

    virtual unsigned int GetNumVisualModelClones() const override { return (unsigned int)GetNparticles(); }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionIndexedParticles,0)

}  // end namespace motion

#endif
