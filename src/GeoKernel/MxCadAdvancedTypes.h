#pragma once

#include <QColor>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QString>
#include <QVector3D>
#include <TopoDS_Shape.hxx>

#include <cstdint>
#include <vector>

namespace MxGeo
{
    enum class TopoKind : uint8_t;
    enum class PrimitiveKind : uint8_t;
    enum class FeatureBoolMode : uint8_t;
    enum class HoleFormKind : uint8_t;
    enum class ChamferMode : uint8_t;
    struct SmartPickHit;

    // =========================================================================
    // 1. 独立可视化基准构造图元（基准平面 / 基准轴 / 基准坐标系）
    // =========================================================================
    enum class DatumKind : uint8_t
    {
        Plane = 0,
        Axis  = 1,
        Csys  = 2
    };

    enum class DatumPlaneMethod : uint8_t
    {
        OffsetFromPlane  = 0, // 拾取平面或 XY/XZ/YZ 基准按有符号距离偏置
        BisectorTwoFaces = 1, // 两平面二等分对称中面
        AngleAroundEdge  = 2, // 过直线边且与参考平面成指定角度 θ°
        ThreePoints      = 3, // 空间三点定基准面
        NormalToCurve    = 4  // 空间曲线端点/中点法平面（供扫掠截面草图使用）
    };

    enum class DatumAxisMethod : uint8_t
    {
        InferredCylinderAxis  = 0, // 圆柱面/圆锥面/圆孔边自动提取回转中心轴
        TwoPoints             = 1, // 空间两点连线定轴
        TwoPlanesIntersection = 2, // 两不平行平面交线定轴
        PointAndDirection     = 3  // 指定基准点与方向矢量定轴
    };

    struct DatumObject
    {
        uint32_t datumId = 0;
        DatumKind kind = DatumKind::Plane;
        DatumPlaneMethod planeMethod = DatumPlaneMethod::OffsetFromPlane;
        DatumAxisMethod  axisMethod  = DatumAxisMethod::InferredCylinderAxis;
        QString name;
        bool visible = true;

        QVector3D originWorld{0.0f, 0.0f, 0.0f};
        QVector3D xAxis{1.0f, 0.0f, 0.0f};
        QVector3D yAxis{0.0f, 1.0f, 0.0f};
        QVector3D normalOrAxis{0.0f, 0.0f, 1.0f}; // Plane: 单位法向; Axis: 单位轴向; Csys: Z 轴

        double offsetMm = 0.0;
        double angleDeg = 0.0;
        float halfWidthMm  = 65.0f; // 基准平面边框半宽或基准轴半长
        float halfHeightMm = 48.0f;
    };

    // =========================================================================
    // 2. 空间锚点-法向持久拓扑命名引用与参数化特征历史树 (Part Feature Navigator DAG)
    // =========================================================================
    struct PersistentTopoRef
    {
        uint8_t topoKindRaw = 0;            // static_cast<uint8_t>(TopoKind)
        uint32_t fallbackSubIndex = 1;      // 原 1-based 子拓扑索引
        QVector3D localAnchorPt{0, 0, 0};   // 局部空间质心 / 边中点 / 圆心锚点
        QVector3D localDirOrNormal{0, 0, 1};// 局部单位法向或边切向/孔轴向
        double characteristicRadius = 0.0;  // 解析半径（0 表示直线或平面）
    };

    enum class FeatureRecordKind : uint8_t
    {
        Extrude = 0,
        Revolve,
        Hole,
        Primitive,
        SweptSection,
        TubeAlongEdges,
        EdgeFillet,
        VarRadiusFillet,
        FaceBlend,
        EdgeChamfer,
        ShellHollow,
        DraftFaces,
        OffsetThicken,
        Rib,
        Thread,
        TrimBodyOrSheet,
        ExtendSheet,
        BoundedPatch,
        BridgeSurface
    };

    struct PartFeatureRecord
    {
        uint32_t featureId = 0;
        uint32_t targetNodeId = 0;
        FeatureRecordKind kind = FeatureRecordKind::Extrude;
        QString name;
        bool suppressed = false;

