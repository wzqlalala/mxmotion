#pragma once
#include "MotionSimulinkCosimEngine.h"
#include <QJsonArray>

namespace MxMotionExt {
// 导出与实际联算使用相同换算。返回的配置仅供本次运行，避免保存后重复乘比例。
bool buildPortMapping(const MotionOcc::NativeMotionDocument&,const CosimSessionConfig& source,
                      CosimSessionConfig& converted,QJsonArray& rows,QString& error);
}
