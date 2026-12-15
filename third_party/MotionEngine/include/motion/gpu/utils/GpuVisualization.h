#pragma once

#include <string>

#include "motion/Config.h"
#include "motion/physics/System.h"
#include "motion/physics/ParticleCloud.h"

#include "motion/gpu/ApiGpu.h"
#include "motion/gpu/physics/SystemGpu.h"

#ifdef MOTION_OPENGL
    #include "motion/opengl/VisualSystemOpenGL.h"
#endif

namespace motion {
namespace gpu {

/// @addtogroup gpu_utils
/// @{

/// Run-time 可视化 support for Motion::Gpu systems.
/// Requires the Motion::OpenGL module; if not available, most MotionGpuVisualization functions are no-op.
///
/// Visualization is based on a separate Motion system which carries proxies for all particles in the Motion::Gpu
/// system. This separate system can be provided by the user or else created automatically. Note that using run-time
/// 可视化 for a Motion::Gpu system incurs the penalty of collecting positions of all particles every time the
/// Render() function is invoked.
class MOTION_GPU_API MotionGpuVisualization {
  public:
    /// <summary>
    /// Create a run-time 可视化 object associated with a given Motion::Gpu system.
    /// If a supplemental Motion system is not provided (default), one will be created internally.
    /// </summary>
    /// <param name="sysGPU">Associated Motion::Gpu system</param>
    MotionGpuVisualization(MotionSystemGpu* sysGPU);

    ~MotionGpuVisualization();

    /// Set title of the 可视化 window (default: "").
    void SetTitle(const std::string& title);

    /// Set window dimensions (default: 1280x720).
    void SetSize(int width, int height);

    /// Set camera position and target (look at) point.
    void SetCameraPosition(const MotionVector<>& pos, const MotionVector<>& target);

    /// Set camera up vector (default: Z).
    void SetCameraUpVector(const MotionVector<>& up);

    /// Set scale for camera movement increments (default: 0.1).
    /// Must be called before Initialize().
    void SetCameraMoveScale(float scale);

    /// Attach a user-provided Motion system for rendering.
    /// By default, the GPU run-time 可视化 renders granular particles.
    /// This function can be used to also render the mechanical system interacting with the granular system.
    void AttachSystem(MotionSystem* system) { m_user_system = system; }

    /// Add additional proxy body to supplemental system.
    /// Must be called before Initialize().
    /// The provided body is set fixed to ground and it is the caller's responsibility to update the position of this
    /// body before a call to Render().
    void AddProxyBody(std::shared_ptr<MotionBody> body);

    /// Initialize the run-time 可视化 system.
    /// If the Motion::OpenGL module is not available, this function is no-op.
    void Initialize();

    /// Render the current state of the Motion::Gpu system. This function, typically invoked from within the main
    /// simulation loop, can only be called after construction of the Gpu system was completed (i.e., the system was
    /// initialized). This funtion querries the positions of all particles in the Gpu system in order to update the
    /// positions of the proxy bodies.
    /// Returns false if the 可视化 window was closed.
    /// If the Motion::OpenGL module is not available, this function is no-op.
    bool Render();

#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL& GetVisualSystem() const { return *m_vsys; }
#endif

  private:
    MotionSystemGpu* m_systemGPU;  ///< associated Motion::Gpu system
    MotionSystem* m_system;        ///< supplemental Motion system (holds proxy bodies)
    MotionSystem* m_user_system;   ///< optional user-provided system
#ifdef MOTION_OPENGL
    opengl::MotionVisualSystemOpenGL* m_vsys;  ///< OpenGL 可视化 system
#endif

    unsigned int m_part_start_index;  ///< start index of particles in m_system's body list
};

/// @} gpu_utils

}  // namespace gpu
}  // namespace motion
