#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"

#include <QColor>
#include <QString>

#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace MxMesh
{
    // 全自研无全局状态 1D/2D/3D 非结构化网格剖分引擎（彻底替代闭源 RebuildMesh / MeGrid）
    // 支持：
    //   1. 八叉树/距离分级背景尺寸场（融合全局尺寸、局部面/边种子、空间加密球与解析曲率尺寸）
    //   2. 100% 跨缝水密共形 2D 曲面剖分（Rivara 最长边加密 + Shewchuk Delaunay 对角翻转 + 真实曲面切向光顺 + Quad4 四边形重组）
    //   3. 基于 Shewchuk RobustPredicates 的 3D Hilbert 排序 Bowyer-Watson 约束 Delaunay 四面体剖分（BCC 体心立方内点 + 空腔可见性保护）
    //   4. Tet4 -> Tet10 / Tri3 -> Tri6 / Quad4 -> Quad8 二阶曲边真实曲面投影与 Bezier 雅可比正定性自动解缠
    //   5. 多体柔性体接口 RBE2/RBE3 蜘蛛网硬点自动耦合、RCM 稀疏矩阵带宽压缩重编号、劣质单元局部自愈与 CalculiX/Abaqus .inp 导出
    class MxMeshEngine
    {
    public:
        MxMeshEngine() = default;

        // 对单个享元几何原型执行独立无状态网格剖分（线程安全，可任意并发调用，支持外部原子取消 cancelFlag）
        static bool generatePrototypeMesh(const MxGeo::PartPrototype& proto,
                                          const MeshSizingConfig& config,
                                          PartMeshData& outMesh,
                                          QString& outError,
                                          const std::atomic<bool>* cancelFlag = nullptr);

        // 多线程并行剖分整个装配体中所有可见唯一享元原型（享元去重：9 份原型剖分即可驱动 22 个装配实例网格！）
        static bool generateAssemblyMeshesParallel(const MxGeo::MxAssemblyDocument& doc,
                                                   const MeshSizingConfig& config,
                                                   std::unordered_map<uint32_t, PartMeshData>& outProtoMeshes,
                                                   QString& outError,
                                                   const std::atomic<bool>* cancelFlag = nullptr);

        // 一键劣质单元局部自动修复（针对低均值比/小二面角四面体执行质量门控顶点智能松弛与局部 2-3 / 3-2 拓扑翻转）
        static int autoFixPoorElements(PartMeshData& mesh, double qualityThreshold = 0.28);

        // 在指定 B-Rep 圆柱孔/安装面上自动生成多体柔性体连接主控节点与 RBE2 / RBE3 蜘蛛网耦合约束
        static bool createRbeSpiderOnFace(PartMeshData& mesh,
                                          const MxGeo::PartPrototype& proto,
                                          uint32_t geomFaceId,
                                          bool isRbe3,
                                          const QString& spiderName,
                                          QString& outError);

        // 重新统计完整网格拓扑水密性、雅可比正定性与单元质量分布报告
        static void recomputeQualityReport(PartMeshData& mesh);

        // 导出单个零件或实例的有限元网格（含 Tet4/Tet10/Tri3/Quad4、面节点集 NSET 及 RBE2/RBE3 蜘蛛网）为标准 CalculiX/Abaqus .inp 文件
        static bool exportPartMeshToInp(const PartMeshData& mesh,
                                        const QMatrix4x4& worldTransform,
                                        const QString& partName,
                                        const QString& filePath,
                                        QString& outError);

        // 根据零件局部几何包围盒与拓扑尺度自动推荐商业 CAE 比例网格尺寸（全局最大尺寸与曲率最小尺寸）
        static void recommendPartSizing(const MxGeo::PartPrototype& proto,
                                        double& outMaxSizeMm,
                                        double& outMinSizeMm);

        // 将原始 CAD 外观色平衡为高可读性的商业 CAE 缎面网格组件色（保留原色相并确保深灰蓝单元棱线清晰锐利）
        static QColor normalizeCaeMeshPartColor(const QColor& rawPartColor);

        // 生成用于 bgfx D3D11 实时绘制的有限元渲染图元（内嵌屏幕空间重心坐标与四级拓扑边掩码）：
        //   - qualityColorMode    = true : 按单元质量色标染色（翠绿优 -> 柠檬黄良 -> 橙红差）
        //   - sectionEnabled      = true : 实时显露被剖切面切开的内部三维 Tet4/Tet10 整单元锯齿剖断面（内外表面自动区分着色）
        //   - elementShrinkFactor < 1.0  : 商业 CAE 单元向心内缩检视模式（如 0.86）
        static void buildViewportMeshPrimitives(const PartMeshData& mesh,
                                                const QMatrix4x4& worldTransform,
                                                const QColor& basePartColor,
                                                bool qualityColorMode,
                                                bool sectionEnabled,
                                                const QVector3D& sectionNormal,
                                                float sectionOffset,
                                                std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
                                                std::vector<MxGeo::RenderEdgeVertex>& outWireLines,
                                                float elementShrinkFactor = 1.0f,
                                                std::vector<uint32_t>* outTriGeomFaceIds = nullptr);

        // 质量标量 [0..1] 转工业 CAE 云图颜色（红 0.0 -> 橙 0.25 -> 黄 0.5 -> 翠绿 0.85+）
        static QColor qualityToColormap(double quality01);
    };
} // namespace MxMesh
