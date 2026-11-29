#ifndef CUDAMALLOCHELPER_H
#define CUDAMALLOCHELPER_H

#include "motion/sensor/optix/OptixUtils.h"

#include <iostream>
#include <sstream>

#include <cuda.h>
#include <device_types.h>
#include <cuda_runtime_api.h>

namespace motion {
namespace sensor {

/// @addtogroup sensor_utils
/// @{

/// Function for creating a chunk of memory that will implicitely desconstruct itself.
/// @param size The number of values for which we should have space. Full memory length will be size*sizeof(T)
template <class T>
inline T* cudaMallocHelper(unsigned int size) {
    void* ret;
    CUDA_ERROR_CHECK(cudaMalloc(&ret, size * sizeof(T)));
    CUDA_ERROR_CHECK(cudaMemset(ret, 0, size * sizeof(T)));
    return (T*)ret;
}

/// The desconstructor that will be called to free memory from the device pointer.
/// @param ptr The pointer to the object that should be freed.
template <class T>
inline void cudaFreeHelper(T* ptr) {
    if (ptr)
        CUDA_ERROR_CHECK(cudaFree(reinterpret_cast<void*>(ptr)));
}

/// Function for creating a chunk of memory that will implicitely desconstruct itself.
/// @param size The number of values for which we should have space. Full memory length will be size*sizeof(T)
template <class T>
inline T* cudaHostMallocHelper(unsigned int size) {
    void* ret;
    CUDA_ERROR_CHECK(cudaHostAlloc(&ret, size * sizeof(T), cudaHostAllocDefault));
    memset(ret, 0, size * sizeof(T));
    return (T*)ret;
}

/// The desconstructor that will be called to free memory from the device pointer.
/// @param ptr The pointer to the object that should be freed.
template <class T>
inline void cudaHostFreeHelper(T* ptr) {
    if (ptr)
        CUDA_ERROR_CHECK(cudaFreeHost(reinterpret_cast<void*>(ptr)));
}

/// @}

}  // namespace sensor
}  // namespace motion

#endif
