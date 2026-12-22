#pragma once

#include "GeoKernel/MxCadAdvancedTypes.h"

#include <QColor>
#include <QMatrix4x4>
#include <QString>
#include <QStringList>
#include <QVector3D>
#include <TopoDS_Shape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <vector>

namespace MxGeo
{
    // 持久化子拓扑类别（编码进 GPU ID 拾取缓冲高 8 位：subCode = (uint32_t(kind) << 16) | subIndex）
    enum class TopoKind : uint8_t
    {
        None   = 0,
        Vertex = 1,
        Edge   = 2,
        Face   = 4,
        Solid  = 6,
        Part   = 7
    };

    inline uint32_t encodeSubShapeCode(TopoKind kind, uint32_t oneBasedIndex)
    {
        return (static_cast<uint32_t>(kind) << 16) | (oneBasedIndex & 0xFFFFu);
    }

    inline void decodeSubShapeCode(uint32_t code, TopoKind& outKind, uint32_t& outOneBasedIndex)
    {
        outKind = static_cast<TopoKind>((code >> 16) & 0xFFu);
        outOneBasedIndex = code & 0xFFFFu;
    }

    // 解析曲面/曲线几何语义缓存（用于悬停零延迟推理圆孔轴心、轴线、球心、平面法向）
    struct AnalyticFeatureMeta
    {
        enum class FeatureKind : uint8_t
        {
            Other = 0,
            Plane,
            Cylinder,
            Cone,
            Sphere,
            Torus,
            LineEdge,
            CircleEdge
        } kind = FeatureKind::Other;

        QVector3D origin{0.0f, 0.0f, 0.0f};      // 局部圆心 / 轴线上中心 / 球心 / 平面形心 (mm)
        QVector3D axis{0.0f, 0.0f, 1.0f};        // 单位轴向或法向（局部坐标系）
        QVector3D axisEndA{0.0f, 0.0f, 0.0f};    // 圆柱/圆孔轴线段下端点（局部 mm）
        QVector3D axisEndB{0.0f, 0.0f, 0.0f};    // 圆柱/圆孔轴线段上端点（局部 mm）
        double radius = 0.0;                     // 半径 (mm)
        double spanLength = 0.0;                 // 轴向长度或边弧长 (mm)
        bool isInternalHole = false;             // true=凹内孔壁，false=凸外圆柱/轴颈

        bool hasInferredAxis() const
        {
            return kind == FeatureKind::Cylinder || kind == FeatureKind::Cone
                || kind == FeatureKind::Torus || kind == FeatureKind::CircleEdge;
        }

        QString summaryText(const QMatrix4x4& worldMtx) const;
    };

    struct MassProperties
    {
        double volumeMm3 = 0.0;
        double massKg = 0.0;
        QVector3D centroidMm{0.0f, 0.0f, 0.0f};
        // 绕质心的 3x3 惯量张量 [kg·mm²]（行优先）
        std::array<double, 9> inertiaAtCentroid{};
    };

    struct RenderSolidVertex
    {
        float px, py, pz;
        float nx, ny, nz;
        uint32_t abgr;
        float u, encodedSubId;
    };

    struct RenderEdgeVertex
    {
        float px, py, pz;
        uint32_t abgr;
        float arcParam, encodedSubId;
    };

    struct BBox3D
    {
        QVector3D minPt{ 1e30f,  1e30f,  1e30f};
        QVector3D maxPt{-1e30f, -1e30f, -1e30f};

        bool isValid() const { return minPt.x() <= maxPt.x(); }
        void expand(const QVector3D& p);
        void expandBox(const BBox3D& b, const QMatrix4x4& tr);
        QVector3D center() const { return (minPt + maxPt) * 0.5f; }
        float diagonal() const { return isValid() ? (maxPt - minPt).length() : 100.0f; }
    };

    // 参数化基本体配方（支持非破坏性重参重建原型 B-Rep 并自动同步全部享元实例）
    enum class PrimitiveKind : uint8_t
    {
        None = 0,
        Box,      // p1=长(dx), p2=宽(dy), p3=高(dz) [mm]
        Cylinder, // p1=半径(R), p2=高(H) [mm]
        Sphere,   // p1=半径(R) [mm]
        Cone,     // p1=底半径(R1), p2=顶半径(R2), p3=高(H) [mm]
        Torus     // p1=主半径(R_major), p2=截面管半径(R_minor) [mm]
    };

    struct ParametricPrimitiveSpec
    {
        PrimitiveKind kind = PrimitiveKind::None;
        double p1 = 40.0;
        double p2 = 30.0;
        double p3 = 25.0;
    };

    enum class BooleanOp : uint8_t
    {
        Fuse = 0, // 布尔并集 (Union)
        Cut,      // 布尔差集 (Subtract: Target - Tool)
        Common    // 布尔交集 (Intersect)
    };

    // 设计特征内嵌布尔模式（新建独立零件 / 与目标体合并 / 从目标体减去 / 与目标体求交）
    enum class FeatureBoolMode : uint8_t
    {
        CreateNew = 0,
        Unite     = 1,
        Subtract  = 2,
        Intersect = 3
    };

    enum class HoleFormKind : uint8_t
    {
        Simple       = 0, // 简单直孔
        Counterbored = 1, // 沉头孔 (D_cb, H_cb, d, H)
        Countersunk  = 2  // 埋头锥孔 (D_cs, Angle_cs, d, H)
    };

