#ifndef MOTION_GLOBAL_H
#define MOTION_GLOBAL_H

#include <string>
#include "motion/core/ApiCE.h"

namespace motion
{

/// Set the start value for the sequence of IDs (ATTENTION: not thread safe)
/// Subsequent calls to GetUniqueIntID() will return val+1, val+2, etc.
/// The default initial value is 100000.
MotionApi void SetFirstIntID(int val);

/// Obtain a unique identifier (thread-safe)
MotionApi int GetUniqueIntID();

/// Set the path to the Motion data directory (ATTENTION: not thread safe)
MotionApi void SetMotionDataPath(const std::string& path);

/// Obtain the current path to the Motion data directory (thread safe)
MotionApi const std::string& GetMotionDataPath();

/// Obtain the complete path to the specified filename, given relative to the
/// Motion data directory (thread safe)
MotionApi std::string GetMotionDataFile(const std::string& filename);

MotionApi std::string NormalizeWindowsPath(std::string path);

// �ж������ļ���·��
MotionApi bool IsAbsolutePath(std::string path);


/// Set the path to the Motion output directory (ATTENTION: not thread safe)
MotionApi void SetMotionOutputPath(const std::string& path);

/// Obtain the path to the output directory for Motion demos.
MotionApi const std::string& GetMotionOutputPath();

}  // end namespace motion

#endif
