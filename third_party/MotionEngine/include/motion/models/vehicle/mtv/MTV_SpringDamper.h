#ifndef MTV_SPRING_DAMPER_H
#define MTV_SPRING_DAMPER_H

#include "motion/physics/LinkTSDA.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// MTV rear spring functor class - implements a nonlinear spring
class MTV_SpringForceRear : public MotionLinkTSDA::ForceFunctor {
  public:
    MTV_SpringForceRear(double spring_constant, double min_length, double max_length);

    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_spring_constant;
    double m_min_length;
    double m_max_length;

    MotionFunction_Recorder m_bump;
};

/// MTV rear shock functor class - implements a nonlinear damper
class MTV_ShockForceRear : public MotionLinkTSDA::ForceFunctor {
  public:
    MTV_ShockForceRear(double compression_slope,
                       double compression_degressivity,
                       double expansion_slope,
                       double expansion_degressivity);

    virtual double evaluate(double time,
                            double rest_length,
                            double length,
                            double vel,
                            const MotionLinkTSDA& link) override;

  private:
    double m_slope_compr;
    double m_slope_expand;
    double m_degres_compr;
    double m_degres_expand;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
