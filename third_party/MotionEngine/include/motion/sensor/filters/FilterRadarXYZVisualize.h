#ifndef MOTION_FILTERRADARXYZVISUALIZE_H
#define MOTION_FILTERRADARXYZVISUALIZE_H

#include "motion/sensor/filters/FilterVisualize.h"
#include "motion/sensor/sensors/RadarSensor.h"

namespace motion {
namespace sensor {

class MotionSensor;
class MOTION_SENSOR_API MotionFilterRadarXYZVisualize: public MotionFilterVisualize {
  public:
    MotionFilterRadarXYZVisualize(int w, int h, float zoom, std::string name = "MotionFilterVisualizeRadarPC");

    virtual ~MotionFilterRadarXYZVisualize();

    virtual void Apply();

    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    float m_zoom;
    std::shared_ptr<MotionRadarSensor> m_radar;
    std::shared_ptr<SensorDeviceRadarXYZBuffer> m_buffer_in;
    std::shared_ptr<SensorHostRadarXYZBuffer> m_host_buffer;
    CUstream m_cuda_stream;
};

}  // namespace sensor
}  // namespace motion

#endif
