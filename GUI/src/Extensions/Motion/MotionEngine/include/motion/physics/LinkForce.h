#ifndef MOTION_LINKFORCE_H
#define MOTION_LINKFORCE_H

#include <cfloat>
#include <cmath>

#include "motion/core/Math.h"
#include "motion/functions/Function.h"

namespace motion {

/// 类： forces in link joints of type MotionLinkLock.
class MotionApi MotionLinkForce {
  public:
    MotionLinkForce();
    MotionLinkForce(const MotionLinkForce& other);
    ~MotionLinkForce() {}

    /// "Virtual" copy constructor (covariant return type).
    MotionLinkForce* Clone() const { return new MotionLinkForce(*this); }

    bool IsActive() const { return m_active; }
    void SetActive(bool val) { m_active = val; }

    double GetF() const { return m_F; }
    void SetF(double F) { m_F = F; }

    double GetK() const { return m_K; }
    void SetK(double K) { m_K = K; }

    double GetR() const { return m_R; }
    void SetR(double R) { m_R = R; }

    std::shared_ptr<MotionFunction> GetModulationF() const { return m_F_modul; }
    std::shared_ptr<MotionFunction> GetModulationK() const { return m_K_modul; }
    std::shared_ptr<MotionFunction> GetModulationR() const { return m_R_modul; }

    void SetModulationF(std::shared_ptr<MotionFunction> funct) { m_F_modul = funct; }
    void SetModulationK(std::shared_ptr<MotionFunction> funct) { m_K_modul = funct; }
    void SetModulationR(std::shared_ptr<MotionFunction> funct) { m_R_modul = funct; }

    double GetFcurrent(double x, double x_dt, double t) const;
    double GetKcurrent(double x, double x_dt, double t) const;
    double GetRcurrent(double x, double x_dt, double t) const;

    // This is the most important function: it is called to evaluate
    // the internal force at instant t, position x and speed x_dt
    double GetForce(double x, double x_dt, double t) const;

    /// Method to allow serialization of transient data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    bool m_active;  ///< true/false

    double m_F;  ///< impressed force
    double m_K;  ///< stiffness of the dof
    double m_R;  ///< damping of the dof

    std::shared_ptr<MotionFunction> m_F_modul;  ///< time-modulation of imp. force
    std::shared_ptr<MotionFunction> m_K_modul;  ///< modulation of K along the dof coord
    std::shared_ptr<MotionFunction> m_R_modul;  ///< modulation of R along the dof coord
};

MOTION_CLASS_VERSION(MotionLinkForce, 0)

}  // end namespace motion

#endif
