#ifndef MOTION_SEGMENTATIONCAMERA_H
#define MOTION_SEGMENTATIONCAMERA_H

// will use same parameters as camera
#include "motion/sensor/sensors/CameraSensor.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Camera class
class MOTION_SENSOR_API MotionSegmentationCamera : public MotionOptixSensor {
  public:
    /// @brief Constructor for a segmentation camera that defaults to a pinhole lens model
    /// @param parent A shared pointer to a body on which the sensor should be attached.
    /// @param updateRate The desired update rate of the sensor in Hz.
    /// @param offsetPose The desired relative position and orientation of the sensor on the body.
    /// @param w The width of the image the camera should generate.
    /// @param h The height of the image the camera should generate.
    /// @param hFOV The horizontal field of view of the camera lens.
    /// @param lens_model A enum specifying the desired lens model.
    MotionSegmentationCamera(std::shared_ptr<motion::MotionBody> parent,  // object to which the sensor is attached
                         float updateRate,                        // rate at which the sensor updates
                         motion::MotionFrame<double> offsetPose,      // position of sensor relative to parent object
                         unsigned int w,                          // image width
                         unsigned int h,                          // image height
                         float hFOV,                              // horizontal field of view
                         CameraLensModelType lens_model = CameraLensModelType::PINHOLE);  // lens model type

    /// camera class destructor
    ~MotionSegmentationCamera();

    /// returns the camera's horizontal field of view. Vertical field of view is determined by the image aspect
    /// ratio and the lens model
    /// @return The horizontal field of view of the camera lens
    float GetHFOV() const { return m_hFOV; }

    /// returns the lens model type used for rendering
    /// @return An enum specifying which lens model is being used. (0: PINHOLE, 1: SPHERICAL)
    CameraLensModelType GetLensModelType() const { return m_lens_model_type; }

    /// returns the lens model parameters
    /// @return LensParams of lens parameters. Will default to zeros for any terms not used. These are coverted for the inverse model
    LensParams GetLensParameters() const { return m_lens_parameters; }

    /// 设置 parameters for a radial lens distortion model
    /// Parameters should be given for the forward model
    /// The backward distortion model will the used and calculated from the forward parameters given
    /// @param params the set of 3 radial parameters (k1,k2,k3)
    void SetRadialLensParameters(MotionVector<float> params);

  private:
    float m_hFOV;                           ///< the horizontal field of view of the sensor
    CameraLensModelType m_lens_model_type;  ///< lens model used by the camera
    LensParams m_lens_parameters;      ///< lens parameters when applicable
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