    enum class ChamferMode : uint8_t
    {
        Symmetric     = 0, // 对称倒斜角 D
        TwoDistances  = 1, // 非对称双距 D1 × D2
        OffsetAndAngle= 2  // 偏置与角度 D × θ°
    };

    struct ExtrudeFeatureSpec
    {
        TopoDS_Shape sectionWorldShape;            // 2D 草图闭合面或直接拾取的零件表面（世界坐标系）
        QVector3D directionWorld{0.0f, 0.0f, 1.0f};
        double startOffsetMm = 0.0;
        double endDepthMm    = 25.0;
        bool symmetric       = false;
        bool throughAll      = false;
        double draftAngleDeg = 0.0;                // 侧面拔模斜度 (°)
        double thinWallMm    = 0.0;                // >0 时生成薄壁拉伸特征
        FeatureBoolMode boolMode = FeatureBoolMode::CreateNew;
        uint32_t targetNodeId = 0;
        QString featureName = QStringLiteral("拉伸特征");
    };

    struct RevolveFeatureSpec
    {
        TopoDS_Shape sectionWorldShape;
        QVector3D axisOriginWorld{0.0f, 0.0f, 0.0f};
        QVector3D axisDirWorld{0.0f, 0.0f, 1.0f};
        double startAngleDeg = 0.0;
        double sweepAngleDeg = 360.0;
        FeatureBoolMode boolMode = FeatureBoolMode::CreateNew;
        uint32_t targetNodeId = 0;
        QString featureName = QStringLiteral("旋转特征");
    };

    struct HoleFeatureSpec
    {
        HoleFormKind form    = HoleFormKind::Simple;
        QVector3D positionWorld{0.0f, 0.0f, 0.0f}; // 孔口基准点（世界坐标）
        QVector3D drillDirWorld{0.0f, 0.0f, -1.0f};// 钻入方向（指向实体内部，默认取拾取面外法向反方向）
        double diameterMm      = 10.0;
        double depthMm         = 24.0;
        bool throughAll        = false;
        double tipAngleDeg     = 118.0;            // 118° 标准麻花钻尖角，>=179.9° 为平底盲孔
        double cboreDiameterMm = 18.0;
        double cboreDepthMm    = 6.0;
        double csinkDiameterMm = 18.0;
        double csinkAngleDeg   = 90.0;
        uint32_t targetNodeId  = 0;
        QString featureName    = QStringLiteral("孔特征");
    };

    // 精确 B-Rep 空间最小距离测量结果
    struct MinDistanceMeasurement
    {
        bool valid = false;
        double distanceMm = 0.0;
        QVector3D worldPointA{0.0f, 0.0f, 0.0f};
        QVector3D worldPointB{0.0f, 0.0f, 0.0f};
        QString labelA;
        QString labelB;
    };

    // 零件装配静态体积干涉检测条目
    struct InterferencePair
    {
        uint32_t nodeA = 0;
        uint32_t nodeB = 0;
        QString partNameA;
        QString partNameB;
        double overlapVolumeMm3 = 0.0;
    };

    // 享元几何原型：多实例共享唯一 B-Rep、拓扑表、解析语义缓存与离散网格数据
    struct PartPrototype
    {
        uint32_t protoId = 0;
        QString name;
        TopoDS_Shape shape;
        ParametricPrimitiveSpec primitiveSpec;
        TopTools_IndexedMapOfShape vertexMap;
        TopTools_IndexedMapOfShape edgeMap;
        TopTools_IndexedMapOfShape faceMap;
        TopTools_IndexedMapOfShape solidMap;

        std::vector<AnalyticFeatureMeta> faceMeta; // size == faceMap.Extent() + 1 (1-based)
        std::vector<AnalyticFeatureMeta> edgeMeta; // size == edgeMap.Extent() + 1 (1-based)
        MassProperties unitDensityMass;            // 密度=1.0 kg/mm³ 基准质量属性（按真实密度线性缩放）

        std::vector<RenderSolidVertex> triVertices;
        std::vector<uint32_t> triIndices;
        std::vector<uint32_t> triFaceIds;          // 每个三角形对应的 1-based faceId
        std::vector<uint32_t> faceTriOffset;       // 1-based faceId 在 triFaceIds 中的起始三角形下标 (O(1) 子曲面射线定位)
        std::vector<uint32_t> faceTriCount;        // 1-based faceId 的三角形数量

        std::vector<RenderEdgeVertex> edgeVertices;
        std::vector<uint32_t> edgeIndices;
        std::vector<uint32_t> segEdgeIds;          // 每条离散线段对应的 1-based edgeId
        std::vector<uint32_t> edgeSegOffset;       // 1-based edgeId 在 segEdgeIds 中的起始线段下标 (O(1) 子边拾取定位)
        std::vector<uint32_t> edgeSegCount;        // 1-based edgeId 的离散线段数量

        std::vector<QVector3D> topoVertexPoints;   // 1-based 拓扑顶点坐标 (index 0 占位)
        BBox3D localBounds;
        QColor defaultColor{0xD5, 0x8F, 0x8F};
    };

