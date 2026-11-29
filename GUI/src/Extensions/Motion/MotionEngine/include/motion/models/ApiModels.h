#ifndef MOTION_API_MODELS_H
#define MOTION_API_MODELS_H

#include "motion/core/Platform.h"

// When compiling the Motion 模型s libraries, remember to define MOTION_API_COMPILE_MODELS
// (so that the symbols with 'MOTION_MODELS_API' in front of them will be marked as
// exported). Otherwise, just do not define it if you link the library to your
// code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_MODELS)
#define MOTION_MODELS_API MotionApiEXPORT
#else
#define MOTION_MODELS_API MotionApiIMPORT
#endif

/**
    @defgroup motion/models Models
    @brief Collections of Motion models
    @{
       @defgroup vehicle_models Vehicle models
       @brief Collection of concrete ground vehicle models
       @{
         @defgroup vehicle_models_hmmwv HMMWV model
         @defgroup vehicle_models_feda FED-alpha model
         @defgroup vehicle_models_sedan Passenger car model
         @defgroup vehicle_models_citybus City bus model
         @defgroup vehicle_models_uaz UAZ model
         @defgroup vehicle_models_gator Gator model
         @defgroup vehicle_models_fmtv FMTV truck models
         @defgroup vehicle_models_man MAN truck models
         @defgroup vehicle_models_kraz Kraz 64431 semi-trailer truck model
         @defgroup vehicle_models_mrole Multi-purpose wheeled vehicle
         @defgroup vehicle_models_rccar RC car vehicle model
         @defgroup vehicle_models_generic Generic wheeled vehicle
         @defgroup vehicle_models_m113 M113 tracked vehicle model
         @defgroup vehicle_models_marder Marder tracked vehicle model
       @}
       @defgroup robot_models Robot models
       @brief Collection of robotic system models
       @{
         @defgroup robot_models_robosimian RoboSimian legged robot model
         @defgroup robot_models_viper Viper moon rover model
         @defgroup robot_models_curiosity Curiosity Mars rover model
         @defgroup robot_models_turtlebot Turtlebot robot model
         @defgroup robot_models_copter LittleHexy copter model
       @}
    @}
*/

#endif
