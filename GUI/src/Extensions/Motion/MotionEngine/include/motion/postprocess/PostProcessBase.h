#ifndef MOTION_POSTPROCESSBASE_H
#define MOTION_POSTPROCESSBASE_H

#include <fstream>
#include <string>
#include <sstream>

#include "motion/physics/System.h"
#include "motion/postprocess/ApiPostProcess.h"

namespace motion {
namespace postprocess {

/// @addtogroup postprocess_module
/// @{

/// 基类 for post processing implementations
class MotionApiPostProcess MotionPostProcessBase {
  public:
    MotionPostProcessBase(MotionSystem* system) { mSystem = system; }
    virtual ~MotionPostProcessBase() {}

    virtual void SetSystem(MotionSystem* system) { mSystem = system; }
    virtual MotionSystem* GetSystem() { return mSystem; }

    /// This function is used to export the script that will
    /// be used (by POV, by Matlab or other scripted tools) to
    /// process all the exported data.
    /// (Must be implemented by children classes)
    virtual void ExportScript(const std::string& filename) = 0;

    /// This function is used at each timestep to export data
    /// formatted in a way that it can be load with the processing script.
    /// The user should call this function in the while() loop
    /// of the simulation, once per frame.
    /// (Must be implemented by children classes)
    virtual void ExportData(const std::string& filename) = 0;

  protected:
    MotionSystem* mSystem;
};

/// @} postprocess_module

}  // end namespace postprocess
}  // end namespace motion

#endif
