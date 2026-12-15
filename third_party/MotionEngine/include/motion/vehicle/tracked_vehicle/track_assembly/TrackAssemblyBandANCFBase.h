#ifndef MOTION_TRACK_ASSEMBLY_BAND_ANCF_H
#define MOTION_TRACK_ASSEMBLY_BAND_ANCF_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_assembly/TrackAssemblyBand.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBandANCFBase.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Definition of a continuous band track assembly using an ANCFshell-based web
/// A track assembly consists of a sprocket, an idler (with tensioner mechanism),
/// a set of 悬架s (road-wheel assemblies), and a collection of track shoes.
/// This class defines the template for a track assembly using a web modeled as
/// an FEA mesh with ANCF shell elements.
class MOTION_VEHICLE_API MotionTrackAssemblyBandANCF : public MotionTrackAssemblyBand {
  public:
    /// Type of the mesh contact surface.
    enum class ContactSurfaceType { NONE, NODE_CLOUD, TRIANGLE_MESH };

    /// Construct an ANCFshell-based track assembly on the specified vehicle side.
    MotionTrackAssemblyBandANCF(const std::string& name,  ///< [in] name of the subsystem
                            VehicleSide side          ///< [in] assembly on left/right vehicle side
    );

    virtual ~MotionTrackAssemblyBandANCF();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackAssemblyBandANCF"; }

    /// 设置 type of contact surface (default: TRIANGLE_MESH).
    void SetContactSurfaceType(ContactSurfaceType type) { m_contact_type = type; }

    /// 获取 number of track shoes.
    virtual size_t GetNumTrackShoes() const override { return m_shoes.size(); }

    /// 获取 specified track shoe subsystem.
    virtual std::shared_ptr<MotionTrackShoe> GetTrackShoe(size_t id) const override { return m_shoes[id]; }

    /// 获取 FEA mesh which contains all track shoe FEA elements in this assembly.
    std::shared_ptr<fea::MotionMesh> GetMesh() const { return m_track_mesh; }

  protected:
    /// Set material properties of the rubber layers (isotropic material).
    void SetRubberLayerMaterial(double rho,            ///< density (default: 1100)
                                const MotionVector<>& E,   ///< elasticity moduli, E_x, E_y, E_z (default: 1e7)
                                const MotionVector<>& nu,  ///< Poisson ratios, nu_x, nu_y, nu_z (default: 0.49)
                                const MotionVector<>& G    ///< shear moduli, G_x, Gy, Gz (default: 0.5 * E / (1 + nu))
    );

    /// Set material properties of the steel layer (isotropic material).
    void SetSteelLayerMaterial(double rho,            ///< density (default: 1100)
                               const MotionVector<>& E,   ///< elasticity moduli, E_x, E_y, E_z (default: 1e7)
                               const MotionVector<>& nu,  ///< Poisson ratios, nu_x, nu_y, nu_z (default: 0.3)
                               const MotionVector<>& G    ///< shear moduli, G_x, Gy, Gz (default: 0.5 * E / (1 + nu))
    );

    /// Set element structural damping (default: 0.05).
    void SetElementStructuralDamping(double alpha);

    /// Set fiber angle for the three layers.
    void SetLayerFiberAngles(double angle_1,  ///< fiber angle for bottom (outter) rubber layer (default: 0 rad)
                             double angle_2,  ///< fiber angle for middle steel layer (default: 0 rad)
                             double angle_3   ///< fiber angle for top (inner) rubber layer (default: 0 rad)
    );

    /// Create the contact material for the web mesh, consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) = 0;

    MotionTrackShoeBandANCFList m_shoes;                        ///< track shoes
    std::shared_ptr<fea::MotionMesh> m_track_mesh;              ///< web mesh
    std::shared_ptr<MotionMaterialSurface> m_contact_material;  ///< contact material for the web mesh
    ContactSurfaceType m_contact_type;                      ///< type of contact surface model (node cloud or mesh)

  private:
    /// Custom callback class for culling broadphase collisions.
    class BroadphaseCulling : public collision::MotionCollisionSystem::BroadphaseCallback {
      public:
        BroadphaseCulling(MotionTrackAssemblyBandANCF* assembly);

      private:
        virtual bool OnBroadphase(collision::MotionCollisionModel* modelA, collision::MotionCollisionModel* modelB) override;

        MotionTrackAssemblyBandANCF* m_assembly;
    };

    /// Assemble track shoes over wheels.
    /// Return true if the track shoes were initialized in a counter clockwise
    /// direction and false otherwise.
    virtual bool Assemble(std::shared_ptr<MotionBodyAuxRef> chassis) override final;

    /// Remove all track shoes from assembly.
    virtual void RemoveTrackShoes() override final;

    /// Add visualization assets for the track assembly subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override final;

    /// Remove visualization assets for the track shoe subsystem.
    virtual void RemoveVisualizationAssets() override final;

    std::shared_ptr<BroadphaseCulling> m_callback;  ///< custom broadphase callback object

    double m_rubber_rho;
    MotionVector<> m_rubber_E;
    MotionVector<> m_rubber_nu;
    MotionVector<> m_rubber_G;

    double m_steel_rho;
    MotionVector<> m_steel_E;
    MotionVector<> m_steel_nu;
    MotionVector<> m_steel_G;

    double m_angle_1;
    double m_angle_2;
    double m_angle_3;

    double m_alpha;

    friend class BroadphaseCulling;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
