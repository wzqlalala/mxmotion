#pragma once

#include <QMatrix4x4>
#include <QString>
#include <QVector3D>

#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace MxMesh
{
    enum class MeshElementOrder : uint8_t
    {
        LinearFirstOrder     = 1, // 一阶线性单元 (Bar2 / Tri3 / Quad4 / Tet4)
        QuadraticSecondOrder = 2  // 二阶高阶曲边单元 (Bar3 / Tri6 / Quad8 / Tet10，带曲面投影与正雅可比解缠)
    };

    enum class SurfaceMeshPolicy : uint8_t
    {
        PureTriangle = 0, // 各向同性高质量全三角壳网格 (Tri3 / Tri6)
        QuadDominant = 1  // Blossom / Q-Morph 拓扑配对四边形占优壳网格 (Quad4/Quad8 + 少量过渡 Tri)
    };

    struct SphereRefinementZone
    {
        QVector3D centerLocal{0.0f, 0.0f, 0.0f};
        float radiusMm = 12.0f;
        double targetSizeMm = 2.0;
    };

    // 无全局状态的单次网格剖分控制配置（完全替代旧版黑盒 GlobalMeshMessage 全局静态单例）
    struct MeshSizingConfig
    {
        double globalMaxSizeMm   = 8.0;
        double globalMinSizeMm   = 1.6;
        double growthRate        = 1.25;  // 背景尺寸场相邻过渡增长率 (1.05 .. 2.0)
        double curvatureAngleDeg = 18.0;  // 曲率自适应加密弦角阈值 (deg)
        bool generateVolumeTetMesh = true;
        bool optimizeRcmNumbering  = true;
        bool autoScalePerPrototype = false; // 全装配一键快速剖分时按各零件包围盒对角线自适应匹配工程尺寸
        SurfaceMeshPolicy surfacePolicy = SurfaceMeshPolicy::PureTriangle;
        MeshElementOrder  elementOrder  = MeshElementOrder::LinearFirstOrder;

        // 局部几何子拓扑尺寸控制 (key = 1-based persistent OCCT faceId / edgeId)
        std::unordered_map<uint32_t, double> localFaceSizesMm;
        std::unordered_map<uint32_t, double> localEdgeSizesMm;
        std::vector<SphereRefinementZone>    refinementZones;
    };

    struct MeshNode
    {
        uint32_t id = 0;            // 1-based 有限元节点编号（支持 RCM 带宽压缩重排）
        QVector3D pos{0.0f, 0.0f, 0.0f};
        uint8_t topoDim = 3;        // 0=拓扑顶点, 1=拓扑边, 2=B-Rep曲面, 3=三维体内部Steiner点, 4=RBE主控硬点
        uint32_t topoSubId = 0;     // 关联的 1-based B-Rep 持久化子拓扑序号（实现几何<->网格双向精确映射）
    };

    struct MeshBarElement
    {
        uint32_t id = 0;
        std::array<uint32_t, 3> nodes{0, 0, 0}; // 1-based node index: [n0, n1, nMid(二阶)]
        uint32_t geomEdgeId = 0;
    };

    struct MeshTriElement
    {
        uint32_t id = 0;
        std::array<uint32_t, 6> nodes{0, 0, 0, 0, 0, 0}; // [n0, n1, n2, n01, n12, n20]
        uint32_t geomFaceId = 0;
        double aspectQuality = 1.0; // 归一化等边质量系数 [0..1]，正三角形 = 1.0
    };

    struct MeshQuadElement
    {
        uint32_t id = 0;
        std::array<uint32_t, 8> nodes{0, 0, 0, 0, 0, 0, 0, 0}; // [n0..n3, n01, n12, n23, n30]
        uint32_t geomFaceId = 0;
        double aspectQuality = 1.0; // 四边形最小内角与长宽比综合质量 [0..1]，正方形 = 1.0
        double warpAngleDeg  = 0.0; // 翘曲折角 (deg)
    };

    struct MeshTetElement
    {
        uint32_t id = 0;
        // [n0, n1, n2, n3, n01, n12, n20, n03, n13, n23]
        // 严格右手正体积约定：((p1 - p0) x (p2 - p0)) . (p3 - p0) > 0
        std::array<uint32_t, 10> nodes{0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
        uint32_t solidId = 1;
        double volumeMm3        = 0.0;
        double meanRatioQuality = 1.0; // Joe-Liu 均值比质量 η = 12*(3V)^(2/3) / sum(l_ij^2) in (0, 1]
        double minDihedralDeg   = 60.0;
        double maxDihedralDeg   = 90.0;
        double scaledJacobian   = 1.0; // 一阶/二阶曲边采样点最小归一化雅可比行列式 (>0 表示零反转正定单元)
    };

    // 多体动力学柔性体接口连接硬点（RBE2 刚性运动学蜘蛛网 / RBE3 载荷分布耦合蜘蛛网）
    struct RbeSpiderCoupling
    {
        uint32_t id = 0;
        bool isRbe3 = false;          // false = RBE2, true = RBE3
        QString name;
        uint32_t masterNodeId = 0;    // 1-based 主控中心参考节点（自动落位于解析圆柱孔轴心）
        uint32_t coupledGeomFaceId = 0;
        std::vector<uint32_t> slaveNodeIds; // 1-based 从属表面有限元节点集合
    };

    struct MeshQualityReport
    {
        uint32_t nodeCount = 0;
        uint32_t barCount  = 0;
        uint32_t triCount  = 0;
        uint32_t quadCount = 0;
        uint32_t tetCount  = 0;
        uint32_t rbeCount  = 0;

        uint32_t freeBoundaryEdgeCount = 0; // 0 表示表面网格 100% 封闭水密无裂缝
        uint32_t nonManifoldEdgeCount  = 0;
        uint32_t invertedElementCount  = 0; // 0 表示全部一阶/二阶单元 100% 正雅可比无翻转
        uint32_t poorElementCount      = 0; // meanRatioQuality < 0.20 的劣质单元数

        double minSurfaceQuality    = 1.0;
        double avgSurfaceQuality    = 1.0;
        double minTetMeanRatio      = 1.0;
        double avgTetMeanRatio      = 1.0;
        double minDihedralAngleDeg  = 0.0;
        double maxDihedralAngleDeg  = 0.0;
        double minScaledJacobian    = 1.0;
        double totalTetVolumeMm3    = 0.0;

        uint32_t rcmBandwidthBefore = 0;
        uint32_t rcmBandwidthAfter  = 0;
        double elapsedMs            = 0.0;

        QString summaryLine() const;
    };

    // 享元原型级完整有限元网格数据包
    struct PartMeshData
    {
        uint32_t protoId = 0;
        MeshElementOrder order = MeshElementOrder::LinearFirstOrder;
        SurfaceMeshPolicy surfacePolicy = SurfaceMeshPolicy::PureTriangle;

        std::vector<MeshNode>          nodes; // 0-indexed 存储，nodes[i].id == i + 1
        std::vector<MeshBarElement>    bars;
        std::vector<MeshTriElement>    tris;
        std::vector<MeshQuadElement>   quads;
        std::vector<MeshTetElement>    tets;
        std::vector<RbeSpiderCoupling> rbeSpiders;

        MeshQualityReport report;

        bool isEmpty() const { return nodes.empty() || (tris.empty() && quads.empty() && tets.empty()); }
        const MeshNode* nodeById(uint32_t oneBasedId) const
        {
            if (oneBasedId == 0 || oneBasedId > nodes.size())
                return nullptr;
            return &nodes[static_cast<std::size_t>(oneBasedId - 1)];
        }
    };

    // 统一按「部件实例 nodeId 优先 -> 未被单件移除时回退至全装配享元 protoId」解析零件有限元网格
    inline const PartMeshData* resolveNodeMesh(
        uint32_t nodeId,
        uint32_t protoId,
        const std::unordered_map<uint32_t, PartMeshData>* instanceMeshes,
        const std::unordered_map<uint32_t, PartMeshData>* prototypeMeshes,
        const std::unordered_set<uint32_t>* protoMeshExcludedNodes = nullptr)
    {
        if (nodeId != 0 && instanceMeshes)
        {
            auto itInst = instanceMeshes->find(nodeId);
            if (itInst != instanceMeshes->end() && !itInst->second.isEmpty())
                return &itInst->second;
        }
        if (nodeId != 0 && protoMeshExcludedNodes && protoMeshExcludedNodes->count(nodeId) > 0)
            return nullptr;
        if (protoId != 0 && prototypeMeshes)
        {
            auto itProto = prototypeMeshes->find(protoId);
            if (itProto != prototypeMeshes->end() && !itProto->second.isEmpty())
                return &itProto->second;
        }
        return nullptr;
    }
} // namespace MxMesh
