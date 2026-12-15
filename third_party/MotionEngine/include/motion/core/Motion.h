#ifndef MOTION_MOTION_H
#define MOTION_MOTION_H

// Definition of the main module and sub-modules in the main Motion library

/**
    @defgroup motion Motion::Engine
    @brief Core Functionality
    @{
        @defgroup motion_physics Physics objects
        @defgroup motion_geometry Geometric objects
        @defgroup motion_collision Collision detection
        @{
           @defgroup collision_bullet Collision detection system based on Bullet
           @defgroup collision_mc Custom multicore collision detection system
        @}
        @defgroup motion_fea Finite Element Analysis
        @{
           @defgroup fea_nodes Nodes
           @defgroup fea_elements Elements
           @defgroup fea_constraints Constraints
           @defgroup fea_contact Contact
           @defgroup fea_math Mathematical support
           @defgroup fea_utils Utility classes
        @}
        @defgroup motion_assets Asset objects
        @defgroup motion_linalg Linear algebra
        @defgroup motion_solver Solver
        @defgroup motion_timestepper Time integrators
        @defgroup motion_functions Function objects
        @defgroup motion_particles Particle factory
        @defgroup motion_serialization Serialization
        @defgroup motion_mc_math Multicore types and math
        @defgroup motion_utils Utility classes
    @}
*/

/// @addtogroup motion
/// @{

/// Main namespace for the Motion package.
namespace motion {
/// Namespace for collision detection.
namespace collision {}
/// Namespace for FEA classes.
namespace fea {}
}



/// @} motion

#endif
