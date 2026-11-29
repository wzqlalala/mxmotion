#ifndef RANDOM_SURFACE_TERRAIN_H
#define RANDOM_SURFACE_TERRAIN_H

#include "motion/physics/Body.h"
#include "motion/physics/System.h"

#include "motion/core/BezierCurve.h"
#include "motion/geometry/TriangleMeshConnected.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_terrain
/// @{

/// Terrain object representing an uneven area with controlled roughness.
///
/// By default, this class implements a terrain modeled as an infinite horizontal plane at a specified height with the
/// uneven terrain lane of specified length and width starting at the origin. This type of terrain can be used in
/// conjunction with 轮胎模型s that perform their own collision detection (e.g., MotionTMeasy MotionPac89, MotionPac02, MotionFiala).
///
/// Alternatively, this terrain type can be represented as a collision mesh representing the uneven lane with an
/// optional flat starting lane.  This terrain type can be used with vehicles that require contact for the
/// vehicle-terrain interaction (wheeled vehicle with rigid tires or 履带式车辆s).
class MOTION_VEHICLE_API RandomSurfaceTerrain : public MotionTerrain {
  public:
    enum class SurfaceType {
        FLAT,
        ISO8608_A_NOCORR,
        ISO8608_B_NOCORR,
        ISO8608_C_NOCORR,
        ISO8608_D_NOCORR,
        ISO8608_E_NOCORR,
        ISO8608_F_NOCORR,
        ISO8608_G_NOCORR,
        ISO8608_H_NOCORR,
        ISO8608_A_CORR,
        ISO8608_B_CORR,
        ISO8608_C_CORR,
        ISO8608_D_CORR,
        ISO8608_E_CORR,
        MAJOR_ROAD_ASPHALTIC_CONCRETE,
        MAJOR_ROAD_CONCRETE,
        MAIN_ROAD_ASPHALTIC_CONCRETE_ON_PAVEMENT,
        MAIN_ROAD_ASPHALTIC_CONCRETE,
        TRACK_TILED_CONCRETE_PAVEMENT
    };

    enum class VisualisationType { NONE, LINES, MESH };

    RandomSurfaceTerrain(MotionSystem* system,       ///< [in] pointer to the containing multibody system
                         double length = 300.0,  ///< [in] uneven terrain length
                         double width = 5.0,     ///< [in] uneven terrain width
                         double height = 0.0,    ///< [in] terrain height offset
                         float friction = 0.8f   ///< [in] terrain coefficient of friction
    );

    ~RandomSurfaceTerrain() {}

    /// 获取 terrain height below the specified location.
    /// 返回 constant value passed at construction.
    virtual double GetHeight(const MotionVector<>& loc) const override;

    /// 获取 terrain normal at the point below the specified location.
    /// 返回一个 constant unit vector along the vertical axis.
    virtual MotionVector<> GetNormal(const MotionVector<>& loc) const override;

    /// 获取 terrain coefficient of friction at the point below the specified location.
    /// This coefficient of friction value may be used by certain 轮胎模型s to modify
    /// the tire characteristics, but it will have no effect on the interaction of the terrain
    /// with other objects (including 轮胎模型s that do not explicitly use it).
    /// For RandomSurfaceTerrain, this function defers to the user-provided functor object
    /// of type MotionTerrain::FrictionFunctor, if one was specified.
    /// Otherwise, it returns the constant value specified at construction.
    virtual float GetCoefficientFriction(const MotionVector<>& loc) const override;

    /// 获取 (detrended) root mean square of the tracks, height offset is not considered [m]
    double GetRMS() { return m_rms; }

    /// 获取 International Roughness Index, estimated from unevenness and waviness [m/km]
    double GetIRI() { return m_iri; }

    /// Enable creation of a collision mesh and enable collision (default: no collision mesh).
    /// Optionally (length > 0), create a flat lane of given length positioned before the uneven portion.
    /// The specified radius (default 0) is used as a "mesh thickness" to improve robustness of the collision detection.
    /// Note that this function must be called before Initialize().
    void EnableCollisionMesh(std::shared_ptr<MotionMaterialSurface> material,
                             double length = 0,
                             double sweep_sphere_radius = 0);

