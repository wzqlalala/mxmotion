#ifndef MOTION_CONTINUUMTHERMAL_H
#define MOTION_CONTINUUMTHERMAL_H

#include "motion/fea/ContinuumPoisson3D.h"

namespace motion {
namespace fea {

/// 类： thermal fields, for FEA problems involving temperature, heat, etc.

class MotionContinuumThermal : public MotionContinuumPoisson3D {
  private:
    double k_thermal_conductivity;
    double c_mass_specific_heat_capacity;

  public:
    MotionContinuumThermal() : k_thermal_conductivity(1), c_mass_specific_heat_capacity(1000) {}
    MotionContinuumThermal(const MotionContinuumThermal& other) : MotionContinuumPoisson3D(other) {
        k_thermal_conductivity = other.k_thermal_conductivity;
        c_mass_specific_heat_capacity = other.c_mass_specific_heat_capacity;
    }
    virtual ~MotionContinuumThermal() {}

    /// 设置 k conductivity constant of the material,
    /// expressed in watts per meter kelvin [ W/(m K) ].
    /// Ex. (approx.): water = 0.6, aluminium = 200, steel = 50, plastics=0.9-0.2
    /// 设置 conductivity matrix as isotropic (diagonal k)
    void SetThermalConductivityK(double mk) {
        k_thermal_conductivity = mk;
        ConstitutiveMatrix.setZero();
        ConstitutiveMatrix.fillDiagonal(k_thermal_conductivity);
    }

    /// 获取 k conductivity constant of the material,
    /// expressed in watts per meter kelvin (W/(m K)).
    double GetThermalConductivityK() const { return k_thermal_conductivity; }

    /// 设置 c mass-specific heat capacity of the material,
    /// expressed as Joule per kg Kelvin [ J / (kg K) ]
    void SetMassSpecificHeatCapacity(double mc) { c_mass_specific_heat_capacity = mc; }
    /// 设置 c mass-specific heat capacity of the material,
    /// expressed as Joule per kg Kelvin [ J / (kg K) ]
    double GetMassSpecificHeatCapacity() const { return c_mass_specific_heat_capacity; }

    /// 获取 k conductivity matrix
    MotionMatrixDynamic<> Get_ThermalKmatrix() { return ConstitutiveMatrix; }

    /// override base: (the dT/dt term has multiplier rho*c with rho=density, c=heat capacity)
    virtual double Get_DtMultiplier() override { return density * c_mass_specific_heat_capacity; }
};

}  // end namespace fea
}  // end namespace motion

#endif
