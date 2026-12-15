#ifndef MOTION_LINK_CURVE_ON_CURVE_H
#define MOTION_LINK_CURVE_ON_CURVE_H

#include <array>
#include <string>
#include <vector>
#include "motion/physics/LinkMarkers.h"
#include "motion/physics/CurveEvaluator.h"
#include "motion/solver/ConstraintNgeneric.h"
#include "motion/solver/VariablesGeneric.h"

namespace motion {

/// Bilateral curve-on-curve higher pair with two massless, unwrapped arc-length coordinates.
/// Five spatial equations enforce a common point and parallel tangents. Locking
/// slip adds (sI-sI0)-sigma*(sJ-sJ0)=0. AUTO additionally keeps planar curves in a
/// common plane, leaving 2 sliding / 1 rolling relative freedoms. SPATIAL keeps
/// the original 3 sliding / 2 rolling freedoms, including common-tangent tilt.
/// This now derives from MotionLinkMarkers rather than MotionLinkLock: an XYZ
/// mask cannot represent the auxiliary coordinates. Marker initialization and
/// sample input remain available. Curves use body COM frames; markers are hints.
/// Requires a direct solver; this is not unilateral separation/contact.
class MotionApi MotionLinkCurveOnCurve : public MotionLinkMarkers {
  public:
    enum class OrientationMode { AUTO, SPATIAL, COPLANAR };

    MotionLinkCurveOnCurve();
    MotionLinkCurveOnCurve(const MotionLinkCurveOnCurve& other);
    ~MotionLinkCurveOnCurve() override = default;
    MotionLinkCurveOnCurve* Clone() const override { return new MotionLinkCurveOnCurve(*this); }
    void SetCurveSamplesI(std::vector<CurveSamplePoint> pts, bool closed);
    void SetCurveSamplesJ(std::vector<CurveSamplePoint> pts, bool closed);
    bool HasCurves() const { return m_curveI.IsValid() && m_curveJ.IsValid(); }
    void SetAllowSliding(bool allow);
    bool GetAllowSliding() const { return m_allowSliding; }
    /// Configure before system Setup: this choice can change the equation count.
    /// AUTO adds plane orientation for two planar curves, or a line and a planar
    /// curve. COPLANAR requires such geometry; two lines do not define a plane.
    void SetOrientationMode(OrientationMode mode);
    OrientationMode GetOrientationMode() const { return m_orientationMode; }
    bool IsPlanarModeActive() const { return m_useCoplanar; }
    void SetOutOfCurveTolerance(double tol);
    bool IsOutOfCurve() const { return m_failed; }
    double GetOutOfCurveDistance() const { return m_gap; }
    const std::string& GetLastError() const { return m_lastError; }
    /// Before first Update, supplied coordinates bypass marker projection and set
    /// the rolling origin. Subsequent assignments never rebase that origin.
    void SetCurveParameters(double sI, double sJ);
    std::array<double, 2> GetCurveParameters() const { return m_s; }
    void SetCurveSpeeds(double vI, double vJ);
    std::array<double, 2> GetCurveSpeeds() const { return m_v; }
    const MotionVector<>& GetContactPointI() const { return m_pI; }
    const MotionVector<>& GetContactPointJ() const { return m_pJ; }
    const MotionVector<>& GetTangentI() const { return m_tI; }
    const MotionVector<>& GetTangentJ() const { return m_tJ; }
    MotionVectorDynamic<> GetConstraintViolation() const override { return m_C; }
    /// Unscaled m x 14 Jacobian: world dxI(3), body-local dthetaI(3), world
    /// dxJ(3), body-local dthetaJ(3), dsI, dsJ. Tangent rows are dimensionless.
    const MotionMatrixDynamic<>& GetConstraintJacobian() const { return m_J; }
    /// Compatibility hooks; state belongs to the integrator. No body projection.
    void CommitAcceptedParameters(double a, double b) { SetCurveParameters(a, b); }
    void CommitAcceptedState(double time) { Update(time, false); }
    bool resolveAccepted();
    void SetIdentityJacobianForDebug(bool on);
    void SetUpMarkers(MotionMarker* mark1, MotionMarker* mark2) override;
    void Setup() override;
    void Update(double time, bool update_assets = true) override;
    using MotionLinkMarkers::Update;
    int GetDOF() override { return 2; }
    int GetDOF_w() override { return 2; }
    int GetDOC() override { return GetDOC_c(); }
    int GetDOC_c() override { return (m_allowSliding ? 5 : 6) + (m_useCoplanar ? 1 : 0); }
    int GetDOC_d() override { return 0; }
    int GetNumCoords() override { return 14; }
    void SetNoSpeedNoAcceleration() override;
    void IntStateGather(unsigned int ox, MotionState& x, unsigned int ov, MotionStateDelta& v, double& T) override;
    void IntStateScatter(unsigned int ox,
                         const MotionState& x,
                         unsigned int ov,
                         const MotionStateDelta& v,
                         double T,
                         bool full_update) override;
    void IntStateGatherAcceleration(unsigned int off, MotionStateDelta& a) override;
    void IntStateScatterAcceleration(unsigned int off, const MotionStateDelta& a) override;
    void IntStateGatherReactions(unsigned int off, MotionVectorDynamic<>& L) override;
    void IntStateScatterReactions(unsigned int off, const MotionVectorDynamic<>& L) override;
    void IntLoadResidual_CqL(unsigned int off,
                             MotionVectorDynamic<>& R,
                             const MotionVectorDynamic<>& L,
                             double c) override;
    void IntLoadConstraint_C(unsigned int off,
                             MotionVectorDynamic<>& Qc,
                             double c,
                             bool do_clamp,
                             double recovery_clamp) override;
    void IntLoadConstraint_Ct(unsigned int, MotionVectorDynamic<>&, double) override {}
    void IntToDescriptor(unsigned int ov,
                         const MotionStateDelta& v,
                         const MotionVectorDynamic<>& R,
                         unsigned int ol,
                         const MotionVectorDynamic<>& L,
                         const MotionVectorDynamic<>& Qc) override;
    void IntFromDescriptor(unsigned int ov, MotionStateDelta& v, unsigned int ol, MotionVectorDynamic<>& L) override;
    void InjectVariables(MotionSystemDescriptor& descriptor) override;
    void InjectConstraints(MotionSystemDescriptor& descriptor) override;
    void VariablesFbReset() override;
    void VariablesQbLoadSpeed() override;
    void VariablesQbSetSpeed(double step = 0) override;
    void VariablesQbIncrementPosition(double step) override;
    void ConstraintsBiReset() override;
    void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    void ConstraintsBiLoad_Ct(double factor = 1) override {}
    void ConstraintsBiLoad_Qc(double factor = 1) override;
    void ConstraintsLoadJacobians() override;
    void ConstraintsFetch_react(double factor = 1) override;
    void ArchiveOUT(MotionArchiveOut& archive) override;
    void ArchiveIN(MotionArchiveIn& archive) override;

