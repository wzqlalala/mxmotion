#ifndef MOTION_FILTERRADARXYZRETURN_H
#define MOTION_FILTERRADARXYZRETURN_H

#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/sensors/RadarSensor.h"
#include <cuda.h>


namespace motion{
namespace sensor {

class MotionSensor;

class MOTION_SENSOR_API MotionFilterRadarXYZReturn : public MotionFilter{
    public:
        MotionFilterRadarXYZReturn(std::string name = "MotionFilterRadarXYZReturn");
    
    virtual void Apply();

    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

    private:
        std::shared_ptr<MotionRadarSensor> m_radar;
        std::shared_ptr<SensorDeviceRadarBuffer> m_buffer_in;
        std::shared_ptr<SensorDeviceRadarXYZBuffer> m_buffer_out;
        CUstream m_cuda_stream; 
        float m_hFOV;
        float m_vFOV;
        float m_min_vert_angle;
};


} // namespace sensor
} // namespace motion

#endif
