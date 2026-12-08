#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <QMatrix4x4>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>

#include <array>
#include <atomic>
#include <functional>
#include <limits>
#include <vector>

namespace ModelData
{
    class mModelData;
}

namespace MechMotionData
{
    class mMotionResultData;
}

namespace MotionOcc
{
    struct RigidResult;
}

namespace MxMotionExt
{
    struct MotionModelRecord;

    // 局部有向包围盒（OBB），用于全帧运动包络与宽相快速距离下界裁剪
    struct OrientedBoxBound
    {
        Eigen::Vector3d center = Eigen::Vector3d::Zero();
        Eigen::Matrix3d axes = Eigen::Matrix3d::Identity(); // 列向量为局部正交主轴
        Eigen::Vector3d halfExtents = Eigen::Vector3d::Zero();
        bool valid = false;
    };

    // 扁平化层次包围盒树（BVH）节点，常驻运动体初始参考系，零逐帧重建开销
    struct ClearanceBvhNode
    {
        Eigen::Vector3d aabbMin = Eigen::Vector3d::Zero();
        Eigen::Vector3d aabbMax = Eigen::Vector3d::Zero();
        int leftChild = -1;
        int rightChild = -1;
        int startPrim = 0;
        int primCount = 0;
        int ownerSolidSlot = -1; // >= 0 表示该子树整体归属于 solidBounds[ownerSolidSlot]
    };

    // 子实体局部紧致轴向包围盒与闭合流形标记，用于多部件刚体的逐子实体精确内外判定与体积积分
    struct SolidLocalBound
    {
        int solidId = -1;
        bool isClosedManifold = false;
        Eigen::Vector3d aabbMin = Eigen::Vector3d::Zero();
        Eigen::Vector3d aabbMax = Eigen::Vector3d::Zero();
        int bvhRoot = -1;         // 该子实体专属局部子 BVH 根节点下标
        int triCount = 0;         // 该子实体包含的三角面片数
        int sampleVertexIdx = -1; // 代表顶点下标（用于完全包含型干涉 O(1) 判定）
    };

    // 运动体中性表面网格与空间加速结构
    struct MX_EXT_MOTION_EXPORT NeutralSurfaceMesh
    {
        int bodyId = -1;
        QString bodyName;
        std::vector<int> partIds;
        std::vector<int> geoSolidIds;
        std::vector<int> geoFaceIds;
        std::vector<Eigen::Vector3d> vertices;            // 运动体初始装配系世界坐标 (mm)
        std::vector<std::array<int, 3>> triangles;        // 表面三角面片顶点索引
        std::vector<int> triangleFaceIds;                 // 三角面片所属中性几何面 ID（无则 -1）
        std::vector<int> triangleSolidIds;                // 三角面片所属中性几何体 ID（无则 -1）
        Eigen::Vector3d localAabbMin = Eigen::Vector3d::Zero();
        Eigen::Vector3d localAabbMax = Eigen::Vector3d::Zero();
        OrientedBoxBound obb;
        std::vector<SolidLocalBound> solidBounds;         // 各中性实体局部包围盒缓存
        std::vector<int> primIndices;
        std::vector<ClearanceBvhNode> bvhNodes;

        void updateBounds();
        void buildSpatialAcceleration();
        bool refitDeformedVertices(const QVector<double>& worldNodeCoords);
        bool empty() const { return vertices.empty() || triangles.empty(); }
    };

    // 单帧间隙与干涉检查采样结果
    struct FrameClearanceSample
    {
        int frameIndex = 0;
        double timeSec = 0.0;
        int closestBodyAId = -1;
        int closestBodyBId = -1;
        QString closestBodyAName;
        QString closestBodyBName;
        double bvhLowerBoundMm = 0.0;          // 宽相 OBB/BVH 距离下界 (mm)
        double minDistanceMm = 0.0;            // > 0 安全间隙；<= 0 接触或穿透（负值代表穿透深度 mm）
        double penetrationDepthMm = 0.0;       // 最大穿透深度 (mm)
        double interferenceVolumeMm3 = 0.0;    // 相交干涉体积 (mm³)
        bool hasInterference = false;          // 是否发生干涉穿透
        bool isWarning = false;                // 是否低于安全间隙阈值（含干涉帧）
        bool refinedByExactProximity = false;  // 是否完成精确曲面邻近度与实体内外精化
        bool usedBooleanPreview = false;       // 是否由布尔求交预览生成高亮网格
        QVector3D witnessPointA;               // 世界系最近点 / 最深穿透点 A (mm)
        QVector3D witnessPointB;               // 世界系最近点 / 对应投影点 B (mm)
        QVector<QVector3D> highlightTriangles; // 相交体高亮三角面片顶点（每 3 点一三角形，世界系 mm）
    };

    // 动态干涉与最小间隙检查配置参数
    struct ClearanceCheckOptions
    {
        std::vector<int> groupABodyIds;
        std::vector<int> groupBBodyIds;
        double safetyThresholdMm = 5.0;
        int frameStride = 1;
        bool refineCloseFramesWithExactCad = true;
        bool computeInterferencePreview = true;
        double exactRefineMarginMm = 25.0;
        int maxHighlightTriangles = 4500;
        const std::atomic<bool>* cancelFlag = nullptr;
    };

