#pragma once
#pragma execution_character_set("utf-8")

#include "MotionModelStore.h"
#include "NativeCablePartSnapshot.h"
#include "NativeMotionSolver.h"

#include <QString>
#include <QStringList>
#include <functional>

namespace MxMotionExt
{
    // 空选择仅列出装配零件，指定编号则读取安装位置的世界坐标三角面（mm）。
    MX_EXT_MOTION_EXPORT std::vector<MotionOcc::CablePartSnapshot> cableRoutingParts(
        ModelData::mModelData* model, const MotionOcc::NativeMotionDocument& doc,
        const std::vector<int>& requested, QString& error);

    // 基于 20261127 底座中性几何引擎（GeoServer::mGeoEngineHandle）与 MXMesh 体网格准备全功能求解输入（零 OpenCASCADE 依赖）
    MX_EXT_MOTION_EXPORT bool prepareBaseNativeMotion(ModelData::mModelData* model,
                                 MotionModelRecord& rec,
                                 int scenarioId,
                                 MotionOcc::NativeMotionInput& input,
                                 QString& error,
                                 const std::function<void(const QString&)>& log = {});

    // 导出按面板未提交的参数准备快照，成功后才写回该网格。
    bool prepareAutoFlexDefinition(ModelData::mModelData* model, const MotionOcc::NativeMotionDocument& document,
                                   const QJsonObject& definition, MotionOcc::NativeMotionInput& input, QString& error,
                                   const std::function<void(const QString&)>& log = {});

    // 准备单个自动柔性体的网格与几何输入（供模态检查器实时预览真实特征频率与振型）
    MX_EXT_MOTION_EXPORT bool prepareSingleAutoFlexInput(ModelData::mModelData* model,
                                    MotionModelRecord& rec,
                                    int flexId,
                                    MotionOcc::NativeMotionInput& input,
                                    QString& error,
                                    const std::function<void(const QString&)>& log = {});

    // 将求解产出的 RigidResult 回填到 mMotionScenario::attachResult（驱动动画回放、动态柔体云图与标准曲线）并缓存多物理场全通道结果
    MX_EXT_MOTION_EXPORT QStringList syncSolvedResultToScenario(ModelData::mModelData* model,
                                           MotionModelRecord& rec,
                                           int scenarioId,
                                           const MotionOcc::NativeMotionInput& input,
                                           const MotionOcc::RigidResult& result);
}
