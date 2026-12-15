#ifndef MOTION_UNILATERAL_FORCES_H
#define MOTION_UNILATERAL_FORCES_H

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LoadsBody.h"

namespace motion {

namespace unilateral_detail {
inline void RequireFinite(double value, const char* name) {
    if (!std::isfinite(value))
        throw std::invalid_argument(std::string(name) + " must be finite");
}
inline void RequireNonnegative(double value, const char* name) {
    RequireFinite(value, name);
    if (value < 0)
        throw std::invalid_argument(std::string(name) + " must be nonnegative");
}
inline double Engagement(double compression, double width) {
    if (compression <= 0)
        return 0;
    if (width <= 0 || compression >= width)
        return 1;
    const double u = compression / width;
    return u * u * (3 - 2 * u);
}
inline double FiniteForce(double force) {
    if (!std::isfinite(force))
        throw std::domain_error("unilateral force overflow/nonfinite result");
    return std::max(0.0, force);
}
inline std::shared_ptr<MotionBody> RequireBody(const std::shared_ptr<MotionBody>& body) {
    if (!body)
        throw std::invalid_argument("soft stop body must not be null");
    return body;
}
}  // namespace unilateral_detail

/// Massless, extensible cable. The complete elastic+damping force is clamped,
/// so neither slack nor rapid unloading can produce a compressive force.
/// engagement_width smooths ONLY damping engagement; elastic tension is k*x.
/// All values use the caller's consistent units (e.g. mm, kg, s => mN).
struct MotionTensionCableLaw {
    double stiffness;
    double damping;
    double engagement_width;

    MotionTensionCableLaw(double k, double c, double width)
        : stiffness(k), damping(c), engagement_width(width) {
        unilateral_detail::RequireNonnegative(k, "cable stiffness");
        unilateral_detail::RequireNonnegative(c, "cable damping");
        unilateral_detail::RequireNonnegative(width, "cable engagement width");
        if (k <= 0)
            throw std::invalid_argument("cable stiffness must be positive");
    }

    double Evaluate(double extension, double rate) const {
        unilateral_detail::RequireFinite(extension, "cable extension");
        unilateral_detail::RequireFinite(rate, "cable extension rate");
        if (extension <= 0)
            return 0;
        return unilateral_detail::FiniteForce(stiffness * extension +
            damping * rate * unilateral_detail::Engagement(extension, engagement_width));
    }
    double ElasticEnergy(double extension) const {
        unilateral_detail::RequireFinite(extension, "cable extension");
        const double x = std::max(0.0, extension);
        return unilateral_detail::FiniteForce(0.5 * stiffness * x * x);
    }
};

/// Compressive soft-stop law. The table, if selected, starts at (0,0), has
/// strictly increasing nonnegative compression and nonnegative force values.
/// It is linearly interpolated and holds the last force beyond its final knot.
struct MotionSoftStopLaw {
    double stiffness;
    double exponent;
    double damping;
    double damping_depth;
    bool has_table;
    std::vector<double> x_table;
    std::vector<double> f_table;

    MotionSoftStopLaw(double k, double e, double c, double depth, bool table = false,
                      const std::vector<double>& x = {}, const std::vector<double>& f = {})
        : stiffness(k), exponent(e), damping(c), damping_depth(depth),
          has_table(table), x_table(x), f_table(f) {
        unilateral_detail::RequireNonnegative(k, "stop stiffness");
        unilateral_detail::RequireFinite(e, "stop exponent");
        unilateral_detail::RequireNonnegative(c, "stop damping");
        unilateral_detail::RequireNonnegative(depth, "stop damping depth");
        if (e < 1)
            throw std::invalid_argument("stop exponent must be at least 1");
        if (!table && k <= 0)
            throw std::invalid_argument("power-law stop stiffness must be positive");
        if (table) {
            if (x.size() < 2 || x.size() != f.size())
                throw std::invalid_argument("stop table needs matching compression/force arrays with at least 2 knots");
            if (x.front() != 0 || f.front() != 0)
                throw std::invalid_argument("stop table must start at compression=0, force=0");
            for (size_t i = 0; i < x.size(); ++i) {
                unilateral_detail::RequireNonnegative(x[i], "stop table compression");
                unilateral_detail::RequireNonnegative(f[i], "stop table force");
                if (i && x[i] <= x[i - 1])
                    throw std::invalid_argument("stop table compression must be strictly increasing");
            }
        }
    }