        uint32_t preFeatureProtoId = 0; // 应用此特征之前的基座原型 ID
        uint32_t resultProtoId     = 0; // 此特征最新重算生成的原型 ID

        // 通用可回放参数载荷
        double p1 = 0.0; // 深度 / 半径 R1 / 厚度 / 螺距 / 延伸量
        double p2 = 0.0; // 起始偏移 / 半径 R2 / 拔模角 / 螺纹长 / 扭转角
        double p3 = 0.0; // 拔模角 / 中点半径 R_mid / 沉头径 / 缩放比
        double p4 = 0.0; // 薄壁厚 / 沉头深 / 钻尖角
        double p5 = 0.0; // 埋头径
        double p6 = 0.0; // 埋头角
        int    modeA = 0;// FeatureBoolMode / ChamferMode / HoleFormKind
        int    modeB = 0;// 辅助模式标记
        bool   flagA = false; // symmetric / useMidRadius / parallelToSketch / reverseKeepSide / leftHand
        bool   flagB = false; // throughAll / makeSolid / frenet / modeledHelical3D

        QVector3D vecOrigin{0.0f, 0.0f, 0.0f};
        QVector3D vecDir{0.0f, 0.0f, 1.0f};
        QVector3D vecAux{0.0f, 1.0f, 0.0f};

        int sketchIndex = -1;               // >=0 时关联会话草图索引（草图修改后重算特征自动读取最新轮廓！）
        TopoDS_Shape cachedSectionOrCurve;  // 独立截面或引导曲线快照
        TopoDS_Shape cachedSpineOrTool;     // 引导脊线或修剪片体快照
        std::vector<PersistentTopoRef> topoRefs; // 持久空间-法向子拓扑引用（上游尺寸变更后自动重匹配边/面！）
    };

    struct PartFeatureTimeline
    {
        uint32_t baseProtoId = 0;
        int rollbackCount = -1; // -1 表示处于历史末尾；0..N 表示回滚至前 k 个特征之后
        std::vector<PartFeatureRecord> features;
    };

    // =========================================================================
    // 3. 自由曲面、引导扫掠与片体修剪/延伸规格
    // =========================================================================
    struct SweptSectionSpec
    {
        TopoDS_Shape sectionWorldShape;  // 任意闭合面、闭合环或开放草图曲线
        TopoDS_Shape spineWorldWire;     // 引导路径 Wire/Edge（三维草图或实体相切边链）
        double twistAngleDeg  = 0.0;     // 沿路径线性扭转总角度 (°)
        double endScaleFactor = 1.0;     // 末端截面等比缩放系数 (0.1 .. 5.0)
        bool makeSolid        = true;    // true=封闭成实体，false=生成开放壳片体
        bool frenetMode       = true;    // true=Frenet 自然标架，false=恒定法向标架
        uint8_t boolModeRaw   = 0;       // FeatureBoolMode
        uint32_t targetNodeId = 0;
        QString featureName   = QStringLiteral("引导扫掠");
    };

    struct BoundedPatchSpec
    {
        std::vector<TopoDS_Shape> boundaryWorldEdges;
        std::vector<TopoDS_Shape> supportWorldFaces; // 非空且 tangentG1=true 时施加 G1 相切连续约束
        bool tangentG1        = true;
        bool sewIntoTarget    = false;
        uint32_t targetNodeId = 0;
        QString featureName   = QStringLiteral("有界补片曲面");
    };

    struct BridgeSurfaceSpec
    {
        TopoDS_Shape edgeWorldA;
        TopoDS_Shape faceWorldA;
        TopoDS_Shape edgeWorldB;
        TopoDS_Shape faceWorldB;
        bool tangentG1          = true;
        double tangentMagnitude = 1.0;
        bool reverseEdgeB       = false;
        QString featureName     = QStringLiteral("桥接过渡曲面");
    };

    struct ExtendSheetSpec
    {
        uint32_t targetNodeId = 0;
        std::vector<uint32_t> faceOrEdgeSubIndices;
        double extensionLengthMm = 12.0;
        QString featureName = QStringLiteral("延伸片体");
    };

