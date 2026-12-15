#ifndef MOTION_APISUBSYS_H
#define MOTION_APISUBSYS_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_VEHICLE
// (so that the symbols with 'MOTION_VEHICLE_API' in front of them will be marked as
// exported). Otherwise, just do not define it if you link the library to your
// code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_VEHICLE)
#define MOTION_VEHICLE_API MotionApiEXPORT
#else
#define MOTION_VEHICLE_API MotionApiIMPORT
#endif


/**
    @defgroup vehicle VEHICLE module
    @brief Ground vehicle modeling and simulation

    This module introduces template-based modeling tools
    for creating wheeled and tracked vehicles.

    For additional information, see:
    - the [installation guide](@ref module_vehicle_installation)
    - the [tutorials](@ref tutorial_table_of_content_motion/vehicle)

    @{
        @defgroup vehicle_driver Driver system
        @defgroup vehicle_powertrain Powertrain system
        @defgroup vehicle_terrain Terrain system
        @defgroup vehicle_utils Utility classes
        
        @defgroup vehicle_wheeled Wheeled vehicles
        @brief Wheeled vehicle subsystems
        @{
            @defgroup vehicle_wheeled_subchassis Subchassis subsystem
            @defgroup vehicle_wheeled_suspension Suspension subsystem
            @defgroup vehicle_wheeled_steering Steering subsystem
            @defgroup vehicle_wheeled_tire Tire subsystem
            @defgroup vehicle_wheeled_driveline Driveline subsystem
            @defgroup vehicle_wheeled_antirollbar Anti-roll bar subsystem
            @defgroup vehicle_wheeled_wheel Wheel subsystem
            @defgroup vehicle_wheeled_brake Brake subsystem
            @defgroup vehicle_wheeled_test_rig Suspension test rig classes
            @defgroup vehicle_wheeled_utils Utility classes
        @}

        @defgroup vehicle_tracked Tracked vehicles
        @brief Tracked vehicle subsystems
        @{
            @defgroup vehicle_tracked_idler Idler subsystem
            @defgroup vehicle_tracked_suspension Suspension subsystem
            @defgroup vehicle_tracked_roller Roller subsystem
            @defgroup vehicle_tracked_sprocket Sprocket subsystem
            @defgroup vehicle_tracked_brake Brake subsystem
            @defgroup vehicle_tracked_driveline Driveline subsystem
            @defgroup vehicle_tracked_shoe Track-shoe subsystem
            @defgroup vehicle_tracked_test_rig Track test rig classes
            @defgroup vehicle_tracked_utils Utility classes
        @}

        @defgroup vehicle_cosim Co-simulation
        @brief Co-simulation support for vehicle-terrain interaction
        @{
            @defgroup vehicle_cosim_mbs Multibody system nodes
            @defgroup vehicle_cosim_tire Tire simulation nodes
            @defgroup vehicle_cosim_motion Terrain nodes using Motion physics
        @}
    @}
*/


namespace motion {

/// @addtogroup vehicle
/// @{

/// Namespace with classes for the VEHICLE module.
namespace vehicle {}

/// @}

}

#endif