    // 全行程动态干涉与最小间隙检查汇总报告
    struct MX_EXT_MOTION_EXPORT DynamicClearanceReport
    {
        int scenarioId = -1;
        std::vector<int> groupABodyIds;
        std::vector<int> groupBBodyIds;
        double safetyThresholdMm = 5.0;
        int frameStride = 1;
        double globalMinClearanceMm = std::numeric_limits<double>::infinity();
        double maxPenetrationDepthMm = 0.0;
        double maxInterferenceVolumeMm3 = 0.0;
        int worstFrameIndex = -1;
        int worstSampleIndex = -1;
        double worstTimeSec = 0.0;
        int totalSampledFrames = 0;
        int interferenceFrameCount = 0;
        int warningFrameCount = 0;
        std::vector<FrameClearanceSample> samples;

        bool isValid() const { return !samples.empty(); }
    };

    // 空间运动包络、动态干涉与最小间隙检查核心引擎
    class MX_EXT_MOTION_EXPORT MotionClearanceInspector
    {
    public:
        // 点到空间三角形的精确最近点
        static Eigen::Vector3d closestPointOnTriangle(
            const Eigen::Vector3d& p,
            const Eigen::Vector3d& a,
            const Eigen::Vector3d& b,
            const Eigen::Vector3d& c);

        // 两空间线段的精确最近点对与距离平方
        static double closestPointsSegmentSegment(
            const Eigen::Vector3d& p1,
            const Eigen::Vector3d& q1,
            const Eigen::Vector3d& p2,
            const Eigen::Vector3d& q2,
            Eigen::Vector3d& outC1,
            Eigen::Vector3d& outC2);

        // 两空间三角形的精确最近点对与距离平方（覆盖顶点-面与边-边全部情形）
        static double closestPointsTriangleTriangle(
            const Eigen::Vector3d& a0,
            const Eigen::Vector3d& a1,
            const Eigen::Vector3d& a2,
            const Eigen::Vector3d& b0,
            const Eigen::Vector3d& b1,
            const Eigen::Vector3d& b2,
            Eigen::Vector3d& outPtA,
            Eigen::Vector3d& outPtB);

        // 空间三角形对精确相交检测与局部穿透估计
        static bool trianglesIntersect(
            const Eigen::Vector3d& v0,
            const Eigen::Vector3d& v1,
            const Eigen::Vector3d& v2,
            const Eigen::Vector3d& u0,
            const Eigen::Vector3d& u1,
            const Eigen::Vector3d& u2,
            double& outPenetrationEst);

        // 两有向包围盒（OBB）分离轴距离下界（mm，重叠时返回 0）
        static double obbDistanceLowerBound(
            const OrientedBoxBound& obbA,
            const Eigen::Isometry3d& poseA,
            const OrientedBoxBound& obbB,
            const Eigen::Isometry3d& poseB);

        // 从模型中性几何与网格数据提取指定运动体的中性表面网格及 BVH/OBB 空间加速结构
        static bool extractBodySurfaceMesh(
            ModelData::mModelData* model,
            const MotionModelRecord& rec,
            int bodyId,
            NeutralSurfaceMesh& outMesh,
            QString* outError = nullptr);

        // 无损执行静态实体布尔相交预览（不落库、不建部件、不污染撤销栈）
        static bool computeStaticBooleanCommonPreview(
            GeoServer::mGeoEngineHandle& engineHandle,
            const std::vector<int>& solidsA,
            const std::vector<int>& solidsB,
            QVector<QVector3D>& outPreviewTriangles,
            double& outVolumeMm3);

        // 单帧两构件位姿下的 BVH/OBB 快速扫描 + 精确曲面邻近度精化 + 无损相交体预览评估
        static FrameClearanceSample evaluateFramePair(
            int frameIdx,
            double timeSec,
            const NeutralSurfaceMesh& meshA,
            const Eigen::Isometry3d& poseA,
            const NeutralSurfaceMesh& meshB,
            const Eigen::Isometry3d& poseB,
            GeoServer::mGeoEngineHandle* engineHandle = nullptr,
            bool refineExactCad = true,
            bool buildInterferencePreview = true,
            int maxHighlightTriangles = 4500);

        // 对指定求解方案结果（mMotionResultData）执行全行程组间动态干涉与最小间隙检查
        static bool runDynamicCheck(
            ModelData::mModelData* model,
            const MotionModelRecord& rec,
            int scenarioId,
            const MechMotionData::mMotionResultData* resultData,
            const ClearanceCheckOptions& options,
            DynamicClearanceReport& outReport,
            QString& outError,
            const std::function<void(int, int)>& progressCallback = {});

        // 将检查报告导出为 UTF-8 CSV 表格（含逐采样帧最小间隙、穿透深度、干涉体积与世界系最近点坐标）
        static bool exportReportCsv(
            const QString& filePath,
            const DynamicClearanceReport& report,
            QString& outError);

        // 独立几何引擎与动态包络自检入口（覆盖 BVH/OBB 扫掠、精确曲面邻近度、相交预览网格与 CSV 导出）
        static bool runHeadlessSelfTest(QString& outSummary);
    };
} // namespace MxMotionExt
