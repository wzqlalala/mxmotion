#pragma once

#include "GeoKernel/MxAssemblyDocument.h"

#include <QWidget>

namespace MxUi
{
    class MxMainWindow;
    class MxActionPanelFrame;

    enum class ModelingCommandKind
    {
        // 设计特征
        Extrude = 0,
        Revolve,
        Hole,
        PrimitiveBox,
        PrimitiveCylinder,
        PrimitiveCone,
        PrimitiveSphere,
        PrimitiveTorus,

        // 扫掠与放样
        TubeSweep,
        LoftSections,

        // 细节与曲面特征
        EdgeBlend,
        EdgeChamfer,
        ShellHollow,
        DraftFaces,
        OffsetThicken,

        // 组合、关联阵列、镜像与拆分
        BooleanUnite,
        BooleanSubtract,
        BooleanIntersect,
        LinearPattern,
        CircularPattern,
        MirrorBody,
        SplitBody,

        // 无历史同步直接建模
        SyncPullFace,
        SyncDeleteFace,
        SyncResizeHole,

        // 自研有限元网格与多点约束面板
        MeshGeneration,
        MeshLocalRefine,
        MeshQualityAndSmooth,
        MeshRbeSpider,

        // 独立基准构造（基准平面 / 基准轴 / 基准坐标系）
        DatumPlane,
        DatumAxis,
        DatumCsys,

        // 高阶引导扫掠与自由曲面片体造型
        SweptSection,
        BoundedPatch,
        BridgeSurface,
        ExtendSheet,
        TrimBodyOrSheet,

        // 高阶机械细节特征（变半径倒圆 / 双面倒圆 / 加强筋 / 三维螺旋真螺纹）
        VarRadiusBlend,
        FaceBlend,
        RibFeature,
        ThreadFeature,

        // 三维装配配合定位约束
        AssemblyMate
    };

    // 构建对应几何建模、同步直接建模或有限元网格交互面板并挂载至主窗口参数栏
    MxActionPanelFrame* openFeatureModelingPanel(MxMainWindow* mainWin,
                                                 ModelingCommandKind kind);

    // 高阶基准、曲面、细节特征与装配配合建模面板及模型树双击原位重参面板
    MxActionPanelFrame* openAdvancedCadModelingPanel(MxMainWindow* mainWin,
                                                     ModelingCommandKind kind);
    MxActionPanelFrame* openEditDatumObjectPanel(MxMainWindow* mainWin,
                                                 uint32_t datumId);
    MxActionPanelFrame* openEditFeatureRecordPanel(MxMainWindow* mainWin,
                                                   uint32_t featureId);
    MxActionPanelFrame* openEditAssemblyMatePanel(MxMainWindow* mainWin,
                                                  uint32_t mateId);
} // namespace MxUi