    double ElasticForce(double compression) const {
        unilateral_detail::RequireFinite(compression, "stop compression");
        if (compression <= 0)
            return 0;
        if (!has_table)
            return unilateral_detail::FiniteForce(stiffness * std::pow(compression, exponent));
        if (compression >= x_table.back())
            return f_table.back();
        const auto upper = std::upper_bound(x_table.begin(), x_table.end(), compression);
        const size_t i = static_cast<size_t>(upper - x_table.begin() - 1);
        const double u = (compression - x_table[i]) / (x_table[i + 1] - x_table[i]);
        return f_table[i] + u * (f_table[i + 1] - f_table[i]);
    }

    double ElasticEnergy(double compression) const {
        unilateral_detail::RequireFinite(compression, "stop compression");
        if (compression <= 0)
            return 0;
        if (!has_table)
            return unilateral_detail::FiniteForce(stiffness * std::pow(compression, exponent + 1) / (exponent + 1));
        double energy = 0;
        for (size_t i = 0; i + 1 < x_table.size(); ++i) {
            if (compression <= x_table[i])
                break;
            const double right = std::min(compression, x_table[i + 1]);
            const double u = (right - x_table[i]) / (x_table[i + 1] - x_table[i]);
            const double force = f_table[i] + u * (f_table[i + 1] - f_table[i]);
            energy += 0.5 * (f_table[i] + force) * (right - x_table[i]);
        }
        if (compression > x_table.back())
            energy += f_table.back() * (compression - x_table.back());
        return unilateral_detail::FiniteForce(energy);
    }

    double Evaluate(double compression, double compression_rate) const {
        unilateral_detail::RequireFinite(compression, "stop compression");
        unilateral_detail::RequireFinite(compression_rate, "stop compression rate");
        if (compression <= 0)
            return 0;
        return unilateral_detail::FiniteForce(ElasticForce(compression) + damping * compression_rate *
            unilateral_detail::Engagement(compression, damping_depth));
    }
};

/// TSDA-backed two-point tension-only cable. GetForce() follows TSDA's signed
/// convention (negative=tension); GetTension() is the user-facing positive value.
class MotionApi MotionLinkTensionCable : public MotionLinkTSDA {
  public:
    MotionLinkTensionCable& operator=(const MotionLinkTensionCable&) = delete;
    MotionLinkTensionCable(double free_length, double stiffness, double damping, double engagement_width = 0)
        : m_law(stiffness, damping, engagement_width) {
        unilateral_detail::RequireFinite(free_length, "cable free length");
        if (free_length <= 0)
            throw std::invalid_argument("cable free length must be positive");
        SetRestLength(free_length);
        RegisterForceFunctor(std::make_shared<CableFunctor>(m_law));
        IsStiff(true);
    }

    MotionLinkTensionCable* Clone() const override { return new MotionLinkTensionCable(*this); }
    double GetTension() const { return std::max(0.0, -GetForce()); }
    bool IsEngaged() const { return GetDeformation() > 0; }
    const MotionTensionCableLaw& GetLaw() const { return m_law; }
    double GetElasticEnergy() const { return m_law.ElasticEnergy(GetDeformation()); }
    MotionVector<> GetForceOnIAbs() const {
        const MotionVector<> r = GetPoint1Abs() - GetPoint2Abs();
        const double length = r.Length();
        return length > 0 ? r * (GetForce() / length) : VNULL;
    }
    MotionVector<> GetForceOnJAbs() const { return -GetForceOnIAbs(); }
    MotionVector<> GetTorqueOnIAbs() const {
        if (!Body1)
            return VNULL;
        return Vcross(GetPoint1Abs() - Body1->GetPos(), GetForceOnIAbs());
    }
    MotionVector<> GetTorqueOnJAbs() const {
        if (!Body2)
            return VNULL;
        return Vcross(GetPoint2Abs() - Body2->GetPos(), GetForceOnJAbs());
    }