    struct TrimBodySpec
    {
        uint32_t targetNodeId = 0;
        QVector3D planeOriginWorld{0.0f, 0.0f, 0.0f};
        QVector3D planeNormalWorld{0.0f, 0.0f, 1.0f};
        uint32_t cutterSheetNodeId = 0; // !=0 时使用片体/曲面零件作为修剪刀具，否则使用基准平面
        bool reverseKeepSide = false;
        QString featureName = QStringLiteral("修剪体");
    };

    // =========================================================================
    // 4. 高阶机械细节特征规格（变半径倒圆 / 双面倒圆 / 加强筋 / ISO 60° 三维螺旋真螺纹）
    // =========================================================================
    struct VarRadiusFilletSpec
    {
        uint32_t targetNodeId = 0;
        std::vector<uint32_t> edgeSubIndices;
        double startRadiusMm = 2.0;
        double midRadiusMm   = 4.0;
        bool   useMidRadius  = false;
        double endRadiusMm   = 6.0;
        QString featureName  = QStringLiteral("变半径倒圆");
    };

    struct FaceBlendSpec
    {
        uint32_t targetNodeId = 0;
        uint32_t faceASubIndex = 0;
        uint32_t faceBSubIndex = 0;
        double radiusMm = 4.0;
        QString featureName = QStringLiteral("面倒圆");
    };

    struct RibFeatureSpec
    {
        TopoDS_Shape profileCurveWorld;      // 开放或闭合草图轮廓线
        QVector3D sketchOriginWorld{0, 0, 0};
        QVector3D sketchNormalWorld{0, 1, 0};
        QVector3D intoBodyDirWorld{0, 0, -1};// 腹板向目标实体延伸填充方向
        double thicknessMm   = 4.0;          // 加强筋对称总壁厚 T (mm)
        double draftAngleDeg = 0.0;          // 筋侧面拔模斜度 (°)
        bool parallelToSketchPlane = true;   // true=腹板平行于草图面延伸；false=垂直于草图面延伸
        uint32_t targetNodeId = 0;
        QString featureName = QStringLiteral("加强筋");
    };

    struct ThreadFeatureSpec
    {
        uint32_t targetNodeId = 0;
        uint32_t cylinderFaceSubIndex = 0;
        double pitchMm        = 1.5;   // 螺距 P (mm)
        double threadLengthMm = 16.0;  // 有效螺纹长度 L (mm)
        double customDepthMm  = 0.0;   // <=0 时按 ISO 60° 标准牙高自动计算
        bool leftHand         = false; // false=右旋标准螺纹，true=左旋反扣螺纹
        QString designation   = QStringLiteral("M10×1.5");
    };

    // =========================================================================
    // 5. 三维装配配合约束定位器 (3D Assembly Positioning Mates)
    // =========================================================================
    enum class AssemblyMateKind : uint8_t
    {
        Concentric     = 0, // 同轴配合（圆柱孔/轴/圆锥/圆边/基准轴共线对齐）
        TouchAlign     = 1, // 接触贴合 / 共面对齐（两平面贴合或共面）
        DistanceOffset = 2, // 距离偏置配合（两平面或点面保持精确偏置距离 d）
        Parallel       = 3, // 平行配合（两轴线或两平面法向平行）
        Perpendicular  = 4, // 垂直配合（两轴线或平面法向正交 90°）
        Angle          = 5, // 角度配合（两平面或轴线呈精确夹角 θ°）
        FixComponent   = 6, // 固定组件当前空间位姿
        PointCoincidence = 7, // 点重合，仅约束两点相对位移
        Width = 9, Symmetry, Tangent, PointOnLine, PointOnPlane, LineOnPlane,
        RigidGroup, DistanceRange, AngleRange, SlotMate, FrameAlign, EqualSpacing
    };

    struct AssemblyMateConstraint
    {
        uint32_t mateId = 0;
        QString name;
        AssemblyMateKind kind = AssemblyMateKind::Concentric;
        uint32_t movingNodeId    = 0;
        uint32_t referenceNodeId = 0;

        uint8_t movingTopoKindRaw    = 0;
        uint32_t movingSubIndex      = 0;
        QVector3D movingLocalPoint{0.0f, 0.0f, 0.0f};
        QVector3D movingLocalAxis{0.0f, 0.0f, 1.0f};

