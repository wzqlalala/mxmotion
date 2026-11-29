#ifndef MOTION_LINK_CABLE_H
#define MOTION_LINK_CABLE_H

#include <array>
#include <memory>
#include <vector>

#include "motion/physics/Link.h"
#include "motion/solver/ConstraintNgeneric.h"

namespace motion {

/// Ideal bilateral transmission between the translations of two prismatic joints.
/// C = (q2-q20) - signed_ratio*(q1-q10) = 0, where signed_ratio is
/// ratio*(reverse ? -1 : 1). Ratio is finite and nonzero, and means signed
/// joint-2 travel per unit joint-1 travel; Reverse additionally flips its sign.
/// The two guides must already exist: this link supplies only the coupling row.
/// It has no auxiliary coordinates, so it supports both direct and inverse-mass
/// iterative solvers. This is a transmission, not a tension-only physical rope.
class MotionApi MotionLinkCable : public MotionLink {
  public:
    MotionLinkCable();
    MotionLinkCable(const MotionLinkCable& other);
    ~MotionLinkCable() override = default;
    MotionLinkCable* Clone() const override { return new MotionLinkCable(*this); }

    /// Accepts MotionLinkLockPrismatic, or a generic mate with exactly one free
    /// translation and all rotations locked. Cylindrical joints are rejected.
    /// Joint frames must be fixed in their respective bodies. Initialize freezes
    /// the two current translations as q10/q20. The guides may share bodies and
    /// may have different axis directions. Invalid/degenerate inputs throw.
    bool Initialize(std::shared_ptr<MotionLink> joint1,
                    std::shared_ptr<MotionLink> joint2,
                    double ratio = 1.0,
                    bool reverse = false);
    std::shared_ptr<MotionLink> GetJoint1() const { return m_joint1; }
    std::shared_ptr<MotionLink> GetJoint2() const { return m_joint2; }

    /// Ratio must be finite and nonzero; negative values reverse the transmission.
    /// Changing it or Reverse keeps q10/q20:
    /// the new relation applies to all travel since initialization, not merely
    /// future increments. Reassemble an already-running model after changing it.
    void SetRatio(double ratio);
    double GetRatio() const { return m_ratio; }
    void SetReverse(bool reverse);
    bool GetReverse() const { return m_reverse; }
    double GetSignedRatio() const { return m_reverse ? -m_ratio : m_ratio; }
    double GetPosition1() const { return m_position[0]; }
    double GetPosition2() const { return m_position[1]; }
    double GetSpeed1() const { return m_speed[0]; }
    double GetSpeed2() const { return m_speed[1]; }
    double GetInitialPosition1() const { return m_zero[0]; }
    double GetInitialPosition2() const { return m_zero[1]; }
    double GetVelocityViolation() const { return m_speed[1] - GetSignedRatio() * m_speed[0]; }

    /// Generalized forces conjugate to the two positive guide coordinates.
    /// They can have either sign: F1=-signed_ratio*lambda and F2=lambda.
    double GetTransmissionForce1() const { return -GetSignedRatio() * m_multiplier; }
    double GetTransmissionForce2() const { return m_multiplier; }
    double GetReactionMultiplier() const { return m_multiplier; }
    MotionVectorDynamic<> GetConstraintViolation() const override { return m_C; }

    /// Ordered unique bodies, in first occurrence order (port1 slave/base,
    /// port2 slave/base). The Jacobian has one row and 6*N columns in this order:
    /// world translation (3), body-local angular increment (3). Shared-body
    /// contributions are summed before connecting MotionConstraintNgeneric.
    const std::vector<MotionBodyFrame*>& GetBodies() const { return m_bodies; }
    const MotionMatrixDynamic<>& GetConstraintJacobian() const { return m_J; }
    /// Includes fixed-body reactions. Forces and COM torques are world vectors.
    MotionVector<> GetBodyReactionForce(const MotionBodyFrame* body) const;
    MotionVector<> GetBodyReactionTorque(const MotionBodyFrame* body) const;

