#pragma once
#include "MotionCore/Engine/RigidMotion.h"
#include "MotionCore/Engine/NativeMotionDocument.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "RenderBgfx/MxPostOverlayTypes.h"

namespace MxMotionUi {
// 绑定求解进度和测量通道。后台只发布数值快照，所有表格操作在主线程执行。
using MeasurementDisplay=std::function<void(const MotionOcc::MeasurementFrame&,const std::vector<MxRender::MeasurementLabel>&)>;
void bindLiveMeasurementTable(const MotionOcc::NativeMotionDocument& doc,MxUi::AsyncTaskOptions& options,
                              MotionOcc::SolverCallbacks& callbacks,MeasurementDisplay display={});
}