    // 多级装配树节点（子装配或叶子零件实例）
    struct AssemblyNode
    {
        uint32_t nodeId = 0;
        uint32_t parentNodeId = 0;
        std::vector<uint32_t> childIds;
        bool isSubAssembly = false;
        uint32_t protoId = 0;                      // isSubAssembly == false 时有效
        QString name;
        QMatrix4x4 localTransform;                 // 相对父装配局部变换
        QMatrix4x4 worldTransform;                 // 初始装配全局变换
        QVector3D explodeVector{0.0f, 0.0f, 0.0f}; // 自动计算的层级爆炸位移向量 (100% 爆炸量对应 mm)
        std::optional<QColor> colorOverride;
        int transparencyPercent = 0;               // 0 = 不透明，1..90 = OIT 半透明
        bool visible = true;
        double densityKgPerMm3 = 7.85e-6;          // 默认结构钢密度
        CadMaterialInfo material;                  // CAD 导入或工程指定的完整材料属性
        bool cadGrounded = false;                  // CAD 装配中标记为固定或机架基准的部件
        QString cadSourceId;                       // CAD 原始产品或实例标识
    };

    // 智能拾取命中结果（GPU ID 缓冲与 CPU 深度穿透射线拾取统一结构）
    struct SmartPickHit
    {
        uint32_t instanceNodeId = 0;
        uint32_t protoId = 0;
        TopoKind topoKind = TopoKind::None;
        uint32_t subShapeIndex = 0;                // 1-based 持久化子拓扑序号
        QVector3D worldHitPoint{0.0f, 0.0f, 0.0f};
        float rayDistance = 0.0f;

        // 若命中的是圆柱孔/轴/圆锥/圆弧/球面/平面，附带变换到全局世界坐标系的语义推理结果
        bool hasAnalyticInference = false;
        AnalyticFeatureMeta worldFeature;
        QVector3D snappedWorldCenter{0.0f, 0.0f, 0.0f}; // 最近推理特征点（下端圆心/轴中点/上端圆心/球心）

        bool isValid() const { return instanceNodeId != 0 && topoKind != TopoKind::None; }
        bool operator==(const SmartPickHit& rhs) const
        {
            return instanceNodeId == rhs.instanceNodeId
                && topoKind == rhs.topoKind
                && subShapeIndex == rhs.subShapeIndex;
        }
    };

    // 推荐运动副候选条目（由装配配合面自动扫描生成）
    struct InferredJointCandidate
    {
        QString suggestedType;                     // "旋转副 (Revolute)" / "圆柱副 (Cylindrical)"
        uint32_t nodeA = 0;
        uint32_t nodeB = 0;
        QString partNameA;
        QString partNameB;
        QVector3D worldOrigin;
        QVector3D worldAxis;
        double diameterMm = 0.0;
    };

    // 装配几何文档完整值快照（供部件/子装配级联删除、清空模型及新建工程的 O(1) 原子撤销/重做使用）
    struct AssemblyDocumentSnapshot
    {
        std::vector<PartPrototype> prototypes;
        std::vector<AssemblyNode> nodes;
        uint32_t nextProtoId = 1;
        uint32_t nextNodeId = 1;
        std::vector<DatumObject> datums;
        uint32_t nextDatumId = 1;
        std::unordered_map<uint32_t, PartFeatureTimeline> featureTimelines;
        uint32_t nextFeatureId = 1;
        std::vector<AssemblyMateConstraint> assemblyMates;
        uint32_t nextMateId = 1;
        std::vector<CadMaterialInfo> materials;
        uint32_t nextMaterialId = 1;
        uint32_t rootNodeId = 0;
    };

    // 配合预览和撤销只保留局部变换与配合，避免复制整套零件的离散网格。
    struct AssemblyPositionSnapshot
    {
        std::unordered_map<uint32_t, QMatrix4x4> localPoses;
        std::vector<AssemblyMateConstraint> mates;
    };

    class MxAssemblyDocument
    {
    public:
        MxAssemblyDocument();

        void clear();
        void resetToEmptyAssembly(const QString& rootName = QStringLiteral("新建装配总成"));

        AssemblyDocumentSnapshot captureSnapshot() const;
        void restoreSnapshot(const AssemblyDocumentSnapshot& snapshot);

        // 导入国产三维 CAD (中望3D / CAXA / 皇冠CAD / 华天SINOVATION / 新迪天工) 与 STEP / IGES / glTF / OBJ / STL / BREP 模型
        // 完整保留部件中文名称、多级父子装配层级、表面颜色、工程材料物性及装配运动约束
        bool importCadFile(const QString& filePath, QString& outError);
        const CadImportReport& lastCadImportReport() const { return m_lastCadImportReport; }
        static CadMaterialInfo lookupEngineeringMaterialByName(const QString& rawMaterialName,
                                                               double explicitDensityKgPerMm3 = 0.0);
        static const std::vector<CadMaterialInfo>& standardMaterialLibrary();

        // ==================== 工程材料目录管理与部件材料批量指派 ====================
        void initDefaultProjectMaterials();
        const std::vector<CadMaterialInfo>& materials() const { return m_materials; }
        const CadMaterialInfo* findMaterialById(uint32_t materialId) const;
        const CadMaterialInfo* findMaterialByName(const QString& name) const;
        uint32_t upsertProjectMaterial(const CadMaterialInfo& mat, QString* outError = nullptr);
        bool removeProjectMaterial(uint32_t materialId, QString* outError = nullptr);
        int assignMaterialToNodes(uint32_t materialId, const std::vector<uint32_t>& targetNodeIds);
        int countLeafPartsUsingMaterial(uint32_t materialId) const;
        std::vector<uint32_t> leafNodesUsingMaterial(uint32_t materialId) const;
        void registerAllNodeMaterialsInCatalog();
        bool exportMaterialLibraryJson(const QString& filePath, QString& outError) const;
        int importMaterialLibraryJson(const QString& filePath, QString& outError);
        static QString supportedCadOpenDialogFilter();
        // 在不清空现有装配的前提下将单个 BREP / STEP 零件追加挂载到指定父装配节点下（供内嵌多部件工程解包使用）
        uint32_t appendCadPartToParent(uint32_t parentNodeId,
                                       const QString& filePath,
                                       const QString& preferredName,
                                       int transparencyPct,
                                       QString& outError);
        // 导出整个装配或指定节点子树为 STEP 文件
        bool exportStepFile(const QString& filePath, uint32_t rootNodeId, QString& outError) const;

