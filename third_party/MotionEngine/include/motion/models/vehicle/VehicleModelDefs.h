#ifndef MOTION_VEHICLE_MODEL_DEFS_H
#define MOTION_VEHICLE_MODEL_DEFS_H

namespace motion {
namespace vehicle {

/// Enumeration of collision 模型 types.
enum class CollisionType {
    NONE,        ///< no contact shapes
    PRIMITIVES,  ///< contact 模型 composed of primitives
    HULLS,       ///< contact 模型 composed of convex hulls
    MESH         ///< contact 模型 composed of trimeshes
};

/// @addtogroup vehicle_模型s
/// @{

/// Namespace for the HMMWV vehicle 模型
namespace hmmwv {}

/// Namespace for the FED-alpha vehicle 模型
namespace feda {}

/// Namespace for the passenger vehicle 模型
namespace sedan {}

/// Namespace for the UAZ vehicle 模型
namespace uaz {}

/// Namespace for the bus vehicle 模型
namespace citybus {}

/// Namespace for the generic wheeled vehicle 模型
namespace generic {}

/// Namespace for the M113 track vehicle 模型
namespace m113 {}

/// Namespace for the MAN truck vehicle 模型s
namespace man {}

/// Namespace for the Marder track vehicle 模型
namespace marder {}

/// Namespace for the MROLE multi-purpose wheeled vehicle 模型
namespace mrole {}

/// Namespace for the rccar vehicle 模型
namespace rccar {}

/// Namespace for the Gator vehicle 模型
namespace gator {}

/// Namespace for the FMTV vehicle 模型s
namespace fmtv {}

/// namespace for the RCCar vehicle 模型
namespace rccar {}

/// namespace for the Kraz truck vehicle 模型
namespace kraz {}

/// @} vehicle_模型s

}  // end namespace vehicle
}  // end namespace motion

#endif
