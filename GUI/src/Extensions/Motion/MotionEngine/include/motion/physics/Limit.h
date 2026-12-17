#ifndef MOTION_LINKLIMIT_H
#define MOTION_LINKLIMIT_H

#include "motion/core/Math.h"
#include "motion/functions/Function.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

/// 类： limits in MotionLinkLock joints.
class MotionApi MotionLinkLimit {
  public:
    MotionConstraintTwoBodies constr_upper;
    MotionConstraintTwoBodies constr_lower;

    MotionLinkLimit();
    MotionLinkLimit(const MotionLinkLimit& other);
    ~MotionLinkLimit() {}

    MotionLinkLimit* Clone() const { return new MotionLinkLimit(*this); }

    bool IsActive() const { return m_active; }
    void SetActive(bool val) { m_active = val; }

    bool IsPenalty() const { return m_penalty_only; }
    bool IsPolar() const { return m_polar; }
    bool IsRotation() const { return m_rotation; }

    void SetPenalty(bool val) { m_penalty_only = val; }
    void SetPolar(bool val) { m_polar = val; }
    void SetRotation(bool val) { m_rotation = val; }

    double GetMax() const { return m_max; }
    double GetMin() const { return m_min; }
    double GetMaxCushion() const { return m_maxCushion; }
    double GetMinCushion() const { return m_minCushion; }
    double GetKmax() const { return m_Kmax; }
    double GetKmin() const { return m_Kmin; }
    double GetRmax() const { return m_Rmax; }
    double GetRmin() const { return m_Rmin; }
    double GetMaxElastic() const { return m_maxElastic; }
    double GetMinElastic() const { return m_minElastic; }
    double GetMaxPolarAngle(double pol_ang) const;

    void SetMax(double val);
    void SetMin(double val);
    void SetMaxCushion(double val);
    void SetMinCushion(double val);
    void SetKmax(double val) { m_Kmax = val; }
    void SetKmin(double val) { m_Kmin = val; }
    void SetRmax(double val) { m_Rmax = val; }
    void SetRmin(double val) { m_Rmin = val; }
    void SetMaxElastic(double val) { m_maxElastic = val; }
    void SetMinElastic(double val) { m_minElastic = val; }

    void SetModulationKmax(std::shared_ptr<MotionFunction> funct) { m_Kmax_modul = funct; }
    void SetModulationKmin(std::shared_ptr<MotionFunction> funct) { m_Kmin_modul = funct; }
    void SetModulationRmax(std::shared_ptr<MotionFunction> funct) { m_Rmax_modul = funct; }
    void SetModulationRmin(std::shared_ptr<MotionFunction> funct) { m_Rmin_modul = funct; }
    void SetPolarMax(std::shared_ptr<MotionFunction> funct) { m_polarMax_funct = funct; }

    std::shared_ptr<MotionFunction> GetModulationKmax() const { return m_Kmax_modul; }
    std::shared_ptr<MotionFunction> GetModulationKmin() const { return m_Kmin_modul; }
    std::shared_ptr<MotionFunction> GetModulationRmax() const { return m_Rmax_modul; }
    std::shared_ptr<MotionFunction> GetModulationRmin() const { return m_Rmin_modul; }
    std::shared_ptr<MotionFunction> GetPolarMax() const { return m_polarMax_funct; }

    /// Return negative violation when x<min, or positive if x>max
    double GetViolation(double x) const;

    double GetForce(double x, double x_dt) const;
    void GetActiveTangent(double x, double x_dt, double& outK, double& outR) const;
    double GetPolarForce(double x, double x_dt, double pol_ang) const;

    /// Method to allow serialization of transient data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow deserialization of transient data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    bool m_active;
    bool m_penalty_only;
    bool m_polar;
    bool m_rotation;

    double m_max;
    double m_min;
    double m_maxCushion;
    double m_minCushion;
    double m_Kmax;
    double m_Kmin;
    double m_Rmax;
    double m_Rmin;
    double m_maxElastic;
    double m_minElastic;

    std::shared_ptr<MotionFunction> m_Kmax_modul;
    std::shared_ptr<MotionFunction> m_Kmin_modul;
    std::shared_ptr<MotionFunction> m_Rmax_modul;
    std::shared_ptr<MotionFunction> m_Rmin_modul;
    std::shared_ptr<MotionFunction> m_polarMax_funct;
};

MOTION_CLASS_VERSION(MotionLinkLimit, 0)

}  // end namespace motion

#endif
