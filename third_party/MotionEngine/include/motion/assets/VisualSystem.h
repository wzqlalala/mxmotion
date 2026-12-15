#ifndef MOTION_VISUAL_SYSTEM_H
#define MOTION_VISUAL_SYSTEM_H

#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/physics/System.h"
#include "motion/physics/PhysicsItem.h"

namespace motion {

/// Vertical direction
enum class CameraVerticalDir { Y, Z };

/// 基类 for a Motion run-time 可视化 system.
class MotionApi MotionVisualSystem {
  public:
    virtual ~MotionVisualSystem() {
        for (auto s : m_systems)
            s->visual_system = nullptr;
    }

    /// Attach a Motion system to this 可视化 system.
    virtual void AttachSystem(MotionSystem* sys) {
        m_systems.push_back(sys);
        sys->visual_system = this;
    }

    /// Process all visual assets in the associated MotionSystem.
    /// This function is called by default when a Motion system is attached to this 可视化 system (see
    /// AttachSystem), but can also be called later if further modifications to 可视化 assets occur.
    virtual void BindAll() {}

    /// Process the visual assets for the spcified physics item.
    /// This function must be called if a new physics item is added to the system or if changes to its visual model
    /// occur after the 可视化 system was attached to the Motion system.
    virtual void BindItem(std::shared_ptr<MotionPhysicsItem> item) {}

    /// Create a snapshot of the last rendered frame and save it to the provided file.
    /// The file extension determines the image format.
    virtual void WriteImageToFile(const std::string& filename) {}

    /// Enable modal analysis 可视化.
    /// If supported, visualize an oscillatory motion of the n-th mode (if the associated system contains a
    /// MotionModalAssembly).
    virtual void EnableModalAnalysis(bool val) {}

    /// 设置 mode to be shown (only if some MotionModalAssembly is found).
    virtual void SetModalModeNumber(int val) {}

    /// 设置 amplitude of the shown mode (only if some MotionModalAssembly is found).
    virtual void SetModalAmplitude(double val) {}

    /// 设置 speed of the shown mode (only if some MotionModalAssembly is found).
    virtual void SetModalSpeed(double val) {}

    /// 获取 list of associated Motion systems.
    std::vector<MotionSystem*> GetSystems() const { return m_systems; }

    /// 获取 specified associated Motion system.
    MotionSystem& GetSystem(int i) const { return *m_systems[i]; }

  protected:
    MotionVisualSystem() {}

    /// Perform any necessary setup operations at the beginning of a time step.
    /// Called by an associated MotionSystem.
    virtual void OnSetup(MotionSystem* sys) {}

    /// Perform any necessary update operations at the end of a time step.
    /// Called by an associated MotionSystem.
    virtual void OnUpdate(MotionSystem* sys) {}

    /// Remove all 可视化 objects from this 可视化 system.
    /// Called by an associated MotionSystem.
    virtual void OnClear(MotionSystem* sys) {}

    std::vector<MotionSystem*> m_systems;  ///< associated Motion system(s)

    friend class MotionSystem;
};

}  // namespace motion

#endif
