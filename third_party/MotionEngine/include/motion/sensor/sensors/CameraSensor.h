#ifndef MOTION_CAMERASENSOR_H
#define MOTION_CAMERASENSOR_H

#include "motion/sensor/sensors/OptixSensor.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Camera class
class MOTION_SENSOR_API MotionCameraSensor : public MotionOptixSensor {
  public:
    /// @brief Constructor for the base camera class that defaults to a pinhole lens model
    /// @param parent A shared pointer to a body on which the sensor should be attached.
    /// @param updateRate The desired update rate of the sensor in Hz.
    /// @param offsetPose The desired relative position and orientation of the sensor on the body.
    /// @param w The width of the image the camera should generate.
    /// @param h The height of the image the camera should generate.
    /// @param hFOV The horizontal field of view of the camera lens.
    /// @param supersample_factor The number of rays that should be sampled per pixel for antialiasing.
    /// @param lens_model A enum specifying the desired lens model.
    /// @param use_gi Enable the global illumination, with significant decrease in performace
    /// @param gamma correction of the image, 1 for linear color space, 2.2 for sRGB
    /// @param use_fog whether to use fog on this camera
    MotionCameraSensor(std::shared_ptr<motion::MotionBody> parent,  // object to which the sensor is attached
                   float updateRate,                        // rate at which the sensor updates
                   motion::MotionFrame<double> offsetPose,      // position of sensor relative to parent object
                   unsigned int w,                          // image width
                   unsigned int h,                          // image height
                   float hFOV,                              // horizontal field of view
                   unsigned int supersample_factor = 1,     // number of samples per pixel for antialiasing
                   CameraLensModelType lens_model = CameraLensModelType::PINHOLE,
                   bool use_gi = false,   // camera model to use for rendering
                   float gamma = 2.2,     // gamma correction value
                   bool use_fog = true);  // whether to use fog

    /// camera class destructor
    ~MotionCameraSensor();

    /// returns the camera's horizontal field of view. Vertical field of view is determined by the image aspect
    /// ratio and the lens model
    /// @return The horizontal field of view of the camera lens
    float GetHFOV() const { return m_hFOV; }

    /// returns the lens model type used for rendering
    /// @return An enum specifying which lens model is being used. (0: PINHOLE, 1: FOV, 2: Radial)
    CameraLensModelType GetLensModelType() const { return m_lens_model_type; }

    /// returns the lens model parameters
    /// @return LensParams struct of lens parameters. Will default to zeros for any terms not used. These are coverted for the inverse model
    LensParams GetLensParameters() const { return m_lens_parameters; }

    /// 设置 parameters for a radial lens distortion model
    /// Parameters should be given for the forward model
    /// The backward distortion model will the used and calculated from the forward parameters given
    /// @param params the set of 3 radial parameters (k1,k2,k3)
    void SetRadialLensParameters(MotionVector<float> params);

    /// returns if the cemera requesting global illumination
    /// @return True if it does request
    bool GetUseGI() { return m_use_gi; }

    /// returns the gamma correction value of this camera.
    /// 1 means no correction and the image is in linear color space. Useful for other ML applications
    /// 2.2 means the image is in sRGB color space. Useful for display
    /// @return Gamma value of the image
    float GetGamma() { return m_gamma; }

    /// 获取 number of samples per pixels in each direction used for super sampling
    /// @return the number of samples per pixel
    unsigned int GetSampleFactor() { return m_supersample_factor; }

    /// returns if the cemera should use fog as dictated by the scene
    /// @return True if it does request
    bool GetUseFog() { return m_use_fog; }

    /// calculate the parameters for the inverse polynomial model
    static LensParams CalcInvRadialModel(MotionVector<float> params);

  private:
    float m_hFOV;                           ///< the horizontal field of view of the sensor
    unsigned int m_supersample_factor;      ///< super sampling factor for antialiasing
    CameraLensModelType m_lens_model_type;  ///< lens model used by the camera
    bool m_use_gi;                          ///< to hold reference to whether user what to use GI or not
    float m_gamma;                          ///< holds the camera's gamma value
    bool m_use_fog;                         ///< holds whether the camera follows the scene fog model
    LensParams m_lens_parameters;      ///< lens parameters when applicable
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