  private:
    class CableFunctor : public MotionLinkTSDA::ForceFunctor {
      public:
        explicit CableFunctor(const MotionTensionCableLaw& law) : m_law(law) {}
        double evaluate(double, double rest, double length, double rate, const MotionLinkTSDA&) override {
            return -m_law.Evaluate(length - rest, rate);
        }
      private:
        MotionTensionCableLaw m_law;
    };
    MotionTensionCableLaw m_law;
};

/// Independent unilateral stop, with no kinematic joint/constraint added.
/// s = (pI-pJ).axis; penetration = side*(s-stop_position), side in {-1,+1}.
/// direction_mode: 1 fixed global, 2 follows marker I, 3 follows marker J.
/// The input axis is ALWAYS initial-global. For a rotating reference axis,
/// s_dot includes axis rotation and its reference body receives the associated
/// reaction couple, so force and velocity are work conjugate.
class MotionApi MotionLoadSoftStop : public MotionLoadBodyBody {
  public:
    MotionLoadSoftStop& operator=(const MotionLoadSoftStop&) = delete;
    MotionLoadSoftStop(std::shared_ptr<MotionBody> bodyI, std::shared_ptr<MotionBody> bodyJ,
                       const MotionFrame<>& absI, const MotionFrame<>& absJ,
                       const MotionVector<>& initial_global_axis, int direction_mode,
                       int side, double stop_position, const MotionSoftStopLaw& law)
        : MotionLoadBodyBody(unilateral_detail::RequireBody(bodyI), unilateral_detail::RequireBody(bodyJ), absJ),
          m_mode(direction_mode), m_side(side),
          m_position(stop_position), m_law(law), m_axis_global(initial_global_axis),
          m_coordinate(0), m_rate(0), m_penetration(0), m_compression_rate(0), m_magnitude(0),
          m_couple_I(VNULL), m_couple_J(VNULL), m_torque_I(VNULL), m_torque_J(VNULL) {
        if (!bodyI || !bodyJ || bodyI == bodyJ)
            throw std::invalid_argument("soft stop requires two distinct bodies");
        if (m_mode < 1 || m_mode > 3)
            throw std::invalid_argument("soft stop direction_mode must be 1, 2 or 3");
        if (side != -1 && side != 1)
            throw std::invalid_argument("soft stop side must be -1 or +1");
        unilateral_detail::RequireFinite(stop_position, "stop position");
        for (int i = 0; i < 3; ++i)
            unilateral_detail::RequireFinite(initial_global_axis[i], "stop axis");
        if (!std::isfinite(initial_global_axis.Length()) || initial_global_axis.Length() <= 1e-12)
            throw std::invalid_argument("soft stop axis must be nonzero");
        m_axis_global.Normalize();
        bodyI->MotionFrame::TransformParentToLocal(absI, loc_application_A);
        bodyJ->MotionFrame::TransformParentToLocal(absJ, loc_application_B);
        m_axis_local = (m_mode == 2 ? absI : absJ).GetRot().RotateBack(m_axis_global);
    }

    // Rebuild the load base instead of shallow-copying its owned Jacobian pointer.
    MotionLoadSoftStop(const MotionLoadSoftStop& other)
        : MotionLoadBodyBody(other.GetBodyA(), other.GetBodyB(), MotionFrame<>()),
          m_mode(other.m_mode), m_side(other.m_side), m_position(other.m_position), m_law(other.m_law),
          m_axis_global(other.m_axis_global), m_axis_local(other.m_axis_local),
          m_coordinate(other.m_coordinate), m_rate(other.m_rate), m_penetration(other.m_penetration),
          m_compression_rate(other.m_compression_rate), m_magnitude(other.m_magnitude),
          m_couple_I(other.m_couple_I), m_couple_J(other.m_couple_J),
          m_torque_I(other.m_torque_I), m_torque_J(other.m_torque_J) {
        loc_application_A = other.loc_application_A;
        loc_application_B = other.loc_application_B;
        frame_Aw = other.frame_Aw;
        frame_Bw = other.frame_Bw;
        locB_force = other.locB_force;
        locB_torque = other.locB_torque;
        load_Q = other.load_Q;
        SetNameString(other.GetNameString());
        SetMotionTime(other.GetMotionTime());
    }

