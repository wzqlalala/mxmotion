#ifndef MOTION_TRTUTILS_H
#define MOTION_TRTUTILS_H

#include <NvUtils.h>
#include <iostream>

namespace motion {
namespace sensor {

/// @addtogroup sensor_tensorrt
/// @{

/// Logger verbosity enumerator
enum LoggerVerbosity {
    NONE,     ///< print nothing when loading and running
    PARTIAL,  ///< print everything except info
    ALL       ///< print everything -> most verbose
};

/// Inference Logger for TensorRT
class Logger : public nvinfer1::ILogger {
  public:
    Logger(LoggerVerbosity verbose_level = NONE) : m_verbose_level(verbose_level), ILogger() {}
    ~Logger() {}
    /// Logging function. Will be called by the TensorRT parser.
    virtual void log(ILogger::Severity severity, const char* msg) {
        switch (m_verbose_level) {
            case PARTIAL: {
                if (severity != Severity::kINFO)
                    std::cout << msg << std::endl;
            }
            case ALL: {
                std::cout << msg << std::endl;
                break;
            }
            default: {
                break;
            }
        }
    }

  private:
    LoggerVerbosity m_verbose_level;  ///< for storing verbosity level
};

/// destructor for tensorRT pointers
struct TRTDestroyer {
    template <typename T>
    void operator()(T* ptr) {
        if (ptr)
            ptr->destroy();
    }
};
/// @} sensor_tensorrt

}  // namespace sensor
}  // namespace motion

#endif
