#ifndef FEADEFORMABLE_TERRAIN_H
#define FEADEFORMABLE_TERRAIN_H

#include "motion/physics/System.h"
#include "motion/fea/Mesh.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// FEA Deformable terrain model.
/// This class implements a terrain made up of isoparametric finite elements. It features
/// Drucker-Prager plasticity and capped Drucker-Prager plasticity.
class MOTION_VEHICLE_API FEADeformableTerrain : public MotionTerrain {
  public:
    /// Construct a default FEADeformableSoil.
    /// The user is responsible for calling various Set methods before Initialize.
    FEADeformableTerrain(MotionSystem* system  ///< [in/out] pointer to the containing system);
                         );

    ~FEADeformableTerrain() {}

    /// 获取 terrain height below the specified location.
    virtual double GetHeight(const MotionVector<>& loc) const override;

    /// 获取 terrain normal at the point below the specified location.
    virtual motion::MotionVector<> GetNormal(const MotionVector<>& loc) const override;

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// This coefficient of friction value may be used by certain 轮胎模型s to modify
    /// the tire characteristics, but it will have no effect on the interaction of the terrain
    /// with other objects (including 轮胎模型s that do not explicitly use it).
    /// For FEADeformableTerrain, this function defers to the user-provided functor object
    /// of type MotionTerrain::FrictionFunctor, if one was specified.
    /// Otherwise, it returns the constant value of 0.8.
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const override;

    /// 设置 properties of the Drucker-Prager FEA soil.
    void SetSoilParametersFEA(double rho,              ///< [in] Soil density
                              double Emod,             ///< [in] Soil modulus of elasticity
                              double nu,               ///< [in] Soil Poisson ratio
                              double yield_stress,     ///< [in] Soil yield stress, for plasticity
                              double hardening_slope,  ///< [in] Soil hardening slope, for plasticity
                              double friction_angle,   ///< [in] Soil internal friction angle
                              double dilatancy_angle   ///< [in] Soil dilatancy angle
                              );

    /// Initialize the terrain system (flat).
    /// This version creates a flat array of points.
    void Initialize(const MotionVector<>& start_point,               ///< [in] Base point to build terrain box
                    const MotionVector<>& terrain_dimension,         ///< [in] terrain dimensions in the 3 directions
                    const MotionVector<int>& terrain_discretization  ///< [in] Number of finite elements in the 3 directions
                    );

    /// 获取 underlying FEA mesh.
    std::shared_ptr<fea::MotionMesh> GetMesh() const { return m_mesh; }

  private:
    std::shared_ptr<fea::MotionMesh> m_mesh;  ///< soil mesh

    double m_rho;  ///< Soil density
    double m_E;    ///< Soil modulus of elasticity
    double m_nu;   ///< Soil Poisson ratio

    double m_yield_stress;     ///< Yield stress for soil plasticity
    double m_hardening_slope;  ///< Hardening slope for soil plasticity
    double m_friction_angle;   ///< Set friction angle for soil plasticity
    double m_dilatancy_angle;  ///< Set dilatancy angle for soil plasticity
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