        uint8_t referenceTopoKindRaw = 0;
        uint32_t referenceSubIndex   = 0;
        QVector3D referenceLocalPoint{0.0f, 0.0f, 0.0f};
        QVector3D referenceLocalAxis{0.0f, 0.0f, 1.0f};
        uint32_t referenceDatumId    = 0; // 若参考对象为独立基准平面/基准轴

        double offsetOrAngle = 0.0; // DistanceOffset 偏置距离 mm 或 Angle 夹角 °
        bool flipAlignment   = false; // true 表示反向贴合或反向同轴
        bool suppressed      = false;
        bool satisfied       = true;
        double maxError      = 0.0;
        bool axialOffsetEnabled = false; // 同轴时约束两个轴点沿参考轴的有符号距离，默认保留滑移自由度
        QJsonObject parameters; // 复合配合的局部几何、附加方向和限位参数
        uint32_t thirdNodeId() const { return uint32_t(parameters.value("third").toInt(0)); }
        bool advanced() const { return kind >= AssemblyMateKind::Width || parameters.value("lockRotation").toBool(); }
    };

    inline QString advancedMateLabel(AssemblyMateKind kind)
    {
        using K=AssemblyMateKind;
        switch(kind) {
        case K::Width:return QStringLiteral("居中（宽度）");
        case K::Symmetry:return QStringLiteral("对称");
        case K::Tangent:return QStringLiteral("相切");
        case K::PointOnLine:return QStringLiteral("点在线上");
        case K::PointOnPlane:return QStringLiteral("点在面上");
        case K::LineOnPlane:return QStringLiteral("线在面上");
        case K::RigidGroup:return QStringLiteral("刚性组合");
        case K::DistanceRange:return QStringLiteral("距离范围");
        case K::AngleRange:return QStringLiteral("角度范围");
        case K::SlotMate:return QStringLiteral("槽配合");
        case K::FrameAlign:return QStringLiteral("坐标系对齐");
        case K::EqualSpacing:return QStringLiteral("等间距");
        default:return {};
        }
    }

    // =========================================================================
    // 6. 国产三维 CAD 与中性格式直接导入的材料物性、装配约束及血统元数据
    // =========================================================================
    struct CadMaterialInfo
    {
        uint32_t materialId     = 1;                          // 工程材料表唯一标识 (1-based)
        QString name            = QStringLiteral("结构钢");
        QString category        = QStringLiteral("钢铁材料");
        QString description;
        double densityKgPerMm3  = 7.85e-6;                    // 密度 kg/mm³
        double youngModulusMPa  = 206000.0;                   // 弹性模量 MPa
        double poissonRatio     = 0.30;                       // 泊松比
        double yieldStrengthMPa = 235.0;                      // 屈服强度 MPa
        double materialDamping  = 0.02;                       // 结构材料阻尼系数
        bool fromCadExplicit    = false;                      // true 表示直接从 CAD 属性或显式指派得到
    };

    struct ImportedCadJointConstraint
    {
        QString name;
        QString motionJointType; // Revolute / Prismatic / Cylindrical / Spherical / Planar / Fixed / Screw / Universal / Gear
        uint32_t actionNodeId = 0;
        uint32_t baseNodeId   = 0; // 0 表示直接相对大地机架约束
        QVector3D worldOrigin{0.0f, 0.0f, 0.0f};
        QVector3D worldAxis{0.0f, 0.0f, 1.0f};
        double pitchOrRatio   = 1.0; // 螺旋副导程 mm 或 齿轮副传动比
        bool explicitFromCad  = false;
    };

    struct CadImportReport
    {
        QString sourceFilePath;
        QString detectedCadSystem;
        int importedSubAssemblyCount        = 0;
        int importedPartCount               = 0;
        int importedExplicitMaterialCount   = 0;
        int importedExplicitConstraintCount = 0;
        int inferredConstraintCount         = 0;
        std::vector<uint32_t> groundedNodeIds;
        std::vector<ImportedCadJointConstraint> jointConstraints;
    };
} // namespace MxGeo
