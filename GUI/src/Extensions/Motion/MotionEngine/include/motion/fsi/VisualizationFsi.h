#pragma once

#include <string>

#include "motion/Config.h"
#include "motion/physics/System.h"
#include "motion/physics/ParticleCloud.h"

#include "motion/fsi/ApiFsi.h"
#include "motion/fsi/SystemFsi.h"

#ifdef MOTION_OPENGL
    #include "motion/opengl/VisualSystemOpenGL.h"
#endif

namespace motion {
namespace fsi {

/// @addtogroup fsi_utils
/// @{

/// Run-time 可视化 support for Motion::FSI systems.
/// Requires the Motion::OpenGL module; if not available, most MotionVisualizationFsi functions are no-op.
///
/// Note that using run-time 可视化 for a Motion::FSI system incurs the penalty of collecting positions of all
/// particles every time the Render() function is invoked.
class MOTION_FSI_API MotionVisualizationFsi {
  public:
    /// Rendering mode for particles and mesh objects.
    enum class RenderMode {POINTS, WIREFRAME, SOLID};

    /// Create a run-time FSI 可视化 object associated with a given Motion::Fsi system.
    MotionVisualizationFsi(MotionSystemFsi* sysFSI);

#ifdef MOTION_OPENGL
    /// Create a run-time FSI 可视化 object associated with a given Motion::Fsi system and using an existing
    /// OpenGL visual system.
    MotionVisualizationFsi(MotionSystemFsi* sysFSI, opengl::MotionVisualSystemOpenGL* vis);
#endif

    ~MotionVisualizationFsi();

    /// Set title of the 可视化 window (default: "").
    void SetTitle(const std::string& title);

    /// Set window dimensions (default: 1280x720).
    void SetSize(int width, int height);

    /// Set camera position and target (look at) point.
    void SetCameraPosition(const MotionVector<>& pos, const MotionVector<>& target);

    /// Set camera up vector (default: Z).
    void SetCameraUpVector(const MotionVector<>& up);

    /// Set scale for camera movement increments (default: 0.1).
    void SetCameraMoveScale(float scale);

    /// Set 可视化 radius for SPH particles (default: half initial spacing).
    /// Must be called before Initialize().
    void SetParticleRenderMode(double radius, RenderMode mode = RenderMode::POINTS);

    /// Set rendering mode for mesh objects (default: WIREFRAME).
    void SetRenderMode(RenderMode mode);

    /// Enable/disable information overlay (default: false).
    void EnableInfoOverlay(bool val);

    /// Enable/disable rendering of fluid SPH particles (default: true).
    void EnableFluidMarkers(bool val) { m_sph_markers = val; }

    /// Enable/disable rendering of rigid-body BCE markers (default: true).
    void EnableRigidBodyMarkers(bool val) { m_rigid_bce_markers = val; }

    /// Enable/disable rendering of flex-body BCE markers (default: true).
    void EnableFlexBodyMarkers(bool val) { m_flex_bce_markers = val; }

    /// Enable/disable rendering of boundary BCE markers (default: false).
    void EnableBoundaryMarkers(bool val) { m_bndry_bce_markers = val; }

    /// Attach a user-provided Motion system for rendering.
    /// By default, the FSI run-time 可视化 renders SPH particles and BCE markers.
    /// This function can be used to also render the mechanical system interacting with the SPH system.
    void AttachSystem(MotionSystem* system) { m_user_system = system; }

    /// Add additional proxy body to supplemental system.
    /// Must be called before Initialize().
    /// The provided body is set fixed to ground and it is the caller's responsibility to update the position of this
    /// body before a call to Render().
    void AddProxyBody(std::shared_ptr<MotionBody> body);

    /// Initialize the run-time 可视化 system.
    /// If the Motion::OpenGL module is not available, this function is no-op.
    void Initialize();

    /// Render the current state of the Motion::Fsi system. This function, typically invoked from within the main
    /// simulation loop, can only be called after construction of the FSI system was completed (i.e., the system was
    /// initialized). This function querries the positions of all particles in the FSI system in order to update the
    /// positions of the proxy bodies.
    /// Returns false if the 可视化 window was closed.
    /// If the Motion::OpenGL module is not available, this function is no-op.
    bool Render();

#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL& GetVisualSystem() const { return *m_vsys; }
#endif

  private:
    MotionSystemFsi* m_systemFSI;  ///< associated Motion::FSI system
    MotionSystem* m_system;        ///< internal Motion system (holds proxy bodies)
    MotionSystem* m_user_system;   ///< optional user-provided system
    bool m_owns_vis;           ///< ownership flag for OpenGL 可视化 system
#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL* m_vsys;  ///< OpenGL 可视化 system
#endif

    double m_radius;           ///< particle 可视化 radius
    bool m_sph_markers;        ///< render fluid SPH particles?
    bool m_rigid_bce_markers;  ///< render rigid-body BCE markers?
    bool m_flex_bce_markers;   ///< render flex-body markers?
    bool m_bndry_bce_markers;  ///< render boundary BCE markers?

    std::shared_ptr<MotionParticleCloud> m_particles;  ///< particle cloud proxy for SPH markers
    unsigned int m_bce_start_index;                ///< start index of BCE proxy bodies in m_system's body list
};

/// @} fsi_utils

}  // namespace fsi
}  // namespace motion
