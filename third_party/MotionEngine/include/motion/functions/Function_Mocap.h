#ifndef MOTION_FUNCT_MOCAP_H
#define MOTION_FUNCT_MOCAP_H

#include "motion/functions/Function_Base.h"

namespace motion {

/// @addtogroup motion_functions
/// @{

/// Motion capture (sample) function:
/// `y = (linear interpolated array of samples)`
class MotionApi MotionFunction_Mocap : public MotionFunction {
  private:
    MotionArray<> array_y;
    MotionArray<> array_y_dt;
    MotionArray<> array_y_dtdt;

    double samp_freq;
    int samples;
    double timetot;

  public:
    MotionFunction_Mocap();
    MotionFunction_Mocap(int m_samples, double freq);
    MotionFunction_Mocap(const MotionFunction_Mocap& other);
    ~MotionFunction_Mocap() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionFunction_Mocap* Clone() const override { return new MotionFunction_Mocap(*this); }

    virtual FunctionType Get_Type() const override { return FUNCT_MOCAP; }
    virtual double Get_y(double x) const override;
    virtual double Get_y_dx(double x) const override;
    virtual double Get_y_dxdx(double x) const override;

    void Set_samp_freq(double m_fr);
    void Set_samples(int m_samples);

    double Get_samp_freq() const { return samp_freq; }
    int Get_samples() const { return samples; }
    double Get_timetot() const { return ((double)samples / samp_freq); }
    double Get_timeslice() const { return (1 / samp_freq); }

    const MotionArray<>& Get_array_y() const { return array_y; }
    const MotionArray<>& Get_array_y_dt() const { return array_y_dt; }
    const MotionArray<>& Get_array_y_dtdt() const { return array_y_dtdt; }

    void Set_array_y(const MotionArray<>& m_array_y);
    void Set_array_y_dt(const MotionArray<>& m_array_y_dt);      // *** TO DO
    void Set_array_y_dtdt(const MotionArray<>& m_array_y_dtdt);  // *** TO DO

    bool Parse_array_AOA();    // *** TO DO
    bool Parse_array_Elite();  // *** TO DO

    virtual void Estimate_x_range(double& xmin, double& xmax) const override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    void Compute_array_dt(const MotionArray<>& array_A, MotionArray<>& array_A_dt) const;
    double LinInterp(const MotionArray<>& array, double x, double x_max) const;
};

/// @} motion_functions

MOTION_CLASS_VERSION(MotionFunction_Mocap, 0)

}  // end namespace motion

#endif
