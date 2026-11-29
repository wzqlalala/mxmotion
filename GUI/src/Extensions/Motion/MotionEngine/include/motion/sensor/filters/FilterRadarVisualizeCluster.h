#ifndef MOTION_FILTERRADARVISUALIZECLUSTER_H
#define MOTION_FILTERRADARVISUALIZECLUSTER_H

#include "motion/sensor/filters/FilterVisualize.h"
#include "motion/sensor/sensors/RadarSensor.h"

namespace motion {
namespace sensor {

class MotionSensor;
class MOTION_SENSOR_API MotionFilterRadarVisualizeCluster : public MotionFilterVisualize {
  public:
    MotionFilterRadarVisualizeCluster(int w, int h, float zoom, std::string name = "MotionFilterVisualizeRadarPC");

    virtual ~MotionFilterRadarVisualizeCluster();

    virtual void Apply();

    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    float m_zoom;
    std::shared_ptr<SensorHostRadarXYZBuffer> m_buffer_in;  ///< input buffer
    CUstream m_cuda_stream;
    std::shared_ptr<MotionRadarSensor> m_radar;
};

}  // namespace sensor
}  // namespace motion

#endif
