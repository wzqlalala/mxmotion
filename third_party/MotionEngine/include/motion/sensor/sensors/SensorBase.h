#ifndef MOTION_SENSOR_H
#define MOTION_SENSOR_H

#include "motion/sensor/ApiSensor.h"

#include <list>
#include <mutex>

#include "motion/sensor/sensors/SensorBuffer.h"
#include "motion/physics/Body.h"
#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/optix/OptixUtils.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// global constanst for use in template parameters
const char MotionFilterR8AccessName[] = "MotionFilterR8Access";          /// single channel 8 bit array
const char MotionFilterRGBA8AccessName[] = "MotionFilterRGBA8Access";    /// 4 channel 8 bit array
const char MotionFilterDIAccessName[] = "MotionFilterDIAccess";          /// 2 channel float array (Depth+Intenisty)
const char MotionFilterXYZIAccessName[] = "MotionFilterXYZIAccess";      /// 4 channel float array (XYZ positions+Intensity)
const char MotionFilterAccelAccessName[] = "MotionFilterAccelAccess";    /// Accelerometer data format (3 doubles total)
const char MotionFilterGyroAccessName[] = "MotionFilterGyroAccess";      /// Gyroscope data format (3 doubles total)
const char MotionFilterMagnetAccessName[] = "MotionFilterMagnetAccess";  /// Magnetometer data format (3 doubles total)
const char MotionFilterGPSAccessName[] = "MotionFilterGPSAccess";        /// GPS data format (4 doubles total)
const char MotionFilterRadarAccessName[] = "MotionFilterRadarAccess";
const char MotionFilterRadarXYZAccessName[] = "MotionFilterRadarXYZAccess";
const char MotionFilterTachometerAccessName[] = "MotionFilterTachometerAccess";

/// 基类 for a motion sensor. A specific sensor can inherit from here
class MOTION_SENSOR_API MotionSensor {
  public:
    ///@brief Constructor for the base sensor class
    ///@param parent Body to which the sensor is attached.
    ///@param updateRate Rate at which the sensor should update.
    ///@param offsetPose Relative position and orientation of the sensor with respect to its parent object.
    //@param lag Lag time between end of data collection and when data becomes available to the user.
    //@param collection_window Collection time over which the sensor should collect data from the simulation.
    MotionSensor(std::shared_ptr<motion::MotionBody> parent, float updateRate, motion::MotionFrame<double> offsetPose);

    /// Class destructor
    virtual ~MotionSensor();

    /// @brief 设置 sensor's relative position and orientation
    /// @param pose The relative position and orientation with respect to the parent body
    void SetOffsetPose(motion::MotionFrame<double> pose) { m_offsetPose = pose; }

    /// 获取 sensor's relative position and orientation
    /// @return The frame that specifies the offset pose
    MotionFrame<double> GetOffsetPose() { return m_offsetPose; }

    /// 获取 object to which the sensor is attached
    /// @return A shared pointer to the body on which the sensor is attached
    std::shared_ptr<MotionBody> GetParent() const { return m_parent; }

    /// @brief 设置 sensor's name
    /// @param name Name of the sensor -> not used for any internal critical mechanisms
    void SetName(std::string name) { m_name = name; }

    /// 获取 name of the sensor
    /// @return The string name of the sensor
    std::string GetName() const { return m_name; }

    /// 获取 sensor update rate (Hz)
    /// @returns The update rate in Hz
    float GetUpdateRate() const { return m_updateRate; }

    /// 设置 lag parameter
    /// @param t The lag time
    void SetLag(float t);

    /// 获取 sensor lag (seconds)
    /// @return The lag of the sensor
    float GetLag() const { return m_lag; }

    /// 设置 collection window
    /// @param t The collection time of the sensor
    void SetCollectionWindow(float t);

    /// 获取 sensor data collection window (seconds)
    /// @return The duration of simulation time over which the sensor generates its data
    float GetCollectionWindow() const { return m_collection_window; }

    ///@brief 设置 sensor update rate (Hz)
    ///@param updateRate Desired update rate in Hz
    void SetUpdateRate(float updateRate) { m_updateRate = updateRate; }

    /// 获取 number of times the sensor has been updated
    /// @return The number of times an update for the sensor has been started
    unsigned int GetNumLaunches() {
        std::lock_guard<std::mutex> lck(m_dataAccess);
        return m_num_launches;
    }

    /// Increments the count of number of updates
    void IncrementNumLaunches() {
        std::lock_guard<std::mutex> lck(m_dataAccess);
        m_num_launches++;
    }

    /// 获取 sensor's list of filters
    /// @return An immutable list of filters that are used to generate and augment the sensor's data
    std::list<std::shared_ptr<MotionFilter>> GetFilterList() const { return m_filters; }

    /// Add a filter to the sensor
    /// @param filter A filter that should be added to the filter list if the filter list is not yet locked. If the
    /// filter list has been locked (i.e. the sensor has started generating data) the new filter will be ignored.
    void PushFilter(std::shared_ptr<MotionFilter> filter);

    /// Add a filter to the front of the list on a sensor
    /// @param filter A filter that should be added to the filter list if the filter list is not yet locked. If the
    /// filter list has been locked (i.e. the sensor has started generating data) the new filter will be ignored.
    void PushFilterFront(std::shared_ptr<MotionFilter> filter);

    /// Gives ability to lock the filter list to prevent race conditions. This is called automatically when the sensor
    /// is added to the MotionSensor manager. This is needed to prevent changing of filters while a worker thread is
    /// processing the filters. WARNING: this operation cannot be undone.
    void LockFilterList() { m_filter_list_locked = true; }

    /// 获取 last filter in the list that matches the template type
    /// @return A shared pointer to a MotionSensorBuffer of the templated type.
    template <class UserBufferType>
    UserBufferType GetMostRecentBuffer();  // explicit specializations exist for each buffer type avaiable

  protected:
    float m_updateRate;  ///< sensor update rate
    float m_lag;         ///< sensor lag from the time all scene information is available (sensor processing time)
    float m_collection_window;  ///< time over which data is collected. (lag+shutter = time from when data collection
                                ///< is started to when it is available to the user)
    float m_timeLastUpdated;    ///< time since previous update
    std::shared_ptr<motion::MotionBody> m_parent;        ///< object to which the sensor is attached
    motion::MotionFrame<double> m_offsetPose;            ///< position and orientation of the sensor relative to its parent
    std::string m_name;                              ///< name of the sensor
    unsigned int m_num_launches;                     ///< number of times the sensor has been updated
    std::list<std::shared_ptr<MotionFilter>> m_filters;  ///< filter list for post-processing sensor data
    bool m_filter_list_locked = false;  ///< gives ability to lock the filter list to prevent race conditions

  private:
    template <class UserBufferType, class FilterType, const char* FilterName>
    UserBufferType GetMostRecentBufferHelper();  ///< explicit specializations exist for each buffer type avaiable
    std::mutex m_dataAccess;                     ///< data access mutex to prevent data race in the sensor class

};  // class MotionSensor

class MOTION_SENSOR_API MotionDynamicSensor : public MotionSensor {
  public:
    MotionDynamicSensor(std::shared_ptr<motion::MotionBody> parent, float updateRate, motion::MotionFrame<double> offsetPose)
        : MotionSensor(parent, updateRate, offsetPose) {}
    ~MotionDynamicSensor() {}
    virtual void PushKeyFrame() = 0;
    virtual void ClearKeyFrames() = 0;
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