    MotionLoadSoftStop* Clone() const override { return new MotionLoadSoftStop(*this); }
    double GetCoordinate() const { return m_coordinate; }
    double GetVelocity() const { return m_rate; }
    double GetCompression() const { return std::max(0.0, m_penetration); }
    double GetSignedPenetration() const { return m_penetration; }
    double GetCompressionRate() const { return m_compression_rate; }
    double GetMagnitude() const { return m_magnitude; }
    double GetElasticEnergy() const { return m_law.ElasticEnergy(m_penetration); }
    bool IsEngaged() const { return m_penetration > 0; }
    MotionVector<> GetAxisAbs() const { return m_axis_global; }
    MotionVector<> GetForceOnIAbs() const { return -m_side * m_magnitude * m_axis_global; }
    MotionVector<> GetForceOnJAbs() const { return -GetForceOnIAbs(); }
    MotionVector<> GetTorqueOnIAbs() const { return m_torque_I; }
    MotionVector<> GetTorqueOnJAbs() const { return m_torque_J; }

    void ComputeBodyBodyForceTorque(const MotionFrameMoving<>&, MotionVector<>& force,
                                    MotionVector<>& torque) override {
        MotionVector<> axis_rate = VNULL;
        if (m_mode != 1) {
            const auto& reference = m_mode == 2 ? frame_Aw : frame_Bw;
            m_axis_global = reference.GetRot().Rotate(m_axis_local);
            axis_rate = Vcross(reference.GetWvel_par(), m_axis_global);
        }
        const MotionVector<> r = frame_Aw.GetPos() - frame_Bw.GetPos();
        const MotionVector<> v = frame_Aw.GetPos_dt() - frame_Bw.GetPos_dt();
        m_coordinate = Vdot(r, m_axis_global);
        m_rate = Vdot(v, m_axis_global) + Vdot(r, axis_rate);
        m_penetration = m_side * (m_coordinate - m_position);
        m_compression_rate = m_side * m_rate;
        m_magnitude = m_law.Evaluate(m_penetration, m_compression_rate);
        force = frame_Bw.GetRot().RotateBack(GetForceOnJAbs());
        torque = VNULL;
        const MotionVector<> reference_couple = m_side * m_magnitude * Vcross(r, m_axis_global);
        m_couple_I = m_mode == 2 ? reference_couple : VNULL;
        m_couple_J = m_mode == 3 ? reference_couple : VNULL;
    }

  protected:
    bool IsStiff() override { return true; }
    void ComputeQ(MotionState* state_x, MotionStateDelta* state_w) override {
        MotionLoadBodyBody::ComputeQ(state_x, state_w);
        MotionFrame<> bodyI(GetBodyA()->GetPos(), GetBodyA()->GetRot());
        MotionFrame<> bodyJ(GetBodyB()->GetPos(), GetBodyB()->GetRot());
        if (state_x) {
            bodyI.SetCoord(state_x->segment(0, 7));
            bodyJ.SetCoord(state_x->segment(7, 7));
        }
        load_Q.segment(3, 3) += bodyI.GetRot().RotateBack(m_couple_I).eigen();
        load_Q.segment(9, 3) += bodyJ.GetRot().RotateBack(m_couple_J).eigen();
        m_torque_I = Vcross(frame_Aw.GetPos() - bodyI.GetPos(), GetForceOnIAbs()) + m_couple_I;
        m_torque_J = Vcross(frame_Bw.GetPos() - bodyJ.GetPos(), GetForceOnJAbs()) + m_couple_J;
    }

  private:
    int m_mode;
    int m_side;
    double m_position;
    MotionSoftStopLaw m_law;
    MotionVector<> m_axis_global;
    MotionVector<> m_axis_local;
    double m_coordinate;
    double m_rate;
    double m_penetration;
    double m_compression_rate;
    double m_magnitude;
    MotionVector<> m_couple_I, m_couple_J, m_torque_I, m_torque_J;
};

}  // namespace motion

#endif
