#pragma once

#include "Engine/NativeMotionDocument.h"
#include "GeoKernel/MxAssemblyDocument.h"

namespace MxMotionCore {
// 模型与实例编号在同一工程内保存。外来无装配清单的算例仍走兼容导入。
bool writeMotionPackage(const QString& file, const MotionOcc::NativeMotionDocument& document,
                        const MxGeo::MxAssemblyDocument& assembly, QString& error);
bool readMotionPackageFolder(const QString& folder, MotionOcc::NativeMotionDocument& document,
                             MxGeo::AssemblyDocumentSnapshot& snapshot, QString& error);
bool extractMotionArchive(const QString& file, const QString& emptyFolder,
                          QSet<QString>& files, QString& modelPath, QString& error);
}
