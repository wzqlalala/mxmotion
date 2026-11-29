#ifndef MOTION_FILTERTACHOMETERUPDATE_H
#define MOTION_FILTERTACHOMETERUPDATE_H

#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/sensors/TachometerSensor.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionTachometerSensor;

class MOTION_SENSOR_API MotionFilterTachometerUpdate : public MotionFilter {
  public:
    MotionFilterTachometerUpdate();
    virtual void Apply();
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<MotionTachometerSensor> m_tachSensor;
    std::shared_ptr<SensorHostTachometerBuffer> m_bufferOut;
};

}  // namespace sensor
}  // namespace motion

#endif