        // 构建内置多级享元装配标杆模型：行星齿轮减速器总成（含半透明观察盖、钻孔法兰、4行星轮享元、8螺栓享元）
        void buildPlanetaryGearboxShowcase();

        uint32_t rootNodeId() const { return m_rootNodeId; }
        const std::vector<PartPrototype>& prototypes() const { return m_prototypes; }
        const PartPrototype* prototype(uint32_t protoId) const;
        const std::vector<AssemblyNode>& nodes() const { return m_nodes; }
        const AssemblyNode* node(uint32_t nodeId) const;
        AssemblyNode* mutableNode(uint32_t nodeId);

        // 统计指标
        int uniquePrototypeCount() const { return static_cast<int>(m_prototypes.size()); }
        int totalLeafInstanceCount() const;
        int prototypeInstanceCount(uint32_t protoId) const;

        // 计算考虑当前爆炸视图系数 explosionFactor (0..1) 后的实例全局矩阵
        QMatrix4x4 effectiveWorldMatrix(uint32_t nodeId, float explosionFactor = 0.0f) const;
        BBox3D computeSceneWorldBounds(float explosionFactor = 0.0f) const;
        bool isNodeEffectivelyVisible(uint32_t nodeId) const;
        QColor effectiveNodeColor(uint32_t nodeId) const;

        // 1:1 对齐原版 MxSim.Motion (PartColorLoop) 八色工业部件轮换色板
        static QColor partColorFromLoop(std::size_t zeroBasedIndex);
        void applyUniformPrototypeColor(uint32_t protoId, const QColor& color);

        // 装配树结构编辑（支持新建子装配、拖拽变更父节点、隔离显示、子树级联删除）
        uint32_t createSubAssembly(uint32_t parentNodeId, const QString& name);
        bool reparentNode(uint32_t nodeId, uint32_t newParentNodeId);
        void isolateSubtree(uint32_t targetNodeId);
        void showAllNodes();
        std::vector<uint32_t> collectSubtreeNodeIds(uint32_t rootId) const;
        bool removeNodesAndSubtrees(const std::vector<uint32_t>& targetNodeIds,
                                    std::vector<uint32_t>* outRemovedNodeIds = nullptr,
                                    std::vector<uint32_t>* outOrphanedProtoIds = nullptr);

        // 平行轴定理精确合成任意零件或子装配树的总质量、世界质心与全局惯量张量
        MassProperties computeSubtreeRigidMassProperties(uint32_t nodeId, float explosionFactor = 0.0f) const;

        // 填充 GPU ID 拾取结果的解析几何语义推理（圆孔轴线、两端圆心自动吸附）
        SmartPickHit enrichGpuPickHit(uint32_t instanceNodeId,
                                      TopoKind kind,
                                      uint32_t subIndex,
                                      const QVector3D& rayOrigin,
                                      const QVector3D& rayDir,
                                      float explosionFactor = 0.0f) const;

        // CPU 精确多穿透层射线求交（支持滚轮 / Tab 隔着箱体外壳穿透拾取内部第 k 层孔面/边）
        std::vector<SmartPickHit> raycastDepthLayers(const QVector3D& rayOrigin,
                                                     const QVector3D& rayDir,
                                                     float explosionFactor = 0.0f) const;

        // 查找同平面同直径孔面阵列（一键批量扩展选择）
        std::vector<SmartPickHit> findCoplanarSameDiameterHoles(const SmartPickHit& seedHole,
                                                                float explosionFactor = 0.0f) const;

        // 扫描装配树中同轴内孔-外轴配合对，自动推荐旋转副/圆柱副
        std::vector<InferredJointCandidate> scanCoaxialJointCandidates(float explosionFactor = 0.0f) const;

        // ==================== M1: 参数化造型、布尔、局部修饰、位姿编辑与精确测量 ====================
        static TopoDS_Shape buildPrimitiveShape(const ParametricPrimitiveSpec& spec, QString& outError);

        // 创建参数化基本体零件并挂载到装配树
        uint32_t createPrimitivePart(uint32_t parentNodeId,
                                     const QString& name,
                                     const ParametricPrimitiveSpec& spec,
                                     const QMatrix4x4& localTr,
                                     const QColor& color,
                                     QString& outError);

        // 原位重参更新参数化原型（所有共享该原型的享元实例同步更新几何与 GPU 缓冲！）
        bool updatePrimitiveParameters(uint32_t protoId,
                                       const ParametricPrimitiveSpec& newSpec,
                                       QString& outError);

        // 将自定义 B-Rep 实体（如 2D 草图拉伸/旋转、3D 管路扫掠结果）加入装配树
        uint32_t addCustomShapePart(uint32_t parentNodeId,
                                    const QString& name,
                                    const TopoDS_Shape& shape,
                                    const QMatrix4x4& localTr,
                                    const QColor& color,
                                    int transparencyPct = 0);