    /// Select a road surface from presets, ISO 8608 and literature
    void Initialize(RandomSurfaceTerrain::SurfaceType surfType = RandomSurfaceTerrain::SurfaceType::FLAT,
                    double vehicleTrackWidth = 2.0,
                    RandomSurfaceTerrain::VisualisationType vType = RandomSurfaceTerrain::VisualisationType::MESH);
    /// Directly generate a road surface from unevenness and waviness, optional consideration of
    /// correlation, if unevenness fits between ISO classes A to E
    void Initialize(double unevenness,
                    double waviness = 2.0,
                    double vehicleTrackWidth = 2.0,
                    bool considerCorrelation = true,
                    RandomSurfaceTerrain::VisualisationType vType = RandomSurfaceTerrain::VisualisationType::MESH);
    /// Directly generate a road surface from International Roughness Index [mm/m], optional consideration of
    /// correlation, if unevenness fits between ISO classes A to E
    void Initialize(double iri,
                    double vehicleTrackWidth = 2.0,
                    bool considerCorrelation = true,
                    RandomSurfaceTerrain::VisualisationType vType = RandomSurfaceTerrain::VisualisationType::MESH);

  private:
    double m_unevenness;
    double m_waviness;
    double m_rms;                      ///< (detrended) root mean square of the uneven tracks
    double m_iri;                      ///< International Roughness Index estimated from unevenness and waviness
    std::shared_ptr<MotionBody> m_ground;  ///< ground body
    std::shared_ptr<MotionBezierCurve> m_road_left;                 ///< curve for left road boundary
    std::shared_ptr<MotionBezierCurve> m_road_right;                ///< curve for right road boundary
    std::shared_ptr<geometry::MotionTriangleMeshConnected> m_mesh;  ///< mesh for visualization/export

    std::string m_curve_left_name;
    std::string m_curve_right_name;

    double m_length;          ///< length of the uneven surface
    double m_width;           ///< width of the uneven surface
    double m_height;          ///< overall terrain height offset
    float m_friction;         ///< contact coefficient of friction
    double m_xmin;            ///< x coordinate where the uneven surface begins
    double m_xmax;            ///< x coordinate where the uneven surface ends
    double m_ymin;            ///< y coordinate where the uneven surface begins
    double m_ymax;            ///< y coordinate where the uneven surface ends
    double m_dx;              ///< length of a single surface patch
    int m_nx;                 ///< number of points in x-direction
    int m_ny;                 ///< number of points in y-direction
    std::vector<double> m_y;  ///< hold the unequally spaced y values

    MotionMatrixDynamic<> m_Q;   ///< matrix of uneven height values
    MotionMatrixDynamic<> m_a0;  ///< polynom coefficients f(x,y) = a0 + a1*x + a2*y + a3*x*y
    MotionMatrixDynamic<> m_a1;
    MotionMatrixDynamic<> m_a2;
    MotionMatrixDynamic<> m_a3;
    MotionVectorDynamic<> m_classLimits;

    double m_lambda_max;  ///< maximal spatial wavelength

    double m_f_fft_min;
    double m_f_fft_max;

    int m_Nfft;                  ///< number of fft coefficients to avoid periodicity in x[xmin...xmax]
    std::vector<double> m_ck;    ///< Fourier coefficients
    std::vector<double> m_wfft;  ///< natural freqencies for iFFT

    MotionVectorDynamic<> m_phase_left;
    MotionVectorDynamic<> m_phase_right;

    std::shared_ptr<MotionMaterialSurface> m_material;
    bool m_collision_mesh;
    double m_start_length;
    double m_sweep_sphere_radius;

    void GenerateSurfaceFromPreset(SurfaceType theSurface, double vehicleTrackWidth = 2.0);
    void GenerateSurfaceCanonical(double unevenness, double waviness = 2.0);
    void GenerateSurfaceCanonicalCorr(double unevenness,
                                      double vehicleTrackWidth,
                                      double omega_p,
                                      double p,
                                      double waviness,
                                      double a);
    void CalculatePolynomialCoefficients();
    void CalculateSpectralCoefficients(double Phi_h0, double waviness = 2.0);
    void CalculateSpectralCoefficientsCorr(double Phi_h0,
                                           double trackWidth,
                                           double omega_p,
                                           double p,
                                           double waviness = 2.0,
                                           double a = 1.0);
    double CalculateAmplitudeLeft(double x);
    double CalculateAmplitudeRight(double x);
    double Coherence(double omega, double trackWidth, double omega_p, double p, double waviness = 2.0, double a = 1.0);
    void ApplyAmplitudes();

    void GenerateCurves();
    void GenerateMesh();

    void SetupVisualization(RandomSurfaceTerrain::VisualisationType vType);
    void SetupCollision();
};

/// @} vehicle_terrain

}  // end namespace vehicle
}  // end namespace motion

#endif
