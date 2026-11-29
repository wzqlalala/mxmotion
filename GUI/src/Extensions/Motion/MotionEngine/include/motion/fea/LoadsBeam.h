#ifndef MOTION_LOADSBEAM_H
#define MOTION_LOADSBEAM_H

#include "motion/physics/Load.h"
#include "motion/physics/LoaderU.h"
#include "motion/fea/ElementBeam.h"

namespace motion {
namespace fea {

/// @addtogroup motion_fea
/// @{

/// Atomic wrench.
/// Loader for a wrench (force+torque) at a specific position of a beam.
/// An atomic load on the beam is a wrench, i.e. force+load applied at
/// a certain abscissa U, that is a six-dimensional load.
/// It is not a distributed load, so inherit it from MotionLoaderUatomic.
class MotionLoaderBeamWrench : public MotionLoaderUatomic {
  private:
    MotionVector<> torque;
    MotionVector<> force;

  public:
    // Useful: a constructor that also sets MotionLoadable
    MotionLoaderBeamWrench(std::shared_ptr<MotionLoadableU> mloadable) : MotionLoaderUatomic(mloadable) {
        this->torque = VNULL;
        this->force = VNULL;
    }

    // Compute F=F(u)
    // This is the function that you have to implement. It should return the
    // load at U. For Eulero beams, loads are expected as 6-rows vectors, containing
    // a wrench: forceX, forceY, forceZ, torqueX, torqueY, torqueZ.
    virtual void ComputeF(const double U,        ///< parametric coordinate in line
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
    ) {
        F.segment(0, 3) = this->force.eigen();   // load, force part
        F.segment(3, 3) = this->torque.eigen();  // load, torque part
    }

    /// Set force (ex. in [N] units)
    void SetForce(const MotionVector<>& mf) { this->force = mf; }
    MotionVector<> GetForce() const { return this->force; }

    /// Set torque (ex. in [Nm] units)
    void SetTorque(const MotionVector<>& mt) { this->torque = mt; }
    MotionVector<> GetTorque() const { return this->torque; }
};

/// Atomic wrench (ready to use load)
/// Load for a wrench (force+torque) at a specific position of a beam.
/// The MotionLoaderBeamWrench is a 'container' for MotionLoadBeamWrench.
/// An atomic load on the beam is a wrench, i.e. force+load applied at
/// a certain abscissa U, that is a six-dimensional load.
/// It is not a distributed load, so inherit it from MotionLoaderUatomic:
class MotionLoadBeamWrench : public MotionLoad<MotionLoaderBeamWrench> {
  public:
    MotionLoadBeamWrench(std::shared_ptr<MotionLoadableU> mloadable) : MotionLoad<MotionLoaderBeamWrench>(mloadable) {}
};

//-----------------------------------------------------------------------------------------

/// Distributed constant wrench.
/// Loader for a constant wrench (force+torque) distributed on a beam.
/// An distributed wrench on the beam contains a "force per unit length"
/// and a "torque per unit length"
class MotionLoaderBeamWrenchDistributed : public MotionLoaderUdistributed {
  private:
    MotionVector<> torqueperunit;
    MotionVector<> forceperunit;

  public:
    // Useful: a constructor that also sets MotionLoadable
    MotionLoaderBeamWrenchDistributed(std::shared_ptr<MotionLoadableU> mloadable) : MotionLoaderUdistributed(mloadable) {
        this->torqueperunit = VNULL;
        this->forceperunit = VNULL;
    };

    // Compute F=F(u)
    // This is the function that you have to implement. It should return the
    // load at U. For Eulero beams, loads are expected as 6-rows vectors, containing
    // a wrench: forceX, forceY, forceZ, torqueX, torqueY, torqueZ.
    virtual void ComputeF(const double U,        ///< parametric coordinate in line
                          MotionVectorDynamic<>& F,  ///< Result F vector here, size must be = n.field coords.of loadable
                          MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate F
                          MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate F
                          ) {
        F.segment(0, 3) = this->forceperunit.eigen();   // load, force part
        F.segment(3, 3) = this->torqueperunit.eigen();  // load, torque part
    }

    virtual int GetIntegrationPointsU() { return 1; }

    /// Set force per unit length (ex. [N/m] )
    void SetForcePerUnit(const MotionVector<>& mf) { this->forceperunit = mf; }
    MotionVector<> GetForcePerUnit() const { return this->forceperunit; }

    /// Set torque per unit length (ex. [Nm/m] )
    void SetTorquePerUnit(const MotionVector<>& mt) { this->torqueperunit = mt; }
    MotionVector<> GetTorquePerUnit() const { return this->torqueperunit; }
};

/// Distributed constant wrench (ready to use load)
/// Load for a wrench (force+torque) at a specific position of a beam.
/// The MotionLoaderBeamWrench is a 'container' for MotionLoadBeamWrench.
/// An atomic load on the beam is a wrench, i.e. force+load applied at
/// a certain abscissa U, that is a six-dimensional load.
/// It is not a distributed load, so inherit it from MotionLoaderUatomic:
class MotionLoadBeamWrenchDistributed : public MotionLoad<MotionLoaderBeamWrenchDistributed> {
  public:
    MotionLoadBeamWrenchDistributed(std::shared_ptr<MotionLoadableU> mloadable)
        : MotionLoad<MotionLoaderBeamWrenchDistributed>(mloadable) {}
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
