#ifndef MOTION_CURVE_EVALUATOR_H
#define MOTION_CURVE_EVALUATOR_H

#include <array>
#include <vector>

#include "motion/core/Vector.h"
#include "motion/core/Quaternion.h"
#include "motion/core/Matrix.h"
#include "motion/core/Frame.h"

namespace motion {

/// Samples in the host body's COM frame. Curvature is dT/ds, not a unit normal.
/// Tangents must follow the order of the samples.
struct MotionApi CurveSamplePoint {
    MotionVector<> point;
    MotionVector<> tangent;
    MotionVector<> curvature;
    double speed = 1.0;  ///< Optional source-parameter speed; must be finite and positive.
};

/// C2 reconstruction of a sampled curve, parameterized by numerical arc length.
/// Quintic Hermite pieces match endpoint point, unit tangent and curvature.
/// All derivatives come from the same curve. This approximates the source CAD
/// curve; samples must resolve its features and must not contain corners/cusps.
/// All returned quantities are in the host body's COM frame.
class MotionApi MotionCurveEvaluator {
  public:
    MotionCurveEvaluator() = default;

    /// Invalid/nonfinite/zero-length input leaves an invalid evaluator.
    /// A repeated closing endpoint is accepted and removed from the raw table.
    /// Adjacent repeated interior points are rejected.
    void BuildFromSamples(std::vector<CurveSamplePoint> pts, bool closed);
    bool IsValid() const { return !m_segments.empty() && m_totalLen > 0.0; }

    /// Canonical samples: normalized tangents, orthogonalized curvature, and no
    /// extra first-point copy at the end of a closed curve. Suitable for archives.
    const std::vector<CurveSamplePoint>& GetRawSamples() const { return m_pts; }

    /// Finite-difference checks of dc/ds=speed*T, dT/ds=speed*K and T.K=0.
    void CheckDifferentialConsistency(double& outPos, double& outTan, double& outOrtho) const;
    bool IsClosed() const { return m_closed; }
    double TotalLength() const { return m_totalLen; }
    int SampleCount() const { return static_cast<int>(m_pts.size()); }

    struct Value {
        MotionVector<> point;
        MotionVector<> tangent;
        MotionVector<> curvature;
        double speed = 1.0;
    };

    /// Closed curves accept unwrapped s; only local evaluation wraps, allowing
    /// the caller to retain winding. Open curves reject coordinates out of range.
    bool Evaluate(double s, Value& out) const;
    double WrapParam(double s) const;

    /// Global segment search with local refinement. The legacy name is retained:
    /// equal-distance branches are deterministic, not proof of uniqueness.
    bool ProjectUniqueInterior(const MotionVector<>& localPoint, double& outS) const;

  private:
    static const int kArcBins = 16;
    struct Segment {
        std::array<MotionVector<>, 6> coefficients;
        std::array<double, kArcBins + 1> arc;
        double length = 0.0;
        double scale = 1.0;
    };
    static void EvaluatePolynomial(const Segment& segment,
                                   double u,
                                   MotionVector<>& p,
                                   MotionVector<>& du,
                                   MotionVector<>& ddu);
    static double IntegrateSpeed(const Segment& segment, double a, double b, int depth = 0);
    static bool SegmentValue(const Segment& segment, double u, Value& out);
    static double ParameterAtLength(const Segment& segment, double length);

    std::vector<CurveSamplePoint> m_pts;
    std::vector<Segment> m_segments;
    std::vector<double> m_arcLen;
    double m_totalLen = 0.0;
    bool m_closed = false;
};

/// Analytic-circle utility. EvaluateAnalytic takes an angle in radians and
/// returns Value::speed=R, unlike the base sampled-curve arc-length API.
class MotionApi MotionCircleEvaluator : public MotionCurveEvaluator {
  public:
    MotionCircleEvaluator(const MotionVector<>& center, double R, const MotionVector<>& normal, bool rev = false);
    virtual ~MotionCircleEvaluator() {}
    bool EvaluateAnalytic(double theta, Value& out) const;
    double Radius() const { return m_R; }
    const MotionVector<>& Center() const { return m_center; }

  private:
    MotionVector<> m_center;
    double m_R = 1.0;
    MotionVector<> m_normal;
    MotionVector<> m_e1, m_e2;
    bool m_rev = false;
    bool m_valid = false;
};

}  // namespace motion

#endif
