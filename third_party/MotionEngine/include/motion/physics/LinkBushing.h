#ifndef MOTION_LINKBUSHING_H
#define MOTION_LINKBUSHING_H

#include "motion/physics/LinkLock.h"

namespace motion {

/// MotionLinkBushing class. This class allows imposing up to 6-degree-of-freedom
/// linear compliance between rigid bodies. In case a spherical or revolute joint is
/// selected upon construction of the joint, the compliance will only be applied
/// to the 3 or 5 degrees of freedom, respectively, which are constrained for
/// the case of an ideal constraint.

class MotionApi MotionLinkBushing : public MotionLinkLock {
  public:
    enum bushing_joint {
        Mount,      ///< Mount bushing: 6 compliant degrees of freedom
        Spherical,  ///< Spherical bushing: 3 compliant degrees of freedom
    };

    /// Default bushing 'joint' is Mount: six applied compliances.
    MotionLinkBushing(bushing_joint m_bushing_joint = MotionLinkBushing::Mount);

    virtual ~MotionLinkBushing();

    virtual MotionLinkBushing* Clone() const override { return new MotionLinkBushing(*this); }

    void Initialize(std::shared_ptr<MotionBody> mbody1,
                    std::shared_ptr<MotionBody> mbody2,
                    const MotionCoordsys<>& mpos,
                    const MotionMatrixNM<double, 6, 6>& K,
                    const MotionMatrixNM<double, 6, 6>& R);

    bushing_joint m_bushing_joint;  ///< Enum for bushing joint type

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    using MotionLinkMarkers::Initialize;

    MotionMatrixNM<double, 6, 6> m_constants_K;  ///< 6x6 matrices for linear stiffness- TODO, coupling terms
    MotionMatrixNM<double, 6, 6> m_constants_R;  ///< 6x6 matrices for linear damping- TODO, coupling terms

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

MOTION_CLASS_VERSION(MotionLinkBushing, 0)

}  // end namespace motion

#endif
