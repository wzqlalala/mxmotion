#pragma once

#include <QColor>
#include <QMatrix4x4>
#include <QString>
#include <QStringList>
#include <QVector3D>
#include <TopoDS_Shape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>

#include <array>
#include <cstdint>
#include <optional>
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

        std::vector<RenderEdgeVertex> edgeVertices;
        std::vector<uint32_t> edgeIndices;
        std::vector<uint32_t> segEdgeIds;          // 每条离散线段对应的 1-based edgeId

        std::vector<QVector3D> topoVertexPoints;   // 1-based 拓扑顶点坐标 (index 0 占位)
        BBox3D localBounds;
        QColor defaultColor{182, 196, 214};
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

    class MxAssemblyDocument
    {
    public:
        MxAssemblyDocument();

        void clear();

        // 导入 STEP / IGES / BREP 文件（完整保留 XCAF 多级装配树、共享原型享元与表面颜色）
        bool importCadFile(const QString& filePath, QString& outError);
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

        // 装配树结构编辑（支持新建子装配、拖拽变更父节点、隔离显示）
        uint32_t createSubAssembly(uint32_t parentNodeId, const QString& name);
        bool reparentNode(uint32_t nodeId, uint32_t newParentNodeId);
        void isolateSubtree(uint32_t targetNodeId);
        void showAllNodes();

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

        uint64_t revision() const { return m_revision; }
        void bumpRevision() { ++m_revision; }

    private:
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
        uint32_t m_rootNodeId = 0;
        uint64_t m_revision = 1;
    };
} // namespace MxGeo
