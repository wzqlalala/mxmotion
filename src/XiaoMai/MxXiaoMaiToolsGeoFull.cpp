#include "XiaoMai/MxXiaoMaiToolEngine.h"

#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "MeshKernel/MxMeshEngine.h"
#include "MeshWorkbench/MxMeshWorkbench.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "SketchWorkbench/MxSketchWorkbench.h"
#include "UiShell/MxMainWindow.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVector2D>
#include <QVector3D>

#include <algorithm>
#include <cmath>

namespace MxXiaoMai
{
    namespace
    {
        QJsonObject okRes(const QJsonValue& data = QJsonObject())
        {
            return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("data"), data}};
        }

        QJsonObject errRes(const QString& msg)
        {
            return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), msg}};
        }

        QJsonObject pStr(const QString& d)  { return {{QStringLiteral("type"), QStringLiteral("string")},  {QStringLiteral("description"), d}}; }
        QJsonObject pNum(const QString& d)  { return {{QStringLiteral("type"), QStringLiteral("number")},  {QStringLiteral("description"), d}}; }
        QJsonObject pInt(const QString& d)  { return {{QStringLiteral("type"), QStringLiteral("integer")}, {QStringLiteral("description"), d}}; }
        QJsonObject pBool(const QString& d) { return {{QStringLiteral("type"), QStringLiteral("boolean")}, {QStringLiteral("description"), d}}; }
        QJsonObject pArr(const QString& d, const QString& itemType = QStringLiteral("number"))
        {
            return {
                {QStringLiteral("type"), QStringLiteral("array")},
                {QStringLiteral("description"), d},
                {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), itemType}}}
            };
        }

        QJsonObject makeSchema(const QString& name,
                               const QString& desc,
                               const QJsonObject& props = QJsonObject(),
                               const QStringList& req = {})
        {
            QJsonObject params{{QStringLiteral("type"), QStringLiteral("object")}, {QStringLiteral("properties"), props}};
            if (!req.isEmpty())
                params.insert(QStringLiteral("required"), QJsonArray::fromStringList(req));
            return {
                {QStringLiteral("type"), QStringLiteral("function")},
                {QStringLiteral("function"), QJsonObject{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("description"), desc},
                    {QStringLiteral("parameters"), params}
                }}
            };
        }

        QVector3D readVec3(const QJsonValue& v, const QVector3D& fb = QVector3D(0, 0, 0))
        {
            if (v.isArray())
            {
                const auto a = v.toArray();
                if (a.size() >= 3)
                    return QVector3D(static_cast<float>(a[0].toDouble()),
                                     static_cast<float>(a[1].toDouble()),
                                     static_cast<float>(a[2].toDouble()));
            }
            if (v.isObject())
            {
                const auto o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fb.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fb.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fb.z())));
            }
            return fb;
        }

        QVector2D readVec2(const QJsonValue& v, const QVector2D& fb = QVector2D(0, 0))
        {
            if (v.isArray())
            {
                const auto a = v.toArray();
                if (a.size() >= 2)
                    return QVector2D(static_cast<float>(a[0].toDouble()), static_cast<float>(a[1].toDouble()));
            }
            if (v.isObject())
            {
                const auto o = v.toObject();
                return QVector2D(static_cast<float>(o.value(QStringLiteral("u")).toDouble(o.value(QStringLiteral("x")).toDouble(fb.x()))),
                                 static_cast<float>(o.value(QStringLiteral("v")).toDouble(o.value(QStringLiteral("y")).toDouble(fb.y()))));
            }
            return fb;
        }

        QJsonArray vec3Arr(const QVector3D& v)
        {
            return QJsonArray{static_cast<double>(v.x()), static_cast<double>(v.y()), static_cast<double>(v.z())};
        }

        std::vector<uint32_t> readUintVec(const QJsonValue& v)
        {
            std::vector<uint32_t> out;
            for (const auto& iv : v.toArray())
            {
                const int n = iv.toInt(0);
                if (n > 0) out.push_back(static_cast<uint32_t>(n));
            }
            return out;
        }

        uint32_t resolveLeafNode(const MxGeo::MxAssemblyDocument& doc, int rawId)
        {
            if (rawId > 0)
            {
                const uint32_t nid = static_cast<uint32_t>(rawId);
                if (const auto* n = doc.node(nid); n && !n->isSubAssembly && n->protoId != 0)
                    return nid;
            }
            uint32_t last = 0;
            for (const auto& n : doc.nodes())
            {
                if (!n.isSubAssembly && n.protoId != 0 && doc.isNodeEffectivelyVisible(n.nodeId))
                    last = n.nodeId;
            }
            return last;
        }

        MxGeo::FeatureBoolMode parseBoolMode(const QString& s)
        {
            const QString k = s.trimmed().toLower();
            if (k == QLatin1String("unite") || k == QLatin1String("fuse")) return MxGeo::FeatureBoolMode::Unite;
            if (k == QLatin1String("subtract") || k == QLatin1String("cut")) return MxGeo::FeatureBoolMode::Subtract;
            if (k == QLatin1String("intersect") || k == QLatin1String("common")) return MxGeo::FeatureBoolMode::Intersect;
            return MxGeo::FeatureBoolMode::CreateNew;
        }

        QString featureKindName(MxGeo::AnalyticFeatureMeta::FeatureKind k)
        {
            using K = MxGeo::AnalyticFeatureMeta::FeatureKind;
            switch (k)
            {
            case K::Plane:      return QStringLiteral("Plane");
            case K::Cylinder:   return QStringLiteral("Cylinder");
            case K::Cone:       return QStringLiteral("Cone");
            case K::Sphere:     return QStringLiteral("Sphere");
            case K::Torus:      return QStringLiteral("Torus");
            case K::LineEdge:   return QStringLiteral("LineEdge");
            case K::CircleEdge: return QStringLiteral("CircleEdge");
            default:            return QStringLiteral("Other");
            }
        }
    } // namespace

    void MxXiaoMaiToolEngine::registerGeoFullCoverageTools()
    {
        auto reg = [this](const QString& domain,
                          const QString& name,
                          const QString& summary,
                          const QJsonObject& props = QJsonObject(),
                          const QStringList& req = {}) {
            ToolCatalogEntry e;
            e.domain  = domain;
            e.name    = name;
            e.summary = summary;
            e.schema  = makeSchema(name, summary, props, req);
            m_catalog.push_back(std::move(e));
        };

        const QString dGeo = QStringLiteral("几何造型");
        const QString dSk  = QStringLiteral("参数草图");
        const QString dMsh = QStringLiteral("有限元网格");

        // 1. 独立基准构造
        reg(dGeo, QStringLiteral("geo_create_datum"),
            QStringLiteral("构造或管理空间独立基准图元：DatumPlane 偏置或中分或成角或三点或法面、DatumAxis 圆柱轴或两点或两面交线或点向、DatumCsys 基准坐标系，以及 List、Delete、SetVisible"),
            QJsonObject{
                {QStringLiteral("action"),   pStr(QStringLiteral("DatumPlane | DatumAxis | DatumCsys | List | Delete | SetVisible"))},
                {QStringLiteral("method"),   pStr(QStringLiteral("Plane: OffsetFromPlane|BisectorTwoFaces|AngleAroundEdge|ThreePoints|NormalToCurve; Axis: InferredCylinderAxis|TwoPoints|TwoPlanesIntersection|PointAndDirection"))},
                {QStringLiteral("p1"),       pArr(QStringLiteral("基准点 1 或原点 x,y,z / mm"))},
                {QStringLiteral("n1OrP2"),   pArr(QStringLiteral("法向 1 或方向 1 或点 2 x,y,z"))},
                {QStringLiteral("p2OrP3"),   pArr(QStringLiteral("点 2 或点 3 x,y,z"))},
                {QStringLiteral("n2OrDir"),  pArr(QStringLiteral("法向 2 或旋转边方向或 Z 轴 x,y,z"))},
                {QStringLiteral("offsetMm"), pNum(QStringLiteral("偏置距离 / mm"))},
                {QStringLiteral("angleDeg"), pNum(QStringLiteral("角度 / °"))},
                {QStringLiteral("datumId"),  pInt(QStringLiteral("Delete 或 SetVisible 时的基准 ID"))},
                {QStringLiteral("visible"),  pBool(QStringLiteral("SetVisible 时的显隐状态"))},
                {QStringLiteral("name"),     pStr(QStringLiteral("基准名称"))}
            },
            {QStringLiteral("action")});

        // 2. 零件拓扑检视、原位重参、装配树结构编辑、拆分体与缝合修复
        reg(dGeo, QStringLiteral("geo_edit_or_delete_part"),
            QStringLiteral("零件与装配树全操作：ListTopology 列出零件面边解析拓扑编号、UpdatePrimitive 基本体原位重参、DeletePart 删除零件或子装配、CreateSubAssembly、ReparentNode、Isolate、ShowAll、HealAndSew 缝合修复、SplitBody 平面拆分体"),
            QJsonObject{
                {QStringLiteral("action"),      pStr(QStringLiteral("ListTopology | UpdatePrimitive | DeletePart | CreateSubAssembly | ReparentNode | Isolate | ShowAll | HealAndSew | SplitBody"))},
                {QStringLiteral("nodeId"),      pInt(QStringLiteral("目标零件或子装配 nodeId，0 表示最新零件"))},
                {QStringLiteral("parentId"),    pInt(QStringLiteral("CreateSubAssembly 或 ReparentNode 目标父节点 ID"))},
                {QStringLiteral("p1"),          pNum(QStringLiteral("UpdatePrimitive 新 p1 / mm"))},
                {QStringLiteral("p2"),          pNum(QStringLiteral("UpdatePrimitive 新 p2 / mm"))},
                {QStringLiteral("p3"),          pNum(QStringLiteral("UpdatePrimitive 新 p3 / mm"))},
                {QStringLiteral("planeOrigin"), pArr(QStringLiteral("SplitBody 剖切平面原点 x,y,z / mm"))},
                {QStringLiteral("planeNormal"), pArr(QStringLiteral("SplitBody 剖切平面法向 nx,ny,nz"))},
                {QStringLiteral("toleranceMm"), pNum(QStringLiteral("HealAndSew 缝合容差 / mm，默认 0.01"))},
                {QStringLiteral("name"),        pStr(QStringLiteral("CreateSubAssembly 名称"))}
            },
            {QStringLiteral("action")});

        // 3. 扫掠与多截面放样造型
        reg(dGeo, QStringLiteral("geo_sweep_and_loft"),
            QStringLiteral("高阶扫掠与放样造型：LoftSections 多草图多截面直纹或光顺放样、SweptSection 沿三维引导线扫掠截面并支持扭转角与末端缩放、TubeAlongEdges 沿实体拓扑边扫掠空心或实心管"),
            QJsonObject{
                {QStringLiteral("mode"),          pStr(QStringLiteral("LoftSections | SweptSection | TubeAlongEdges"))},
                {QStringLiteral("sketchIndices"), pArr(QStringLiteral("LoftSections 截面草图索引数组"), QStringLiteral("integer"))},
                {QStringLiteral("sectionSketch"), pInt(QStringLiteral("SweptSection 截面草图索引"))},
                {QStringLiteral("spineSketch"),   pInt(QStringLiteral("SweptSection 引导路径草图索引"))},
                {QStringLiteral("pathNodeId"),    pInt(QStringLiteral("TubeAlongEdges 路径所在零件 nodeId"))},
                {QStringLiteral("edgeIds"),       pArr(QStringLiteral("TubeAlongEdges 1-based 边序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("outerDiameter"), pNum(QStringLiteral("TubeAlongEdges 外径 / mm"))},
                {QStringLiteral("innerDiameter"), pNum(QStringLiteral("TubeAlongEdges 内径 / mm，0 为实心"))},
                {QStringLiteral("ruled"),         pBool(QStringLiteral("LoftSections 是否直纹放样，默认 false"))},
                {QStringLiteral("twistDeg"),      pNum(QStringLiteral("SweptSection 扭转角 / °"))},
                {QStringLiteral("endScale"),      pNum(QStringLiteral("SweptSection 末端缩放比例，默认 1.0"))},
                {QStringLiteral("makeSolid"),     pBool(QStringLiteral("是否封闭成实体，默认 true"))},
                {QStringLiteral("boolMode"),      pStr(QStringLiteral("CreateNew | Unite | Subtract | Intersect"))},
                {QStringLiteral("targetNodeId"),  pInt(QStringLiteral("布尔目标零件 nodeId"))},
                {QStringLiteral("name"),          pStr(QStringLiteral("特征或零件名称"))}
            },
            {QStringLiteral("mode")});

        // 4. 自由曲面与片体修剪/延伸
        reg(dGeo, QStringLiteral("geo_freeform_surface"),
            QStringLiteral("自由曲面片体造型与修剪：BoundedPatch 有界补片曲面并支持 G1 相切、BridgeSurface 双边桥接过渡曲面、ExtendSheet 延伸片体、TrimBodyOrSheet 平面或刀具片体修剪体"),
            QJsonObject{
                {QStringLiteral("action"),          pStr(QStringLiteral("BoundedPatch | BridgeSurface | ExtendSheet | TrimBodyOrSheet"))},
                {QStringLiteral("nodeId"),          pInt(QStringLiteral("目标零件 nodeId"))},
                {QStringLiteral("edgeIds"),         pArr(QStringLiteral("BoundedPatch 边界 1-based 边序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("faceIds"),         pArr(QStringLiteral("支撑面或 ExtendSheet 面序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("nodeA"),           pInt(QStringLiteral("BridgeSurface 边 A 所在零件 nodeId"))},
                {QStringLiteral("edgeA"),           pInt(QStringLiteral("BridgeSurface 边 A 序号"))},
                {QStringLiteral("faceA"),           pInt(QStringLiteral("BridgeSurface 支撑面 A 序号"))},
                {QStringLiteral("nodeB"),           pInt(QStringLiteral("BridgeSurface 边 B 所在零件 nodeId"))},
                {QStringLiteral("edgeB"),           pInt(QStringLiteral("BridgeSurface 边 B 序号"))},
                {QStringLiteral("faceB"),           pInt(QStringLiteral("BridgeSurface 支撑面 B 序号"))},
                {QStringLiteral("tangentG1"),       pBool(QStringLiteral("是否启用 G1 相切连续，默认 true"))},
                {QStringLiteral("tangentMag"),      pNum(QStringLiteral("桥接切矢幅值，默认 1.0"))},
                {QStringLiteral("extensionMm"),     pNum(QStringLiteral("ExtendSheet 延伸长度 / mm"))},
                {QStringLiteral("planeOrigin"),     pArr(QStringLiteral("TrimBodyOrSheet 修剪平面原点 x,y,z"))},
                {QStringLiteral("planeNormal"),     pArr(QStringLiteral("TrimBodyOrSheet 修剪平面法向 nx,ny,nz"))},
                {QStringLiteral("cutterSheetNode"), pInt(QStringLiteral("TrimBodyOrSheet 可选刀具片体零件 nodeId"))},
                {QStringLiteral("reverseKeep"),     pBool(QStringLiteral("是否反转保留侧，默认 false"))},
                {QStringLiteral("name"),            pStr(QStringLiteral("曲面或特征名称"))}
            },
            {QStringLiteral("action")});

        // 5. 高阶机械细节特征
        reg(dGeo, QStringLiteral("geo_advanced_detail_feature"),
            QStringLiteral("高阶机械细节特征：VarRadiusBlend 变半径倒圆、FaceBlend 双面倒圆、AdvancedChamfer 双距或距角倒斜角、DraftFaces 面拔模、OffsetThicken 偏置加厚、Rib 草图加强筋、Thread 三维螺旋真螺纹"),
            QJsonObject{
                {QStringLiteral("feature"),      pStr(QStringLiteral("VarRadiusBlend | FaceBlend | AdvancedChamfer | DraftFaces | OffsetThicken | Rib | Thread"))},
                {QStringLiteral("nodeId"),       pInt(QStringLiteral("目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("edgeIds"),      pArr(QStringLiteral("1-based 边序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("faceIds"),      pArr(QStringLiteral("1-based 面序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("faceA"),        pInt(QStringLiteral("FaceBlend 面 A 序号"))},
                {QStringLiteral("faceB"),        pInt(QStringLiteral("FaceBlend 面 B 序号"))},
                {QStringLiteral("cylinderFace"), pInt(QStringLiteral("Thread 目标圆柱面 1-based 序号，0 自动选首个圆柱面"))},
                {QStringLiteral("radiusStart"),  pNum(QStringLiteral("VarRadiusBlend 起点半径或 FaceBlend 半径 / mm"))},
                {QStringLiteral("radiusMid"),    pNum(QStringLiteral("VarRadiusBlend 中点半径 / mm，大于 0 生效"))},
                {QStringLiteral("radiusEnd"),    pNum(QStringLiteral("VarRadiusBlend 终点半径 / mm"))},
                {QStringLiteral("chamferMode"),  pStr(QStringLiteral("Symmetric | TwoDistances | OffsetAndAngle"))},
                {QStringLiteral("dist1Mm"),      pNum(QStringLiteral("倒角距离 1 或偏置加厚厚度或加强筋壁厚 / mm"))},
                {QStringLiteral("dist2OrAngle"), pNum(QStringLiteral("倒角距离 2 / mm 或倒角与拔模角度 / °"))},
                {QStringLiteral("pullDir"),      pArr(QStringLiteral("DraftFaces 拔模方向或 Rib 延伸方向 x,y,z"))},
                {QStringLiteral("neutralPoint"), pArr(QStringLiteral("DraftFaces 中性点 x,y,z / mm"))},
                {QStringLiteral("sketchIndex"),  pInt(QStringLiteral("Rib 轮廓草图索引，-1 表示最新草图"))},
                {QStringLiteral("pitchMm"),      pNum(QStringLiteral("Thread 螺距 / mm，小于等于 0 按标准粗牙自动推荐"))},
                {QStringLiteral("lengthMm"),     pNum(QStringLiteral("Thread 螺纹有效长度 / mm"))},
                {QStringLiteral("leftHand"),     pBool(QStringLiteral("Thread 是否左旋螺纹，默认 false"))}
            },
            {QStringLiteral("feature")});

        // 6. 无历史同步直接建模
        reg(dGeo, QStringLiteral("geo_sync_direct_modeling"),
            QStringLiteral("无历史同步直接建模：PullFace 推拉偏置指定面、DeleteFaceHeal 删除倒角或孔面并自动愈合、ResizeHole 直接修改圆柱孔径"),
            QJsonObject{
                {QStringLiteral("action"),        pStr(QStringLiteral("PullFace | DeleteFaceHeal | ResizeHole"))},
                {QStringLiteral("nodeId"),        pInt(QStringLiteral("目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("faceIds"),       pArr(QStringLiteral("目标 1-based 面序号数组，ResizeHole 留空自动选首个内孔圆柱面"), QStringLiteral("integer"))},
                {QStringLiteral("distanceMm"),    pNum(QStringLiteral("PullFace 有符号推拉距离 / mm"))},
                {QStringLiteral("direction"),     pArr(QStringLiteral("PullFace 可选自定义推拉方向 x,y,z"))},
                {QStringLiteral("newDiameterMm"), pNum(QStringLiteral("ResizeHole 新孔径 / mm"))}
            },
            {QStringLiteral("action")});

        // 7. 三维装配配合约束定位器
        reg(dGeo, QStringLiteral("geo_assembly_mate"),
            QStringLiteral("三维装配配合约束定位器：Add 支持 Concentric 同轴、TouchAlign 接触贴合、DistanceOffset 距离偏置、Parallel 平行、Perpendicular 垂直、Angle 角度、FixComponent 固定，以及 List、Remove、Suppress、SolveAll"),
            QJsonObject{
                {QStringLiteral("action"),        pStr(QStringLiteral("Add | List | Remove | Suppress | SolveAll"))},
                {QStringLiteral("kind"),          pStr(QStringLiteral("Concentric | TouchAlign | DistanceOffset | Parallel | Perpendicular | Angle | FixComponent"))},
                {QStringLiteral("movingNodeId"),  pInt(QStringLiteral("被移动定位零件 nodeId"))},
                {QStringLiteral("movingFaceId"),  pInt(QStringLiteral("被移动零件 1-based 面序号，默认 1"))},
                {QStringLiteral("refNodeId"),     pInt(QStringLiteral("参考零件 nodeId，0 表示参考独立基准"))},
                {QStringLiteral("refFaceId"),     pInt(QStringLiteral("参考零件 1-based 面序号，默认 1"))},
                {QStringLiteral("refDatumId"),    pInt(QStringLiteral("可选参考独立基准 ID"))},
                {QStringLiteral("offsetOrAngle"), pNum(QStringLiteral("偏置距离 / mm 或夹角 / °"))},
                {QStringLiteral("flipAlignment"), pBool(QStringLiteral("是否反向对齐，默认 false"))},
                {QStringLiteral("mateId"),        pInt(QStringLiteral("Remove 或 Suppress 配合 ID"))},
                {QStringLiteral("suppressed"),    pBool(QStringLiteral("Suppress 状态"))}
            },
            {QStringLiteral("action")});

        // 8. 参数化特征历史时间线管理
        reg(dGeo, QStringLiteral("geo_feature_timeline"),
            QStringLiteral("参数化零件特征历史树管理：List 列出零件特征历史、Suppress 抑制或解除抑制并重算、Rollback 回滚至前 N 个特征、DeleteFeature 删除特征并重算、Replay 全量重算"),
            QJsonObject{
                {QStringLiteral("action"),      pStr(QStringLiteral("List | Suppress | Rollback | DeleteFeature | Replay"))},
                {QStringLiteral("nodeId"),      pInt(QStringLiteral("零件 nodeId"))},
                {QStringLiteral("featureId"),   pInt(QStringLiteral("Suppress 或 DeleteFeature 特征 ID"))},
                {QStringLiteral("suppressed"),  pBool(QStringLiteral("是否抑制"))},
                {QStringLiteral("activeCount"), pInt(QStringLiteral("Rollback 保留前 N 个特征"))}
            },
            {QStringLiteral("action")});

        // 9. 参数草图高级编辑、显式 GCS 约束与面贴合/3D 草图
        reg(dSk, QStringLiteral("sketch_edit_and_constrain"),
            QStringLiteral("参数草图全功能编辑与显式几何约束：ListSketches、CreateOnFace 实体平面建草图、Create3D 三维空间草图、AddCurve 圆弧椭圆样条、AddConstraint 几何与尺寸约束求解、Offset 偏置、Mirror 镜像、PatternLinear 与 PatternCircular 草图阵列、FilletCorner 与 ChamferCorner 拐角修饰、QuickTrim 快速修剪、ProjectBRep 投影外部边面、DeleteSketch"),
            QJsonObject{
                {QStringLiteral("action"),         pStr(QStringLiteral("ListSketches | CreateOnFace | Create3D | AddCurve | AddConstraint | Offset | Mirror | PatternLinear | PatternCircular | FilletCorner | ChamferCorner | QuickTrim | ProjectBRep | DeleteSketch"))},
                {QStringLiteral("sketchIndex"),    pInt(QStringLiteral("草图索引，-1 表示最新草图"))},
                {QStringLiteral("nodeId"),         pInt(QStringLiteral("CreateOnFace 或 ProjectBRep 目标零件 nodeId"))},
                {QStringLiteral("faceOrEdgeId"),   pInt(QStringLiteral("1-based 面或边序号"))},
                {QStringLiteral("topoKind"),       pStr(QStringLiteral("Face | Edge | Vertex，默认 Face"))},
                {QStringLiteral("curveType"),      pStr(QStringLiteral("Arc | Ellipse | Spline | Line | Circle"))},
                {QStringLiteral("center"),         pArr(QStringLiteral("圆心或椭圆心 u,v / mm"))},
                {QStringLiteral("p1"),             pArr(QStringLiteral("点 1 u,v 或三维起点"))},
                {QStringLiteral("p2"),             pArr(QStringLiteral("点 2 u,v"))},
                {QStringLiteral("points"),         pArr(QStringLiteral("样条或三维折线控制点坐标数组"), QStringLiteral("array"))},
                {QStringLiteral("radius"),         pNum(QStringLiteral("半径或椭圆长半轴或倒圆半径 / mm"))},
                {QStringLiteral("minorRadius"),    pNum(QStringLiteral("椭圆短半轴或倒角第二距离 / mm"))},
                {QStringLiteral("startDeg"),       pNum(QStringLiteral("圆弧起始角 / °"))},
                {QStringLiteral("endDeg"),         pNum(QStringLiteral("圆弧终止角 / °"))},
                {QStringLiteral("constraintKind"), pStr(QStringLiteral("Coincident|PointOnCurve|Midpoint|Horizontal2D|Vertical2D|Parallel|Perpendicular|Tangent|Concentric|Collinear|Equal|Symmetric|Fixed|Distance|Radius|Diameter|Angle"))},
                {QStringLiteral("entityA"),        pInt(QStringLiteral("图元 A 的 EntityId"))},
                {QStringLiteral("entityB"),        pInt(QStringLiteral("图元 B 的 EntityId"))},
                {QStringLiteral("entityC"),        pInt(QStringLiteral("对称轴线等第三图元 EntityId"))},
                {QStringLiteral("entityIds"),      pArr(QStringLiteral("Offset、Mirror 或 Pattern 源图元 ID 数组"), QStringLiteral("integer"))},
                {QStringLiteral("value"),          pNum(QStringLiteral("尺寸值、偏置距离或间距 / mm 或 °"))},
                {QStringLiteral("count"),          pInt(QStringLiteral("阵列数量"))},
                {QStringLiteral("countV"),         pInt(QStringLiteral("线性阵列第二方向数量，默认 1"))},
                {QStringLiteral("pitchV"),         pNum(QStringLiteral("线性阵列第二方向间距 / mm"))},
                {QStringLiteral("spanDeg"),        pNum(QStringLiteral("圆周阵列跨度角 / °，默认 360"))},
                {QStringLiteral("name"),           pStr(QStringLiteral("新建草图名称"))}
            },
            {QStringLiteral("action")});

        // 10. 有限元网格局部加密、质量自愈光顺与显示控制
        reg(dMsh, QStringLiteral("mesh_refine_and_quality"),
            QStringLiteral("有限元网格进阶控制：LocalRefine 对指定零件面局部加密重划、QualitySmooth 自动检测并光顺修复低质量四面体单元、SetDisplay 切换质量云图或网格边模式或缩进或显隐、ClearMeshes 清空网格"),
            QJsonObject{
                {QStringLiteral("action"),           pStr(QStringLiteral("LocalRefine | QualitySmooth | SetDisplay | ClearMeshes"))},
                {QStringLiteral("nodeId"),           pInt(QStringLiteral("目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("faceIds"),          pArr(QStringLiteral("LocalRefine 目标 1-based 面序号数组"), QStringLiteral("integer"))},
                {QStringLiteral("localSizeMm"),      pNum(QStringLiteral("LocalRefine 局部单元尺寸 / mm，默认 3.0"))},
                {QStringLiteral("qualityThreshold"), pNum(QStringLiteral("QualitySmooth 劣质单元阈值，默认 0.30"))},
                {QStringLiteral("qualityColor"),     pBool(QStringLiteral("SetDisplay 是否开启单元质量云图"))},
                {QStringLiteral("edgeMode"),         pStr(QStringLiteral("ElementAndFeature | FeatureOnly | NoEdges"))},
                {QStringLiteral("shrink"),           pBool(QStringLiteral("SetDisplay 是否开启单元缩进"))},
                {QStringLiteral("visible"),          pBool(QStringLiteral("SetDisplay 是否显示有限元网格"))}
            },
            {QStringLiteral("action")});
    }

    bool MxXiaoMaiToolEngine::tryExecuteGeoFullCoverageTool(const QString& toolName,
                                                            const QJsonObject& args,
                                                            bool* outMutated,
                                                            QString* outStepTrace,
                                                            QJsonObject& outResult)
    {
        auto& sess = m_mainWin->workspaceSession();
        auto& doc  = m_mainWin->assemblyDocument();
        auto* wb   = m_mainWin->motionWorkbench();

        auto markMutated = [&](const QString& label) {
            const SnapshotTier tier = MxXiaoMaiUndoAndAudit::tierForToolName(toolName);
            const QString script = MxXiaoMaiUndoAndAudit::formatToolCallScript(toolName, args);
            m_undoAudit.captureSnapshot(m_mainWin, tier, label, m_activeStageId, script, label);
            if (outMutated) *outMutated = true;
            if (outStepTrace && outStepTrace->isEmpty()) *outStepTrace = label;
        };

        // ==================== 1. geo_create_datum ====================
        if (toolName == QLatin1String("geo_create_datum"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("List"), Qt::CaseInsensitive) == 0)
            {
                QJsonArray arr;
                for (const auto& d : doc.datums())
                {
                    arr.push_back(QJsonObject{
                        {QStringLiteral("datumId"), static_cast<int>(d.datumId)},
                        {QStringLiteral("name"),    d.name},
                        {QStringLiteral("kind"),    d.kind == MxGeo::DatumKind::Plane ? QStringLiteral("Plane")
                                                   : (d.kind == MxGeo::DatumKind::Axis ? QStringLiteral("Axis") : QStringLiteral("Csys"))},
                        {QStringLiteral("origin"),  vec3Arr(d.originWorld)},
                        {QStringLiteral("normalOrAxis"), vec3Arr(d.normalOrAxis)},
                        {QStringLiteral("visible"), d.visible}
                    });
                }
                if (outStepTrace) *outStepTrace = QStringLiteral("列出空间基准图元 · %1 个").arg(arr.size());
                outResult = okRes(arr);
                return true;
            }
            if (act.compare(QLatin1String("Delete"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t did = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("datumId")).toInt()));
                markMutated(QStringLiteral("删除空间基准 #%1").arg(did));
                const bool ok = doc.removeDatumObject(did);
                syncCadAndViewportAfterEdit(0, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("deletedDatumId"), static_cast<int>(did)}})
                               : errRes(QStringLiteral("未找到基准 ID #%1").arg(did));
                return true;
            }
            if (act.compare(QLatin1String("SetVisible"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t did = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("datumId")).toInt()));
                const bool vis = args.value(QStringLiteral("visible")).toBool(true);
                const bool ok = doc.setDatumVisible(did, vis);
                syncCadAndViewportAfterEdit(0, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("datumId"), static_cast<int>(did)}, {QStringLiteral("visible"), vis}})
                               : errRes(QStringLiteral("未找到基准 ID #%1").arg(did));
                return true;
            }

            const QVector3D p1 = readVec3(args.value(QStringLiteral("p1")));
            const QVector3D n1 = readVec3(args.value(QStringLiteral("n1OrP2")), QVector3D(0, 0, 1));
            const QVector3D p2 = readVec3(args.value(QStringLiteral("p2OrP3")), QVector3D(1, 0, 0));
            const QVector3D n2 = readVec3(args.value(QStringLiteral("n2OrDir")), QVector3D(0, 1, 0));
            const QString nm   = args.value(QStringLiteral("name")).toString();

            MxGeo::DatumObject dObj;
            QString err;
            if (act.compare(QLatin1String("DatumAxis"), Qt::CaseInsensitive) == 0)
            {
                const QString ms = args.value(QStringLiteral("method")).toString(QStringLiteral("PointAndDirection")).toLower();
                auto method = MxGeo::DatumAxisMethod::PointAndDirection;
                if (ms.contains(QLatin1String("twopoint")))      method = MxGeo::DatumAxisMethod::TwoPoints;
                else if (ms.contains(QLatin1String("twoplane"))) method = MxGeo::DatumAxisMethod::TwoPlanesIntersection;
                else if (ms.contains(QLatin1String("cylinder"))) method = MxGeo::DatumAxisMethod::InferredCylinderAxis;
                if (!MxGeo::MxAssemblyDocument::computeDatumAxis(method, p1, n1, p2, n2, dObj, err))
                {
                    outResult = errRes(err.isEmpty() ? QStringLiteral("基准轴构造失败") : err);
                    return true;
                }
                if (!nm.isEmpty()) dObj.name = nm;
                markMutated(QStringLiteral("新建基准轴 %1").arg(dObj.name));
                const uint32_t id = doc.addDatumObject(dObj);
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("datumId"), static_cast<int>(id)}, {QStringLiteral("kind"), QStringLiteral("Axis")}, {QStringLiteral("origin"), vec3Arr(dObj.originWorld)}, {QStringLiteral("axis"), vec3Arr(dObj.normalOrAxis)}});
                return true;
            }
            if (act.compare(QLatin1String("DatumCsys"), Qt::CaseInsensitive) == 0)
            {
                const QVector3D xDir = readVec3(args.value(QStringLiteral("n1OrP2")), QVector3D(1, 0, 0));
                const QVector3D zDir = readVec3(args.value(QStringLiteral("n2OrDir")), QVector3D(0, 0, 1));
                dObj = MxGeo::MxAssemblyDocument::makeDatumCsys(p1, xDir, zDir, nm);
                markMutated(QStringLiteral("新建基准坐标系 %1").arg(dObj.name));
                const uint32_t id = doc.addDatumObject(dObj);
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("datumId"), static_cast<int>(id)}, {QStringLiteral("kind"), QStringLiteral("Csys")}, {QStringLiteral("origin"), vec3Arr(dObj.originWorld)}, {QStringLiteral("xAxis"), vec3Arr(dObj.xAxis)}, {QStringLiteral("zAxis"), vec3Arr(dObj.normalOrAxis)}});
                return true;
            }
            // Default: DatumPlane
            const QString ms = args.value(QStringLiteral("method")).toString(QStringLiteral("OffsetFromPlane")).toLower();
            auto method = MxGeo::DatumPlaneMethod::OffsetFromPlane;
            if (ms.contains(QLatin1String("bisect")))      method = MxGeo::DatumPlaneMethod::BisectorTwoFaces;
            else if (ms.contains(QLatin1String("angle")))  method = MxGeo::DatumPlaneMethod::AngleAroundEdge;
            else if (ms.contains(QLatin1String("three")))  method = MxGeo::DatumPlaneMethod::ThreePoints;
            else if (ms.contains(QLatin1String("normal"))) method = MxGeo::DatumPlaneMethod::NormalToCurve;
            if (!MxGeo::MxAssemblyDocument::computeDatumPlane(
                    method, p1, n1, p2, n2,
                    args.value(QStringLiteral("offsetMm")).toDouble(0.0),
                    args.value(QStringLiteral("angleDeg")).toDouble(0.0),
                    dObj, err))
            {
                outResult = errRes(err.isEmpty() ? QStringLiteral("基准平面构造失败") : err);
                return true;
            }
            if (!nm.isEmpty()) dObj.name = nm;
            markMutated(QStringLiteral("新建基准平面 %1").arg(dObj.name));
            const uint32_t id = doc.addDatumObject(dObj);
            syncCadAndViewportAfterEdit(0, false);
            outResult = okRes(QJsonObject{{QStringLiteral("datumId"), static_cast<int>(id)}, {QStringLiteral("kind"), QStringLiteral("Plane")}, {QStringLiteral("origin"), vec3Arr(dObj.originWorld)}, {QStringLiteral("normal"), vec3Arr(dObj.normalOrAxis)}});
            return true;
        }

        // ==================== 2. geo_edit_or_delete_part ====================
        if (toolName == QLatin1String("geo_edit_or_delete_part"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListTopology"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const auto* nd = doc.node(nid);
                const auto* pr = nd ? doc.prototype(nd->protoId) : nullptr;
                if (!pr) { outResult = errRes(QStringLiteral("未找到目标零件")); return true; }

                QJsonArray faces, edges;
                const int maxF = std::min<int>(static_cast<int>(pr->faceMeta.size()) - 1, 64);
                for (int fi = 1; fi <= maxF; ++fi)
                {
                    const auto& fm = pr->faceMeta[static_cast<std::size_t>(fi)];
                    faces.push_back(QJsonObject{
                        {QStringLiteral("faceId"), fi},
                        {QStringLiteral("kind"),   featureKindName(fm.kind)},
                        {QStringLiteral("origin"), vec3Arr(fm.origin)},
                        {QStringLiteral("axis"),   vec3Arr(fm.axis)},
                        {QStringLiteral("radius"), fm.radius},
                        {QStringLiteral("isInternalHole"), fm.isInternalHole}
                    });
                }
                const int maxE = std::min<int>(static_cast<int>(pr->edgeMeta.size()) - 1, 64);
                for (int ei = 1; ei <= maxE; ++ei)
                {
                    const auto& em = pr->edgeMeta[static_cast<std::size_t>(ei)];
                    edges.push_back(QJsonObject{
                        {QStringLiteral("edgeId"), ei},
                        {QStringLiteral("kind"),   featureKindName(em.kind)},
                        {QStringLiteral("origin"), vec3Arr(em.origin)},
                        {QStringLiteral("radius"), em.radius},
                        {QStringLiteral("length"), em.spanLength}
                    });
                }
                if (outStepTrace) *outStepTrace = QStringLiteral("查询零件 #%1 拓扑结构 · %2 面 / %3 边").arg(nid).arg(pr->faceMap.Extent()).arg(pr->edgeMap.Extent());
                outResult = okRes(QJsonObject{
                    {QStringLiteral("nodeId"), static_cast<int>(nid)},
                    {QStringLiteral("totalFaces"), pr->faceMap.Extent()},
                    {QStringLiteral("totalEdges"), pr->edgeMap.Extent()},
                    {QStringLiteral("faces"), faces},
                    {QStringLiteral("edges"), edges}
                });
                return true;
            }
            if (act.compare(QLatin1String("UpdatePrimitive"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const auto* nd = doc.node(nid);
                const auto* pr = nd ? doc.prototype(nd->protoId) : nullptr;
                if (!pr || pr->primitiveSpec.kind == MxGeo::PrimitiveKind::None)
                {
                    outResult = errRes(QStringLiteral("目标零件不是可原位重参的基本体"));
                    return true;
                }
                MxGeo::ParametricPrimitiveSpec spec = pr->primitiveSpec;
                if (args.contains(QStringLiteral("p1"))) spec.p1 = args.value(QStringLiteral("p1")).toDouble(spec.p1);
                if (args.contains(QStringLiteral("p2"))) spec.p2 = args.value(QStringLiteral("p2")).toDouble(spec.p2);
                if (args.contains(QStringLiteral("p3"))) spec.p3 = args.value(QStringLiteral("p3")).toDouble(spec.p3);
                markMutated(QStringLiteral("原位重参零件 #%1 · %2, %3, %4").arg(nid).arg(spec.p1).arg(spec.p2).arg(spec.p3));
                QString err;
                if (!doc.updatePrimitiveParameters(pr->protoId, spec, err))
                {
                    outResult = errRes(err);
                    return true;
                }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("p1"), spec.p1}, {QStringLiteral("p2"), spec.p2}, {QStringLiteral("p3"), spec.p3}});
                return true;
            }
            if (act.compare(QLatin1String("DeletePart"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0)));
                if (nid == 0 || !doc.node(nid)) { outResult = errRes(QStringLiteral("未找到待删除节点 #%1").arg(nid)); return true; }
                markMutated(QStringLiteral("删除装配节点 #%1").arg(nid));
                std::vector<uint32_t> removedIds, orphanProtos;
                const bool ok = doc.removeNodesAndSubtrees({nid}, &removedIds, &orphanProtos);
                if (ok && wb && !removedIds.empty())
                {
                    auto mdoc = wb->motionDocument();
                    if (MxMotionUi::MxMotionWorkbench::unbindRemovedAssemblyNodes(mdoc, removedIds))
                        wb->applyMotionDocumentDirect(mdoc);
                }
                syncCadAndViewportAfterEdit(0, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("removedCount"), static_cast<int>(removedIds.size())}})
                               : errRes(QStringLiteral("删除节点失败"));
                return true;
            }
            if (act.compare(QLatin1String("CreateSubAssembly"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t pid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("parentId")).toInt(static_cast<int>(doc.rootNodeId()))));
                const QString nm = args.value(QStringLiteral("name")).toString(QStringLiteral("新建子装配"));
                markMutated(QStringLiteral("新建子装配 %1").arg(nm));
                const uint32_t newId = doc.createSubAssembly(pid == 0 ? doc.rootNodeId() : pid, nm);
                syncCadAndViewportAfterEdit(0, false);
                outResult = (newId != 0) ? okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(newId)}, {QStringLiteral("name"), nm}})
                                         : errRes(QStringLiteral("新建子装配失败"));
                return true;
            }
            if (act.compare(QLatin1String("ReparentNode"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt()));
                const uint32_t pid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("parentId")).toInt(static_cast<int>(doc.rootNodeId()))));
                markMutated(QStringLiteral("调整节点 #%1 归属至 #%2").arg(nid).arg(pid));
                const bool ok = doc.reparentNode(nid, pid);
                syncCadAndViewportAfterEdit(nid, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("parentId"), static_cast<int>(pid)}})
                               : errRes(QStringLiteral("调整装配父节点失败"));
                return true;
            }
            if (act.compare(QLatin1String("Isolate"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                doc.isolateSubtree(nid);
                syncCadAndViewportAfterEdit(nid, true);
                outResult = okRes(QJsonObject{{QStringLiteral("isolatedNodeId"), static_cast<int>(nid)}});
                return true;
            }
            if (act.compare(QLatin1String("ShowAll"), Qt::CaseInsensitive) == 0)
            {
                doc.showAllNodes();
                syncCadAndViewportAfterEdit(0, true);
                outResult = okRes(QJsonObject{{QStringLiteral("shownAll"), true}});
                return true;
            }
            if (act.compare(QLatin1String("HealAndSew"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const double tol = std::max(1.0e-5, args.value(QStringLiteral("toleranceMm")).toDouble(0.01));
                markMutated(QStringLiteral("对零件 #%1 执行缝合修复 · 容差 %2 mm").arg(nid).arg(tol));
                QString err;
                const uint32_t newProto = doc.healAndSewShape(nid, tol, err);
                if (newProto == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("缝合修复失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("newProtoId"), static_cast<int>(newProto)}});
                return true;
            }
            if (act.compare(QLatin1String("SplitBody"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const QVector3D po = readVec3(args.value(QStringLiteral("planeOrigin")));
                const QVector3D pn = readVec3(args.value(QStringLiteral("planeNormal")), QVector3D(0, 0, 1));
                markMutated(QStringLiteral("使用基准平面拆分零件 #%1").arg(nid));
                QString err;
                const auto pieces = doc.applySplitBodyByPlane(nid, po, pn, err);
                if (pieces.empty()) { outResult = errRes(err.isEmpty() ? QStringLiteral("拆分体失败") : err); return true; }
                syncCadAndViewportAfterEdit(pieces.front(), true);
                QJsonArray ids;
                for (uint32_t p : pieces) ids.push_back(static_cast<int>(p));
                outResult = okRes(QJsonObject{{QStringLiteral("resultNodeIds"), ids}, {QStringLiteral("count"), ids.size()}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的 geo_edit_or_delete_part 动作：%1").arg(act));
            return true;
        }

        // ==================== 3. geo_sweep_and_loft ====================
        if (toolName == QLatin1String("geo_sweep_and_loft"))
        {
            const QString mode = args.value(QStringLiteral("mode")).toString();
            const auto boolMode = parseBoolMode(args.value(QStringLiteral("boolMode")).toString());
            const uint32_t targetId = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("targetNodeId")).toInt(0)));
            const QString featName = args.value(QStringLiteral("name")).toString(mode);
            QString err;
            uint32_t affected = 0;

            if (mode.compare(QLatin1String("LoftSections"), Qt::CaseInsensitive) == 0)
            {
                std::vector<TopoDS_Shape> secs;
                const auto idxArr = args.value(QStringLiteral("sketchIndices")).toArray();
                for (const auto& iv : idxArr)
                {
                    const int si = iv.toInt(-1);
                    if (si >= 0 && si < static_cast<int>(sess.sketches.size()) && sess.sketches[static_cast<std::size_t>(si)])
                    {
                        QString se;
                        TopoDS_Shape sh = sess.sketches[static_cast<std::size_t>(si)]->buildPlanarProfileFace(se);
                        if (sh.IsNull()) sh = sess.sketches[static_cast<std::size_t>(si)]->buildCurveWireWorld(se);
                        if (!sh.IsNull()) secs.push_back(sh);
                    }
                }
                if (secs.size() < 2) { outResult = errRes(QStringLiteral("放样至少需要 2 个有效草图截面索引")); return true; }
                markMutated(QStringLiteral("执行多截面放样特征 · %1 个截面").arg(secs.size()));
                const uint32_t pid = doc.applyLoftThroughSectionsFeature(
                    secs, args.value(QStringLiteral("ruled")).toBool(false), boolMode, targetId, featName, err, &affected);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("放样失败") : err); return true; }
                syncCadAndViewportAfterEdit(affected, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(affected)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (mode.compare(QLatin1String("SweptSection"), Qt::CaseInsensitive) == 0)
            {
                const int secIdx = args.value(QStringLiteral("sectionSketch")).toInt(0);
                const int spnIdx = args.value(QStringLiteral("spineSketch")).toInt(1);
                if (secIdx < 0 || secIdx >= static_cast<int>(sess.sketches.size()) ||
                    spnIdx < 0 || spnIdx >= static_cast<int>(sess.sketches.size()))
                {
                    outResult = errRes(QStringLiteral("sectionSketch 或 spineSketch 索引越界"));
                    return true;
                }
                MxGeo::SweptSectionSpec spec;
                QString se;
                spec.sectionWorldShape = sess.sketches[static_cast<std::size_t>(secIdx)]->buildPlanarProfileFace(se);
                if (spec.sectionWorldShape.IsNull())
                    spec.sectionWorldShape = sess.sketches[static_cast<std::size_t>(secIdx)]->buildCurveWireWorld(se);
                spec.spineWorldWire = sess.sketches[static_cast<std::size_t>(spnIdx)]->buildCurveWireWorld(se);
                spec.twistAngleDeg  = args.value(QStringLiteral("twistDeg")).toDouble(0.0);
                spec.endScaleFactor = args.value(QStringLiteral("endScale")).toDouble(1.0);
                spec.makeSolid      = args.value(QStringLiteral("makeSolid")).toBool(true);
                spec.boolModeRaw    = static_cast<uint8_t>(boolMode);
                spec.targetNodeId   = targetId;
                spec.featureName    = featName;

                markMutated(QStringLiteral("执行引导扫掠特征 %1").arg(featName));
                const uint32_t pid = doc.applySweptSectionFeature(spec, err, &affected);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("引导扫掠失败") : err); return true; }
                syncCadAndViewportAfterEdit(affected, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(affected)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (mode.compare(QLatin1String("TubeAlongEdges"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t pathNode = resolveLeafNode(doc, args.value(QStringLiteral("pathNodeId")).toInt(0));
                std::vector<uint32_t> eids = readUintVec(args.value(QStringLiteral("edgeIds")));
                if (eids.empty()) eids = {1};
                const double od = std::max(0.5, args.value(QStringLiteral("outerDiameter")).toDouble(8.0));
                const double id = std::clamp(args.value(QStringLiteral("innerDiameter")).toDouble(0.0), 0.0, od - 0.4);
                markMutated(QStringLiteral("沿零件 #%1 拓扑边扫掠管路 · 外径 %2 mm").arg(pathNode).arg(od));
                const uint32_t pid = doc.applyTubeAlongEdgesFeature(pathNode, eids, od, id, boolMode, targetId, featName, err, &affected);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("沿边管道扫掠失败") : err); return true; }
                syncCadAndViewportAfterEdit(affected, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(affected)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的扫掠/放样模式：%1").arg(mode));
            return true;
        }

        // ==================== 4. geo_freeform_surface ====================
        if (toolName == QLatin1String("geo_freeform_surface"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            QString err;
            uint32_t affected = 0;

            if (act.compare(QLatin1String("BoundedPatch"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                MxGeo::BoundedPatchSpec spec;
                spec.targetNodeId = nid;
                spec.tangentG1    = args.value(QStringLiteral("tangentG1")).toBool(true);
                spec.featureName  = args.value(QStringLiteral("name")).toString(QStringLiteral("有界补片曲面"));
                for (uint32_t eid : readUintVec(args.value(QStringLiteral("edgeIds"))))
                {
                    TopoDS_Shape es = doc.extractSubShapeInWorld(nid, MxGeo::TopoKind::Edge, eid, 0.0f);
                    if (!es.IsNull()) spec.boundaryWorldEdges.push_back(es);
                }
                for (uint32_t fid : readUintVec(args.value(QStringLiteral("faceIds"))))
                {
                    TopoDS_Shape fs = doc.extractSubShapeInWorld(nid, MxGeo::TopoKind::Face, fid, 0.0f);
                    if (!fs.IsNull()) spec.supportWorldFaces.push_back(fs);
                }
                markMutated(QStringLiteral("构造有界补片曲面 · %1 条边界边").arg(spec.boundaryWorldEdges.size()));
                const uint32_t pid = doc.applyBoundedPatchFeature(spec, err, &affected);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("有界补片曲面构造失败") : err); return true; }
                syncCadAndViewportAfterEdit(affected, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(affected)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (act.compare(QLatin1String("BridgeSurface"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nA = resolveLeafNode(doc, args.value(QStringLiteral("nodeA")).toInt(args.value(QStringLiteral("nodeId")).toInt(0)));
                const uint32_t nB = resolveLeafNode(doc, args.value(QStringLiteral("nodeB")).toInt(static_cast<int>(nA)));
                const uint32_t eA = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("edgeA")).toInt(1)));
                const uint32_t eB = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("edgeB")).toInt(2)));
                MxGeo::BridgeSurfaceSpec spec;
                spec.edgeWorldA = doc.extractSubShapeInWorld(nA, MxGeo::TopoKind::Edge, eA, 0.0f);
                spec.edgeWorldB = doc.extractSubShapeInWorld(nB, MxGeo::TopoKind::Edge, eB, 0.0f);
                if (args.value(QStringLiteral("faceA")).toInt(0) > 0)
                    spec.faceWorldA = doc.extractSubShapeInWorld(nA, MxGeo::TopoKind::Face, static_cast<uint32_t>(args.value(QStringLiteral("faceA")).toInt()), 0.0f);
                if (args.value(QStringLiteral("faceB")).toInt(0) > 0)
                    spec.faceWorldB = doc.extractSubShapeInWorld(nB, MxGeo::TopoKind::Face, static_cast<uint32_t>(args.value(QStringLiteral("faceB")).toInt()), 0.0f);
                spec.tangentG1 = args.value(QStringLiteral("tangentG1")).toBool(true);
                spec.tangentMagnitude = args.value(QStringLiteral("tangentMag")).toDouble(1.0);
                spec.featureName = args.value(QStringLiteral("name")).toString(QStringLiteral("桥接过渡曲面"));
                markMutated(QStringLiteral("构造双边桥接过渡曲面"));
                const uint32_t pid = doc.applyBridgeSurfaceFeature(spec, err, &affected);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("桥接曲面失败") : err); return true; }
                syncCadAndViewportAfterEdit(affected, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(affected)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (act.compare(QLatin1String("ExtendSheet"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                MxGeo::ExtendSheetSpec spec;
                spec.targetNodeId = nid;
                spec.faceOrEdgeSubIndices = readUintVec(args.value(QStringLiteral("faceIds")));
                if (spec.faceOrEdgeSubIndices.empty()) spec.faceOrEdgeSubIndices = readUintVec(args.value(QStringLiteral("edgeIds")));
                if (spec.faceOrEdgeSubIndices.empty()) spec.faceOrEdgeSubIndices = {1};
                spec.extensionLengthMm = std::max(0.5, args.value(QStringLiteral("extensionMm")).toDouble(12.0));
                markMutated(QStringLiteral("延伸片体 #%1 · %2 mm").arg(nid).arg(spec.extensionLengthMm));
                const uint32_t pid = doc.applyExtendSheetFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("延伸片体失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (act.compare(QLatin1String("TrimBodyOrSheet"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                MxGeo::TrimBodySpec spec;
                spec.targetNodeId      = nid;
                spec.planeOriginWorld  = readVec3(args.value(QStringLiteral("planeOrigin")));
                spec.planeNormalWorld  = readVec3(args.value(QStringLiteral("planeNormal")), QVector3D(0, 0, 1));
                spec.cutterSheetNodeId = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("cutterSheetNode")).toInt(0)));
                spec.reverseKeepSide   = args.value(QStringLiteral("reverseKeep")).toBool(false);
                markMutated(QStringLiteral("修剪实体/片体 #%1").arg(nid));
                const uint32_t pid = doc.applyTrimBodyOrSheetFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("修剪体失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, true);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的自由曲面动作：%1").arg(act));
            return true;
        }

        // ==================== 5. geo_advanced_detail_feature ====================
        if (toolName == QLatin1String("geo_advanced_detail_feature"))
        {
            const QString feat = args.value(QStringLiteral("feature")).toString();
            const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
            if (nid == 0) { outResult = errRes(QStringLiteral("未找到目标三维零件")); return true; }
            QString err;

            if (feat.compare(QLatin1String("VarRadiusBlend"), Qt::CaseInsensitive) == 0)
            {
                MxGeo::VarRadiusFilletSpec spec;
                spec.targetNodeId   = nid;
                spec.edgeSubIndices = readUintVec(args.value(QStringLiteral("edgeIds")));
                if (spec.edgeSubIndices.empty()) spec.edgeSubIndices = {1};
                spec.startRadiusMm  = std::max(0.2, args.value(QStringLiteral("radiusStart")).toDouble(2.0));
                spec.endRadiusMm    = std::max(0.2, args.value(QStringLiteral("radiusEnd")).toDouble(5.0));
                const double rMid   = args.value(QStringLiteral("radiusMid")).toDouble(0.0);
                spec.useMidRadius   = rMid > 0.1;
                spec.midRadiusMm    = rMid > 0.1 ? rMid : 0.5 * (spec.startRadiusMm + spec.endRadiusMm);
                markMutated(QStringLiteral("零件 #%1 变半径倒圆 R%2->R%3").arg(nid).arg(spec.startRadiusMm).arg(spec.endRadiusMm));
                const uint32_t pid = doc.applyVarRadiusFilletFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("变半径倒圆失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (feat.compare(QLatin1String("FaceBlend"), Qt::CaseInsensitive) == 0)
            {
                MxGeo::FaceBlendSpec spec;
                spec.targetNodeId  = nid;
                spec.faceASubIndex = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("faceA")).toInt(1)));
                spec.faceBSubIndex = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("faceB")).toInt(2)));
                spec.radiusMm      = std::max(0.2, args.value(QStringLiteral("radiusStart")).toDouble(3.0));
                markMutated(QStringLiteral("零件 #%1 双面倒圆 R%2").arg(nid).arg(spec.radiusMm));
                const uint32_t pid = doc.applyFaceBlendFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("双面倒圆失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (feat.compare(QLatin1String("AdvancedChamfer"), Qt::CaseInsensitive) == 0)
            {
                std::vector<uint32_t> eids = readUintVec(args.value(QStringLiteral("edgeIds")));
                if (eids.empty()) eids = {1};
                const QString cm = args.value(QStringLiteral("chamferMode")).toString(QStringLiteral("TwoDistances")).toLower();
                MxGeo::ChamferMode mode = MxGeo::ChamferMode::TwoDistances;
                if (cm.contains(QLatin1String("sym")))        mode = MxGeo::ChamferMode::Symmetric;
                else if (cm.contains(QLatin1String("angle"))) mode = MxGeo::ChamferMode::OffsetAndAngle;
                const double d1 = std::max(0.2, args.value(QStringLiteral("dist1Mm")).toDouble(2.0));
                const double d2 = std::max(0.2, args.value(QStringLiteral("dist2OrAngle")).toDouble(4.0));
                markMutated(QStringLiteral("零件 #%1 高级倒斜角 · %2, %3").arg(nid).arg(d1).arg(d2));
                const uint32_t pid = doc.applyAdvancedChamfer(nid, eids, mode, d1, d2, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("高级倒斜角失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (feat.compare(QLatin1String("DraftFaces"), Qt::CaseInsensitive) == 0)
            {
                std::vector<uint32_t> fids = readUintVec(args.value(QStringLiteral("faceIds")));
                const QVector3D pull = readVec3(args.value(QStringLiteral("pullDir")), QVector3D(0, 0, 1)).normalized();
                if (fids.empty())
                {
                    // 自动筛选垂直于拔模方向的侧面（平面法向与拔模方向夹角接近 90°）
                    if (const auto* nd = doc.node(nid))
                    {
                        if (const auto* pr = doc.prototype(nd->protoId))
                        {
                            for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
                            {
                                if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane &&
                                    std::abs(QVector3D::dotProduct(pr->faceMeta[fi].axis.normalized(), pull)) < 0.2f)
                                {
                                    fids.push_back(static_cast<uint32_t>(fi));
                                }
                            }
                        }
                    }
                }
                const QVector3D neutralPt = readVec3(args.value(QStringLiteral("neutralPoint")));
                const double ang = args.value(QStringLiteral("dist2OrAngle")).toDouble(3.0);
                markMutated(QStringLiteral("零件 #%1 侧面拔模 %2° · %3 面").arg(nid).arg(ang).arg(fids.size()));
                const uint32_t pid = doc.applyDraftFaces(nid, fids, pull, neutralPt, ang, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("面拔模失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}, {QStringLiteral("draftedFaces"), static_cast<int>(fids.size())}});
                return true;
            }
            if (feat.compare(QLatin1String("OffsetThicken"), Qt::CaseInsensitive) == 0)
            {
                const double th = args.value(QStringLiteral("dist1Mm")).toDouble(2.0);
                markMutated(QStringLiteral("零件 #%1 偏置/加厚 %2 mm").arg(nid).arg(th));
                const uint32_t pid = doc.applyOffsetOrThickenShape(nid, th, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("偏置加厚失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (feat.compare(QLatin1String("Rib"), Qt::CaseInsensitive) == 0)
            {
                int skIdx = args.value(QStringLiteral("sketchIndex")).toInt(-1);
                if (skIdx < 0) skIdx = static_cast<int>(sess.sketches.size()) - 1;
                if (skIdx < 0 || skIdx >= static_cast<int>(sess.sketches.size()) || !sess.sketches[static_cast<std::size_t>(skIdx)])
                {
                    outResult = errRes(QStringLiteral("加强筋需要有效草图轮廓，请先建草图"));
                    return true;
                }
                const auto& sk = *sess.sketches[static_cast<std::size_t>(skIdx)];
                MxGeo::RibFeatureSpec spec;
                spec.targetNodeId      = nid;
                spec.profileCurveWorld = sk.buildCurveWireWorld(err);
                spec.sketchOriginWorld = sk.sketchPlane().origin;
                spec.sketchNormalWorld = sk.sketchPlane().normal;
                spec.intoBodyDirWorld  = readVec3(args.value(QStringLiteral("pullDir")), QVector3D(0, 0, -1));
                spec.thicknessMm       = std::max(0.5, args.value(QStringLiteral("dist1Mm")).toDouble(4.0));
                spec.draftAngleDeg     = args.value(QStringLiteral("dist2OrAngle")).toDouble(0.0);
                markMutated(QStringLiteral("零件 #%1 新增加强筋 · 壁厚 %2 mm").arg(nid).arg(spec.thicknessMm));
                const uint32_t pid = doc.applyRibFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("加强筋构造失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (feat.compare(QLatin1String("Thread"), Qt::CaseInsensitive) == 0)
            {
                uint32_t cylFace = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("cylinderFace")).toInt(0)));
                double diamMm = 10.0;
                if (const auto* nd = doc.node(nid))
                {
                    if (const auto* pr = doc.prototype(nd->protoId))
                    {
                        if (cylFace == 0)
                        {
                            for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
                            {
                                if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                                {
                                    cylFace = static_cast<uint32_t>(fi);
                                    diamMm = pr->faceMeta[fi].radius * 2.0;
                                    break;
                                }
                            }
                        }
                        else if (cylFace < pr->faceMeta.size())
                        {
                            diamMm = std::max(2.0, pr->faceMeta[cylFace].radius * 2.0);
                        }
                    }
                }
                if (cylFace == 0) { outResult = errRes(QStringLiteral("目标零件未找到圆柱面用于构造螺纹")); return true; }
                MxGeo::ThreadFeatureSpec spec;
                spec.targetNodeId         = nid;
                spec.cylinderFaceSubIndex = cylFace;
                QString autoDesig;
                const double recPitch = MxGeo::MxAssemblyDocument::recommendedIsoCoarsePitchMm(diamMm, &autoDesig);
                spec.pitchMm        = args.value(QStringLiteral("pitchMm")).toDouble(0.0) > 0.1 ? args.value(QStringLiteral("pitchMm")).toDouble() : recPitch;
                spec.threadLengthMm = std::max(spec.pitchMm * 2.0, args.value(QStringLiteral("lengthMm")).toDouble(12.0));
                spec.leftHand       = args.value(QStringLiteral("leftHand")).toBool(false);
                spec.designation    = autoDesig.isEmpty() ? QStringLiteral("M%1×%2").arg(diamMm, 0, 'f', 1).arg(spec.pitchMm, 0, 'f', 2) : autoDesig;
                markMutated(QStringLiteral("零件 #%1 圆柱面 #%2 构造三维螺旋真螺纹 %3").arg(nid).arg(cylFace).arg(spec.designation));
                const uint32_t pid = doc.applyThreadFeature(spec, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("三维螺旋螺纹构造失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}, {QStringLiteral("designation"), spec.designation}, {QStringLiteral("pitchMm"), spec.pitchMm}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的高阶细节特征：%1").arg(feat));
            return true;
        }

        // ==================== 6. geo_sync_direct_modeling ====================
        if (toolName == QLatin1String("geo_sync_direct_modeling"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
            if (nid == 0) { outResult = errRes(QStringLiteral("未找到目标三维零件")); return true; }
            std::vector<uint32_t> fids = readUintVec(args.value(QStringLiteral("faceIds")));
            QString err;

            if (act.compare(QLatin1String("PullFace"), Qt::CaseInsensitive) == 0)
            {
                if (fids.empty()) fids = {1};
                const double dist = args.value(QStringLiteral("distanceMm")).toDouble(5.0);
                const QVector3D customDir = args.contains(QStringLiteral("direction")) ? readVec3(args.value(QStringLiteral("direction"))) : QVector3D(0, 0, 0);
                markMutated(QStringLiteral("同步建模推拉面 · 零件 #%1 · %2 mm").arg(nid).arg(dist));
                const uint32_t pid = doc.applySyncPullOrOffsetFaces(nid, fids, dist, customDir, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("推拉面失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (act.compare(QLatin1String("DeleteFaceHeal"), Qt::CaseInsensitive) == 0)
            {
                if (fids.empty()) { outResult = errRes(QStringLiteral("请通过 faceIds 指定要删除并愈合的面序号")); return true; }
                markMutated(QStringLiteral("同步建模删除面并愈合 · 零件 #%1 · %2 面").arg(nid).arg(fids.size()));
                const uint32_t pid = doc.applySyncDeleteFacesAndHeal(nid, fids, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("删除面愈合失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}});
                return true;
            }
            if (act.compare(QLatin1String("ResizeHole"), Qt::CaseInsensitive) == 0)
            {
                if (fids.empty())
                {
                    if (const auto* nd = doc.node(nid))
                    {
                        if (const auto* pr = doc.prototype(nd->protoId))
                        {
                            for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
                            {
                                if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder && pr->faceMeta[fi].isInternalHole)
                                {
                                    fids.push_back(static_cast<uint32_t>(fi));
                                    break;
                                }
                            }
                        }
                    }
                }
                if (fids.empty()) { outResult = errRes(QStringLiteral("未找到可调整孔径的圆柱孔面")); return true; }
                const double newD = std::max(0.5, args.value(QStringLiteral("newDiameterMm")).toDouble(12.0));
                markMutated(QStringLiteral("同步建模调整零件 #%1 孔径至 Φ%2 mm").arg(nid).arg(newD));
                const uint32_t pid = doc.applySyncResizeHole(nid, fids, newD, err);
                if (pid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("调整孔径失败") : err); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("protoId"), static_cast<int>(pid)}, {QStringLiteral("newDiameterMm"), newD}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的同步建模动作：%1").arg(act));
            return true;
        }

        // ==================== 7. geo_assembly_mate ====================
        if (toolName == QLatin1String("geo_assembly_mate"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("List"), Qt::CaseInsensitive) == 0)
            {
                QJsonArray arr;
                for (const auto& m : doc.assemblyMates())
                {
                    arr.push_back(QJsonObject{
                        {QStringLiteral("mateId"), static_cast<int>(m.mateId)},
                        {QStringLiteral("name"), m.name},
                        {QStringLiteral("movingNodeId"), static_cast<int>(m.movingNodeId)},
                        {QStringLiteral("referenceNodeId"), static_cast<int>(m.referenceNodeId)},
                        {QStringLiteral("offsetOrAngle"), m.offsetOrAngle},
                        {QStringLiteral("satisfied"), m.satisfied},
                        {QStringLiteral("suppressed"), m.suppressed},
                        {QStringLiteral("maxError"), m.maxError}
                    });
                }
                outResult = okRes(arr);
                return true;
            }
            if (act.compare(QLatin1String("Remove"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t mid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("mateId")).toInt()));
                markMutated(QStringLiteral("移除装配配合 #%1").arg(mid));
                const bool ok = doc.removeAssemblyMate(mid);
                syncCadAndViewportAfterEdit(0, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("removedMateId"), static_cast<int>(mid)}})
                               : errRes(QStringLiteral("未找到配合 #%1").arg(mid));
                return true;
            }
            if (act.compare(QLatin1String("Suppress"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t mid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("mateId")).toInt()));
                const bool sup = args.value(QStringLiteral("suppressed")).toBool(true);
                markMutated(QStringLiteral("切换装配配合 #%1 抑制=%2").arg(mid).arg(sup));
                QString err;
                const bool ok = doc.setAssemblyMateSuppressed(mid, sup, err);
                syncCadAndViewportAfterEdit(0, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("mateId"), static_cast<int>(mid)}, {QStringLiteral("suppressed"), sup}})
                               : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("SolveAll"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("求解全装配配合定位约束"));
                QString diag;
                const bool ok = doc.solveAssemblyMates(&diag);
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("converged"), ok}, {QStringLiteral("diagnostic"), diag}});
                return true;
            }
            if (act.compare(QLatin1String("Add"), Qt::CaseInsensitive) == 0)
            {
                const QString ks = args.value(QStringLiteral("kind")).toString(QStringLiteral("Concentric")).toLower();
                MxGeo::AssemblyMateKind mk = MxGeo::AssemblyMateKind::Concentric;
                if (ks.contains(QLatin1String("touch")) || ks.contains(QLatin1String("align"))) mk = MxGeo::AssemblyMateKind::TouchAlign;
                else if (ks.contains(QLatin1String("dist")))  mk = MxGeo::AssemblyMateKind::DistanceOffset;
                else if (ks.contains(QLatin1String("para")))  mk = MxGeo::AssemblyMateKind::Parallel;
                else if (ks.contains(QLatin1String("perp")))  mk = MxGeo::AssemblyMateKind::Perpendicular;
                else if (ks.contains(QLatin1String("angle"))) mk = MxGeo::AssemblyMateKind::Angle;
                else if (ks.contains(QLatin1String("fix")))   mk = MxGeo::AssemblyMateKind::FixComponent;

                const uint32_t mN = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("movingNodeId")).toInt()));
                const uint32_t mF = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("movingFaceId")).toInt(1)));
                const uint32_t rN = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("refNodeId")).toInt()));
                const uint32_t rF = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("refFaceId")).toInt(1)));
                const uint32_t rD = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("refDatumId")).toInt()));

                MxGeo::SmartPickHit mHit = doc.enrichGpuPickHit(mN, MxGeo::TopoKind::Face, mF, QVector3D(0, 0, 0), QVector3D(0, 0, -1), 0.0f);
                MxGeo::SmartPickHit rHit;
                if (rN > 0)
                    rHit = doc.enrichGpuPickHit(rN, MxGeo::TopoKind::Face, rF, QVector3D(0, 0, 0), QVector3D(0, 0, -1), 0.0f);

                const auto mate = doc.makeMateFromPicks(
                    mk, mHit, rHit, rD,
                    args.value(QStringLiteral("offsetOrAngle")).toDouble(0.0),
                    args.value(QStringLiteral("flipAlignment")).toBool(false));
                markMutated(QStringLiteral("添加装配配合 %1 · 零件 #%2 至 #%3").arg(ks).arg(mN).arg(rN));
                QString err;
                const uint32_t mid = doc.addAssemblyMate(mate, err);
                if (mid == 0) { outResult = errRes(err.isEmpty() ? QStringLiteral("添加装配配合失败") : err); return true; }
                syncCadAndViewportAfterEdit(mN, false);
                outResult = okRes(QJsonObject{{QStringLiteral("mateId"), static_cast<int>(mid)}, {QStringLiteral("kind"), ks}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的装配配合动作：%1").arg(act));
            return true;
        }

        // ==================== 8. geo_feature_timeline ====================
        if (toolName == QLatin1String("geo_feature_timeline"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
            auto resolver = [&sess](int skIdx) -> TopoDS_Shape {
                if (skIdx >= 0 && skIdx < static_cast<int>(sess.sketches.size()) && sess.sketches[static_cast<std::size_t>(skIdx)])
                {
                    QString e;
                    return sess.sketches[static_cast<std::size_t>(skIdx)]->buildPlanarProfileFace(e);
                }
                return TopoDS_Shape();
            };
            if (act.compare(QLatin1String("List"), Qt::CaseInsensitive) == 0)
            {
                const auto* tl = doc.partTimeline(nid);
                QJsonArray arr;
                if (tl)
                {
                    for (const auto& f : tl->features)
                    {
                        arr.push_back(QJsonObject{
                            {QStringLiteral("featureId"), static_cast<int>(f.featureId)},
                            {QStringLiteral("name"), f.name},
                            {QStringLiteral("suppressed"), f.suppressed},
                            {QStringLiteral("p1"), f.p1},
                            {QStringLiteral("p2"), f.p2}
                        });
                    }
                }
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("features"), arr}});
                return true;
            }
            QString err;
            if (act.compare(QLatin1String("Suppress"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t fid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("featureId")).toInt()));
                const bool sup = args.value(QStringLiteral("suppressed")).toBool(true);
                markMutated(QStringLiteral("切换特征 #%1 抑制=%2 并重算").arg(fid).arg(sup));
                const bool ok = doc.setFeatureSuppressedAndReplay(fid, sup, err, resolver);
                syncCadAndViewportAfterEdit(nid, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("featureId"), static_cast<int>(fid)}, {QStringLiteral("suppressed"), sup}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("Rollback"), Qt::CaseInsensitive) == 0)
            {
                const int cnt = args.value(QStringLiteral("activeCount")).toInt(0);
                markMutated(QStringLiteral("回滚零件 #%1 特征历史至前 %2 项").arg(nid).arg(cnt));
                const bool ok = doc.rollbackPartToFeatureCount(nid, cnt, err, resolver);
                syncCadAndViewportAfterEdit(nid, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("activeCount"), cnt}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("DeleteFeature"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t fid = static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("featureId")).toInt()));
                markMutated(QStringLiteral("删除零件特征 #%1 并重算").arg(fid));
                const bool ok = doc.deleteFeatureAndReplay(fid, err, resolver);
                syncCadAndViewportAfterEdit(nid, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("deletedFeatureId"), static_cast<int>(fid)}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("Replay"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("重算零件 #%1 特征时间线").arg(nid));
                const bool ok = doc.replayPartTimeline(nid, err, resolver);
                syncCadAndViewportAfterEdit(nid, false);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("replayedNodeId"), static_cast<int>(nid)}}) : errRes(err);
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的特征时间线动作：%1").arg(act));
            return true;
        }

        // ==================== 9. sketch_edit_and_constrain ====================
        if (toolName == QLatin1String("sketch_edit_and_constrain"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListSketches"), Qt::CaseInsensitive) == 0)
            {
                QJsonArray arr;
                for (std::size_t i = 0; i < sess.sketches.size(); ++i)
                {
                    if (!sess.sketches[i]) continue;
                    const auto& sk = *sess.sketches[i];
                    QJsonArray ents;
                    for (const auto& e : sk.solver().entities())
                    {
                        ents.push_back(QJsonObject{
                            {QStringLiteral("id"), static_cast<int>(e.id)},
                            {QStringLiteral("kind"), static_cast<int>(e.kind)},
                            {QStringLiteral("construction"), e.isConstruction}
                        });
                    }
                    arr.push_back(QJsonObject{
                        {QStringLiteral("sketchIndex"), static_cast<int>(i)},
                        {QStringLiteral("name"), sk.name()},
                        {QStringLiteral("is3D"), sk.is3DSketch()},
                        {QStringLiteral("entityCount"), static_cast<int>(sk.solver().entities().size())},
                        {QStringLiteral("constraintCount"), static_cast<int>(sk.solver().constraints().size())},
                        {QStringLiteral("remainingDofs"), sk.lastDiagnosis().remainingDofs},
                        {QStringLiteral("entities"), ents}
                    });
                }
                outResult = okRes(arr);
                return true;
            }
            if (act.compare(QLatin1String("CreateOnFace"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const uint32_t fid = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("faceOrEdgeId")).toInt(1)));
                MxGeo::SmartPickHit hit = doc.enrichGpuPickHit(nid, MxGeo::TopoKind::Face, fid, QVector3D(0, 0, 0), QVector3D(0, 0, -1), 0.0f);
                const QString nm = args.value(QStringLiteral("name")).toString(QStringLiteral("实体面草图_%1").arg(sess.sketches.size() + 1));
                markMutated(QStringLiteral("在零件 #%1 面 #%2 上创建 2D 草图").arg(nid).arg(fid));
                auto sk = std::make_unique<MxSketch::MxSketchDocument>(nm, false);
                if (!sk->setPlaneFromDocumentFace(doc, hit, 0.0f))
                {
                    outResult = errRes(QStringLiteral("目标面 #%1 不是有效平面，无法贴合草图").arg(fid));
                    return true;
                }
                sess.sketches.push_back(std::move(sk));
                const int idx = static_cast<int>(sess.sketches.size()) - 1;
                sess.activeSketchIndex = idx;
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("sketchIndex"), idx}, {QStringLiteral("name"), nm}});
                return true;
            }
            if (act.compare(QLatin1String("Create3D"), Qt::CaseInsensitive) == 0)
            {
                const QString nm = args.value(QStringLiteral("name")).toString(QStringLiteral("三维草图_%1").arg(sess.sketches.size() + 1));
                markMutated(QStringLiteral("创建三维空间草图 %1").arg(nm));
                auto sk = std::make_unique<MxSketch::MxSketchDocument>(nm, true);
                std::vector<QVector3D> pts;
                for (const auto& pv : args.value(QStringLiteral("points")).toArray())
                    pts.push_back(readVec3(pv));
                const QString ctype = args.value(QStringLiteral("curveType")).toString(QStringLiteral("Polyline")).toLower();
                if (pts.size() >= 2)
                {
                    if (ctype.contains(QLatin1String("spline")))
                        sk->addSpatialSpline3D(pts);
                    else
                        sk->addSpatialPolyline3D(pts, true, false);
                }
                const auto diag = sk->solveAndDiagnose();
                sess.sketches.push_back(std::move(sk));
                const int idx = static_cast<int>(sess.sketches.size()) - 1;
                sess.activeSketchIndex = idx;
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("sketchIndex"), idx}, {QStringLiteral("pointCount"), static_cast<int>(pts.size())}, {QStringLiteral("remainingDofs"), diag.remainingDofs}});
                return true;
            }

            int skIdx = args.value(QStringLiteral("sketchIndex")).toInt(-1);
            if (skIdx < 0) skIdx = static_cast<int>(sess.sketches.size()) - 1;
            if (skIdx < 0 || skIdx >= static_cast<int>(sess.sketches.size()) || !sess.sketches[static_cast<std::size_t>(skIdx)])
            {
                outResult = errRes(QStringLiteral("当前没有可编辑的草图，请先创建草图"));
                return true;
            }
            if (act.compare(QLatin1String("DeleteSketch"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("删除草图 #%1").arg(skIdx));
                sess.sketches.erase(sess.sketches.begin() + skIdx);
                if (sess.activeSketchIndex >= static_cast<int>(sess.sketches.size()))
                    sess.activeSketchIndex = static_cast<int>(sess.sketches.size()) - 1;
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("deletedSketchIndex"), skIdx}});
                return true;
            }

            auto& sk = *sess.sketches[static_cast<std::size_t>(skIdx)];
            if (act.compare(QLatin1String("AddCurve"), Qt::CaseInsensitive) == 0)
            {
                const QString ct = args.value(QStringLiteral("curveType")).toString(QStringLiteral("Arc")).toLower();
                markMutated(QStringLiteral("草图 #%1 新增曲线 · %2").arg(skIdx).arg(ct));
                QJsonArray added;
                if (ct == QLatin1String("arc"))
                {
                    const QVector2D c = readVec2(args.value(QStringLiteral("center")));
                    const auto eid = sk.addArc2D(c.x(), c.y(), std::max(0.5, args.value(QStringLiteral("radius")).toDouble(20.0)),
                                                 args.value(QStringLiteral("startDeg")).toDouble(0.0),
                                                 args.value(QStringLiteral("endDeg")).toDouble(180.0));
                    added.push_back(static_cast<int>(eid));
                }
                else if (ct == QLatin1String("ellipse"))
                {
                    const QVector2D c = readVec2(args.value(QStringLiteral("center")));
                    const auto eid = sk.addEllipse2D(c, std::max(1.0, args.value(QStringLiteral("radius")).toDouble(30.0)),
                                                     std::max(0.5, args.value(QStringLiteral("minorRadius")).toDouble(18.0)));
                    added.push_back(static_cast<int>(eid));
                }
                else if (ct == QLatin1String("spline"))
                {
                    std::vector<QVector2D> pts;
                    for (const auto& pv : args.value(QStringLiteral("points")).toArray()) pts.push_back(readVec2(pv));
                    for (auto eid : sk.addSmoothSpline2D(pts)) added.push_back(static_cast<int>(eid));
                }
                else if (ct == QLatin1String("circle"))
                {
                    const QVector2D c = readVec2(args.value(QStringLiteral("center")));
                    added.push_back(static_cast<int>(sk.addCircle2D(c.x(), c.y(), std::max(0.5, args.value(QStringLiteral("radius")).toDouble(15.0)))));
                }
                else
                {
                    const QVector2D a = readVec2(args.value(QStringLiteral("p1")));
                    const QVector2D b = readVec2(args.value(QStringLiteral("p2")), QVector2D(40, 0));
                    added.push_back(static_cast<int>(sk.addLineSegment2D(a.x(), a.y(), b.x(), b.y())));
                }
                const auto diag = sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("addedEntityIds"), added}, {QStringLiteral("remainingDofs"), diag.remainingDofs}});
                return true;
            }
            if (act.compare(QLatin1String("AddConstraint"), Qt::CaseInsensitive) == 0)
            {
                const QString ck = args.value(QStringLiteral("constraintKind")).toString();
                const auto eA = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityA")).toInt()));
                const auto eB = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityB")).toInt()));
                const auto eC = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityC")).toInt()));
                const double val = args.value(QStringLiteral("value")).toDouble(0.0);
                markMutated(QStringLiteral("草图 #%1 添加约束 %2").arg(skIdx).arg(ck));
                MxGcs::ConstraintId cid = 0;
                auto& slv = sk.solver();
                const QString k = ck.trimmed().toLower();
                if (k == QLatin1String("coincident"))              cid = slv.addCoincident(eA, eB);
                else if (k == QLatin1String("pointoncurve"))       cid = slv.addPointOnCurve(eA, eB);
                else if (k == QLatin1String("midpoint"))           cid = slv.addMidpoint(eA, eB);
                else if (k == QLatin1String("horizontal2d") || k == QLatin1String("horizontal")) cid = slv.addHorizontal2D(eA, eB);
                else if (k == QLatin1String("vertical2d")   || k == QLatin1String("vertical"))   cid = slv.addVertical2D(eA, eB);
                else if (k == QLatin1String("parallel"))           cid = slv.addParallel(eA, eB);
                else if (k == QLatin1String("perpendicular"))      cid = slv.addPerpendicular(eA, eB);
                else if (k == QLatin1String("collinear"))          cid = slv.addCollinear2D(eA, eB);
                else if (k == QLatin1String("tangent"))            cid = slv.addTangent(eA, eB);
                else if (k == QLatin1String("concentric"))         cid = slv.addConcentric(eA, eB);
                else if (k == QLatin1String("equal"))              cid = slv.addEqual(eA, eB);
                else if (k == QLatin1String("symmetric"))          cid = slv.addSymmetric2D(eA, eB, eC);
                else if (k == QLatin1String("fixed"))              cid = slv.addFixed(eA);
                else if (k == QLatin1String("distance"))           cid = slv.addDistance(eA, eB, val, 0, false);
                else if (k == QLatin1String("radius"))             cid = slv.addRadius(eA, val, false, false);
                else if (k == QLatin1String("diameter"))           cid = slv.addRadius(eA, val * 0.5, true, false);
                else if (k == QLatin1String("angle"))              cid = slv.addAngleDegrees(eA, eB, val, false);
                else { outResult = errRes(QStringLiteral("不支持的草图约束类型：%1").arg(ck)); return true; }

                const auto diag = sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{
                    {QStringLiteral("constraintId"), static_cast<int>(cid)},
                    {QStringLiteral("remainingDofs"), diag.remainingDofs},
                    {QStringLiteral("maxResidualNorm"), diag.maxResidualNorm}
                });
                return true;
            }
            if (act.compare(QLatin1String("Offset"), Qt::CaseInsensitive) == 0)
            {
                std::vector<MxGcs::EntityId> src = readUintVec(args.value(QStringLiteral("entityIds")));
                if (src.empty())
                {
                    for (const auto& e : sk.solver().entities())
                        if (e.kind != MxGcs::SketchEntityKind::Point2D) src.push_back(e.id);
                }
                markMutated(QStringLiteral("草图 #%1 曲线偏置 %2 mm").arg(skIdx).arg(args.value(QStringLiteral("value")).toDouble(5.0)));
                const auto res = sk.offsetCurves2D(src, args.value(QStringLiteral("value")).toDouble(5.0));
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("createdCount"), static_cast<int>(res.size())}});
                return true;
            }
            if (act.compare(QLatin1String("Mirror"), Qt::CaseInsensitive) == 0)
            {
                std::vector<MxGcs::EntityId> src = readUintVec(args.value(QStringLiteral("entityIds")));
                const auto axisId = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityA")).toInt()));
                markMutated(QStringLiteral("草图 #%1 曲线镜像").arg(skIdx));
                const auto res = sk.mirrorCurves2D(src, axisId);
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("createdCount"), static_cast<int>(res.size())}});
                return true;
            }
            if (act.compare(QLatin1String("PatternLinear"), Qt::CaseInsensitive) == 0)
            {
                std::vector<MxGcs::EntityId> src = readUintVec(args.value(QStringLiteral("entityIds")));
                markMutated(QStringLiteral("草图 #%1 线性阵列").arg(skIdx));
                const auto res = sk.patternCurvesLinear2D(
                    src,
                    std::max(2, args.value(QStringLiteral("count")).toInt(3)),
                    args.value(QStringLiteral("value")).toDouble(20.0),
                    std::max(1, args.value(QStringLiteral("countV")).toInt(1)),
                    args.value(QStringLiteral("pitchV")).toDouble(0.0));
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("createdCount"), static_cast<int>(res.size())}});
                return true;
            }
            if (act.compare(QLatin1String("PatternCircular"), Qt::CaseInsensitive) == 0)
            {
                std::vector<MxGcs::EntityId> src = readUintVec(args.value(QStringLiteral("entityIds")));
                markMutated(QStringLiteral("草图 #%1 圆周阵列").arg(skIdx));
                const auto res = sk.patternCurvesCircular2D(
                    src,
                    readVec2(args.value(QStringLiteral("center"))),
                    std::max(2, args.value(QStringLiteral("count")).toInt(4)),
                    args.value(QStringLiteral("spanDeg")).toDouble(360.0));
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("createdCount"), static_cast<int>(res.size())}});
                return true;
            }
            if (act.compare(QLatin1String("FilletCorner"), Qt::CaseInsensitive) == 0)
            {
                const auto eA = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityA")).toInt()));
                const auto eB = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityB")).toInt()));
                markMutated(QStringLiteral("草图 #%1 拐角倒圆").arg(skIdx));
                QString err;
                const auto arcId = sk.filletCorner2D(eA, eB, std::max(0.5, args.value(QStringLiteral("radius")).toDouble(5.0)), &err);
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = (arcId != 0) ? okRes(QJsonObject{{QStringLiteral("arcEntityId"), static_cast<int>(arcId)}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("ChamferCorner"), Qt::CaseInsensitive) == 0)
            {
                const auto eA = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityA")).toInt()));
                const auto eB = static_cast<MxGcs::EntityId>(std::max(0, args.value(QStringLiteral("entityB")).toInt()));
                const double d1 = std::max(0.5, args.value(QStringLiteral("radius")).toDouble(5.0));
                const double d2 = std::max(0.5, args.value(QStringLiteral("minorRadius")).toDouble(d1));
                markMutated(QStringLiteral("草图 #%1 拐角倒斜角").arg(skIdx));
                QString err;
                const auto lid = sk.chamferCorner2D(eA, eB, d1, d2, &err);
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = (lid != 0) ? okRes(QJsonObject{{QStringLiteral("chamferLineId"), static_cast<int>(lid)}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("QuickTrim"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("草图 #%1 快速修剪").arg(skIdx));
                const bool ok = sk.quickTrimAt2D(readVec2(args.value(QStringLiteral("p1"))), std::max(1.0, args.value(QStringLiteral("value")).toDouble(6.0)));
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("trimmed"), ok}});
                return true;
            }
            if (act.compare(QLatin1String("ProjectBRep"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));
                const uint32_t sub = static_cast<uint32_t>(std::max(1, args.value(QStringLiteral("faceOrEdgeId")).toInt(1)));
                const QString tk = args.value(QStringLiteral("topoKind")).toString(QStringLiteral("Face")).toLower();
                MxGeo::TopoKind kind = MxGeo::TopoKind::Face;
                if (tk == QLatin1String("edge")) kind = MxGeo::TopoKind::Edge;
                else if (tk == QLatin1String("vertex")) kind = MxGeo::TopoKind::Vertex;
                const auto hit = doc.enrichGpuPickHit(nid, kind, sub, QVector3D(0, 0, 0), QVector3D(0, 0, -1), 0.0f);
                markMutated(QStringLiteral("草图 #%1 投影零件 #%2 拓扑元素").arg(skIdx).arg(nid));
                const auto proj = sk.projectExternalBRepTo2D(doc, hit, false, 0.0f);
                sk.solveAndDiagnose();
                syncCadAndViewportAfterEdit(0, false);
                outResult = okRes(QJsonObject{{QStringLiteral("projectedCount"), static_cast<int>(proj.size())}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的草图编辑动作：%1").arg(act));
            return true;
        }

        // ==================== 10. mesh_refine_and_quality ====================
        if (toolName == QLatin1String("mesh_refine_and_quality"))
        {
            auto* mw = m_mainWin->meshWorkbench();
            if (!mw) { outResult = errRes(QStringLiteral("有限元网格工作台未初始化")); return true; }
            const QString act = args.value(QStringLiteral("action")).toString();
            const uint32_t nid = resolveLeafNode(doc, args.value(QStringLiteral("nodeId")).toInt(0));

            if (act.compare(QLatin1String("LocalRefine"), Qt::CaseInsensitive) == 0)
            {
                if (nid == 0) { outResult = errRes(QStringLiteral("未找到目标零件")); return true; }
                std::vector<uint32_t> fids = readUintVec(args.value(QStringLiteral("faceIds")));
                if (fids.empty()) fids = {1};
                sess.selectionState.selectedHits.clear();
                for (uint32_t fid : fids)
                {
                    MxGeo::SmartPickHit h;
                    h.instanceNodeId = nid;
                    if (const auto* nd = doc.node(nid)) h.protoId = nd->protoId;
                    h.topoKind = MxGeo::TopoKind::Face;
                    h.subShapeIndex = fid;
                    sess.selectionState.selectedHits.push_back(h);
                }
                const double sz = std::max(0.5, args.value(QStringLiteral("localSizeMm")).toDouble(3.0));
                markMutated(QStringLiteral("局部面加密重划 · 零件 #%1 · 尺寸 %2 mm").arg(nid).arg(sz));
                const bool ok = mw->refineSelectedFacesAndRemesh(sz);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("localSizeMm"), sz}, {QStringLiteral("refinedFaces"), static_cast<int>(fids.size())}})
                               : errRes(QStringLiteral("局部面加密重划失败"));
                return true;
            }
            if (act.compare(QLatin1String("QualitySmooth"), Qt::CaseInsensitive) == 0)
            {
                if (nid == 0) { outResult = errRes(QStringLiteral("未找到目标零件")); return true; }
                syncCadAndViewportAfterEdit(nid, false);
                const double thr = std::clamp(args.value(QStringLiteral("qualityThreshold")).toDouble(0.30), 0.05, 0.9);
                markMutated(QStringLiteral("有限元网格质量光顺自愈 零件 #%1").arg(nid));
                const int fixed = mw->autoFixSelectedPartPoorElements(thr);
                outResult = okRes(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(nid)}, {QStringLiteral("fixedPoorElements"), fixed}});
                return true;
            }
            if (act.compare(QLatin1String("SetDisplay"), Qt::CaseInsensitive) == 0)
            {
                if (args.contains(QStringLiteral("qualityColor"))) mw->setMeshQualityColorMode(args.value(QStringLiteral("qualityColor")).toBool());
                if (args.contains(QStringLiteral("shrink")))       mw->setMeshShrinkEnabled(args.value(QStringLiteral("shrink")).toBool());
                if (args.contains(QStringLiteral("visible")))      mw->setShowFiniteElementMesh(args.value(QStringLiteral("visible")).toBool());
                if (args.contains(QStringLiteral("edgeMode")))
                {
                    const QString em = args.value(QStringLiteral("edgeMode")).toString().toLower();
                    if (em.contains(QLatin1String("no")))           mw->setMeshEdgeDisplayMode(MxRender::FemEdgeDisplayMode::NoMeshEdges);
                    else if (em.contains(QLatin1String("feature"))) mw->setMeshEdgeDisplayMode(MxRender::FemEdgeDisplayMode::FeatureEdgesOnly);
                    else                                            mw->setMeshEdgeDisplayMode(MxRender::FemEdgeDisplayMode::ElementAndFeatureEdges);
                }
                outResult = okRes(QJsonObject{{QStringLiteral("updated"), true}});
                return true;
            }
            if (act.compare(QLatin1String("ClearMeshes"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("清空全工作区有限元网格"));
                mw->clearAllMeshes();
                outResult = okRes(QJsonObject{{QStringLiteral("cleared"), true}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的网格进阶动作：%1").arg(act));
            return true;
        }

        return false;
    }
} // namespace MxXiaoMai