  private:
    void InitializeCoordinates();
    void RefreshOrientationMode();
    void InitializeOrientation();
    void BindConstraints();
    void CheckDirectSolver() const;
    void ComputeGeometry(const Coordsys& poseI,
                         const Coordsys& poseJ,
                         const std::array<double, 2>& s,
                         MotionVectorDynamic<>& C,
                         MotionMatrixDynamic<>* J,
                         int dropped_axis) const;
    void UpdateReactions();
    int TwistRow() const { return m_allowSliding ? 5 : 6; }
    double RowScale(int row) const {
        return row == 3 || row == 4 || (m_useCoplanar && row == TwistRow()) ? m_lengthScale : 1.0;
    }
    [[noreturn]] void Fail(const std::string& message);
    MotionCurveEvaluator m_curveI, m_curveJ;
    MotionVariablesGeneric m_variables;
    std::array<MotionConstraintNgeneric, 7> m_constraints;
    std::array<double, 2> m_s{{0, 0}}, m_v{{0, 0}}, m_a{{0, 0}}, m_s0{{0, 0}};
    MotionVectorDynamic<> m_C, m_reactions;
    MotionMatrixDynamic<> m_J;
    MotionVector<> m_pI{0, 0, 0}, m_pJ{0, 0, 0}, m_tI{1, 0, 0}, m_tJ{1, 0, 0};
    MotionVector<> m_normalI{0, 0, 1}, m_normalJ{0, 0, 1};
    double m_sigma = 1, m_lengthScale = 1, m_outTol = 2, m_gap = 0;
    double m_normalBranch = 1;
    OrientationMode m_orientationMode = OrientationMode::AUTO;
    bool m_allowSliding = false, m_initialized = false, m_parametersProvided = false, m_failed = false;
    bool m_useCoplanar = false, m_orientationInitialized = false;
    bool m_bound = false;
    int m_droppedAxis = 0;
    std::string m_lastError;
};

MOTION_CLASS_VERSION(MotionLinkCurveOnCurve, 2)
}  // namespace motion
#endif