        // 替换指定节点的原型 ID（供 O(1) 撤销/重做直接切换前后 B-Rep 原型快照）
        bool setNodePrototypeId(uint32_t nodeId, uint32_t protoId);

        // 更新零件或子装配节点的局部/世界空间位姿（供 3D Transform Gizmo 拖拽驱动）
        bool setNodeLocalTransform(uint32_t nodeId, const QMatrix4x4& newLocalTr);
        bool setNodeWorldTransform(uint32_t nodeId, const QMatrix4x4& newWorldTr);

        // 三维布尔运算（并集/差集/交集）：结果生成新原型赋给 targetNodeId，返回新 protoId (0 表示失败)
        uint32_t applyBooleanOperation(BooleanOp op,
                                       uint32_t targetNodeId,
                                       uint32_t toolNodeId,
                                       bool hideToolNode,
                                       QString& outError);

        // 局部修饰特征：边倒圆角、边斜倒角、开口面薄壁抽壳、脏几何缝合修复（返回生成的新 protoId）
        uint32_t applyEdgeFillet(uint32_t nodeId,
                                 const std::vector<uint32_t>& edgeSubIndices,
                                 double radiusMm,
                                 QString& outError);

        uint32_t applyEdgeChamfer(uint32_t nodeId,
                                  const std::vector<uint32_t>& edgeSubIndices,
                                  double distanceMm,
                                  QString& outError);

        uint32_t applyFaceShellHollow(uint32_t nodeId,
                                      const std::vector<uint32_t>& openFaceSubIndices,
                                      double wallThicknessMm,
                                      QString& outError);

        uint32_t healAndSewShape(uint32_t nodeId,
                                 double sewingToleranceMm,
                                 QString& outError);

        // 精确 B-Rep 最小空间距离测量（支持 点/边/面/零件 任意组合）
        MinDistanceMeasurement measureMinimumDistance(const SmartPickHit& hitA,
                                                      const SmartPickHit& hitB,
                                                      float explosionFactor = 0.0f) const;

        // 全装配零件静态体积干涉检查
        std::vector<InterferencePair> checkAssemblyInterferences(float explosionFactor = 0.0f) const;

        // ==================== 高级设计特征、实时预览三角化与无历史同步建模 ====================
        static void tessellatePreviewShape(const TopoDS_Shape& worldShape,
                                           std::vector<RenderSolidVertex>& outSolidTris,
                                           std::vector<RenderEdgeVertex>& outEdgeLines,
                                           double linearDeflection = 0.45);

        TopoDS_Shape extractSubShapeInWorld(uint32_t nodeId,
                                            TopoKind kind,
                                            uint32_t subIndex,
                                            float explosionFactor = 0.0f) const;

        std::vector<uint32_t> findTangentConnectedEdges(uint32_t nodeId,
                                                        uint32_t seedEdgeSubIndex,
                                                        double maxAngleTolDeg = 6.0) const;

