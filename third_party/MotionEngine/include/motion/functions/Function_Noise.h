#ifndef MOTION_FUNCT_NOISE_H
#define MOTION_FUNCT_NOISE_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Noise function:
/// y = multi-octave noise with cubic interpolation
class MotionApi MotionFunction_Noise : public MotionFunction {
  private:
    double amp;
    double freq;
    double amp_ratio;
    int octaves;

  public:
    MotionFunction_Noise() : amp(1), freq(1), amp_ratio(0.5), octaves(2) {}
    MotionFunction_Noise(const MotionFunction_Noise& other);
    ~MotionFunction_Noise() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Noise* Clone() const override { return new MotionFunction_Noise(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_NOISE; }

    virtual double Get_y(double x) const override;

    void Set_Amp(double mamp) { amp = mamp; }
    double Get_Amp() const { return amp; }

    void Set_Freq(double mf) { freq = mf; }
    double Get_Freq() const { return freq; }

    void Set_AmpRatio(double ma) { amp_ratio = ma; }
    double Get_AmpRatio() const { return amp_ratio; }

    void Set_Octaves(int mo) { octaves = mo; }
    int Get_Octaves() const { return octaves; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Noise, 0)

}  // end namespace motion

#endif
