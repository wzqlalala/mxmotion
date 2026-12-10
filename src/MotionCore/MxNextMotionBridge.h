#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshEngine.h"
#include "MotionCore/MxFlexStressRecovery.h"

#include "MotionLinearizationEngine.h"
#include "MotionPostSignalAnalyzer.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMotionDocument.h"
#include "NativeMotionGeometry.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QString>
#include <QStringList>

#include <functional>
#include <unordered_map>
#include <vector>

namespace MxMotionCore
{
    // 新一代零拷贝几何/网格 -> 多体动力学与刚柔耦合大一统桥接引擎
    // 核心优势：
    // 1. 单一数据源（NativeMotionDocument SSOT），彻底废除旧版 MechMotionData <-> JSON 双模型往返序列化；
    // 2. 享元原型级质量惯量与接触网格缓存（O(P) 预计算 + 平行轴定理 O(1) 实例合成）；
    // 3. 内存直连自研 MxMeshEngine 体网格与圆孔 RBE2 蜘蛛束 -> MotionEngine_modal 模态缩减与瞬态求解。
    class MxNextMotionBridge
    {
    public:
        // 初始化标准空白多体文档（含默认动力学求解方案与液压油液默认参数）
        static void ensureInitializedDocument(MotionOcc::NativeMotionDocument& doc);

        // 读取/写入 motionData.<collection>
        static QJsonArray getCollection(const MotionOcc::NativeMotionDocument& doc, const QString& collection);
        static void setCollection(MotionOcc::NativeMotionDocument& doc, const QString& collection, const QJsonArray& arr);
        static int allocateEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection);
        static int upsertEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, QJsonObject row);
        static bool removeEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, int id);

        // 一键由 OCCT 装配树智能生成运动体（自动合并子装配或逐零件建体、精确计算 BRepGProp 质量/质心/惯量张量、智能固定机架）
        static int autoCreateBodiesFromAssembly(
            const MxGeo::MxAssemblyDocument& assembly,
            MotionOcc::NativeMotionDocument& doc,
            bool groupByTopSubAssembly = false,
            bool autoFixLowestOrFirstHousing = true,
            QStringList* outLog = nullptr);

        // 基于同轴圆柱面几何语义推理，一键自动生成同轴旋转副/圆柱副（旧架构不具备的新一代智能装配能力）
        static int autoCreateCoaxialJoints(
            const MxGeo::MxAssemblyDocument& assembly,
            MotionOcc::NativeMotionDocument& doc,
            const QString& defaultJointType = QStringLiteral("Revolute"),
            QStringList* outLog = nullptr);

        // 根据三维视口智能拾取命中点（如圆孔柱面、平面或顶点），自动反查所属运动体并提取解析圆心与轴向
        struct SmartJointPickSeed
        {
            bool valid = false;
            int bodyId = -1;
            uint32_t nodeId = 0;
            QVector3D originMm{0.0f, 0.0f, 0.0f};
            QVector3D axisDir{0.0f, 0.0f, 1.0f};
            QString summary;
        };
        static SmartJointPickSeed resolvePickToMotionSeed(
            const MxGeo::MxAssemblyDocument& assembly,
            const MotionOcc::NativeMotionDocument& doc,
            const MxGeo::SmartPickHit& hit);

        // 零拷贝准备 NativeMotionInput（自动按需调用自研 MxMeshEngine 为 AutoFlex 运动体生成四面体网格并绑定运动副孔口节点簇）
        static bool prepareMotionInput(
            const MxGeo::MxAssemblyDocument& assembly,
            std::unordered_map<uint32_t, MxMesh::PartMeshData>& inOutProtoMeshes,
            const MotionOcc::NativeMotionDocument& doc,
            int scenarioId,
            MotionOcc::NativeMotionInput& outInput,
            QString& outError,
            const std::function<void(const QString&)>& log = {});

        // 计算某帧下各装配叶子节点的世界变换矩阵：T_post(t) = T_body(t) * T_body(0)^(-1) * T_node_initial
        static void evaluateFrameNodeTransforms(
            const MxGeo::MxAssemblyDocument& assembly,
            const MotionOcc::NativeMotionDocument& doc,
            const MotionOcc::NativeMotionInput& preparedInput,
            const MotionOcc::RigidResult& result,
            std::size_t leftFrame,
            std::size_t rightFrame,
            double alpha,
            std::unordered_map<uint32_t, QMatrix4x4>& outNodeWorldTransforms,
            std::unordered_map<int, QMatrix4x4>& outBodyDeltaTransforms);
    };
}