        uint32_t commitFeatureToolShape(const TopoDS_Shape& worldToolShape,
                                        FeatureBoolMode boolMode,
                                        uint32_t targetNodeId,
                                        const QString& featureName,
                                        const QColor& newPartColor,
                                        QString& outError,
                                        uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildExtrudeToolShape(const ExtrudeFeatureSpec& spec, QString& outError) const;
        uint32_t applyExtrudeFeature(const ExtrudeFeatureSpec& spec,
                                     QString& outError,
                                     uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildRevolveToolShape(const RevolveFeatureSpec& spec, QString& outError) const;
        uint32_t applyRevolveFeature(const RevolveFeatureSpec& spec,
                                     QString& outError,
                                     uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildHoleToolShape(const HoleFeatureSpec& spec, QString& outError) const;
        uint32_t applyHoleFeature(const HoleFeatureSpec& spec,
                                  QString& outError,
                                  uint32_t* outAffectedNodeId = nullptr);

        static TopoDS_Shape buildPositionedPrimitiveWorldShape(const ParametricPrimitiveSpec& spec,
                                                               const QVector3D& originWorld,
                                                               const QVector3D& axisDirWorld,
                                                               QString& outError);
        uint32_t applyPositionedPrimitiveFeature(const ParametricPrimitiveSpec& spec,
                                                 const QVector3D& originWorld,
                                                 const QVector3D& axisDirWorld,
                                                 FeatureBoolMode boolMode,
                                                 uint32_t targetNodeId,
                                                 const QString& featureName,
                                                 const QColor& color,
                                                 QString& outError,
                                                 uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildTubeAlongEdgesShape(uint32_t pathNodeId,
                                              const std::vector<uint32_t>& edgeSubIndices,
                                              double outerDiameterMm,
                                              double innerDiameterMm,
                                              QString& outError) const;
        uint32_t applyTubeAlongEdgesFeature(uint32_t pathNodeId,
                                            const std::vector<uint32_t>& edgeSubIndices,
                                            double outerDiameterMm,
                                            double innerDiameterMm,
                                            FeatureBoolMode boolMode,
                                            uint32_t targetNodeId,
                                            const QString& featureName,
                                            QString& outError,
                                            uint32_t* outAffectedNodeId = nullptr);

        static TopoDS_Shape buildLoftThroughSectionsShape(const std::vector<TopoDS_Shape>& sectionWorldShapes,
                                                          bool ruledStraight,
                                                          QString& outError);
        uint32_t applyLoftThroughSectionsFeature(const std::vector<TopoDS_Shape>& sectionWorldShapes,
                                                 bool ruledStraight,
                                                 FeatureBoolMode boolMode,
                                                 uint32_t targetNodeId,
                                                 const QString& featureName,
                                                 QString& outError,
                                                 uint32_t* outAffectedNodeId = nullptr);

        uint32_t applyAdvancedChamfer(uint32_t nodeId,
                                      const std::vector<uint32_t>& edgeSubIndices,
                                      ChamferMode mode,
                                      double dist1Mm,
                                      double dist2OrAngle,
                                      QString& outError);

        uint32_t applyDraftFaces(uint32_t nodeId,
                                 const std::vector<uint32_t>& faceSubIndices,
                                 const QVector3D& pullDirWorld,
                                 const QVector3D& neutralPointWorld,
                                 double draftAngleDeg,
                                 QString& outError);

        uint32_t applyOffsetOrThickenShape(uint32_t nodeId,
                                           double offsetThicknessMm,
                                           QString& outError);

        std::vector<uint32_t> applyLinearPattern(uint32_t sourceNodeId,
                                                 const QVector3D& dir1World,
                                                 int count1,
                                                 double pitch1Mm,
                                                 const QVector3D& dir2World,
                                                 int count2,
                                                 double pitch2Mm,
                                                 bool uniteIntoSingleSolid,
                                                 QString& outError);

        std::vector<uint32_t> applyCircularPattern(uint32_t sourceNodeId,
                                                   const QVector3D& axisOriginWorld,
                                                   const QVector3D& axisDirWorld,
                                                   int totalCount,
                                                   double totalSpanDeg,
                                                   bool uniteIntoSingleSolid,
                                                   QString& outError);

        uint32_t applyMirrorBody(uint32_t sourceNodeId,
                                 const QVector3D& planeOriginWorld,
                                 const QVector3D& planeNormalWorld,
                                 bool uniteWithOriginal,
                                 QString& outError);

        std::vector<uint32_t> applySplitBodyByPlane(uint32_t targetNodeId,
                                                    const QVector3D& planeOriginWorld,
                                                    const QVector3D& planeNormalWorld,
                                                    QString& outError);

        // 无历史同步直接建模 (Synchronous Direct Modeling)
        TopoDS_Shape buildSyncPullFacePreviewTool(uint32_t nodeId,
                                                  const std::vector<uint32_t>& faceSubIndices,
                                                  double signedDistanceMm,
                                                  const QVector3D& customDirWorld,
                                                  bool& outIsSubtractCut,
                                                  QString& outError) const;
        uint32_t applySyncPullOrOffsetFaces(uint32_t nodeId,
                                            const std::vector<uint32_t>& faceSubIndices,
                                            double signedDistanceMm,
                                            const QVector3D& customDirWorld,
                                            QString& outError);
        uint32_t applySyncDeleteFacesAndHeal(uint32_t nodeId,
                                             const std::vector<uint32_t>& faceSubIndices,
                                             QString& outError);
        uint32_t applySyncResizeHole(uint32_t nodeId,
                                     const std::vector<uint32_t>& holeFaceSubIndices,
                                     double newDiameterMm,
                                     QString& outError);

        // 非破坏性世界空间特征实时预览形体构建器（供细节/布尔/阵列/镜像/拆分/同步建模面板提交前实时预览）
        TopoDS_Shape buildEdgeFilletPreviewWorldShape(uint32_t nodeId,
                                                      const std::vector<uint32_t>& edgeSubIndices,
                                                      double radiusMm,
                                                      QString& outError) const;
        TopoDS_Shape buildAdvancedChamferPreviewWorldShape(uint32_t nodeId,
                                                           const std::vector<uint32_t>& edgeSubIndices,
                                                           ChamferMode mode,
                                                           double dist1Mm,
                                                           double dist2OrAngle,
                                                           QString& outError) const;
        TopoDS_Shape buildShellHollowPreviewWorldShape(uint32_t nodeId,
                                                       const std::vector<uint32_t>& openFaceSubIndices,
                                                       double wallThicknessMm,
                                                       QString& outError) const;
        TopoDS_Shape buildDraftFacesPreviewWorldShape(uint32_t nodeId,
                                                      const std::vector<uint32_t>& faceSubIndices,
                                                      const QVector3D& pullDirWorld,
                                                      const QVector3D& neutralPointWorld,
                                                      double draftAngleDeg,
                                                      QString& outError) const;
        TopoDS_Shape buildOffsetThickenPreviewWorldShape(uint32_t nodeId,
                                                         double offsetThicknessMm,
                                                         QString& outError) const;
        TopoDS_Shape buildBooleanPreviewWorldShape(BooleanOp op,
                                                   uint32_t targetNodeId,
                                                   uint32_t toolNodeId,
                                                   QString& outError) const;
        TopoDS_Shape buildLinearPatternPreviewWorldShape(uint32_t sourceNodeId,
                                                         const QVector3D& dir1World,
                                                         int count1,
                                                         double pitch1Mm,
                                                         const QVector3D& dir2World,
                                                         int count2,
                                                         double pitch2Mm,
                                                         QString& outError) const;
        TopoDS_Shape buildCircularPatternPreviewWorldShape(uint32_t sourceNodeId,
                                                           const QVector3D& axisOriginWorld,
                                                           const QVector3D& axisDirWorld,
                                                           int totalCount,
                                                           double totalSpanDeg,
                                                           QString& outError) const;
        TopoDS_Shape buildMirrorBodyPreviewWorldShape(uint32_t sourceNodeId,
                                                      const QVector3D& planeOriginWorld,
                                                      const QVector3D& planeNormalWorld,
                                                      QString& outError) const;
        TopoDS_Shape buildSplitPlaneCutterPreviewWorldShape(uint32_t targetNodeId,
                                                            const QVector3D& planeOriginWorld,
                                                            const QVector3D& planeNormalWorld) const;
        TopoDS_Shape buildSyncDeleteFacesPreviewWorldShape(uint32_t nodeId,
                                                           const std::vector<uint32_t>& faceSubIndices,
                                                           QString& outError) const;
        TopoDS_Shape buildSyncResizeHolePreviewWorldShape(uint32_t nodeId,
                                                          const std::vector<uint32_t>& holeFaceSubIndices,
                                                          double newDiameterMm,
                                                          QString& outError) const;

        // ==================== 独立基准图元（基准平面 / 基准轴 / 基准坐标系） ====================
        enum class NameTarget { Node, Datum, Feature, Mate };
        // 名称不是定位或特征参数。改名不触发几何重放和装配变换。
        bool renameObject(NameTarget owner, uint32_t id, const QString& name, QString& error,
                          bool validateOnly = false, bool restore = false);

        const std::vector<DatumObject>& datums() const { return m_datums; }
        const DatumObject* datum(uint32_t datumId) const;
        uint32_t addDatumObject(const DatumObject& spec);
        bool updateDatumObject(uint32_t datumId, const DatumObject& updated);
        bool removeDatumObject(uint32_t datumId);
        bool setDatumVisible(uint32_t datumId, bool visible);

        static bool computeDatumPlane(DatumPlaneMethod method,
                                      const QVector3D& p1World,
                                      const QVector3D& n1OrP2World,
                                      const QVector3D& p2OrP3World,
                                      const QVector3D& n2OrEdgeDirWorld,
                                      double offsetMm,
                                      double angleDeg,
                                      DatumObject& outDatum,
                                      QString& outError);

        static bool computeDatumAxis(DatumAxisMethod method,
                                     const QVector3D& p1World,
                                     const QVector3D& d1OrP2World,
                                     const QVector3D& p2World,
                                     const QVector3D& n2World,
                                     DatumObject& outDatum,
                                     QString& outError);

        static DatumObject makeDatumCsys(const QVector3D& originWorld,
                                         const QVector3D& xDirWorld,
                                         const QVector3D& zDirWorld,
                                         const QString& name = QString());

        // ==================== 参数化特征历史树 (Part Feature Navigator DAG) ====================
        using SketchProfileResolver = std::function<TopoDS_Shape(int sketchIndex)>;

        const PartFeatureTimeline* partTimeline(uint32_t nodeId) const;
        std::vector<PersistentTopoRef> capturePersistentTopoRefs(uint32_t nodeId,
                                                                 TopoKind kind,
                                                                 const std::vector<uint32_t>& subIndices) const;
        std::vector<uint32_t> resolvePersistentTopoRefs(uint32_t protoId,
                                                        TopoKind expectedKind,
                                                        const std::vector<PersistentTopoRef>& refs) const;
        uint32_t recordPartFeature(PartFeatureRecord rec);
        const PartFeatureRecord* findFeatureRecord(uint32_t featureId, uint32_t* outNodeId = nullptr) const;

        bool replayPartTimeline(uint32_t nodeId,
                                QString& outError,
                                const SketchProfileResolver& sketchResolver = {});
        bool updateFeatureRecordAndReplay(uint32_t featureId,
                                          const PartFeatureRecord& updated,
                                          QString& outError,
                                          const SketchProfileResolver& sketchResolver = {});
        bool setFeatureSuppressedAndReplay(uint32_t featureId,
                                           bool suppressed,
                                           QString& outError,
                                           const SketchProfileResolver& sketchResolver = {});
        bool rollbackPartToFeatureCount(uint32_t nodeId,
                                        int activeCount,
                                        QString& outError,
                                        const SketchProfileResolver& sketchResolver = {});
        bool deleteFeatureAndReplay(uint32_t featureId,
                                    QString& outError,
                                    const SketchProfileResolver& sketchResolver = {});

        // ==================== 引导扫掠、自由曲面补片、桥接、片体延伸与修剪 ====================
        TopoDS_Shape buildSweptSectionWorldShape(const SweptSectionSpec& spec, QString& outError) const;
        uint32_t applySweptSectionFeature(const SweptSectionSpec& spec,
                                          QString& outError,
                                          uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildBoundedPatchWorldShape(const BoundedPatchSpec& spec, QString& outError) const;
        uint32_t applyBoundedPatchFeature(const BoundedPatchSpec& spec,
                                          QString& outError,
                                          uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildBridgeSurfaceWorldShape(const BridgeSurfaceSpec& spec, QString& outError) const;
        uint32_t applyBridgeSurfaceFeature(const BridgeSurfaceSpec& spec,
                                           QString& outError,
                                           uint32_t* outAffectedNodeId = nullptr);

        TopoDS_Shape buildExtendSheetPreviewWorldShape(const ExtendSheetSpec& spec, QString& outError) const;
        uint32_t applyExtendSheetFeature(const ExtendSheetSpec& spec, QString& outError);

        TopoDS_Shape buildTrimBodyPreviewWorldShape(const TrimBodySpec& spec, QString& outError) const;
        uint32_t applyTrimBodyOrSheetFeature(const TrimBodySpec& spec, QString& outError);

        // ==================== 高阶机械细节特征（变半径倒圆 / 面倒圆 / 加强筋 / 三维螺旋真螺纹） ====================
        TopoDS_Shape buildVarRadiusFilletPreviewWorldShape(const VarRadiusFilletSpec& spec, QString& outError) const;
        uint32_t applyVarRadiusFilletFeature(const VarRadiusFilletSpec& spec, QString& outError);

        TopoDS_Shape buildFaceBlendPreviewWorldShape(const FaceBlendSpec& spec, QString& outError) const;
        uint32_t applyFaceBlendFeature(const FaceBlendSpec& spec, QString& outError);

        TopoDS_Shape buildRibToolWorldShape(const RibFeatureSpec& spec, QString& outError) const;
        TopoDS_Shape buildRibPreviewWorldShape(const RibFeatureSpec& spec, QString& outError) const;
        uint32_t applyRibFeature(const RibFeatureSpec& spec, QString& outError);

        static double recommendedIsoCoarsePitchMm(double nominalDiameterMm, QString* outDesignation = nullptr);
        TopoDS_Shape buildThreadCutterLocalShape(const PartPrototype& proto,
                                                 const ThreadFeatureSpec& spec,
                                                 QString& outError) const;
        TopoDS_Shape buildThreadPreviewWorldShape(const ThreadFeatureSpec& spec, QString& outError) const;
        uint32_t applyThreadFeature(const ThreadFeatureSpec& spec, QString& outError);

        // ==================== 三维装配配合约束定位器 (3D Assembly Positioning Mates) ====================
        const std::vector<AssemblyMateConstraint>& assemblyMates() const { return m_assemblyMates; }
        const AssemblyMateConstraint* assemblyMate(uint32_t mateId) const;
        AssemblyMateConstraint makeMateFromPicks(AssemblyMateKind kind,
                                                 const SmartPickHit& movingHit,
                                                 const SmartPickHit& refHit,
                                                 uint32_t refDatumId,
                                                 double offsetOrAngle,
                                                 bool flipAlignment) const;
        bool previewAssemblyMateTransform(const AssemblyMateConstraint& draftMate,
                                          QMatrix4x4& outNewMovingWorldTr,
                                          double* outResidualError = nullptr) const;
        uint32_t addAssemblyMate(const AssemblyMateConstraint& mate, QString& outError);
        bool updateAssemblyMate(uint32_t mateId, const AssemblyMateConstraint& updated, QString& outError);
        bool removeAssemblyMate(uint32_t mateId);
        bool setAssemblyMateSuppressed(uint32_t mateId, bool suppressed, QString& outError);
        bool solveAssemblyMates(QString* outDiagnostic = nullptr);
        QString assemblyFreedom(uint32_t nodeId) const;
        bool solveDrivenMates(const std::vector<uint32_t>& drivenIds, bool constrainedDrag,
                              QString* outDiagnostic = nullptr);
        AssemblyPositionSnapshot capturePositions() const;
        void restorePositions(const AssemblyPositionSnapshot& snapshot);

        static uint64_t nextGlobalRevision()
        {
            static std::atomic<uint64_t> s_globalRev{1};
            return s_globalRev.fetch_add(1, std::memory_order_relaxed);
        }

        uint64_t revision() const { return m_revision; }
        void bumpRevision() { m_revision = nextGlobalRevision(); }

    private:
        bool replaySingleFeatureRecord(uint32_t nodeId,
                                       PartFeatureRecord& rec,
                                       QString& outError,
                                       const SketchProfileResolver& sketchResolver);
        void rebuildPrototypeInPlace(PartPrototype& proto,
                                     const TopoDS_Shape& rawShape,
                                     const QColor& defaultColor,
                                     const std::vector<QColor>& faceColors = {});
        uint32_t addPrototypeFromShape(const QString& name,
                                       const TopoDS_Shape& shape,
                                       const QColor& defaultColor,
                                       const std::vector<QColor>& faceColors = {});
        uint32_t addAssemblyNode(uint32_t parentId,
                                 const QString& name,
                                 bool isSubAsm,
                                 uint32_t protoId,
                                 const QMatrix4x4& localTr,
                                 std::optional<QColor> colorOverride = std::nullopt,
                                 int transparencyPct = 0);
        void updateWorldTransformsAndExplosion();
        void updateNodeWorldRecursive(uint32_t nodeId, const QMatrix4x4& parentWorld);

        std::vector<PartPrototype> m_prototypes;
        std::vector<AssemblyNode> m_nodes;
        uint32_t m_nextProtoId = 1;
        uint32_t m_nextNodeId = 1;
        std::vector<DatumObject> m_datums;
        uint32_t m_nextDatumId = 1;
        std::unordered_map<uint32_t, PartFeatureTimeline> m_featureTimelines;
        uint32_t m_nextFeatureId = 1;
        std::vector<AssemblyMateConstraint> m_assemblyMates;
        uint32_t m_nextMateId = 1;
        std::vector<CadMaterialInfo> m_materials;
        uint32_t m_nextMaterialId = 1;
        uint32_t m_rootNodeId = 0;
        CadImportReport m_lastCadImportReport;
        uint64_t m_revision = nextGlobalRevision();
    };
} // namespace MxGeo