    int GetDOF() override { return 0; }
    int GetDOF_w() override { return 0; }
    int GetDOC() override { return 1; }
    int GetDOC_c() override { return 1; }
    int GetDOC_d() override { return 0; }
    int GetNumCoords() override { return static_cast<int>(6 * m_bodies.size()); }
    Coordsys GetLinkRelativeCoords() override;
    Coordsys GetLinkAbsoluteCoords() override;
    /// Legacy single-wrench reporting uses port-1's slave, referred to its base
    /// joint-frame origin and axes. Use per-body accessors for the full system.
    MotionVector<> Get_react_force() override { return react_force; }
    MotionVector<> Get_react_torque() override { return react_torque; }
    void SetDisabled(bool disabled) override;
    void SetBroken(bool broken) override;
    void Setup() override;
    void Update(double time, bool update_assets = true) override;
    using MotionLink::Update;

    void IntStateGatherReactions(unsigned int off, MotionVectorDynamic<>& L) override;
    void IntStateScatterReactions(unsigned int off, const MotionVectorDynamic<>& L) override;
    void IntLoadResidual_CqL(unsigned int off, MotionVectorDynamic<>& R,
                            const MotionVectorDynamic<>& L, double c) override;
    void IntLoadConstraint_C(unsigned int off, MotionVectorDynamic<>& Qc, double c,
                            bool do_clamp, double recovery_clamp) override;
    void IntLoadConstraint_Ct(unsigned int, MotionVectorDynamic<>&, double) override {}
    void IntToDescriptor(unsigned int, const MotionStateDelta&, const MotionVectorDynamic<>&,
                         unsigned int ol, const MotionVectorDynamic<>& L,
                         const MotionVectorDynamic<>& Qc) override;
    void IntFromDescriptor(unsigned int, MotionStateDelta&, unsigned int ol, MotionVectorDynamic<>& L) override;
    void InjectConstraints(MotionSystemDescriptor& descriptor) override;
    void ConstraintsBiReset() override;
    void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    void ConstraintsBiLoad_Ct(double factor = 1) override {}
    void ConstraintsBiLoad_Qc(double factor = 1) override;
    void ConstraintsLoadJacobians() override;
    void ConstraintsFetch_react(double factor = 1) override;
    void ArchiveOUT(MotionArchiveOut& archive) override;
    void ArchiveIN(MotionArchiveIn& archive) override;

  private:
    struct Port {
        MotionBodyFrame* slave = nullptr;
        MotionBodyFrame* base = nullptr;
        Coordsys frame1 = CSYSNORM;
        Coordsys frame2 = CSYSNORM;
        int axis = 2;
    };
    Port ReadPort(const std::shared_ptr<MotionLink>& joint, bool allow_unbound) const;
    bool BindPorts(bool allow_unbound);
    void ComputePort(const Port& port, double& position, double& speed, double& bias,
                     MotionRowVectorDynamic<>& slaveJ, MotionRowVectorDynamic<>& baseJ) const;
    void CheckEffectiveMass() const;
    bool RestoreArchivedMates();
    void CaptureArchiveBindings();
    void UpdateReactionWrench();
    void ResetReactions();

    std::shared_ptr<MotionLink> m_joint1, m_joint2;
    std::array<Port, 2> m_ports;
    std::vector<MotionBodyFrame*> m_bodies;
    MotionConstraintNgeneric m_constraint;
    MotionMatrixDynamic<> m_J;
    MotionVectorN<double, 1> m_C;
    std::array<double, 2> m_zero{{0, 0}}, m_position{{0, 0}}, m_speed{{0, 0}};
    std::array<int, 4> m_archiveBodyIDs{{0, 0, 0, 0}};
    std::array<Coordsys, 4> m_archiveFrames{{CSYSNORM, CSYSNORM, CSYSNORM, CSYSNORM}};
    std::array<bool, 2> m_pendingMateRebind{{false, false}};
    double m_ratio = 1.0, m_multiplier = 0.0, m_accelerationBias = 0.0;
    bool m_reverse = false, m_initialized = false, m_haveArchiveBindings = false;
};

MOTION_CLASS_VERSION(MotionLinkCable, 0)
}  // namespace motion

#endif
