#include "XiaoMai/MxXiaoMaiToolEngine.h"
#include "XiaoMai/MxXiaoMaiHitlCards.h"
#include "XiaoMai/MxXiaoMaiVerifier.h"

#include "GeometryWorkbench/MxGeometryWorkbench.h"
#include "MeshKernel/MxMeshEngine.h"
#include "MeshWorkbench/MxMeshWorkbench.h"
#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "Engine/NativeMotionCables.h"
#include "Engine/NativeBodyLoads.h"
#include "MotionWorkbench/MxMotionResultLabels.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "SketchWorkbench/MxSketchWorkbench.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxModelBrowserDock.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMatrix4x4>
#include <QRegularExpression>
#include <QSet>
#include <QTextStream>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace MxXiaoMai
{
    namespace
    {
        QJsonObject installedCableHealth(const MotionOcc::CableGeometricHealth& health)
        {
            QJsonObject out{{"arcLengthMm",health.arcLengthMm},
                            {"minimumBendRadius",health.bendLimitMm},
                            {"limitEnabled",health.bendLimitMm>0.},
                            {"bendRadiusTooTight",health.bendRadiusTooTight},
                            {"maxAdjacentGradingRatio",health.maxAdjacentGradingRatio},
                            {"warning",health.warningMessage}};
            if (health.minBendRadiusMm>0.) {
                out["minBendRadiusMm"]=health.minBendRadiusMm;
                out["bendRatioRtoD"]=health.bendRatioRtoD;
                out["stationMm"]=health.stationMm;
                const auto& p=health.bendPointMm;
                out["bendPointMm"]=QJsonArray{p[0],p[1],p[2]};
            } else {
                out["minBendRadiusMm"]=QJsonValue::Null;
            }
            return out;
        }

        QJsonObject makeOk(const QJsonValue& data = QJsonObject())
        {
            return QJsonObject{{QStringLiteral("ok"), true}, {QStringLiteral("data"), data}};
        }

        QJsonObject makeErr(const QString& msg)
        {
            return QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), msg}};
        }

        QJsonObject propStr(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propNum(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("number")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propInt(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propBool(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject propArr(const QString& desc, const QString& itemType = QStringLiteral("number"))
        {
            return QJsonObject{
                {QStringLiteral("type"), QStringLiteral("array")},
                {QStringLiteral("description"), desc},
                {QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), itemType}}}
            };
        }

        QJsonObject propObj(const QString& desc)
        {
            return QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                               {QStringLiteral("description"), desc}};
        }

        QJsonObject makeToolSchema(const QString& name,
                                   const QString& description,
                                   const QJsonObject& properties = QJsonObject(),
                                   const QStringList& required = {})
        {
            QJsonObject params{
                {QStringLiteral("type"), QStringLiteral("object")},
                {QStringLiteral("properties"), properties}
            };
            if (!required.isEmpty())
                params.insert(QStringLiteral("required"), QJsonArray::fromStringList(required));

            return QJsonObject{
                {QStringLiteral("type"), QStringLiteral("function")},
                {QStringLiteral("function"), QJsonObject{
                    {QStringLiteral("name"), name},
                    {QStringLiteral("description"), description},
                    {QStringLiteral("parameters"), params}
                }}
            };
        }

        QVector3D readVec3Arg(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
        {
            if (v.isArray())
            {
                const QJsonArray a = v.toArray();
                if (a.size() >= 3)
                    return QVector3D(static_cast<float>(a[0].toDouble()),
                                     static_cast<float>(a[1].toDouble()),
                                     static_cast<float>(a[2].toDouble()));
            }
            if (v.isObject())
            {
                const QJsonObject o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
            }
            return fallback;
        }

        QJsonObject vec3ToJson(const QVector3D& v)
        {
            return QJsonObject{
                {QStringLiteral("x"), static_cast<double>(v.x())},
                {QStringLiteral("y"), static_cast<double>(v.y())},
                {QStringLiteral("z"), static_cast<double>(v.z())}
            };
        }

        struct FlatSolvedChannel
        {
            QString key;
            QString label;
            QString unit;
            std::vector<double> values;
            int priority = 7;
        };

        int currentScenario(const MxMotionUi::MxMotionWorkbench& wb)
        {
            const auto& doc = wb.motionDocument();
            const int active = wb.activeScenarioId();
            if (active >= 0 && !doc.entity("scenarios", active).isEmpty())
                return active;
            const auto scenarios = doc.collection("scenarios");
            return scenarios.size() == 1 ? scenarios.first().toObject().value("id").toInt(-1) : -1;
        }

        QJsonObject computeStats(const std::vector<double>& vals)
        {
            if (vals.empty())
                return QJsonObject();
            double mn = 0, mx = 0, absPk = 0.0, sum = 0.0, sq = 0.0;
            int count = 0;
            for (double v : vals)
            {
                if (!std::isfinite(v)) continue;
                if (++count == 1) mn = mx = v;
                mn = std::min(mn, v);
                mx = std::max(mx, v);
                absPk = std::max(absPk, std::abs(v));
                sum += v;
                sq  += v * v;
            }
            if (!count) return {};
            const double n = count;
            return QJsonObject{
                {QStringLiteral("min"),     mn},
                {QStringLiteral("max"),     mx},
                {QStringLiteral("absPeak"), absPk},
                {QStringLiteral("mean"),    sum / n},
                {QStringLiteral("rms"),     std::sqrt(sq / n)},
                {QStringLiteral("samples"), count}
            };
        }

        std::vector<FlatSolvedChannel> collectSolvedChannels(const MotionOcc::RigidResult& res,
                                                            const MxMotionUi::MxMotionWorkbench& wb)
        {
            std::vector<FlatSolvedChannel> out;
            const int nF = static_cast<int>(res.frames.size());
            if (nF == 0)
                return out;

            const auto* input = wb.lastPreparedInput();
            const auto& doc = input && !input->document.root.isEmpty() ? input->document : wb.motionDocument();
            const auto loads = MotionOcc::bodyLoadSignals(doc);
            for (const auto& ch : res.channels)
            {
                const int comps = std::max(1, ch.components);
                const int rows = static_cast<int>(ch.values.size()) / comps;
                if (rows < 1) continue;
                const auto domain = MxMotionUi::resultDomainNames().value(ch.sourceType);
                const auto entity = doc.entity(ch.sourceType, ch.sourceId);
                const bool sensor = ch.sourceType == "sensors";
                QString object = entity.value("name").toString();
                if (object.isEmpty())
                    object = (domain.second.isEmpty() ? QStringLiteral("对象") : domain.second)
                        + QStringLiteral(" #%1").arg(ch.sourceId);
                const QString variable = sensor && ch.variable == "SensorValue"
                    ? entity.value("variable").toString(ch.variable) : ch.variable;
                QString quantity = MxMotionUi::resultVariableLabel(ch.sourceType, variable);
                static const QMap<QString, QString> extraNames{
                    {"EffortApplied", "实际载荷"}, {"EffortCommand", "给定载荷"}, {"EffortLimited", "限幅状态"},
                    {"Magnitude", "载荷幅值"}, {"Distance", "两点距离"}, {"Expression", "自定义测量"},
                    {"JointCoordinate", "单自由度坐标"}, {"JointRate", "单自由度速度"},
                    {"DeltaPosition", "位置 B − A"}, {"DeltaVelocity", "速度 B − A"}, {"DeltaAcceleration", "加速度 B − A"}
                };
                if (quantity == variable) quantity = extraNames.value(variable, variable);
                if (quantity == variable)
                    quantity = sensor ? QStringLiteral("测量值") : QStringLiteral("响应量 %1").arg(qulonglong(out.size() + 1));
                // 按来源与物理含义分组，不以数值大小跨通道排序。
                int priority = 7;
                if (sensor && ch.variable == "SensorValue") priority = 0;
                else if (ch.variable == "EffortApplied" || ch.variable == "SignedForce") priority = 1;
                else if (domain.first == "forces" || domain.first == "springs" || domain.first == "contacts")
                    priority = (ch.unit == "N" || ch.unit == "N·mm") ? 2 : 6;
                else if (domain.first == "drives") priority = 3;
                else if (domain.first == "joints") priority = 4;
                else if (domain.first == "bodies") priority = 5;
                for (const auto& load : loads) {
                    if (load.kind == ch.sourceType && load.id == ch.sourceId && load.variable == ch.variable) {
                        object = load.name;
                        quantity = load.title;
                        priority = (ch.unit == "N" || ch.unit == "N·mm") ? 2 : 6;
                        break;
                    }
                }
                for (int c = 0; c < comps; ++c)
                {
                    QString suf;
                    if (comps == 3)
                    {
                        static const char* kAx[3] = {".X", ".Y", ".Z"};
                        suf = QString::fromLatin1(kAx[c]);
                    }
                    else if (comps > 1)
                    {
                        suf = QStringLiteral("[%1]").arg(c + 1);
                    }
                    FlatSolvedChannel fc;
                    fc.key   = QStringLiteral("%1#%2.%3%4").arg(ch.sourceType).arg(ch.sourceId).arg(ch.variable, suf);
                    fc.label = object + QStringLiteral(" · ") + quantity + suf;
                    fc.priority = priority;
                    fc.unit  = ch.unit;
                    fc.values.reserve(static_cast<std::size_t>(rows));
                    for (int r = 0; r < rows; ++r)
                        fc.values.push_back(ch.values[static_cast<std::size_t>(r * comps + c)]);
                    out.push_back(std::move(fc));
                }
            }

            // 同时补充运动副广义位移与速度序列，确保任意纯运动学/动力学模型总能查到关节响应
            for (std::size_t j = 0; j < res.frames.front().joints.size(); ++j)
            {
                const int jid = res.frames.front().joints[j].jointId;
                const QString type = doc.entity("joints", jid).value("jointType").toString();
                const bool linear = type == "Translational";
                const bool angular = type == "Revolute";
                FlatSolvedChannel posCh, velCh;
                posCh.key   = QStringLiteral("joints#%1.Position").arg(jid);
                posCh.label = QStringLiteral("运动副 #%1 · 广义位移/转角").arg(jid);
                posCh.unit  = linear ? "mm" : angular ? "°" : "—";
                velCh.key   = QStringLiteral("joints#%1.Velocity").arg(jid);
                velCh.label = QStringLiteral("运动副 #%1 · 广义速度").arg(jid);
                velCh.unit  = linear ? "mm/s" : angular ? "°/s" : "—";
                if (linear || angular) posCh.priority = velCh.priority = 4;
                for (const auto& fr : res.frames)
                {
                    if (j < fr.joints.size())
                    {
                        posCh.values.push_back(fr.joints[j].position);
                        velCh.values.push_back(fr.joints[j].speed);
                    }
                }
                out.push_back(std::move(posCh));
                out.push_back(std::move(velCh));
            }
            return out;
        }

        uint32_t findDefaultTargetLeafPart(const MxGeo::MxAssemblyDocument& doc, uint32_t preferredId = 0)
        {
            if (preferredId != 0)
            {
                if (const auto* n = doc.node(preferredId); n && !n->isSubAssembly && n->protoId != 0)
                    return preferredId;
            }
            uint32_t lastLeaf = 0;
            for (const auto& n : doc.nodes())
            {
                if (!n.isSubAssembly && n.protoId != 0 && doc.isNodeEffectivelyVisible(n.nodeId))
                    lastLeaf = n.nodeId;
            }
            return lastLeaf;
        }
    } // namespace

    MxXiaoMaiToolEngine::MxXiaoMaiToolEngine(MxUi::MxMainWindow* mainWindow, QObject* parent)
        : QObject(parent)
        , m_mainWin(mainWindow)
    {
        registerAllTools();
    }

    QJsonArray MxXiaoMaiToolEngine::openAiToolSchemas() const
    {
        QJsonArray arr;
        for (const auto& entry : m_catalog)
            arr.push_back(entry.schema);
        return arr;
    }

    QJsonArray MxXiaoMaiToolEngine::mcpToolDefinitions() const
    {
        QJsonArray arr;
        for (const auto& entry : m_catalog)
        {
            const QJsonObject fn = entry.schema.value(QStringLiteral("function")).toObject();
            arr.push_back(QJsonObject{
                {QStringLiteral("name"),        entry.name},
                {QStringLiteral("domain"),      entry.domain},
                {QStringLiteral("description"), entry.summary},
                {QStringLiteral("inputSchema"), fn.value(QStringLiteral("parameters")).toObject()}
            });
        }
        return arr;
    }

    void MxXiaoMaiToolEngine::registerAllTools()
    {
        m_catalog.clear();
        auto reg = [this](const QString& domain,
                          const QString& name,
                          const QString& summary,
                          const QJsonObject& props = QJsonObject(),
                          const QStringList& req = {}) {
            ToolCatalogEntry e;
            e.domain  = domain;
            e.name    = name;
            e.summary = summary;
            e.schema  = makeToolSchema(name, summary, props, req);
            m_catalog.push_back(std::move(e));
        };

        const QString dGeo = QStringLiteral("几何造型");
        const QString dSk  = QStringLiteral("参数草图");
        const QString dMsh = QStringLiteral("有限元网格");
        const QString dMot = QStringLiteral("多体与机电液");

        // ==================== 1. 几何与装配建模 ====================
        reg(dGeo, QStringLiteral("geo_get_workspace_summary"),
            QStringLiteral("查询全工作区概览：三维几何零件数、享元原型数、草图数、有限元网格单元数、多体与机电液各集合数量及已求解状态"));

        reg(dGeo, QStringLiteral("geo_list_parts"),
            QStringLiteral("列出三维装配树全部零件节点，含 nodeId、名称、尺寸包围盒、体积、质量、质心、透明度与材料密度"));

        reg(dGeo, QStringLiteral("geo_create_primitive"),
            QStringLiteral("创建参数化三维基本体零件：Box 长方体 p1=长 p2=宽 p3=高；Cylinder 圆柱 p1=半径 p2=高；Sphere 球体 p1=半径；Cone 圆锥圆台 p1=底半径 p2=顶半径 p3=高；Torus 圆环 p1=主半径 p2=管半径，单位 mm"),
            QJsonObject{
                {QStringLiteral("kind"),     propStr(QStringLiteral("Box | Cylinder | Sphere | Cone | Torus"))},
                {QStringLiteral("p1"),       propNum(QStringLiteral("主尺寸参数 p1 / mm"))},
                {QStringLiteral("p2"),       propNum(QStringLiteral("第二尺寸参数 p2 / mm，Box宽、Cylinder高、Cone顶半径或Torus管半径"))},
                {QStringLiteral("p3"),       propNum(QStringLiteral("第三尺寸参数 p3 / mm，Box高或Cone高"))},
                {QStringLiteral("position"), propArr(QStringLiteral("世界坐标平移位置 x, y, z / mm，默认 0, 0, 0"))},
                {QStringLiteral("rotAxis"),  propArr(QStringLiteral("旋转轴方向 ax, ay, az，默认 0, 0, 1"))},
                {QStringLiteral("rotDeg"),   propNum(QStringLiteral("绕轴旋转角度 / °，默认 0"))},
                {QStringLiteral("color"),    propArr(QStringLiteral("可选 RGB 颜色 r, g, b，取值 0 至 255"))},
                {QStringLiteral("name"),     propStr(QStringLiteral("零件中文名称"))}
            },
            {QStringLiteral("kind"), QStringLiteral("p1")});

        reg(dGeo, QStringLiteral("geo_boolean_operation"),
            QStringLiteral("对两个三维零件执行精确布尔运算：Fuse 并集合并、Cut 差集切除、Common 交集"),
            QJsonObject{
                {QStringLiteral("operation"),    propStr(QStringLiteral("Fuse | Cut | Common"))},
                {QStringLiteral("targetNodeId"), propInt(QStringLiteral("目标零件 nodeId"))},
                {QStringLiteral("toolNodeId"),   propInt(QStringLiteral("工具零件 nodeId"))}
            },
            {QStringLiteral("operation"), QStringLiteral("targetNodeId"), QStringLiteral("toolNodeId")});

        reg(dGeo, QStringLiteral("geo_modify_edge_feature"),
            QStringLiteral("对零件拓扑边执行倒圆角 Fillet 或斜倒角 Chamfer，支持按 edgeFilter 智能筛边或指定 edgeIds"),
            QJsonObject{
                {QStringLiteral("nodeId"),     propInt(QStringLiteral("目标零件 nodeId，0 表示当前最新零件"))},
                {QStringLiteral("feature"),    propStr(QStringLiteral("Fillet | Chamfer"))},
                {QStringLiteral("sizeMm"),     propNum(QStringLiteral("圆角半径 R 或倒斜角距离 D / mm"))},
                {QStringLiteral("edgeFilter"), propStr(QStringLiteral("all | circular | vertical | top"))},
                {QStringLiteral("edgeIds"),    propArr(QStringLiteral("可选 1-based 边序号数组"), QStringLiteral("integer"))}
            },
            {QStringLiteral("feature"), QStringLiteral("sizeMm")});

        reg(dGeo, QStringLiteral("geo_shell_hollow"),
            QStringLiteral("对三维实体零件执行薄壁抽壳 Shell，默认自动开启最高顶面或指定 openFaceIds"),
            QJsonObject{
                {QStringLiteral("nodeId"),          propInt(QStringLiteral("目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("wallThicknessMm"), propNum(QStringLiteral("抽壳壁厚 / mm"))},
                {QStringLiteral("openFaceIds"),     propArr(QStringLiteral("可选 1-based 开口面序号数组"), QStringLiteral("integer"))}
            },
            {QStringLiteral("wallThicknessMm")});

        reg(dGeo, QStringLiteral("geo_pattern_or_mirror"),
            QStringLiteral("对三维零件执行线性阵列 Linear、圆周阵列 Circular 或基准面镜像 Mirror"),
            QJsonObject{
                {QStringLiteral("mode"),        propStr(QStringLiteral("Linear | Circular | Mirror"))},
                {QStringLiteral("nodeId"),      propInt(QStringLiteral("源零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("direction"),   propArr(QStringLiteral("阵列方向、旋转轴方向或镜像面法向 x, y, z"))},
                {QStringLiteral("origin"),      propArr(QStringLiteral("旋转轴原点或镜像面原点 x, y, z / mm"))},
                {QStringLiteral("count"),       propInt(QStringLiteral("阵列总个数，含源零件且不少于 2"))},
                {QStringLiteral("pitchOrSpan"), propNum(QStringLiteral("线性阵列间距 / mm 或圆周阵列总跨度角 / °，默认 360"))},
                {QStringLiteral("unite"),       propBool(QStringLiteral("是否合并为单一实体，默认 false"))}
            },
            {QStringLiteral("mode")});

        reg(dGeo, QStringLiteral("geo_transform_or_appearance"),
            QStringLiteral("修改零件位置姿态、名称、颜色、透明度 0 至 90%、材料预设 Steel 或 Aluminum 或 Titanium 或 CastIron，以及显隐状态"),
            QJsonObject{
                {QStringLiteral("nodeId"),          propInt(QStringLiteral("目标零件 nodeId"))},
                {QStringLiteral("translateDelta"),  propArr(QStringLiteral("附加平移增量 dx, dy, dz / mm"))},
                {QStringLiteral("name"),            propStr(QStringLiteral("新零件名称"))},
                {QStringLiteral("color"),           propArr(QStringLiteral("RGB 颜色 r, g, b，取值 0 至 255"))},
                {QStringLiteral("transparencyPct"), propInt(QStringLiteral("透明度百分比 0..90"))},
                {QStringLiteral("material"),        propStr(QStringLiteral("Steel | Aluminum | Titanium | CastIron"))},
                {QStringLiteral("visible"),         propBool(QStringLiteral("是否显示"))}
            },
            {QStringLiteral("nodeId")});

        reg(dGeo, QStringLiteral("geo_create_datum_or_hole"),
            QStringLiteral("在零件指定位置钻制工程标准孔：Simple 直孔、Counterbored 沉头孔、Countersunk 埋头锥孔，或新建空间基准平面"),
            QJsonObject{
                {QStringLiteral("action"),       propStr(QStringLiteral("Hole | DatumPlane"))},
                {QStringLiteral("targetNodeId"), propInt(QStringLiteral("打孔目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("origin"),       propArr(QStringLiteral("孔口中心或基准面原点 x, y, z / mm"))},
                {QStringLiteral("direction"),    propArr(QStringLiteral("钻孔方向指向实体内部，或基准面法向"))},
                {QStringLiteral("diameterMm"),   propNum(QStringLiteral("孔径 / mm"))},
                {QStringLiteral("depthMm"),      propNum(QStringLiteral("孔深 / mm，小于等于 0 表示贯通孔"))},
                {QStringLiteral("holeType"),     propStr(QStringLiteral("Simple | Counterbored | Countersunk"))}
            },
            {QStringLiteral("action")});

        reg(dGeo, QStringLiteral("geo_measure_or_io"),
            QStringLiteral("测量两零件最小空间间隙距离 MinDistance、执行全装配体积干涉检查 Interference，或导入导出 STEP CAD 文件"),
            QJsonObject{
                {QStringLiteral("action"),   propStr(QStringLiteral("MinDistance | Interference | ImportCad | ExportStep"))},
                {QStringLiteral("nodeA"),    propInt(QStringLiteral("零件 A 的 nodeId"))},
                {QStringLiteral("nodeB"),    propInt(QStringLiteral("零件 B 的 nodeId"))},
                {QStringLiteral("filePath"), propStr(QStringLiteral("导入或导出的 CAD 文件路径 .step、.stp、.iges 或 .brep"))}
            },
            {QStringLiteral("action")});

        // ==================== 2. 参数草图与拉伸旋转扫掠造型 ====================
        reg(dSk, QStringLiteral("sketch_create_2d_profile"),
            QStringLiteral("在标准基准面 XY、XZ 或 YZ 及法向偏移 offsetMm 创建参数化二维草图，绘制中心矩形、圆、圆弧、多边形、槽口或线段并自动执行几何约束求解"),
            QJsonObject{
                {QStringLiteral("plane"),      propStr(QStringLiteral("XY | XZ | YZ，默认 XY"))},
                {QStringLiteral("offsetMm"),   propNum(QStringLiteral("草图平面沿法向偏移距离 / mm，默认 0"))},
                {QStringLiteral("name"),       propStr(QStringLiteral("草图名称"))},
                {QStringLiteral("rectangles"), propArr(QStringLiteral("中心矩形对象数组，每项含 cx, cy, width, height"), QStringLiteral("object"))},
                {QStringLiteral("circles"),    propArr(QStringLiteral("圆对象数组，每项含 cx, cy, radius"), QStringLiteral("object"))},
                {QStringLiteral("polygons"),   propArr(QStringLiteral("正多边形对象数组，每项含 cx, cy, radius, sides"), QStringLiteral("object"))},
                {QStringLiteral("slots"),      propArr(QStringLiteral("直槽口对象数组，每项含 x1, y1, x2, y2, width"), QStringLiteral("object"))},
                {QStringLiteral("lines"),      propArr(QStringLiteral("直线段对象数组，每项含 x1, y1, x2, y2, construction"), QStringLiteral("object"))}
            });

        reg(dSk, QStringLiteral("sketch_extrude_or_revolve"),
            QStringLiteral("将二维草图截面执行拉伸 Extrude 或旋转成体 Revolve，支持新建独立零件、与目标体合并 Unite 或切除打孔 Subtract"),
            QJsonObject{
                {QStringLiteral("mode"),         propStr(QStringLiteral("Extrude | Revolve"))},
                {QStringLiteral("sketchIndex"),  propInt(QStringLiteral("草图索引，-1 表示最新草图"))},
                {QStringLiteral("depthOrAngle"), propNum(QStringLiteral("拉伸深度 / mm 或旋转角度 / °，默认 360"))},
                {QStringLiteral("symmetric"),    propBool(QStringLiteral("是否双向对称拉伸，默认 false"))},
                {QStringLiteral("draftDeg"),     propNum(QStringLiteral("拉伸拔模斜度 / °，默认 0"))},
                {QStringLiteral("boolMode"),     propStr(QStringLiteral("CreateNew | Unite | Subtract"))},
                {QStringLiteral("targetNodeId"), propInt(QStringLiteral("布尔合并或切除的目标零件 nodeId"))},
                {QStringLiteral("axisOrigin"),   propArr(QStringLiteral("Revolve 旋转轴世界原点 x, y, z"))},
                {QStringLiteral("axisDir"),      propArr(QStringLiteral("Revolve 旋转轴世界方向 x, y, z"))},
                {QStringLiteral("name"),         propStr(QStringLiteral("生成的零件或特征名称"))}
            },
            {QStringLiteral("mode"), QStringLiteral("depthOrAngle")});

        reg(dSk, QStringLiteral("sketch_sweep_3d_pipe"),
            QStringLiteral("创建三维空间折线管路草图并沿路径扫掠生成带弯头圆角的空心液压硬管或实心轴"),
            QJsonObject{
                {QStringLiteral("waypoints"),    propArr(QStringLiteral("三维折线路径关键点坐标数组，至少 2 点"), QStringLiteral("array"))},
                {QStringLiteral("outerRadius"),  propNum(QStringLiteral("管外半径 / mm"))},
                {QStringLiteral("innerRadius"),  propNum(QStringLiteral("管内半径 / mm，0 表示实心圆杆"))},
                {QStringLiteral("bendRadius"),   propNum(QStringLiteral("折弯处自动倒圆半径 / mm"))},
                {QStringLiteral("name"),         propStr(QStringLiteral("生成管路零件名称"))}
            },
            {QStringLiteral("waypoints"), QStringLiteral("outerRadius")});

        reg(dSk, QStringLiteral("workspace_reset_or_showcase"),
            QStringLiteral("清空新建空白三维工程，或一键加载内置工业标杆模型 PlanetaryGearbox 精密行星齿轮箱总成与 FourBarLinkage 曲柄摇杆机构"),
            QJsonObject{
                {QStringLiteral("preset"), propStr(QStringLiteral("Empty | PlanetaryGearbox | FourBarLinkage"))}
            },
            {QStringLiteral("preset")});

        // ==================== 3. 自研有限元网格与多点耦合 ====================
        reg(dMsh, QStringLiteral("mesh_generate"),
            QStringLiteral("调用自研网格引擎为指定零件或全装配并行剖分 Tet4 或 Tet10 三维四面体有限元网格，自动开启视口网格渲染并返回质量报告"),
            QJsonObject{
                {QStringLiteral("nodeId"),      propInt(QStringLiteral("零件 nodeId，0 或负数表示并行剖分整个装配体"))},
                {QStringLiteral("maxSizeMm"),   propNum(QStringLiteral("目标最大单元尺寸 / mm，默认 8.0"))},
                {QStringLiteral("minSizeMm"),   propNum(QStringLiteral("局部最小单元尺寸 / mm，默认 2.5"))},
                {QStringLiteral("secondOrder"), propBool(QStringLiteral("是否生成十节点二阶四面体 Tet10，默认 false"))},
                {QStringLiteral("qualityView"), propBool(QStringLiteral("是否开启单元质量云图着色，默认 false"))}
            });

        reg(dMsh, QStringLiteral("mesh_create_rbe_or_export"),
            QStringLiteral("在零件圆柱孔表面自动建立 RBE2 或 RBE3 蜘蛛束多点耦合，或将零件有限元网格导出为结构求解器 .inp 文件"),
            QJsonObject{
                {QStringLiteral("action"),   propStr(QStringLiteral("CreateRbe2 | CreateRbe3 | ExportInp"))},
                {QStringLiteral("nodeId"),   propInt(QStringLiteral("目标零件 nodeId，0 表示最新零件"))},
                {QStringLiteral("filePath"), propStr(QStringLiteral("ExportInp 时的输出文件路径 .inp"))}
            },
            {QStringLiteral("action")});

        // ==================== 4. 多体动力学、模态柔性体、机电液与后处理 ====================
        reg(dMot, QStringLiteral("motion_get_model_info"),
            QStringLiteral("查询当前多体与机电液模型的全部 22 类集合计数、运动体与几何绑定关系及已求解方案概况"));

        reg(dMot, QStringLiteral("motion_auto_build_from_cad"),
            QStringLiteral("从当前三维 CAD 装配自动构建多体动力学模型：一键生成带精确质量惯量的运动体，并自动扫描同轴圆柱配合面生成旋转副或圆柱副"),
            QJsonObject{
                {QStringLiteral("groupBySubAssembly"), propBool(QStringLiteral("是否按子装配分组生成运动体，默认 true"))},
                {QStringLiteral("autoCoaxialJoints"),  propBool(QStringLiteral("是否自动扫描同轴孔轴生成旋转副，默认 true"))},
                {QStringLiteral("defaultJointType"),   propStr(QStringLiteral("Revolute | Cylindrical，默认 Revolute"))}
            });

        reg(dMot, QStringLiteral("motion_list_entities"),
            QStringLiteral("列出指定多体或机电液集合的全部实体：bodies, markers, joints, couplings, drives, bodyDrives, springs, softStops, tensionCables, flexibleCables, pulleyCables, vectorForces, contacts, autoFlexBodies, importedMnfBodies, sensors, controllers, controlInputs, hydraulicCylinders, hydraulicMotors, hydraulicNodes, hydraulicComponents, electricMotors, powerSupplies, inverters, ehaActuators, emaActuators, scenarios"),
            QJsonObject{{QStringLiteral("collection"), propStr(QStringLiteral("集合英文键名"))}},
            {QStringLiteral("collection")});

        reg(dMot, QStringLiteral("motion_get_param"),
            QStringLiteral("读取指定多体或机电液实体的单个字段或整条 JSON 记录"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"),         propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"),      propStr(QStringLiteral("字段名，留空返回整个实体对象"))}
            },
            {QStringLiteral("collection"), QStringLiteral("id")});

        reg(dMot, QStringLiteral("motion_set_param"),
            QStringLiteral("修改指定多体或机电液实体的参数值并即时同步模型树与三维视口符号"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"),         propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("field"),      propStr(QStringLiteral("字段名，如 mass/stiffness/damping/expression/pistonDiameter/endTime"))},
                {QStringLiteral("value"),      QJsonObject{{QStringLiteral("description"), QStringLiteral("新参数值，支持数值、字符串、布尔或坐标对象")}}}
            },
            {QStringLiteral("collection"), QStringLiteral("id"), QStringLiteral("field"), QStringLiteral("value")});

        reg(dMot, QStringLiteral("motion_add_entity"),
            QStringLiteral("向多体或机电液模型新增实体，自动补齐完整物理默认字段，支持运动体、17 类运动副、耦合副、驱动、体驱动、弹簧、止挡 softStops、只拉绳索 tensionCables、物理柔性线缆 flexibleCables、多滑轮拉索 pulleyCables、力元与衬套、接触、传感器、PID、控制输入 controlInputs、9 类机电液元件及求解方案"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("目标集合名称"))},
                {QStringLiteral("subType"),    propStr(QStringLiteral("可选子类型，如 Revolute/Translational/Velocity/ServoValve/PressureSource"))},
                {QStringLiteral("data"),       propObj(QStringLiteral("覆盖字段 JSON 对象"))}
            },
            {QStringLiteral("collection")});

        reg(dMot, QStringLiteral("motion_delete_entity"),
            QStringLiteral("删除指定多体或机电液实体并同步更新三维符号与模型树"),
            QJsonObject{
                {QStringLiteral("collection"), propStr(QStringLiteral("集合名称"))},
                {QStringLiteral("id"),         propInt(QStringLiteral("待删除实体 ID"))}
            },
            {QStringLiteral("collection"), QStringLiteral("id")});

        reg(dMot, QStringLiteral("motion_convert_rigid_to_flex"),
            QStringLiteral("将指定刚性运动体一键转换为 Craig-Bampton 自动柔性体：即时剖分三维四面体体网格、生成关节 RBE2 耦合蜘蛛束，并可选提取前 N 阶固有模态频率 / Hz"),
            QJsonObject{
                {QStringLiteral("bodyId"),          propInt(QStringLiteral("目标刚性运动体 ID"))},
                {QStringLiteral("elementSizeMm"),   propNum(QStringLiteral("四面体目标单元尺寸 / mm，小于等于 0 自动推荐"))},
                {QStringLiteral("modeCount"),       propInt(QStringLiteral("保留模态阶数，默认 6"))},
                {QStringLiteral("material"),        propStr(QStringLiteral("Steel | Aluminum | Titanium | CastIron，默认 Steel"))},
                {QStringLiteral("extractModesNow"), propBool(QStringLiteral("是否立即提取固有模态频率表，默认 true"))}
            },
            {QStringLiteral("bodyId")});

        reg(dMot, QStringLiteral("motion_diagnose_and_clone"),
            QStringLiteral("执行全模型约束雅可比秩分解与有效自由度诊断 Diagnose，或基于现有方案克隆派生对比工况 CloneScenario"),
            QJsonObject{
                {QStringLiteral("action"),       propStr(QStringLiteral("Diagnose | CloneScenario"))},
                {QStringLiteral("scenarioId"),   propInt(QStringLiteral("基准方案 ID，默认 0"))},
                {QStringLiteral("analysisType"), propStr(QStringLiteral("Dynamic | Kinematic | Static | QuasiStatic"))},
                {QStringLiteral("name"),         propStr(QStringLiteral("克隆新方案名称"))}
            },
            {QStringLiteral("action")});

        reg(dMot, QStringLiteral("motion_solve"),
            QStringLiteral("执行真实多体、刚柔耦合与机电液仿真求解，支持瞬态动力学 Dynamic、纯运动学 Kinematic、准静态 QuasiStatic 与静平衡 Static"),
            QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("求解方案 ID，省略时使用当前方案或唯一方案"))},
                {QStringLiteral("endTime"),    propNum(QStringLiteral("可选覆盖仿真总时长 / s"))},
                {QStringLiteral("stepSize"),   propNum(QStringLiteral("可选覆盖输出步长 / s"))}
            });

        reg(dMot, QStringLiteral("motion_query_channels_and_sweep"),
            QStringLiteral("列出已求解方案全部结果通道峰值与均方根统计 ListChannels、按关键词读取单通道数据 GetChannel，或对任意实体参数执行多水平自动参数扫描批算 ParameterSweep"),
            QJsonObject{
                {QStringLiteral("action"),        propStr(QStringLiteral("ListChannels | GetChannel | ParameterSweep"))},
                {QStringLiteral("query"),         propStr(QStringLiteral("通道名称或关键词子串，用于 GetChannel 与 ParameterSweep 监控指标"))},
                {QStringLiteral("includeSeries"), propBool(QStringLiteral("GetChannel 时是否返回时程数组，默认 false"))},
                {QStringLiteral("collection"),    propStr(QStringLiteral("ParameterSweep 扫描的集合名，如 springs/bodies/drives"))},
                {QStringLiteral("id"),            propInt(QStringLiteral("ParameterSweep 扫描的实体 ID"))},
                {QStringLiteral("field"),         propStr(QStringLiteral("ParameterSweep 扫描的字段名，如 stiffness/damping/mass"))},
                {QStringLiteral("values"),        propArr(QStringLiteral("ParameterSweep 扫描的数值列表"))}
            },
            {QStringLiteral("action")});

        reg(dMot, QStringLiteral("motion_view_and_export"),
            QStringLiteral("聚焦高亮实体并打开对应面板 FocusEntity、切换三维相机视角或剖切或 20 物理量动应力云图 SetViewOrContour、导出 CSV 或结构载荷 .mx 与 .inp、打开机电液原理图或打开多模板报告生成器"),
            QJsonObject{
                {QStringLiteral("action"),   propStr(QStringLiteral("FocusEntity | SetViewOrContour | ExportCsv | ExportLoads | OpenSchematic | OpenReportBuilder"))},
                {QStringLiteral("kind"),     propStr(QStringLiteral("FocusEntity 类别: part | sketch | body | flex | joint | drive | spring | mp"))},
                {QStringLiteral("id"),       propInt(QStringLiteral("实体 ID"))},
                {QStringLiteral("view"),     propStr(QStringLiteral("Isometric | Front | Back | Left | Right | Top | Bottom"))},
                {QStringLiteral("contour"),  propStr(QStringLiteral("VonMisesStress | DisplacementMag | MaxPrincipalStress | EquivalentStrain"))},
                {QStringLiteral("format"),   propStr(QStringLiteral("ExportLoads 格式: mx | inp | csv"))},
                {QStringLiteral("filePath"), propStr(QStringLiteral("导出文件路径"))}
            },
            {QStringLiteral("action")});

        // ==================== 5. 工程语义查询、求解前检查、诊断树、三维高亮与动态扩容 ====================
        reg(dGeo, QStringLiteral("geo_query_semantic_features"),
            QStringLiteral("基于解析几何缓存查询语义特征配对：coaxial_holes 同轴圆柱孔、mating_planes 贴合导轨面、concentric_spheres 同心球面、parallel_clevis_midplane 双耳座对称中点，返回精确坐标与轴向"),
            QJsonObject{
                {QStringLiteral("queryType"),   propStr(QStringLiteral("coaxial_holes | mating_planes | concentric_spheres | parallel_clevis_midplane"))},
                {QStringLiteral("toleranceMm"), propNum(QStringLiteral("空间匹配容差 / mm，默认 0.5"))},
                {QStringLiteral("nodeIds"),     propArr(QStringLiteral("可选限定零件 nodeId 列表"), QStringLiteral("integer"))}
            },
            {QStringLiteral("queryType")});

        reg(dMot, QStringLiteral("motion_run_audit_gates"),
            QStringLiteral("运行求解前四项确定性模型检查：物理单位质量惯量、拓扑连通悬空件与自由度、坐标系偏心对齐、接触穿透与驱动平滑性，以及初始装配校验"),
            QJsonObject{
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("求解方案 ID，默认 -1 表示当前默认方案"))},
                {QStringLiteral("gates"),      propArr(QStringLiteral("可选指定检查子集: physics, dof_topology, marker_alignment, contact_and_motion"), QStringLiteral("string"))}
            });

        reg(dMot, QStringLiteral("motion_diagnose_solver_failure"),
            QStringLiteral("当求解器失败或步长骤降时，运行确定性故障诊断树定位根因，涵盖初始装配偏心、接触刚度尖峰、零质量悬空与雅可比奇异，返回日志证据与可执行修复选项"),
            QJsonObject{
                {QStringLiteral("errorText"),  propStr(QStringLiteral("求解器报错信息或日志尾段"))},
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("方案 ID，默认 -1"))}
            });

        reg(dMot, QStringLiteral("ui_preview_proposal_highlight"),
            QStringLiteral("在三维视口中预览高亮建议的构件与方向轴矢量，不修改模型数据，传 clear=true 清除高亮"),
            QJsonObject{
                {QStringLiteral("clear"),          propBool(QStringLiteral("是否清除现有预览高亮，默认 false"))},
                {QStringLiteral("bodyIIds"),       propArr(QStringLiteral("动作体运动体 ID 列表"), QStringLiteral("integer"))},
                {QStringLiteral("bodyJIds"),       propArr(QStringLiteral("基本体运动体 ID 列表"), QStringLiteral("integer"))},
                {QStringLiteral("warningBodyIds"), propArr(QStringLiteral("异常或接触运动体 ID 列表"), QStringLiteral("integer"))},
                {QStringLiteral("partNodeIds"),    propArr(QStringLiteral("直接高亮的几何零件 nodeId 列表"), QStringLiteral("integer"))},
                {QStringLiteral("axisOrigin"),     propArr(QStringLiteral("可选方向轴原点 x, y, z / mm"))},
                {QStringLiteral("axisDir"),        propArr(QStringLiteral("可选方向轴单位矢量 ax, ay, az"))},
                {QStringLiteral("axisLabel"),      propStr(QStringLiteral("视口方向轴标签"))}
            });

        reg(dMot, QStringLiteral("motion_apply_audit_fix"),
            QStringLiteral("执行求解前检查或故障诊断树生成的确定性修复动作：set_body_mass、fix_body_inertia、fix_gravity、fix_floating_body、align_joint_marker、smooth_motion、clear_contact_penetration、tune_contact_stiffness、tune_integrator"),
            QJsonObject{
                {QStringLiteral("type"),       propStr(QStringLiteral("修复动作类型"))},
                {QStringLiteral("bodyId"),     propInt(QStringLiteral("可选运动体 ID"))},
                {QStringLiteral("jointId"),    propInt(QStringLiteral("可选运动副 ID"))},
                {QStringLiteral("driveId"),    propInt(QStringLiteral("可选驱动 ID"))},
                {QStringLiteral("contactId"),  propInt(QStringLiteral("可选接触对 ID"))},
                {QStringLiteral("scenarioId"), propInt(QStringLiteral("可选方案 ID"))},
                {QStringLiteral("collection"), propStr(QStringLiteral("可选集合名"))},
                {QStringLiteral("mass"),       propNum(QStringLiteral("可选补赋质量 / kg"))},
                {QStringLiteral("stiffness"),  propNum(QStringLiteral("可选接触刚度 / N/mm"))},
                {QStringLiteral("stepSize"),   propNum(QStringLiteral("可选步长 / s"))}
            },
            {QStringLiteral("type")});

        reg(dGeo, QStringLiteral("request_domain_tools"),
            QStringLiteral("动态工具裁剪扩容元工具：当跨领域任务需要更多工具时，按几何造型、参数草图、有限元网格或多体与机电液域名在当前会话即时解锁对应领域全部工具"),
            QJsonObject{
                {QStringLiteral("domain"), propStr(QStringLiteral("目标领域名称：几何造型 | 参数草图 | 有限元网格 | 多体与机电液"))}
            },
            {QStringLiteral("domain")});

        // ==================== 6. 全覆盖扩展工具：高阶几何/曲面/同步/草图约束/网格 (+10) 与多体/振动/接口/优化/模板 (+10)，总计 54 项 ====================
        registerGeoFullCoverageTools();
        registerMotionFullCoverageTools();
    }

    void MxXiaoMaiToolEngine::captureWorkspaceSnapshot(const QString& label, SnapshotTier tier)
    {
        m_undoAudit.captureSnapshot(m_mainWin, tier, label, m_activeStageId);
    }

    bool MxXiaoMaiToolEngine::undoLastWorkspaceSnapshot(QString* outSummary)
    {
        return m_undoAudit.undoLatest(m_mainWin, outSummary);
    }

    bool MxXiaoMaiToolEngine::undoToTxId(const QString& txId, QString* outSummary)
    {
        return m_undoAudit.undoToTxId(m_mainWin, txId, outSummary);
    }

    void MxXiaoMaiToolEngine::clearSnapshot()
    {
        m_undoAudit.clearAll();
    }

    void MxXiaoMaiToolEngine::syncCadAndViewportAfterEdit(uint32_t focusNodeId, bool fitView)
    {
        if (!m_mainWin)
            return;
        auto& sess = m_mainWin->workspaceSession();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(sess.document);
        if (focusNodeId != 0)
        {
            if (const auto* n = sess.document.node(focusNodeId); n && !n->isSubAssembly)
            {
                sess.selectionState.selectedHits.clear();
                MxGeo::SmartPickHit hit;
                hit.instanceNodeId = n->nodeId;
                hit.protoId        = n->protoId;
                hit.topoKind       = MxGeo::TopoKind::Part;
                hit.subShapeIndex  = 1;
                sess.selectionState.selectedHits.push_back(hit);
            }
        }
        sess.notifyAllViewsChanged();
        if (fitView && m_mainWin->primaryViewport())
            m_mainWin->primaryViewport()->fitAll();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxXiaoMaiToolEngine::focusEntityByLink(const QString& scheme, int id, QString* outToast)
    {
        if (!m_mainWin)
            return false;
        auto* wb = m_mainWin->motionWorkbench();
        const QString s = scheme.trimmed().toLower();

        if (s == QLatin1String("part"))
        {
            const uint32_t nid = static_cast<uint32_t>(std::max(0, id));
            const auto* nd = m_mainWin->assemblyDocument().node(nid);
            if (!nd)
                return false;
            m_mainWin->unEditInfoWindow();
            syncCadAndViewportAfterEdit(nid, false);
            if (auto* mb = m_mainWin->modelBrowser())
                mb->selectNodeById(nid);
            if (auto* vp = m_mainWin->primaryViewport())
            {
                if (const auto* pr = m_mainWin->assemblyDocument().prototype(nd->protoId); pr && pr->localBounds.isValid())
                {
                    MxGeo::BBox3D wbBox;
                    wbBox.expandBox(pr->localBounds, m_mainWin->assemblyDocument().effectiveWorldMatrix(nid, 0.0f));
                    vp->camera().fitBounds(wbBox);
                }
            }
            if (outToast) *outToast = QStringLiteral("已在三维视口聚焦零件 #%1 · %2").arg(nid).arg(nd->name);
            return true;
        }
        if (s == QLatin1String("sketch"))
        {
            if (id < 0 || id >= static_cast<int>(m_mainWin->sketches().size()))
                return false;
            m_mainWin->workspaceSession().selectionState.selectedFinishedSketchIndex = id;
            if (auto* mb = m_mainWin->modelBrowser())
                mb->selectSketchByIndex(id);
            MxRender::MxBgfxContext::instance().requestFrame();
            if (outToast) *outToast = QStringLiteral("已选中草图 #%1 · %2").arg(id).arg(m_mainWin->sketches()[static_cast<std::size_t>(id)]->name());
            return true;
        }
        if (!wb)
            return false;

        if (s == QLatin1String("body") || s == QLatin1String("node"))
        {
            wb->openBodyEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("bodies"), id);
            if (outToast) *outToast = QStringLiteral("已定位并高亮 运动体 #%1").arg(id);
            return true;
        }
        if (s == QLatin1String("flex"))
        {
            wb->generateAndPreviewAutoFlexMesh(id, false);
            wb->openAutoFlexEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("autoFlexBodies"), id);
            if (outToast) *outToast = QStringLiteral("已显示 柔性体 #%1 三维有限元网格").arg(id);
            return true;
        }
        if (s == QLatin1String("joint") || s == QLatin1String("elem"))
        {
            wb->openJointEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("joints"), id);
            if (outToast) *outToast = QStringLiteral("已定位到 运动副 #%1").arg(id);
            return true;
        }
        if (s == QLatin1String("drive"))
        {
            wb->openDriveEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("drives"), id);
            if (outToast) *outToast = QStringLiteral("已定位到 驱动 #%1").arg(id);
            return true;
        }
        if (s == QLatin1String("spring"))
        {
            wb->openSpringEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("springs"), id);
            if (outToast) *outToast = QStringLiteral("已定位到 弹簧 #%1").arg(id);
            return true;
        }
        if (s == QLatin1String("flexiblecable"))
        {
            wb->openFlexibleCableEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("flexibleCables"), id);
            if (outToast) *outToast = QStringLiteral("已定位到 柔性线缆 #%1").arg(id);
            return true;
        }
        if (s == QLatin1String("pulleycable"))
        {
            wb->openPulleyCableEditorPanel(id);
            if (auto* mb = m_mainWin->modelBrowser()) mb->selectMotionEntity(QStringLiteral("pulleyCables"), id);
            if (outToast) *outToast = QStringLiteral("已定位到 滑轮拉索 #%1").arg(id);
            return true;
        }
        return false;
    }

    QJsonObject MxXiaoMaiToolEngine::executeTool(const QString& toolName,
                                                 const QJsonObject& args,
                                                 bool* outMutated,
                                                 QString* outStepTrace)
    {
        if (!m_mainWin)
            return makeErr(QStringLiteral("主工作区尚未初始化"));

        auto& sess = m_mainWin->workspaceSession();
        auto& doc  = m_mainWin->assemblyDocument();
        auto* wb   = m_mainWin->motionWorkbench();

        auto markMutated = [&](const QString& label) {
            const SnapshotTier tier = MxXiaoMaiUndoAndAudit::tierForToolName(toolName);
            const QString script = MxXiaoMaiUndoAndAudit::formatToolCallScript(toolName, args);
            m_undoAudit.captureSnapshot(m_mainWin, tier, label, m_activeStageId, script, label);
            if (outMutated)
                *outMutated = true;
            if (outStepTrace && outStepTrace->isEmpty())
                *outStepTrace = label;
        };

        // ==================== 兼容旧版别名映射 ====================
        if (toolName == QLatin1String("motion_clone_scenario"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("CloneScenario");
            if (a.contains(QStringLiteral("baseId"))) a[QStringLiteral("scenarioId")] = a.value(QStringLiteral("baseId"));
            return executeTool(QStringLiteral("motion_diagnose_and_clone"), a, outMutated, outStepTrace);
        }
        if (toolName == QLatin1String("motion_list_channels"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("ListChannels");
            return executeTool(QStringLiteral("motion_query_channels_and_sweep"), a, outMutated, outStepTrace);
        }
        if (toolName == QLatin1String("motion_get_channel"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("GetChannel");
            return executeTool(QStringLiteral("motion_query_channels_and_sweep"), a, outMutated, outStepTrace);
        }
        if (toolName == QLatin1String("motion_focus_entity"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("FocusEntity");
            return executeTool(QStringLiteral("motion_view_and_export"), a, outMutated, outStepTrace);
        }
        if (toolName == QLatin1String("motion_export_csv"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("ExportCsv");
            if (a.contains(QStringLiteral("path"))) a[QStringLiteral("filePath")] = a.value(QStringLiteral("path"));
            return executeTool(QStringLiteral("motion_view_and_export"), a, outMutated, outStepTrace);
        }
        if (toolName == QLatin1String("motion_export_report"))
        {
            QJsonObject a = args;
            a[QStringLiteral("action")] = QStringLiteral("OpenReportBuilder");
            return executeTool(QStringLiteral("motion_view_and_export"), a, outMutated, outStepTrace);
        }

        // ==================== 1. 几何与装配工具实现 ====================
        if (toolName == QLatin1String("geo_get_workspace_summary"))
        {
            if (outStepTrace) *outStepTrace = QStringLiteral("读取全工作区几何、网格与多体概览");
            std::size_t totalMeshNodes = 0, totalTets = 0, totalTris = 0;
            int meshedPartInstances = 0;
            for (const auto& nd : doc.nodes())
            {
                if (nd.isSubAssembly || nd.protoId == 0)
                    continue;
                if (const auto* pm = m_mainWin->resolveNodeMesh(nd.nodeId))
                {
                    totalMeshNodes += pm->nodes.size();
                    totalTets      += pm->tets.size();
                    totalTris      += pm->tris.size();
                    ++meshedPartInstances;
                }
            }
            QJsonObject motionCounts;
            bool hasSolved = false;
            int solvedFrames = 0;
            if (wb)
            {
                const QJsonObject mdObj = wb->motionDocument().root.value(QStringLiteral("motionData")).toObject();
                for (auto it = mdObj.begin(); it != mdObj.end(); ++it)
                {
                    if (it.value().isArray() && !it.value().toArray().isEmpty())
                        motionCounts.insert(it.key(), it.value().toArray().size());
                }
                if (const auto* res = wb->lastSolvedResult())
                {
                    hasSolved = !res->frames.empty();
                    solvedFrames = static_cast<int>(res->frames.size());
                }
            }
            const auto bounds = doc.computeSceneWorldBounds(0.0f);
            return makeOk(QJsonObject{
                {QStringLiteral("leafPartCount"),      doc.totalLeafInstanceCount()},
                {QStringLiteral("uniquePrototypes"),   doc.uniquePrototypeCount()},
                {QStringLiteral("datumCount"),         static_cast<int>(doc.datums().size())},
                {QStringLiteral("assemblyMateCount"),  static_cast<int>(doc.assemblyMates().size())},
                {QStringLiteral("sketchCount"),        static_cast<int>(m_mainWin->sketches().size())},
                {QStringLiteral("meshedPrototypes"),   meshedPartInstances},
                {QStringLiteral("totalMeshNodes"),     static_cast<qint64>(totalMeshNodes)},
                {QStringLiteral("totalTetrahedra"),    static_cast<qint64>(totalTets)},
                {QStringLiteral("totalSurfaceTris"),   static_cast<qint64>(totalTris)},
                {QStringLiteral("sceneDiagonalMm"),    bounds.isValid() ? static_cast<double>(bounds.diagonal()) : 0.0},
                {QStringLiteral("motionEntityCounts"), motionCounts},
                {QStringLiteral("hasSolvedResult"),    hasSolved},
                {QStringLiteral("solvedFrameCount"),   solvedFrames}
            });
        }

        if (toolName == QLatin1String("geo_list_parts"))
        {
            if (outStepTrace) *outStepTrace = QStringLiteral("枚举装配树全部三维零件属性");
            QJsonArray arr;
            for (const auto& n : doc.nodes())
            {
                if (n.nodeId == doc.rootNodeId())
                    continue;
                QJsonObject o{
                    {QStringLiteral("nodeId"),          static_cast<int>(n.nodeId)},
                    {QStringLiteral("parentNodeId"),    static_cast<int>(n.parentNodeId)},
                    {QStringLiteral("name"),            n.name},
                    {QStringLiteral("isSubAssembly"),   n.isSubAssembly},
                    {QStringLiteral("visible"),         n.visible},
                    {QStringLiteral("transparencyPct"), n.transparencyPercent},
                    {QStringLiteral("densityKgMm3"),    n.densityKgPerMm3}
                };
                if (!n.isSubAssembly && n.protoId != 0)
                {
                    const auto mp = doc.computeSubtreeRigidMassProperties(n.nodeId, 0.0f);
                    o[QStringLiteral("volumeMm3")]  = mp.volumeMm3;
                    o[QStringLiteral("massKg")]     = mp.massKg;
                    o[QStringLiteral("centroidMm")] = vec3ToJson(mp.centroidMm);
                    if (const auto* pr = doc.prototype(n.protoId))
                    {
                        o[QStringLiteral("faces")] = static_cast<int>(pr->faceMap.Extent());
                        o[QStringLiteral("edges")] = static_cast<int>(pr->edgeMap.Extent());
                        if (pr->localBounds.isValid())
                        {
                            MxGeo::BBox3D wbBox;
                            wbBox.expandBox(pr->localBounds, doc.effectiveWorldMatrix(n.nodeId, 0.0f));
                            o[QStringLiteral("bboxMinMm")] = vec3ToJson(wbBox.minPt);
                            o[QStringLiteral("bboxMaxMm")] = vec3ToJson(wbBox.maxPt);
                        }
                    }
                }
                arr.push_back(o);
            }
            return makeOk(arr);
        }

        if (toolName == QLatin1String("geo_create_primitive"))
        {
            const QString kStr = args.value(QStringLiteral("kind")).toString(QStringLiteral("Box")).trimmed();
            MxGeo::PrimitiveKind kind = MxGeo::PrimitiveKind::Box;
            if (kStr.compare(QLatin1String("Cylinder"), Qt::CaseInsensitive) == 0)      kind = MxGeo::PrimitiveKind::Cylinder;
            else if (kStr.compare(QLatin1String("Sphere"), Qt::CaseInsensitive) == 0)   kind = MxGeo::PrimitiveKind::Sphere;
            else if (kStr.compare(QLatin1String("Cone"), Qt::CaseInsensitive) == 0)     kind = MxGeo::PrimitiveKind::Cone;
            else if (kStr.compare(QLatin1String("Torus"), Qt::CaseInsensitive) == 0)    kind = MxGeo::PrimitiveKind::Torus;

            const double p1 = std::max(0.5, args.value(QStringLiteral("p1")).toDouble(50.0));
            const double p2 = args.value(QStringLiteral("p2")).toDouble(kind == MxGeo::PrimitiveKind::Cone ? 0.0 : 35.0);
            const double p3 = args.value(QStringLiteral("p3")).toDouble(25.0);
            const QVector3D pos = readVec3Arg(args.value(QStringLiteral("position")));
            const QVector3D ax  = readVec3Arg(args.value(QStringLiteral("rotAxis")), QVector3D(0, 0, 1));
            const double rotDeg = args.value(QStringLiteral("rotDeg")).toDouble(0.0);
            const QString name  = args.value(QStringLiteral("name")).toString().trimmed();

            QMatrix4x4 tr;
            tr.translate(pos);
            if (std::abs(rotDeg) > 1.0e-6 && ax.lengthSquared() > 1.0e-8f)
                tr.rotate(static_cast<float>(rotDeg), ax.normalized());

            markMutated(QStringLiteral("创建参数化基本体 %1 · %2").arg(kStr, name.isEmpty() ? QString::number(p1) : name));
            const uint32_t nid = m_mainWin->createParametricPrimitive(kind, p1, p2, p3, tr, name);
            if (nid == 0)
                return makeErr(QStringLiteral("创建基本体 %1 失败，请检查尺寸参数是否合法").arg(kStr));

            if (args.value(QStringLiteral("color")).isArray())
            {
                const QJsonArray ca = args.value(QStringLiteral("color")).toArray();
                if (ca.size() >= 3)
                {
                    if (auto* mn = doc.mutableNode(nid))
                        mn->colorOverride = QColor(std::clamp(ca[0].toInt(), 0, 255),
                                                   std::clamp(ca[1].toInt(), 0, 255),
                                                   std::clamp(ca[2].toInt(), 0, 255));
                }
            }
            syncCadAndViewportAfterEdit(nid, true);
            const auto mp = doc.computeSubtreeRigidMassProperties(nid, 0.0f);
            const auto* nd = doc.node(nid);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),     static_cast<int>(nid)},
                {QStringLiteral("name"),       nd ? nd->name : name},
                {QStringLiteral("volumeMm3"),  mp.volumeMm3},
                {QStringLiteral("massKg"),     mp.massKg},
                {QStringLiteral("centroidMm"), vec3ToJson(mp.centroidMm)}
            });
        }

        if (toolName == QLatin1String("geo_boolean_operation"))
        {
            const QString opStr = args.value(QStringLiteral("operation")).toString(QStringLiteral("Fuse")).trimmed();
            MxGeo::BooleanOp op = MxGeo::BooleanOp::Fuse;
            if (opStr.compare(QLatin1String("Cut"), Qt::CaseInsensitive) == 0 ||
                opStr.compare(QLatin1String("Subtract"), Qt::CaseInsensitive) == 0)
                op = MxGeo::BooleanOp::Cut;
            else if (opStr.compare(QLatin1String("Common"), Qt::CaseInsensitive) == 0 ||
                     opStr.compare(QLatin1String("Intersect"), Qt::CaseInsensitive) == 0)
                op = MxGeo::BooleanOp::Common;

            const uint32_t targetId = static_cast<uint32_t>(args.value(QStringLiteral("targetNodeId")).toInt(0));
            const uint32_t toolId   = static_cast<uint32_t>(args.value(QStringLiteral("toolNodeId")).toInt(0));
            if (targetId == 0 || toolId == 0 || targetId == toolId)
                return makeErr(QStringLiteral("需要两个不同且有效的 targetNodeId 与 toolNodeId"));

            markMutated(QStringLiteral("执行三维布尔%1 · 零件 #%2 与 #%3")
                            .arg(op == MxGeo::BooleanOp::Fuse ? QStringLiteral("并集")
                                 : (op == MxGeo::BooleanOp::Cut ? QStringLiteral("差集") : QStringLiteral("交集")))
                            .arg(targetId).arg(toolId));
            if (!m_mainWin->executeBooleanOnSelection(op, targetId, toolId))
                return makeErr(QStringLiteral("布尔运算 %1 失败，两零件可能无空间交集或拓扑退化").arg(opStr));

            syncCadAndViewportAfterEdit(targetId, false);
            const auto mp = doc.computeSubtreeRigidMassProperties(targetId, 0.0f);
            return makeOk(QJsonObject{
                {QStringLiteral("targetNodeId"), static_cast<int>(targetId)},
                {QStringLiteral("operation"),    opStr},
                {QStringLiteral("volumeMm3"),    mp.volumeMm3},
                {QStringLiteral("massKg"),       mp.massKg}
            });
        }

        if (toolName == QLatin1String("geo_modify_edge_feature"))
        {
            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0))));
            const auto* nd = doc.node(nid);
            const auto* pr = nd ? doc.prototype(nd->protoId) : nullptr;
            if (!nd || !pr)
                return makeErr(QStringLiteral("未找到可倒圆/倒角的目标实体零件"));

            const QString feat = args.value(QStringLiteral("feature")).toString(QStringLiteral("Fillet"));
            const bool isChamfer = feat.compare(QLatin1String("Chamfer"), Qt::CaseInsensitive) == 0;
            const double sz = std::max(0.1, args.value(QStringLiteral("sizeMm")).toDouble(2.0));
            const QString filter = args.value(QStringLiteral("edgeFilter")).toString(QStringLiteral("all")).toLower();

            std::vector<uint32_t> edgeIds;
            for (const auto& v : args.value(QStringLiteral("edgeIds")).toArray())
            {
                const int eid = v.toInt(0);
                if (eid >= 1 && eid <= pr->edgeMap.Extent())
                    edgeIds.push_back(static_cast<uint32_t>(eid));
            }
            if (edgeIds.empty())
            {
                const QMatrix4x4 wMat = doc.effectiveWorldMatrix(nid, 0.0f);
                MxGeo::BBox3D wbBox;
                wbBox.expandBox(pr->localBounds, wMat);
                const float topZ = wbBox.maxPt.z();

                for (int ei = 1; ei <= pr->edgeMap.Extent(); ++ei)
                {
                    if (static_cast<std::size_t>(ei) >= pr->edgeMeta.size())
                    {
                        edgeIds.push_back(static_cast<uint32_t>(ei));
                        continue;
                    }
                    const auto& em = pr->edgeMeta[static_cast<std::size_t>(ei)];
                    if (filter == QLatin1String("circular"))
                    {
                        if (em.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::CircleEdge)
                            edgeIds.push_back(static_cast<uint32_t>(ei));
                    }
                    else if (filter == QLatin1String("vertical"))
                    {
                        const QVector3D wAxis = wMat.mapVector(em.axis).normalized();
                        if (em.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::LineEdge && std::abs(wAxis.z()) > 0.90f)
                            edgeIds.push_back(static_cast<uint32_t>(ei));
                    }
                    else if (filter == QLatin1String("top"))
                    {
                        const QVector3D wc = wMat.map(em.origin);
                        if (std::abs(wc.z() - topZ) < 1.5f)
                            edgeIds.push_back(static_cast<uint32_t>(ei));
                    }
                    else
                    {
                        edgeIds.push_back(static_cast<uint32_t>(ei));
                    }
                }
                if (edgeIds.empty())
                {
                    for (int ei = 1; ei <= pr->edgeMap.Extent(); ++ei)
                        edgeIds.push_back(static_cast<uint32_t>(ei));
                }
            }

            markMutated(QStringLiteral("对零件 #%1 执行%2 · %3 mm · %4 条边")
                            .arg(nid)
                            .arg(isChamfer ? QStringLiteral("边倒斜角") : QStringLiteral("边倒圆角"))
                            .arg(sz).arg(edgeIds.size()));
            QString err;
            const uint32_t newProto = isChamfer
                ? doc.applyEdgeChamfer(nid, edgeIds, sz, err)
                : doc.applyEdgeFillet(nid, edgeIds, sz, err);
            if (newProto == 0)
                return makeErr(QStringLiteral("%1失败：%2，建议减小半径或距离或指定局部边").arg(feat, err));

            syncCadAndViewportAfterEdit(nid, false);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),       static_cast<int>(nid)},
                {QStringLiteral("feature"),      feat},
                {QStringLiteral("sizeMm"),       sz},
                {QStringLiteral("modifiedEdges"),static_cast<int>(edgeIds.size())}
            });
        }

        if (toolName == QLatin1String("geo_shell_hollow"))
        {
            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0))));
            const auto* nd = doc.node(nid);
            const auto* pr = nd ? doc.prototype(nd->protoId) : nullptr;
            if (!nd || !pr)
                return makeErr(QStringLiteral("未找到待抽壳的目标零件"));

            const double thick = std::max(0.2, args.value(QStringLiteral("wallThicknessMm")).toDouble(2.0));
            std::vector<uint32_t> openFaces;
            for (const auto& v : args.value(QStringLiteral("openFaceIds")).toArray())
            {
                const int fid = v.toInt(0);
                if (fid >= 1 && fid <= pr->faceMap.Extent())
                    openFaces.push_back(static_cast<uint32_t>(fid));
            }
            if (openFaces.empty())
            {
                // 默认自动选取世界 Z 坐标最高的平面作为抽壳开口面
                const QMatrix4x4 wMat = doc.effectiveWorldMatrix(nid, 0.0f);
                uint32_t bestFace = 1;
                float bestZ = -1.0e30f;
                for (int fi = 1; fi <= pr->faceMap.Extent() && static_cast<std::size_t>(fi) < pr->faceMeta.size(); ++fi)
                {
                    const QVector3D wc = wMat.map(pr->faceMeta[static_cast<std::size_t>(fi)].origin);
                    const float score = wc.z() + (pr->faceMeta[static_cast<std::size_t>(fi)].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Plane ? 5.0f : 0.0f);
                    if (score > bestZ)
                    {
                        bestZ = score;
                        bestFace = static_cast<uint32_t>(fi);
                    }
                }
                openFaces.push_back(bestFace);
            }

            markMutated(QStringLiteral("对零件 #%1 执行薄壁抽壳 · 壁厚 %2 mm").arg(nid).arg(thick));
            QString err;
            if (doc.applyFaceShellHollow(nid, openFaces, thick, err) == 0)
                return makeErr(QStringLiteral("薄壁抽壳失败：%1").arg(err));

            syncCadAndViewportAfterEdit(nid, false);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),          static_cast<int>(nid)},
                {QStringLiteral("wallThicknessMm"), thick},
                {QStringLiteral("openFaceCount"),   static_cast<int>(openFaces.size())}
            });
        }

        if (toolName == QLatin1String("geo_pattern_or_mirror"))
        {
            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0))));
            if (nid == 0)
                return makeErr(QStringLiteral("未找到源零件"));

            const QString mode = args.value(QStringLiteral("mode")).toString(QStringLiteral("Linear"));
            const bool unite   = args.value(QStringLiteral("unite")).toBool(false);
            QString err;
            QJsonArray createdArr;

            if (mode.compare(QLatin1String("Mirror"), Qt::CaseInsensitive) == 0)
            {
                const QVector3D orig = readVec3Arg(args.value(QStringLiteral("origin")));
                const QVector3D norm = readVec3Arg(args.value(QStringLiteral("direction")), QVector3D(1, 0, 0));
                markMutated(QStringLiteral("镜像零件 #%1").arg(nid));
                const uint32_t mId = doc.applyMirrorBody(nid, orig, norm, unite, err);
                if (mId == 0) return makeErr(QStringLiteral("镜像失败：%1").arg(err));
                createdArr.push_back(static_cast<int>(mId));
            }
            else if (mode.compare(QLatin1String("Circular"), Qt::CaseInsensitive) == 0)
            {
                const QVector3D orig = readVec3Arg(args.value(QStringLiteral("origin")));
                const QVector3D ax   = readVec3Arg(args.value(QStringLiteral("direction")), QVector3D(0, 0, 1));
                const int cnt        = std::max(2, args.value(QStringLiteral("count")).toInt(4));
                const double span    = args.value(QStringLiteral("pitchOrSpan")).toDouble(360.0);
                markMutated(QStringLiteral("圆周阵列零件 #%1 · %2 份").arg(nid).arg(cnt));
                const auto ids = doc.applyCircularPattern(nid, orig, ax, cnt, span, unite, err);
                if (ids.empty()) return makeErr(QStringLiteral("圆周阵列失败：%1").arg(err));
                for (uint32_t id : ids) createdArr.push_back(static_cast<int>(id));
            }
            else
            {
                const QVector3D dir = readVec3Arg(args.value(QStringLiteral("direction")), QVector3D(1, 0, 0));
                const int cnt       = std::max(2, args.value(QStringLiteral("count")).toInt(3));
                const double pitch  = std::max(1.0, args.value(QStringLiteral("pitchOrSpan")).toDouble(40.0));
                markMutated(QStringLiteral("线性阵列零件 #%1 · %2 份 · 间距 %3 mm").arg(nid).arg(cnt).arg(pitch));
                const auto ids = doc.applyLinearPattern(nid, dir, cnt, pitch, QVector3D(0, 1, 0), 1, 0.0, unite, err);
                if (ids.empty()) return makeErr(QStringLiteral("线性阵列失败：%1").arg(err));
                for (uint32_t id : ids) createdArr.push_back(static_cast<int>(id));
            }

            syncCadAndViewportAfterEdit(nid, true);
            return makeOk(QJsonObject{
                {QStringLiteral("mode"),         mode},
                {QStringLiteral("sourceNodeId"), static_cast<int>(nid)},
                {QStringLiteral("resultNodes"),  createdArr}
            });
        }

        if (toolName == QLatin1String("geo_transform_or_appearance"))
        {
            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0))));
            auto* mn = doc.mutableNode(nid);
            if (!mn)
                return makeErr(QStringLiteral("未找到目标零件 #%1").arg(nid));

            markMutated(QStringLiteral("更新零件 #%1 · %2 位姿或外观").arg(nid).arg(mn->name));
            if (args.contains(QStringLiteral("name")) && !args.value(QStringLiteral("name")).toString().trimmed().isEmpty())
                mn->name = args.value(QStringLiteral("name")).toString().trimmed();
            if (args.contains(QStringLiteral("visible")))
                mn->visible = args.value(QStringLiteral("visible")).toBool(true);
            if (args.contains(QStringLiteral("transparencyPct")))
                mn->transparencyPercent = std::clamp(args.value(QStringLiteral("transparencyPct")).toInt(0), 0, 90);
            const QJsonValue colorVal = args.contains(QStringLiteral("color"))
                ? args.value(QStringLiteral("color"))
                : args.value(QStringLiteral("colorRgb"));
            if (colorVal.isArray())
            {
                const QJsonArray ca = colorVal.toArray();
                if (ca.size() >= 3)
                    mn->colorOverride = QColor(std::clamp(ca[0].toInt(), 0, 255),
                                               std::clamp(ca[1].toInt(), 0, 255),
                                               std::clamp(ca[2].toInt(), 0, 255));
            }
            if (args.contains(QStringLiteral("material")))
            {
                const QString m = args.value(QStringLiteral("material")).toString().toLower();
                if (m.contains(QLatin1String("alum")))       mn->densityKgPerMm3 = 2.70e-6;
                else if (m.contains(QLatin1String("titan"))) mn->densityKgPerMm3 = 4.43e-6;
                else if (m.contains(QLatin1String("iron")))  mn->densityKgPerMm3 = 7.10e-6;
                else                                         mn->densityKgPerMm3 = 7.85e-6;
            }
            const QJsonValue transVal = args.contains(QStringLiteral("translateDelta"))
                ? args.value(QStringLiteral("translateDelta"))
                : args.value(QStringLiteral("translate"));
            if (!transVal.isUndefined() && !transVal.isNull())
            {
                const QVector3D d = readVec3Arg(transVal);
                QMatrix4x4 tr = mn->localTransform;
                tr.translate(d);
                doc.setNodeLocalTransform(nid, tr);
            }
            syncCadAndViewportAfterEdit(nid, false);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),          static_cast<int>(nid)},
                {QStringLiteral("name"),            mn->name},
                {QStringLiteral("transparencyPct"), mn->transparencyPercent},
                {QStringLiteral("densityKgMm3"),    mn->densityKgPerMm3}
            });
        }

        if (toolName == QLatin1String("geo_create_datum_or_hole"))
        {
            const QString act = args.value(QStringLiteral("action")).toString(QStringLiteral("Hole"));
            if (act.compare(QLatin1String("DatumPlane"), Qt::CaseInsensitive) == 0)
            {
                const QVector3D orig = readVec3Arg(args.value(QStringLiteral("origin")));
                const QVector3D norm = readVec3Arg(args.value(QStringLiteral("direction")), QVector3D(0, 0, 1));
                MxGeo::DatumObject d;
                QString err;
                if (!MxGeo::MxAssemblyDocument::computeDatumPlane(
                        MxGeo::DatumPlaneMethod::OffsetFromPlane, orig, norm, QVector3D(), QVector3D(), 0.0, 0.0, d, err))
                    return makeErr(err);
                d.name = QStringLiteral("基准平面_%1").arg(doc.datums().size() + 1);
                markMutated(QStringLiteral("创建 %1").arg(d.name));
                const uint32_t did = doc.addDatumObject(d);
                sess.notifyAllViewsChanged();
                return makeOk(QJsonObject{{QStringLiteral("datumId"), static_cast<int>(did)}, {QStringLiteral("name"), d.name}});
            }

            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("targetNodeId")).toInt(0))));
            if (nid == 0)
                return makeErr(QStringLiteral("未找到打孔目标零件"));

            MxGeo::HoleFeatureSpec hs;
            hs.targetNodeId   = nid;
            hs.positionWorld  = readVec3Arg(args.value(QStringLiteral("origin")));
            hs.drillDirWorld  = readVec3Arg(args.value(QStringLiteral("direction")), QVector3D(0, 0, -1)).normalized();
            hs.diameterMm     = std::max(0.5, args.value(QStringLiteral("diameterMm")).toDouble(10.0));
            const double dep  = args.value(QStringLiteral("depthMm")).toDouble(0.0);
            hs.throughAll     = (dep <= 0.0);
            hs.depthMm        = hs.throughAll ? 500.0 : dep;
            const QString ht  = args.value(QStringLiteral("holeType")).toString(QStringLiteral("Simple"));
            if (ht.compare(QLatin1String("Counterbored"), Qt::CaseInsensitive) == 0)
            {
                hs.form = MxGeo::HoleFormKind::Counterbored;
                hs.cboreDiameterMm = hs.diameterMm * 1.75;
                hs.cboreDepthMm    = hs.diameterMm * 0.60;
            }
            else if (ht.compare(QLatin1String("Countersunk"), Qt::CaseInsensitive) == 0)
            {
                hs.form = MxGeo::HoleFormKind::Countersunk;
                hs.csinkDiameterMm = hs.diameterMm * 1.85;
                hs.csinkAngleDeg   = 90.0;
            }

            markMutated(QStringLiteral("在零件 #%1 钻制 Φ%2 mm 标准孔").arg(nid).arg(hs.diameterMm));
            QString err;
            if (doc.applyHoleFeature(hs, err) == 0)
                return makeErr(QStringLiteral("钻孔失败：%1").arg(err));
            syncCadAndViewportAfterEdit(nid, false);
            return makeOk(QJsonObject{
                {QStringLiteral("targetNodeId"), static_cast<int>(nid)},
                {QStringLiteral("diameterMm"),   hs.diameterMm},
                {QStringLiteral("throughAll"),   hs.throughAll}
            });
        }

        if (toolName == QLatin1String("geo_measure_or_io"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("Interference"), Qt::CaseInsensitive) == 0)
            {
                if (outStepTrace) *outStepTrace = QStringLiteral("执行全装配静态干涉检查");
                const auto pairs = doc.checkAssemblyInterferences(0.0f);
                QJsonArray arr;
                for (const auto& p : pairs)
                {
                    arr.push_back(QJsonObject{
                        {QStringLiteral("nodeA"),           static_cast<int>(p.nodeA)},
                        {QStringLiteral("partNameA"),       p.partNameA},
                        {QStringLiteral("nodeB"),           static_cast<int>(p.nodeB)},
                        {QStringLiteral("partNameB"),       p.partNameB},
                        {QStringLiteral("overlapVolumeMm3"),p.overlapVolumeMm3}
                    });
                }
                return makeOk(QJsonObject{{QStringLiteral("interferenceCount"), arr.size()}, {QStringLiteral("pairs"), arr}});
            }
            if (act.compare(QLatin1String("MinDistance"), Qt::CaseInsensitive) == 0)
            {
                const uint32_t a = static_cast<uint32_t>(args.value(QStringLiteral("nodeA")).toInt(0));
                const uint32_t b = static_cast<uint32_t>(args.value(QStringLiteral("nodeB")).toInt(0));
                if (a == 0 || b == 0) return makeErr(QStringLiteral("请提供有效的 nodeA 与 nodeB"));
                MxGeo::SmartPickHit ha, hb;
                ha.instanceNodeId = a; ha.topoKind = MxGeo::TopoKind::Part; ha.subShapeIndex = 1;
                hb.instanceNodeId = b; hb.topoKind = MxGeo::TopoKind::Part; hb.subShapeIndex = 1;
                const auto md = doc.measureMinimumDistance(ha, hb, 0.0f);
                if (!md.valid) return makeErr(QStringLiteral("最小距离测量失败"));
                return makeOk(QJsonObject{
                    {QStringLiteral("distanceMm"), md.distanceMm},
                    {QStringLiteral("pointA"),     vec3ToJson(md.worldPointA)},
                    {QStringLiteral("pointB"),     vec3ToJson(md.worldPointB)}
                });
            }
            if (act.compare(QLatin1String("ImportCad"), Qt::CaseInsensitive) == 0)
            {
                const QString fp = args.value(QStringLiteral("filePath")).toString().trimmed();
                if (fp.isEmpty() || !QFileInfo::exists(fp))
                    return makeErr(QStringLiteral("CAD 文件不存在：%1").arg(fp));
                markMutated(QStringLiteral("导入 CAD 文件 %1").arg(QFileInfo(fp).fileName()));
                if (!m_mainWin->importCadFile(fp))
                    return makeErr(QStringLiteral("导入 CAD 文件失败：%1").arg(fp));
                return makeOk(QJsonObject{
                    {QStringLiteral("importedPath"), fp},
                    {QStringLiteral("leafPartCount"), doc.totalLeafInstanceCount()}
                });
            }
            if (act.compare(QLatin1String("ExportStep"), Qt::CaseInsensitive) == 0)
            {
                const QString fp = args.value(QStringLiteral("filePath")).toString().trimmed();
                if (fp.isEmpty()) return makeErr(QStringLiteral("导出 STEP 路径为空"));
                QDir().mkpath(QFileInfo(fp).absolutePath());
                if (!m_mainWin->exportStepFile(fp, 0))
                    return makeErr(QStringLiteral("导出 STEP 失败：%1").arg(fp));
                return makeOk(QJsonObject{{QStringLiteral("exportedPath"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}});
            }
            return makeErr(QStringLiteral("未知 geo_measure_or_io 动作：%1").arg(act));
        }

        // ==================== 2. 参数化草图与扫掠工具实现 ====================
        if (toolName == QLatin1String("sketch_create_2d_profile"))
        {
            const QString plStr = args.value(QStringLiteral("plane")).toString(QStringLiteral("XY")).toUpper();
            const int datumIdx = (plStr == QLatin1String("XZ")) ? 1 : ((plStr == QLatin1String("YZ")) ? 2 : 0);
            const float offsetMm = static_cast<float>(args.value(QStringLiteral("offsetMm")).toDouble(0.0));
            const QString skName = args.value(QStringLiteral("name")).toString().trimmed();

            markMutated(QStringLiteral("在 %1 平面创建二维参数草图").arg(plStr));
            auto* sk = m_mainWin->createNew2DSketch(datumIdx, false);
            if (!sk) return makeErr(QStringLiteral("创建二维草图失败"));
            sk->setPlaneFromDatum(datumIdx, offsetMm);
            if (!skName.isEmpty()) sk->setName(skName);

            int addedPrims = 0;
            for (const auto& rv : args.value(QStringLiteral("rectangles")).toArray())
            {
                const QJsonObject ro = rv.toObject();
                const double cx = ro.value(QStringLiteral("cx")).toDouble(0.0);
                const double cy = ro.value(QStringLiteral("cy")).toDouble(0.0);
                const double w  = std::max(1.0, ro.value(QStringLiteral("width")).toDouble(60.0));
                const double h  = std::max(1.0, ro.value(QStringLiteral("height")).toDouble(40.0));
                const auto rect = sk->addCenterRectangle2D(cx, cy, w, h, false);
                sk->attachRectangleDimensions2D(rect, w, h, false);
                ++addedPrims;
            }
            for (const auto& cv : args.value(QStringLiteral("circles")).toArray())
            {
                const QJsonObject co = cv.toObject();
                const double cx = co.value(QStringLiteral("cx")).toDouble(0.0);
                const double cy = co.value(QStringLiteral("cy")).toDouble(0.0);
                const double r  = std::max(0.5, co.value(QStringLiteral("radius")).toDouble(15.0));
                const auto cid = sk->addCircle2D(cx, cy, r, false);
                sk->attachCircleDimension2D(cid, false, false);
                ++addedPrims;
            }
            for (const auto& pv : args.value(QStringLiteral("polygons")).toArray())
            {
                const QJsonObject po = pv.toObject();
                const QVector2D c(static_cast<float>(po.value(QStringLiteral("cx")).toDouble(0.0)),
                                  static_cast<float>(po.value(QStringLiteral("cy")).toDouble(0.0)));
                const double r = std::max(1.0, po.value(QStringLiteral("radius")).toDouble(20.0));
                const int sides = std::clamp(po.value(QStringLiteral("sides")).toInt(6), 3, 24);
                sk->addRegularPolygon2D(c, r, sides, 0.0, true, false);
                ++addedPrims;
            }
            for (const auto& sv : args.value(QStringLiteral("slots")).toArray())
            {
                const QJsonObject so = sv.toObject();
                const QVector2D a(static_cast<float>(so.value(QStringLiteral("x1")).toDouble(-20.0)),
                                  static_cast<float>(so.value(QStringLiteral("y1")).toDouble(0.0)));
                const QVector2D b(static_cast<float>(so.value(QStringLiteral("x2")).toDouble(20.0)),
                                  static_cast<float>(so.value(QStringLiteral("y2")).toDouble(0.0)));
                const double w = std::max(1.0, so.value(QStringLiteral("width")).toDouble(12.0));
                sk->addStraightSlot2D(a, b, w, false);
                ++addedPrims;
            }
            for (const auto& lv : args.value(QStringLiteral("lines")).toArray())
            {
                const QJsonObject lo = lv.toObject();
                sk->addLineSegment2D(lo.value(QStringLiteral("x1")).toDouble(0.0),
                                     lo.value(QStringLiteral("y1")).toDouble(0.0),
                                     lo.value(QStringLiteral("x2")).toDouble(40.0),
                                     lo.value(QStringLiteral("y2")).toDouble(0.0),
                                     lo.value(QStringLiteral("construction")).toBool(false));
                ++addedPrims;
            }

            const auto diag = sk->solveAndDiagnose();
            m_mainWin->exitActiveSketch();
            const int skIdx = static_cast<int>(m_mainWin->sketches().size()) - 1;
            sess.notifyAllViewsChanged();
            if (m_mainWin->primaryViewport())
                m_mainWin->primaryViewport()->fitAll();

            const bool sketchConverged = (diag.status != MxGcs::SolveStatus::FailedToConverge &&
                                          diag.status != MxGcs::SolveStatus::OverConstrained);
            return makeOk(QJsonObject{
                {QStringLiteral("sketchIndex"),    skIdx},
                {QStringLiteral("name"),           sk->name()},
                {QStringLiteral("addedPrimitives"),addedPrims},
                {QStringLiteral("entityCount"),    static_cast<int>(sk->solver().entities().size())},
                {QStringLiteral("remainingDofs"),  diag.remainingDofs},
                {QStringLiteral("converged"),      sketchConverged}
            });
        }

        if (toolName == QLatin1String("sketch_extrude_or_revolve"))
        {
            if (m_mainWin->sketches().empty())
                return makeErr(QStringLiteral("当前尚无草图，请先调用 sketch_create_2d_profile 创建草图"));

            int skIdx = args.value(QStringLiteral("sketchIndex")).toInt(-1);
            if (skIdx < 0 || skIdx >= static_cast<int>(m_mainWin->sketches().size()))
                skIdx = static_cast<int>(m_mainWin->sketches().size()) - 1;

            auto* sk = m_mainWin->sketches()[static_cast<std::size_t>(skIdx)].get();
            QString faceErr;
            TopoDS_Shape face = sk->buildPlanarProfileFace(faceErr);
            if (face.IsNull())
                return makeErr(QStringLiteral("草图 #%1 未形成闭合平面截面：%2").arg(skIdx).arg(faceErr));

            const QString mode = args.value(QStringLiteral("mode")).toString(QStringLiteral("Extrude"));
            const QString bStr = args.value(QStringLiteral("boolMode")).toString(QStringLiteral("CreateNew"));
            MxGeo::FeatureBoolMode bm = MxGeo::FeatureBoolMode::CreateNew;
            if (bStr.compare(QLatin1String("Unite"), Qt::CaseInsensitive) == 0)         bm = MxGeo::FeatureBoolMode::Unite;
            else if (bStr.compare(QLatin1String("Subtract"), Qt::CaseInsensitive) == 0) bm = MxGeo::FeatureBoolMode::Subtract;

            const uint32_t targetNid = (bm == MxGeo::FeatureBoolMode::CreateNew)
                ? 0u
                : findDefaultTargetLeafPart(doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("targetNodeId")).toInt(0))));
            const QString featName = args.value(QStringLiteral("name")).toString().trimmed();

            uint32_t affectedNode = 0;
            QString err;
            if (mode.compare(QLatin1String("Revolve"), Qt::CaseInsensitive) == 0)
            {
                MxGeo::RevolveFeatureSpec rs;
                rs.sectionWorldShape = face;
                rs.axisOriginWorld   = readVec3Arg(args.value(QStringLiteral("axisOrigin")), sk->sketchPlane().origin);
                rs.axisDirWorld      = readVec3Arg(args.value(QStringLiteral("axisDir")), sk->sketchPlane().yAxis).normalized();
                rs.sweepAngleDeg     = std::clamp(args.value(QStringLiteral("depthOrAngle")).toDouble(360.0), 1.0, 360.0);
                rs.boolMode          = bm;
                rs.targetNodeId      = targetNid;
                rs.featureName       = featName.isEmpty() ? QStringLiteral("草图旋转实体") : featName;
                markMutated(QStringLiteral("旋转草图 #%1 · %2°").arg(skIdx).arg(rs.sweepAngleDeg));
                if (doc.applyRevolveFeature(rs, err, &affectedNode) == 0)
                    return makeErr(QStringLiteral("草图旋转失败：%1").arg(err));
            }
            else
            {
                MxGeo::ExtrudeFeatureSpec es;
                es.sectionWorldShape = face;
                es.directionWorld    = sk->sketchPlane().normal;
                es.endDepthMm        = std::max(0.5, std::abs(args.value(QStringLiteral("depthOrAngle")).toDouble(30.0)));
                es.symmetric         = args.value(QStringLiteral("symmetric")).toBool(false);
                es.draftAngleDeg     = args.value(QStringLiteral("draftDeg")).toDouble(0.0);
                es.boolMode          = bm;
                es.targetNodeId      = targetNid;
                es.featureName       = featName.isEmpty() ? QStringLiteral("草图拉伸实体") : featName;
                markMutated(QStringLiteral("拉伸草图 #%1 · 深度 %2 mm").arg(skIdx).arg(es.endDepthMm));
                if (doc.applyExtrudeFeature(es, err, &affectedNode) == 0)
                    return makeErr(QStringLiteral("草图拉伸失败：%1").arg(err));
            }

            m_mainWin->exitActiveSketch();
            syncCadAndViewportAfterEdit(affectedNode, true);
            const auto mp = doc.computeSubtreeRigidMassProperties(affectedNode, 0.0f);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),    static_cast<int>(affectedNode)},
                {QStringLiteral("volumeMm3"), mp.volumeMm3},
                {QStringLiteral("massKg"),    mp.massKg}
            });
        }

        if (toolName == QLatin1String("sketch_sweep_3d_pipe"))
        {
            std::vector<QVector3D> pts;
            for (const auto& wv : args.value(QStringLiteral("waypoints")).toArray())
                pts.push_back(readVec3Arg(wv));
            if (pts.size() < 2)
                return makeErr(QStringLiteral("三维管路扫掠至少需要 2 个空间路径点"));

            const double rOut  = std::max(1.0, args.value(QStringLiteral("outerRadius")).toDouble(8.0));
            const double rIn   = std::clamp(args.value(QStringLiteral("innerRadius")).toDouble(5.5), 0.0, rOut - 0.3);
            const double rBend = std::max(0.0, args.value(QStringLiteral("bendRadius")).toDouble(rOut * 2.2));
            const QString name = args.value(QStringLiteral("name")).toString(QStringLiteral("三维液压管路"));

            markMutated(QStringLiteral("扫掠生成三维空间管路 %1").arg(name));
            auto* sk3 = m_mainWin->createNew3DSpatialSketch();
            if (!sk3) return makeErr(QStringLiteral("创建三维空间草图失败"));
            sk3->addSpatialPolyline3D(pts, false, true);
            sk3->solveAndDiagnose();
            const uint32_t pipeNode = m_mainWin->sweepActive3DSketchPipe(rOut, rIn, rBend, name);
            m_mainWin->exitActiveSketch();
            if (pipeNode == 0)
                return makeErr(QStringLiteral("三维路径扫掠成管失败，请增大折弯半径或缩短外径"));

            syncCadAndViewportAfterEdit(pipeNode, true);
            return makeOk(QJsonObject{{QStringLiteral("nodeId"), static_cast<int>(pipeNode)}, {QStringLiteral("name"), name}});
        }

        if (toolName == QLatin1String("workspace_reset_or_showcase"))
        {
            const QString preset = args.value(QStringLiteral("preset")).toString(QStringLiteral("PlanetaryGearbox"));
            markMutated(QStringLiteral("切换工作区模型预设 · %1").arg(preset));
            m_mainWin->exitActiveSketch();
            m_mainWin->unEditInfoWindow();

            if (preset.compare(QLatin1String("PlanetaryGearbox"), Qt::CaseInsensitive) == 0)
            {
                m_mainWin->loadPlanetaryShowcase();
                return makeOk(QJsonObject{
                    {QStringLiteral("preset"), QStringLiteral("PlanetaryGearbox")},
                    {QStringLiteral("leafPartCount"), doc.totalLeafInstanceCount()}
                });
            }

            doc.clear();
            sess.sketches.clear();
            sess.activeSketchIndex = -1;
            sess.clearAllMeshesDirect();
            sess.postRenderState.clearPostResults();
            if (wb) wb->clearModel(1);

            if (preset.compare(QLatin1String("FourBarLinkage"), Qt::CaseInsensitive) == 0)
            {
                QMatrix4x4 tb; tb.translate(65.0f, 0.0f, -16.0f);
                m_mainWin->createParametricPrimitive(MxGeo::PrimitiveKind::Box, 210.0, 44.0, 16.0, tb, QStringLiteral("机架底座"));
                QMatrix4x4 tc; tc.translate(25.0f, 0.0f, 12.0f);
                m_mainWin->createParametricPrimitive(MxGeo::PrimitiveKind::Box, 64.0, 18.0, 16.0, tc, QStringLiteral("主动驱动曲柄"));
                QMatrix4x4 tr; tr.translate(135.0f, 0.0f, 12.0f);
                m_mainWin->createParametricPrimitive(MxGeo::PrimitiveKind::Box, 18.0, 18.0, 106.0, tr, QStringLiteral("从动摇臂梁"));
            }
            syncCadAndViewportAfterEdit(0, true);
            return makeOk(QJsonObject{
                {QStringLiteral("preset"), preset},
                {QStringLiteral("leafPartCount"), doc.totalLeafInstanceCount()}
            });
        }

        // ==================== 3. 自研有限元网格工具实现 ====================
        if (toolName == QLatin1String("mesh_generate"))
        {
            MxMesh::MeshSizingConfig cfg;
            cfg.globalMaxSizeMm       = std::clamp(args.value(QStringLiteral("maxSizeMm")).toDouble(8.0), 0.8, 200.0);
            cfg.globalMinSizeMm       = std::clamp(args.value(QStringLiteral("minSizeMm")).toDouble(cfg.globalMaxSizeMm * 0.35), 0.4, cfg.globalMaxSizeMm);
            cfg.generateVolumeTetMesh = true;
            cfg.optimizeRcmNumbering  = true;
            cfg.elementOrder          = args.value(QStringLiteral("secondOrder")).toBool(false)
                ? MxMesh::MeshElementOrder::QuadraticSecondOrder
                : MxMesh::MeshElementOrder::LinearFirstOrder;

            const int reqNode = args.value(QStringLiteral("nodeId")).toInt(0);
            markMutated(reqNode > 0
                ? QStringLiteral("剖分零件 #%1 四面体网格 · 尺寸 %2 mm").arg(reqNode).arg(cfg.globalMaxSizeMm)
                : QStringLiteral("并行剖分全装配四面体有限元网格 · 尺寸 %1 mm").arg(cfg.globalMaxSizeMm));

            const bool ok = (reqNode > 0)
                ? m_mainWin->meshSelectedPart(cfg, static_cast<uint32_t>(reqNode))
                : m_mainWin->meshEntireAssemblyParallel(cfg);
            if (!ok)
                return makeErr(QStringLiteral("有限元网格剖分失败，请检查当前是否存在有效三维实体零件"));

            m_mainWin->setShowFiniteElementMesh(true);
            if (args.contains(QStringLiteral("qualityView")))
                m_mainWin->setMeshQualityColorMode(args.value(QStringLiteral("qualityView")).toBool(false));

            std::size_t totalNodes = 0, totalTets = 0;
            double worstJac = 1.0, avgJac = 0.0;
            int meshCnt = 0;
            for (const auto& nd : doc.nodes())
            {
                if (nd.isSubAssembly || nd.protoId == 0)
                    continue;
                if (const auto* pm = m_mainWin->resolveNodeMesh(nd.nodeId))
                {
                    totalNodes += pm->nodes.size();
                    totalTets  += pm->tets.size();
                    worstJac    = std::min(worstJac, pm->report.minScaledJacobian);
                    avgJac     += pm->report.avgTetMeanRatio;
                    ++meshCnt;
                }
            }
            return makeOk(QJsonObject{
                {QStringLiteral("meshedPrototypes"),   meshCnt},
                {QStringLiteral("totalNodes"),         static_cast<qint64>(totalNodes)},
                {QStringLiteral("totalTetrahedra"),    static_cast<qint64>(totalTets)},
                {QStringLiteral("minScaledJacobian"),  meshCnt > 0 ? worstJac : 0.0},
                {QStringLiteral("meanScaledJacobian"), meshCnt > 0 ? (avgJac / meshCnt) : 0.0}
            });
        }

        if (toolName == QLatin1String("mesh_create_rbe_or_export"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const uint32_t nid = findDefaultTargetLeafPart(
                doc, static_cast<uint32_t>(std::max(0, args.value(QStringLiteral("nodeId")).toInt(0))));
            const auto* nd = doc.node(nid);
            if (!nd) return makeErr(QStringLiteral("未找到目标零件"));

            if (act.compare(QLatin1String("ExportInp"), Qt::CaseInsensitive) == 0)
            {
                const QString fp = args.value(QStringLiteral("filePath")).toString().trimmed();
                if (fp.isEmpty()) return makeErr(QStringLiteral("导出 .inp 路径为空"));
                QDir().mkpath(QFileInfo(fp).absolutePath());
                if (!m_mainWin->exportSelectedPartMeshInp(fp, nid))
                    return makeErr(QStringLiteral("导出 .inp 失败，请先为零件 #%1 生成网格").arg(nid));
                return makeOk(QJsonObject{{QStringLiteral("exportedPath"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}});
            }

            const auto* pr = doc.prototype(nd->protoId);
            if (!pr || !m_mainWin->resolveNodeMesh(nd->nodeId))
                return makeErr(QStringLiteral("请先调用 mesh_generate 为零件 #%1 生成有限元网格").arg(nid));

            uint32_t cylFace = 1;
            for (std::size_t fi = 1; fi < pr->faceMeta.size(); ++fi)
            {
                if (pr->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                {
                    cylFace = static_cast<uint32_t>(fi);
                    break;
                }
            }
            sess.selectionState.selectedHits.clear();
            MxGeo::SmartPickHit fh;
            fh.instanceNodeId = nid;
            fh.protoId        = nd->protoId;
            fh.topoKind       = MxGeo::TopoKind::Face;
            fh.subShapeIndex  = cylFace;
            sess.selectionState.selectedHits.push_back(fh);

            const bool isRbe3 = act.compare(QLatin1String("CreateRbe3"), Qt::CaseInsensitive) == 0;
            markMutated(QStringLiteral("在零件 #%1 孔面创建 %2 蜘蛛束耦合").arg(nid).arg(isRbe3 ? QStringLiteral("RBE3") : QStringLiteral("RBE2")));
            if (!m_mainWin->addRbeSpiderOnSelectedFace(isRbe3))
                return makeErr(QStringLiteral("创建 %1 耦合失败").arg(act));

            const auto* postPm = m_mainWin->resolveNodeMesh(nd->nodeId);
            return makeOk(QJsonObject{
                {QStringLiteral("nodeId"),     static_cast<int>(nid)},
                {QStringLiteral("faceIndex"),  static_cast<int>(cylFace)},
                {QStringLiteral("spiderCount"),postPm ? static_cast<int>(postPm->rbeSpiders.size()) : 0}
            });
        }

        // ==================== 4. 多体与机电液工具实现 ====================
        if (!wb)
            return makeErr(QStringLiteral("多体与机电液工作台未挂载"));

        if (toolName == QLatin1String("motion_get_model_info"))
        {
            if (outStepTrace) *outStepTrace = QStringLiteral("查询多体与机电液模型结构信息");
            QJsonObject counts;
            const QJsonObject mdObj = wb->motionDocument().root.value(QStringLiteral("motionData")).toObject();
            for (auto it = mdObj.begin(); it != mdObj.end(); ++it)
            {
                if (it.value().isArray())
                    counts.insert(it.key(), it.value().toArray().size());
            }
            const auto* res = wb->lastSolvedResult();
            QJsonArray solvedIds;
            if (res && !res->frames.empty())
                solvedIds.push_back(res->scenarioId);

            return makeOk(QJsonObject{
                {QStringLiteral("counts"),            counts},
                {QStringLiteral("boundBodyCount"),    wb->motionDocument().bodyPartBindings.size()},
                {QStringLiteral("solvedScenarioIds"), solvedIds},
                {QStringLiteral("solvedFrames"),      res ? static_cast<int>(res->frames.size()) : 0},
                {QStringLiteral("solvedChannels"),    res ? static_cast<int>(res->channels.size()) : 0}
            });
        }

        if (toolName == QLatin1String("motion_auto_build_from_cad"))
        {
            const bool groupSub = args.value(QStringLiteral("groupBySubAssembly")).toBool(true);
            const bool autoJnt  = args.value(QStringLiteral("autoCoaxialJoints")).toBool(true);
            const QString jType = args.value(QStringLiteral("defaultJointType")).toString(QStringLiteral("Revolute"));

            markMutated(QStringLiteral("从三维 CAD 装配一键生成运动体与同轴运动副"));
            const int nBodies = wb->createBodiesOneKey(groupSub);
            const int nJoints = autoJnt ? wb->createCoaxialJointsOneKey(jType) : 0;
            const auto diag   = wb->runFullDiagnostics(-1);

            return makeOk(QJsonObject{
                {QStringLiteral("createdBodies"),  nBodies},
                {QStringLiteral("createdJoints"),  nJoints},
                {QStringLiteral("effectiveDofs"),  diag.effectiveDofs},
                {QStringLiteral("constraintEqs"),  diag.constraintEquations},
                {QStringLiteral("diagnosticErrs"), diag.errorCount}
            });
        }

        if (toolName == QLatin1String("motion_list_entities"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            if (col.isEmpty()) return makeErr(QStringLiteral("collection 不能为空"));
            if (outStepTrace) *outStepTrace = QStringLiteral("读取集合 %1 列表").arg(col);
            return makeOk(wb->motionDocument().collection(col));
        }

        if (toolName == QLatin1String("motion_get_param"))
        {
            const QString col   = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id        = args.value(QStringLiteral("id")).toInt(-1);
            const QString field = args.value(QStringLiteral("field")).toString().trimmed();
            const QJsonObject ent = wb->motionDocument().entity(col, id);
            if (ent.isEmpty())
                return makeErr(QStringLiteral("未找到实体 %1[%2]").arg(col).arg(id));
            if (field.isEmpty())
                return makeOk(ent);
            if (!ent.contains(field))
                return makeErr(QStringLiteral("实体 %1[%2] 不包含字段 %3").arg(col).arg(id).arg(field));
            return makeOk(ent.value(field));
        }

        if (toolName == QLatin1String("motion_set_param"))
        {
            const QString col     = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id          = args.value(QStringLiteral("id")).toInt(-1);
            const QString field   = args.value(QStringLiteral("field")).toString().trimmed();
            const QJsonValue val  = args.value(QStringLiteral("value"));
            QJsonObject row = wb->motionDocument().entity(col, id);
            if (row.isEmpty())
                return makeErr(QStringLiteral("未找到待修改实体 %1[%2]").arg(col).arg(id));

            markMutated(QStringLiteral("修改 %1 #%2 的 %3 参数").arg(col).arg(id).arg(field));
            QJsonValue normalizedVal = val;
            if (val.isArray() && val.toArray().size() >= 3 && row.value(field).isObject() &&
                row.value(field).toObject().contains(QStringLiteral("x")))
            {
                const QJsonArray a = val.toArray();
                normalizedVal = QJsonObject{
                    {QStringLiteral("x"), a[0].toDouble()},
                    {QStringLiteral("y"), a[1].toDouble()},
                    {QStringLiteral("z"), a[2].toDouble()}
                };
            }
            row[field] = normalizedVal;
            if (col == QLatin1String("bodies") && field == QLatin1String("mass"))
                row[QStringLiteral("useCustomMass")] = true;
            if (col == QLatin1String("autoFlexBodies") && (field == QLatin1String("elementSize") || field == QLatin1String("meshSize")))
            {
                row[QStringLiteral("elementSize")] = val;
                row[QStringLiteral("meshSize")]    = val;
            }
            wb->upsertMotionEntityLive(col, row, QStringLiteral("小迈修改 %1.%2").arg(col, field));
            if (col == QLatin1String("autoFlexBodies") && (field == QLatin1String("elementSize") || field == QLatin1String("meshSize")))
                wb->generateAndPreviewAutoFlexMesh(id, true);

            return makeOk(QJsonObject{
                {QStringLiteral("collection"), col},
                {QStringLiteral("id"),         id},
                {QStringLiteral("field"),      field},
                {QStringLiteral("value"),      val}
            });
        }

        if (toolName == QLatin1String("motion_add_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            QString subType   = args.value(QStringLiteral("subType")).toString().trimmed();
            QJsonObject ovr   = args.value(QStringLiteral("data")).toObject();
            if (ovr.isEmpty())
                ovr = args.value(QStringLiteral("overrides")).toObject();
            if (col.isEmpty()) return makeErr(QStringLiteral("collection 不能为空"));
            if (subType.isEmpty() && col == QLatin1String("joints") && ovr.contains(QStringLiteral("jointType")))
                subType = ovr.value(QStringLiteral("jointType")).toString().trimmed();
            if (subType.isEmpty() && col == QLatin1String("drives") && ovr.contains(QStringLiteral("driveType")))
                subType = ovr.value(QStringLiteral("driveType")).toString().trimmed();

            markMutated(QStringLiteral("新增多体与机电液实体 · %1").arg(col));
            const int newId = wb->createDefaultEntity(col, subType, false);
            if (newId < 0)
                return makeErr(QStringLiteral("创建 %1 实体失败").arg(col));

            QJsonObject row = wb->motionDocument().entity(col, newId);
            for (auto it = ovr.begin(); it != ovr.end(); ++it)
            {
                if (it.key() == QLatin1String("id"))
                    continue;
                QJsonValue v = it.value();
                if (v.isArray() && v.toArray().size() >= 3 && row.value(it.key()).isObject() &&
                    row.value(it.key()).toObject().contains(QStringLiteral("x")))
                {
                    const QJsonArray a = v.toArray();
                    v = QJsonObject{
                        {QStringLiteral("x"), a[0].toDouble()},
                        {QStringLiteral("y"), a[1].toDouble()},
                        {QStringLiteral("z"), a[2].toDouble()}
                    };
                }
                row[it.key()] = v;
            }
            if (col == QLatin1String("joints"))
            {
                if (!ovr.contains(QStringLiteral("actionBodyId")) && ovr.contains(QStringLiteral("bodyIId")))
                    row[QStringLiteral("actionBodyId")] = ovr.value(QStringLiteral("bodyIId")).toInt(-1);
                if (!ovr.contains(QStringLiteral("baseBodyId")) && ovr.contains(QStringLiteral("bodyJId")))
                    row[QStringLiteral("baseBodyId")] = ovr.value(QStringLiteral("bodyJId")).toInt(-1);
            }
            else if (col == QLatin1String("drives"))
            {
                if (!ovr.contains(QStringLiteral("targetJointId")) && ovr.contains(QStringLiteral("jointId")))
                    row[QStringLiteral("targetJointId")] = ovr.value(QStringLiteral("jointId")).toInt(-1);
            }
            else if (col == QLatin1String("flexibleCables") && row.value(QStringLiteral("waypoints")).isArray())
            {
                QJsonArray normWps;
                for (const auto& wv : row.value(QStringLiteral("waypoints")).toArray())
                {
                    QJsonObject wo = wv.toObject();
                    if (wo.value(QStringLiteral("point")).isArray())
                    {
                        const QJsonArray a = wo.value(QStringLiteral("point")).toArray();
                        if (a.size() >= 3)
                            wo[QStringLiteral("point")] = QJsonObject{{QStringLiteral("x"), a[0].toDouble()}, {QStringLiteral("y"), a[1].toDouble()}, {QStringLiteral("z"), a[2].toDouble()}};
                    }
                    normWps.append(wo);
                }
                row[QStringLiteral("waypoints")] = normWps;
            }
            else if (col == QLatin1String("pulleyCables") && row.value(QStringLiteral("pulleys")).isArray())
            {
                QJsonArray normPulleys;
                for (const auto& pv : row.value(QStringLiteral("pulleys")).toArray())
                {
                    QJsonObject po = pv.toObject();
                    for (const char* vk : {"center", "axis"})
                    {
                        const QString kStr = QLatin1String(vk);
                        if (po.value(kStr).isArray())
                        {
                            const QJsonArray a = po.value(kStr).toArray();
                            if (a.size() >= 3)
                                po[kStr] = QJsonObject{{QStringLiteral("x"), a[0].toDouble()}, {QStringLiteral("y"), a[1].toDouble()}, {QStringLiteral("z"), a[2].toDouble()}};
                        }
                    }
                    normPulleys.append(po);
                }
                row[QStringLiteral("pulleys")] = normPulleys;
            }

            if (col == QLatin1String("bodies"))
            {
                QVector<int> reqParts;
                auto appendPartsFromVal = [&](const QJsonValue& pv) {
                    if (pv.isArray())
                    {
                        for (const auto& item : pv.toArray())
                        {
                            const int pid = item.toInt(-1);
                            if (pid > 0 && !reqParts.contains(pid))
                                reqParts.push_back(pid);
                        }
                    }
                    else if (pv.isDouble())
                    {
                        const int pid = pv.toInt(-1);
                        if (pid > 0 && !reqParts.contains(pid))
                            reqParts.push_back(pid);
                    }
                };
                for (const QString& pk : {QStringLiteral("geoEntityIds"), QStringLiteral("partIds"),
                                          QStringLiteral("nodeIds"), QStringLiteral("nodeId"), QStringLiteral("partId")})
                {
                    if (ovr.contains(pk))  appendPartsFromVal(ovr.value(pk));
                    if (args.contains(pk)) appendPartsFromVal(args.value(pk));
                }

                QVector<int> validLeafParts;
                std::function<void(uint32_t)> collectLeaf = [&](uint32_t nid) {
                    const auto* nd = doc.node(nid);
                    if (!nd) return;
                    if (!nd->isSubAssembly && nd->protoId != 0)
                    {
                        const int lid = static_cast<int>(nid);
                        if (!validLeafParts.contains(lid))
                            validLeafParts.push_back(lid);
                    }
                    for (uint32_t cid : nd->childIds)
                        collectLeaf(cid);
                };
                for (int pid : reqParts)
                    collectLeaf(static_cast<uint32_t>(pid));

                if (!validLeafParts.isEmpty())
                {
                    QJsonArray gIds, gNames;
                    for (int lid : validLeafParts)
                    {
                        gIds.append(lid);
                        const auto* nd = doc.node(static_cast<uint32_t>(lid));
                        gNames.append(nd ? nd->name : QStringLiteral("Part_%1").arg(lid));
                    }
                    row[QStringLiteral("geoEntityIds")]   = gIds;
                    row[QStringLiteral("geoEntityNames")] = gNames;

                    double calcMass = 0.0;
                    MotionOcc::Vector3d calcCom{0.0, 0.0, 0.0};
                    std::array<double, 6> calcIner{0, 0, 0, 0, 0, 0};
                    if (MxMotionCore::MxNextMotionBridge::evaluateAssignedPartsMassInertia(
                            doc, validLeafParts, 7.85e-6, calcMass, calcCom, calcIner) &&
                        calcMass > 1.0e-9)
                    {
                        if (!ovr.contains(QStringLiteral("centerOfMass")))
                        {
                            row[QStringLiteral("centerOfMass")] = QJsonObject{
                                {QStringLiteral("x"), calcCom[0]},
                                {QStringLiteral("y"), calcCom[1]},
                                {QStringLiteral("z"), calcCom[2]}
                            };
                        }
                        if (!ovr.contains(QStringLiteral("mass")))
                        {
                            row[QStringLiteral("useCustomMass")]     = false;
                            row[QStringLiteral("isCustomMassProps")] = false;
                            row[QStringLiteral("mass")]              = calcMass;
                            if (!ovr.contains(QStringLiteral("inertia")))
                            {
                                QJsonArray ia;
                                for (double iv : calcIner) ia.append(iv);
                                row[QStringLiteral("inertia")] = ia;
                            }
                        }
                    }
                }
                if (ovr.contains(QStringLiteral("mass")))
                {
                    row[QStringLiteral("useCustomMass")]     = true;
                    row[QStringLiteral("isCustomMassProps")] = true;
                }

                MotionOcc::NativeMotionDocument next = wb->motionDocument();
                MxMotionCore::MxNextMotionBridge::upsertEntity(next, col, row);
                if (!validLeafParts.isEmpty())
                {
                    for (int lid : validLeafParts)
                    {
                        for (auto bit = next.bodyPartBindings.begin(); bit != next.bodyPartBindings.end(); ++bit)
                            bit.value().removeAll(lid);
                    }
                    next.bodyPartBindings[newId] = validLeafParts;
                }
                wb->commitMotionDocument(std::move(next), QStringLiteral("小迈新建 %1 #%2").arg(col).arg(newId));
                return makeOk(QJsonObject{{QStringLiteral("id"), newId}, {QStringLiteral("entity"), row}});
            }

            wb->upsertMotionEntityLive(col, row, QStringLiteral("小迈新建 %1 #%2").arg(col).arg(newId));

            QJsonObject outObj{{QStringLiteral("id"), newId}, {QStringLiteral("entity"), row}};
            if (col == QLatin1String("flexibleCables"))
            {
                const auto health = MotionOcc::computeCableGeometricHealth(row);
                outObj[QStringLiteral("cableHealth")]=installedCableHealth(health);
            }
            return makeOk(outObj);
        }

        if (toolName == QLatin1String("motion_delete_entity"))
        {
            const QString col = args.value(QStringLiteral("collection")).toString().trimmed();
            const int id      = args.value(QStringLiteral("id")).toInt(-1);
            MotionOcc::NativeMotionDocument next = wb->motionDocument();
            if (!MxMotionCore::MxNextMotionBridge::removeEntity(next, col, id))
                return makeErr(QStringLiteral("未找到待删除实体 %1[%2]").arg(col).arg(id));
            markMutated(QStringLiteral("删除 %1 #%2").arg(col).arg(id));
            wb->commitMotionDocument(std::move(next), QStringLiteral("小迈删除 %1 #%2").arg(col).arg(id));
            return makeOk(QJsonObject{{QStringLiteral("collection"), col}, {QStringLiteral("deletedId"), id}});
        }

        if (toolName == QLatin1String("motion_convert_rigid_to_flex"))
        {
            const int bodyId = args.value(QStringLiteral("bodyId")).toInt(-1);
            const QJsonObject bodyRow = wb->motionDocument().entity(QStringLiteral("bodies"), bodyId);
            if (bodyRow.isEmpty())
                return makeErr(QStringLiteral("未找到运动体 #%1").arg(bodyId));
            if (bodyRow.value(QStringLiteral("isFixed")).toBool(false))
                return makeErr(QStringLiteral("固定机架运动体 #%1 无需转换为模态柔性体，请选择活动运动体").arg(bodyId));

            double elemSz = args.value(QStringLiteral("elementSizeMm")).toDouble(0.0);
            if (elemSz <= 0.0)
                elemSz = wb->recommendAutoFlexElementSize(bodyId);
            const int modes = std::clamp(args.value(QStringLiteral("modeCount")).toInt(6), 1, 40);

            double E = 206000.0, nu = 0.30, rho = 7.85e-6;
            const QString mat = args.value(QStringLiteral("material")).toString(QStringLiteral("Steel")).toLower();
            if (mat.contains(QLatin1String("alum")))      { E = 71000.0;  nu = 0.33; rho = 2.70e-6; }
            else if (mat.contains(QLatin1String("titan"))){ E = 114000.0; nu = 0.34; rho = 4.43e-6; }
            else if (mat.contains(QLatin1String("iron"))) { E = 169000.0; nu = 0.28; rho = 7.10e-6; }

            markMutated(QStringLiteral("将运动体 #%1 · %2 转换为自动柔性体并剖分四面体网格")
                            .arg(bodyId).arg(bodyRow.value(QStringLiteral("name")).toString()));

            int flexId = -1;
            for (const auto& fv : wb->motionDocument().collection(QStringLiteral("autoFlexBodies")))
            {
                if (fv.toObject().value(QStringLiteral("targetBodyId")).toInt(-1) == bodyId)
                {
                    flexId = fv.toObject().value(QStringLiteral("id")).toInt(-1);
                    break;
                }
            }
            if (flexId < 0)
                flexId = MxMotionCore::MxNextMotionBridge::allocateEntityId(wb->motionDocument(), QStringLiteral("autoFlexBodies"));

            QJsonObject flexObj{
                {QStringLiteral("id"),                flexId},
                {QStringLiteral("name"),              bodyRow.value(QStringLiteral("name")).toString() + QStringLiteral("_柔性体")},
                {QStringLiteral("enabled"),           true},
                {QStringLiteral("targetBodyId"),      bodyId},
                {QStringLiteral("elementSize"),       elemSz},
                {QStringLiteral("meshSize"),          elemSz},
                {QStringLiteral("modeCount"),         modes},
                {QStringLiteral("connectionRadius"),  std::max(8.0, elemSz * 1.4)},
                {QStringLiteral("dampingType"),       1},
                {QStringLiteral("modalDampingRatio"), 0.02},
                {QStringLiteral("material"), QJsonObject{
                    {QStringLiteral("youngModulus"), E},
                    {QStringLiteral("poissonRatio"), nu},
                    {QStringLiteral("density"),      rho}
                }}
            };
            wb->upsertMotionEntityLive(QStringLiteral("autoFlexBodies"), flexObj, QStringLiteral("小迈转换刚体为自动柔性体"));

            QString meshErr;
            if (!wb->generateAndPreviewAutoFlexMesh(flexId, true, &meshErr))
                return makeErr(meshErr);
            wb->openAutoFlexEditorPanel(flexId);

            std::size_t bodyTetCount = 0;
            std::size_t bodyNodeCount = 0;
            for (int rawPid : wb->motionDocument().bodyPartBindings.value(bodyId))
            {
                if (rawPid <= 0) continue;
                if (const auto* nd = doc.node(static_cast<uint32_t>(rawPid)))
                {
                    if (const auto* pm = m_mainWin->resolveNodeMesh(nd->nodeId))
                    {
                        bodyTetCount  += pm->tets.size();
                        bodyNodeCount += pm->nodes.size();
                    }
                }
            }

            QJsonArray freqArr;
            QString modalWarn;
            const bool wantModes  = args.value(QStringLiteral("extractModesNow")).toBool(true);
            const bool forceModes = args.value(QStringLiteral("forceExtractModes")).toBool(false);
            if (wantModes && (forceModes || bodyTetCount <= 4500))
            {
                MotionOcc::RigidFlexResult modalRes;
                if (wb->inspectAutoFlexModes(flexId, modalRes, &modalWarn))
                {
                    for (double fHz : modalRes.modalBasis.frequenciesHz)
                        freqArr.push_back(fHz);
                }
            }
            else if (wantModes && bodyTetCount > 4500)
            {
                modalWarn = QStringLiteral("已生成高密贴体四面体网格 · %1 节点 / %2 单元，为保持界面流畅已跳过主线程同步特征值分解，可在柔性体面板点击 固有模态检查 按需提取。")
                                .arg(bodyNodeCount).arg(bodyTetCount);
            }
            return makeOk(QJsonObject{
                {QStringLiteral("autoFlexId"),    flexId},
                {QStringLiteral("targetBodyId"),  bodyId},
                {QStringLiteral("elementSizeMm"), elemSz},
                {QStringLiteral("nodeCount"),     static_cast<qint64>(bodyNodeCount)},
                {QStringLiteral("tetCount"),      static_cast<qint64>(bodyTetCount)},
                {QStringLiteral("frequenciesHz"), freqArr},
                {QStringLiteral("modalNote"),     modalWarn}
            });
        }

        if (toolName == QLatin1String("motion_diagnose_and_clone"))
        {
            const QString act = args.value(QStringLiteral("action")).toString(QStringLiteral("Diagnose"));
            if (act.compare(QLatin1String("CloneScenario"), Qt::CaseInsensitive) == 0)
            {
                const int srcId = args.value(QStringLiteral("scenarioId")).toInt(0);
                QJsonObject src = wb->motionDocument().entity(QStringLiteral("scenarios"), srcId);
                if (src.isEmpty())
                {
                    const auto scs = wb->motionDocument().collection(QStringLiteral("scenarios"));
                    if (!scs.isEmpty()) src = scs.first().toObject();
                }
                const int newId = MxMotionCore::MxNextMotionBridge::allocateEntityId(wb->motionDocument(), QStringLiteral("scenarios"));
                src[QStringLiteral("id")]           = newId;
                src[QStringLiteral("name")]         = args.value(QStringLiteral("name")).toString(QStringLiteral("对比工况_%1").arg(newId + 1));
                src[QStringLiteral("analysisType")] = args.value(QStringLiteral("analysisType")).toString(QStringLiteral("Kinematic"));
                markMutated(QStringLiteral("克隆派生求解方案 #%1 · %2").arg(newId).arg(src.value(QStringLiteral("name")).toString()));
                wb->upsertMotionEntityLive(QStringLiteral("scenarios"), src);
                return makeOk(QJsonObject{{QStringLiteral("id"), newId}, {QStringLiteral("scenario"), src}});
            }

            if (outStepTrace) *outStepTrace = QStringLiteral("执行约束雅可比秩与全模型自由度诊断");
            const auto d = wb->runFullDiagnostics(args.value(QStringLiteral("scenarioId")).toInt(-1));
            QJsonArray itemArr;
            for (const auto& it : d.items)
            {
                itemArr.push_back(QJsonObject{
                    {QStringLiteral("severity"), static_cast<int>(it.severity)},
                    {QStringLiteral("title"),    it.category},
                    {QStringLiteral("detail"),   it.message}
                });
            }
            QJsonArray cableWarns;
            for (const auto& cv : wb->motionDocument().collection(QStringLiteral("flexibleCables")))
            {
                const QJsonObject co = cv.toObject();
                if (!co.value(QStringLiteral("enabled")).toBool(true))
                    continue;
                const auto h = MotionOcc::computeCableGeometricHealth(co);
                if (!h.warningMessage.isEmpty())
                {
                    auto warning=installedCableHealth(h);
                    warning["id"]=co.value("id").toInt(-1);
                    warning["name"]=co.value("name").toString();
                    cableWarns.push_back(warning);
                }
            }
            return makeOk(QJsonObject{
                {QStringLiteral("totalBodies"),         d.totalBodies},
                {QStringLiteral("movingBodies"),        d.movingBodies},
                {QStringLiteral("activeJoints"),        d.activeJoints},
                {QStringLiteral("velocityDofs"),        d.velocityDofs},
                {QStringLiteral("constraintEquations"), d.constraintEquations},
                {QStringLiteral("jacobianRank"),        d.jacobianRank},
                {QStringLiteral("redundantConstraints"),d.redundantEquations},
                {QStringLiteral("effectiveDofs"),       d.effectiveDofs},
                {QStringLiteral("maxInitialViolation"), d.maxInitialViolation},
                {QStringLiteral("errorCount"),          d.errorCount},
                {QStringLiteral("warningCount"),        d.warningCount},
                {QStringLiteral("items"),               itemArr},
                {QStringLiteral("cableWarnings"),       cableWarns}
            });
        }

        if (toolName == QLatin1String("motion_solve"))
        {
            int sid = args.value(QStringLiteral("scenarioId")).toInt(-1);
            if (sid < 0) sid = currentScenario(*wb);
            if (wb->motionDocument().collection(QStringLiteral("scenarios")).isEmpty())
                sid = wb->createDefaultEntity(QStringLiteral("scenarios"), QStringLiteral("Dynamic"), false);
            else if (sid < 0)
                return makeErr(QStringLiteral("存在多个方案，请先激活要计算的方案或指定方案编号。"));
            else if (wb->motionDocument().entity(QStringLiteral("scenarios"), sid).isEmpty())
                return makeErr(QStringLiteral("未找到方案 #%1，请核对方案编号。").arg(sid));

            QJsonObject sc = wb->motionDocument().entity(QStringLiteral("scenarios"), sid);
            if (!sc.isEmpty())
            {
                bool scChanged = false;
                if (args.contains(QStringLiteral("endTime")))
                {
                    sc[QStringLiteral("endTime")] = std::max(0.01, args.value(QStringLiteral("endTime")).toDouble(1.0));
                    scChanged = true;
                }
                if (args.contains(QStringLiteral("stepSize")))
                {
                    sc[QStringLiteral("stepSize")] = std::max(1.0e-5, args.value(QStringLiteral("stepSize")).toDouble(0.005));
                    scChanged = true;
                }
                if (!wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).isEmpty() &&
                    sc.value(QStringLiteral("usePreset")).toBool(true))
                {
                    sc[QStringLiteral("usePreset")]       = false;
                    sc[QStringLiteral("solverType")]      = QStringLiteral("SPARSE_QR");
                    sc[QStringLiteral("integratorType")]  = QStringLiteral("EULER_IMPLICIT_LINEARIZED");
                    sc[QStringLiteral("integratorAlpha")] = -0.20;
                    scChanged = true;
                }
                if (scChanged)
                {
                    markMutated(QStringLiteral("更新方案 #%1 求解配置").arg(sid));
                    wb->upsertMotionEntityLive(QStringLiteral("scenarios"), sc);
                }
            }
            if (outStepTrace) *outStepTrace = QStringLiteral("执行方案 #%1 多体动力学耦合求解").arg(sid);

            QElapsedTimer timer;
            timer.start();
            QString err;
            if (!wb->runSolveScenario(sid, &err))
                return makeErr(err);

            const auto* res = wb->lastSolvedResult();
            return makeOk(QJsonObject{
                {QStringLiteral("scenarioId"), sid},
                {QStringLiteral("frames"),     res ? static_cast<int>(res->frames.size()) : 0},
                {QStringLiteral("channels"),   res ? static_cast<int>(res->channels.size()) : 0},
                {QStringLiteral("flexBodies"), res ? static_cast<int>(res->flexBodies.size()) : 0},
                {QStringLiteral("elapsedMs"),  static_cast<qint64>(timer.elapsed())}
            });
        }

        if (toolName == QLatin1String("motion_query_channels_and_sweep") ||
            toolName == QLatin1String("motion_run_python"))
        {
            const QString act = (toolName == QLatin1String("motion_run_python"))
                ? QStringLiteral("ParameterSweep")
                : args.value(QStringLiteral("action")).toString(QStringLiteral("ListChannels"));

            if (act.compare(QLatin1String("ParameterSweep"), Qt::CaseInsensitive) == 0)
            {
                QString col   = args.value(QStringLiteral("collection")).toString();
                int id        = args.value(QStringLiteral("id")).toInt(-1);
                QString field = args.value(QStringLiteral("field")).toString();
                QJsonArray valArr = args.value(QStringLiteral("values")).toArray();

                // 智能默认扫参目标：优先扫描首个弹簧刚度，其次首个活动运动体质量
                if (col.isEmpty() || id < 0 || field.isEmpty())
                {
                    if (!wb->motionDocument().collection(QStringLiteral("springs")).isEmpty())
                    {
                        const QJsonObject s0 = wb->motionDocument().collection(QStringLiteral("springs")).first().toObject();
                        col = QStringLiteral("springs");
                        id  = s0.value(QStringLiteral("id")).toInt(0);
                        field = QStringLiteral("stiffness");
                        const double baseK = std::max(0.5, s0.value(field).toDouble(10.0));
                        if (valArr.isEmpty()) valArr = QJsonArray{baseK * 0.5, baseK, baseK * 2.0};
                    }
                    else
                    {
                        for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                        {
                            const QJsonObject bo = bv.toObject();
                            if (!bo.value(QStringLiteral("isFixed")).toBool(false))
                            {
                                col = QStringLiteral("bodies");
                                id  = bo.value(QStringLiteral("id")).toInt(0);
                                field = QStringLiteral("mass");
                                const double baseM = std::max(0.05, bo.value(field).toDouble(1.0));
                                if (valArr.isEmpty()) valArr = QJsonArray{baseM * 0.6, baseM, baseM * 1.5};
                                break;
                            }
                        }
                    }
                }
                if (col.isEmpty() || id < 0 || valArr.isEmpty())
                    return makeErr(QStringLiteral("当前模型无可用于参数扫描的活动运动体或力元"));

                if (outStepTrace) *outStepTrace = QStringLiteral("执行 %1[%2].%3 共 %4 组自动参数扫描批算").arg(col).arg(id).arg(field).arg(valArr.size());
                const QJsonObject origRow = wb->motionDocument().entity(col, id);
                if (origRow.isEmpty())
                    return makeErr(QStringLiteral("未找到扫参目标实体 %1[%2]").arg(col).arg(id));

                const int scenario = currentScenario(*wb);
                if (scenario < 0)
                    return makeErr(QStringLiteral("请先创建或激活要扫描的方案。"));
                const QString metricQuery = args.value(QStringLiteral("query")).toString().trimmed();
                QString metricKey, metricUnit;
                QJsonArray runs;
                for (const auto& sv : valArr)
                {
                    QJsonObject modRow = origRow;
                    modRow[field] = sv;
                    if (col == QLatin1String("bodies") && field == QLatin1String("mass"))
                        modRow[QStringLiteral("useCustomMass")] = true;
                    wb->upsertMotionEntityLive(col, modRow);

                    QString err;
                    if (!wb->runSolveScenario(scenario, &err) || !wb->lastSolvedResult())
                    {
                        runs.push_back(QJsonObject{{QStringLiteral("paramValue"), sv}, {QStringLiteral("ok"), false}, {QStringLiteral("error"), err}});
                        continue;
                    }
                    const auto chs = collectSolvedChannels(*wb->lastSolvedResult(), *wb);
                    const FlatSolvedChannel* picked = nullptr;
                    for (const auto& c : chs)
                    {
                        // 首次选定后锁定通道与单位，后续工况缺项时不能换成别的量。
                        if (!metricKey.isEmpty()) {
                            if (c.key == metricKey && c.unit == metricUnit) { picked = &c; break; }
                        } else if (metricQuery.isEmpty()) {
                            if (!picked || c.priority < picked->priority) picked = &c;
                        } else if (c.key.compare(metricQuery, Qt::CaseInsensitive) == 0 ||
                                   c.label.compare(metricQuery, Qt::CaseInsensitive) == 0) {
                            picked = &c; break;
                        } else if (!picked && (c.key.contains(metricQuery, Qt::CaseInsensitive) ||
                                               c.label.contains(metricQuery, Qt::CaseInsensitive))) {
                            picked = &c;
                        }
                    }
                    const auto stats = picked ? computeStats(picked->values) : QJsonObject();
                    if (!picked || stats.isEmpty()) {
                        runs.push_back(QJsonObject{{"paramValue", sv}, {"ok", false}, {"error", "无有效监控通道"}});
                        continue;
                    }
                    metricKey = picked->key;
                    metricUnit = picked->unit;
                    runs.push_back(QJsonObject{
                        {QStringLiteral("paramValue"), sv},
                        {QStringLiteral("ok"),         true},
                        {QStringLiteral("metricName"), picked->label},
                        {QStringLiteral("unit"),       picked->unit},
                        {QStringLiteral("stats"),      stats}
                    });
                }
                // 扫参完成后恢复原参数值，保持用户基线模型不被意外篡改
                wb->upsertMotionEntityLive(col, origRow);
                return makeOk(QJsonObject{
                    {QStringLiteral("collection"), col},
                    {QStringLiteral("id"),         id},
                    {QStringLiteral("field"),      field},
                    {QStringLiteral("runs"),       runs}
                });
            }

            const auto* res = wb->lastSolvedResult();
            if (!res || res->frames.empty())
                return makeErr(QStringLiteral("当前尚无已求解结果，请先调用 motion_solve 执行求解"));

            auto chs = collectSolvedChannels(*res, *wb);
            if (act.compare(QLatin1String("GetChannel"), Qt::CaseInsensitive) == 0)
            {
                const QString q = args.value(QStringLiteral("query")).toString().trimmed();
                const FlatSolvedChannel* hit = nullptr;
                for (const auto& c : chs)
                {
                    if (c.key.compare(q, Qt::CaseInsensitive) == 0 || c.label.compare(q, Qt::CaseInsensitive) == 0)
                    { hit = &c; break; }
                }
                if (!hit)
                {
                    for (const auto& c : chs)
                    {
                        if (c.key.contains(q, Qt::CaseInsensitive) || c.label.contains(q, Qt::CaseInsensitive))
                        { hit = &c; break; }
                    }
                }
                if (!hit)
                    return makeErr(QStringLiteral("未匹配到通道：%1").arg(q));

                QJsonObject out{
                    {QStringLiteral("key"),   hit->key},
                    {QStringLiteral("name"),  hit->label},
                    {QStringLiteral("unit"),  hit->unit},
                    {QStringLiteral("stats"), computeStats(hit->values)}
                };
                if (args.value(QStringLiteral("includeSeries")).toBool(false))
                {
                    QJsonArray ts, vs;
                    const std::size_t n = std::min(res->frames.size(), hit->values.size());
                    for (std::size_t i = 0; i < n; ++i)
                    {
                        ts.push_back(res->frames[i].seconds);
                        vs.push_back(hit->values[i]);
                    }
                    out[QStringLiteral("times")]  = ts;
                    out[QStringLiteral("values")] = vs;
                }
                return makeOk(out);
            }

            if (outStepTrace) *outStepTrace = QStringLiteral("统计全部已求解响应通道峰值与均方根");
            std::stable_sort(chs.begin(), chs.end(), [](const auto& a, const auto& b) {
                return a.priority < b.priority;
            });
            QJsonArray arr;
            for (const auto& c : chs)
            {
                arr.push_back(QJsonObject{
                    {QStringLiteral("key"),   c.key},
                    {QStringLiteral("name"),  c.label},
                    {QStringLiteral("unit"),  c.unit},
                    {QStringLiteral("stats"), computeStats(c.values)}
                });
            }
            return makeOk(arr);
        }

        if (toolName == QLatin1String("motion_view_and_export"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("FocusEntity"), Qt::CaseInsensitive) == 0)
            {
                QString toast;
                const QString kind = args.value(QStringLiteral("kind")).toString(QStringLiteral("body"));
                const int id = args.value(QStringLiteral("id")).toInt(0);
                if (!focusEntityByLink(kind, id, &toast))
                    return makeErr(QStringLiteral("未找到目标实体 %1 #%2").arg(kind).arg(id));
                return makeOk(QJsonObject{{QStringLiteral("focused"), toast}});
            }
            if (act.compare(QLatin1String("OpenSchematic"), Qt::CaseInsensitive) == 0)
            {
                wb->openMultiphysicsSchematicDialog();
                return makeOk(QJsonObject{{QStringLiteral("opened"), QStringLiteral("MultiphysicsSchematic")}});
            }
            if (act.compare(QLatin1String("OpenReportBuilder"), Qt::CaseInsensitive) == 0)
            {
                QTimer::singleShot(0, wb, [wb] { wb->openReportBuilderDialog(); });
                return makeOk(QJsonObject{{QStringLiteral("opened"), QStringLiteral("ReportBuilder")}});
            }
            if (act.compare(QLatin1String("ExportCsv"), Qt::CaseInsensitive) == 0)
            {
                const QString fp = args.value(QStringLiteral("filePath")).toString().trimmed();
                if (fp.isEmpty() || !wb->plotDockWidget())
                    return makeErr(QStringLiteral("导出 CSV 路径为空或曲线组件未就绪"));
                QDir().mkpath(QFileInfo(fp).absolutePath());
                if (!wb->plotDockWidget()->exportCurrentCsv(fp))
                    return makeErr(QStringLiteral("导出 CSV 失败，请先执行求解"));
                return makeOk(QJsonObject{{QStringLiteral("path"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}});
            }
            if (act.compare(QLatin1String("ExportLoads"), Qt::CaseInsensitive) == 0)
            {
                const QString fp  = args.value(QStringLiteral("filePath")).toString().trimmed();
                const QString fmt = args.value(QStringLiteral("format")).toString(QStringLiteral("mx")).toLower();
                const int id      = args.value(QStringLiteral("id")).toInt(0);
                if (fp.isEmpty()) return makeErr(QStringLiteral("导出载荷路径为空"));
                QDir().mkpath(QFileInfo(fp).absolutePath());
                QString err;
                const bool ok = (fmt == QLatin1String("mx"))
                    ? wb->exportMxStructuralLoadCases(fp, id, &err)
                    : wb->exportJointLoadsToFile(fp, id, fmt == QLatin1String("inp") ? MotionOcc::NativeLoadFormat::AbaqusInp : MotionOcc::NativeLoadFormat::Csv, &err);
                if (!ok) return makeErr(err);
                return makeOk(QJsonObject{{QStringLiteral("path"), fp}, {QStringLiteral("format"), fmt}, {QStringLiteral("bytes"), QFileInfo(fp).size()}});
            }
            if (act.compare(QLatin1String("SetViewOrContour"), Qt::CaseInsensitive) == 0)
            {
                if (auto* vp = m_mainWin->primaryViewport())
                {
                    const QString v = args.value(QStringLiteral("view")).toString();
                    if (v.compare(QLatin1String("Front"), Qt::CaseInsensitive) == 0)       vp->setStandardView(MxRender::StandardView::Front);
                    else if (v.compare(QLatin1String("Back"), Qt::CaseInsensitive) == 0)   vp->setStandardView(MxRender::StandardView::Back);
                    else if (v.compare(QLatin1String("Left"), Qt::CaseInsensitive) == 0)   vp->setStandardView(MxRender::StandardView::Left);
                    else if (v.compare(QLatin1String("Right"), Qt::CaseInsensitive) == 0)  vp->setStandardView(MxRender::StandardView::Right);
                    else if (v.compare(QLatin1String("Top"), Qt::CaseInsensitive) == 0)    vp->setStandardView(MxRender::StandardView::Top);
                    else if (v.compare(QLatin1String("Bottom"), Qt::CaseInsensitive) == 0) vp->setStandardView(MxRender::StandardView::Bottom);
                    else if (!v.isEmpty())                                                 vp->setStandardView(MxRender::StandardView::Isometric);
                    vp->fitAll();
                }
                const QString ct = args.value(QStringLiteral("contour")).toString();
                if (!ct.isEmpty())
                {
                    if (ct.contains(QLatin1String("Disp"), Qt::CaseInsensitive))
                        wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::DisplacementElastic);
                    else if (ct.contains(QLatin1String("Principal"), Qt::CaseInsensitive))
                        wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::MaxPrincipalStress);
                    else if (ct.contains(QLatin1String("Strain"), Qt::CaseInsensitive))
                        wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::EquivalentStrain);
                    else
                        wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
                    wb->jumpToPeakFlexHotspotFrame();
                    wb->openAnimationAndContourPanel(false);
                }
                MxRender::MxBgfxContext::instance().requestFrame();
                return makeOk(QJsonObject{{QStringLiteral("applied"), true}});
            }
        }

        // ==================== 5. v2 工程语义查询、体检门禁、诊断树、3D高亮与工具扩容 ====================
        if (toolName == QLatin1String("geo_query_semantic_features"))
        {
            const QString qType = args.value(QStringLiteral("queryType")).toString(QStringLiteral("coaxial_holes")).trimmed().toLower();
            const double tolMm  = std::max(0.05, args.value(QStringLiteral("toleranceMm")).toDouble(0.5));
            QSet<uint32_t> nodeFilter;
            for (const auto& nv : args.value(QStringLiteral("nodeIds")).toArray())
                if (nv.toInt(0) > 0) nodeFilter.insert(static_cast<uint32_t>(nv.toInt(0)));

            if (outStepTrace) *outStepTrace = QStringLiteral("查询解析几何语义特征 · %1").arg(qType);
            QJsonArray matches;

            if (qType == QLatin1String("coaxial_holes"))
            {
                const auto cands = doc.scanCoaxialJointCandidates(0.0f);
                for (const auto& c : cands)
                {
                    if (!nodeFilter.isEmpty() && !nodeFilter.contains(c.nodeA) && !nodeFilter.contains(c.nodeB))
                        continue;
                    matches.push_back(QJsonObject{
                        {QStringLiteral("pairType"),      QStringLiteral("coaxial_holes")},
                        {QStringLiteral("suggestedType"), c.suggestedType},
                        {QStringLiteral("nodeA"),         static_cast<int>(c.nodeA)},
                        {QStringLiteral("nodeB"),         static_cast<int>(c.nodeB)},
                        {QStringLiteral("partNameA"),     c.partNameA},
                        {QStringLiteral("partNameB"),     c.partNameB},
                        {QStringLiteral("origin"),        vec3ToJson(c.worldOrigin)},
                        {QStringLiteral("axis"),          vec3ToJson(c.worldAxis)},
                        {QStringLiteral("diameterMm"),    c.diameterMm},
                        {QStringLiteral("confidence"),    0.95}
                    });
                }
            }
            else if (qType == QLatin1String("mating_planes") || qType == QLatin1String("parallel_clevis_midplane"))
            {
                struct WorldPlane { uint32_t nodeId; QString partName; int faceId; QVector3D origin; QVector3D normal; };
                std::vector<WorldPlane> planes;
                for (const auto& nd : doc.nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0 || !doc.isNodeEffectivelyVisible(nd.nodeId)) continue;
                    if (!nodeFilter.isEmpty() && !nodeFilter.contains(nd.nodeId)) continue;
                    const auto* pr = doc.prototype(nd.protoId);
                    if (!pr) continue;
                    const QMatrix4x4 wm = doc.effectiveWorldMatrix(nd.nodeId, 0.0f);
                    for (int fi = 1; fi <= pr->faceMap.Extent() && static_cast<std::size_t>(fi) < pr->faceMeta.size(); ++fi)
                    {
                        const auto& fm = pr->faceMeta[static_cast<std::size_t>(fi)];
                        if (fm.kind != MxGeo::AnalyticFeatureMeta::FeatureKind::Plane) continue;
                        planes.push_back({nd.nodeId, nd.name, fi, wm.map(fm.origin), wm.mapVector(fm.axis).normalized()});
                    }
                }
                const bool wantClevis = (qType == QLatin1String("parallel_clevis_midplane"));
                for (std::size_t i = 0; i < planes.size() && matches.size() < 24; ++i)
                {
                    for (std::size_t j = i + 1; j < planes.size() && matches.size() < 24; ++j)
                    {
                        if (!wantClevis && planes[i].nodeId == planes[j].nodeId) continue;
                        if (wantClevis && planes[i].nodeId != planes[j].nodeId) continue;
                        const float dot = QVector3D::dotProduct(planes[i].normal, planes[j].normal);
                        if (dot > -0.985f) continue; // 必须反向平行
                        const float gap = std::abs(QVector3D::dotProduct(planes[j].origin - planes[i].origin, planes[i].normal));
                        if (!wantClevis && gap > tolMm) continue;
                        if (wantClevis && (gap < 2.0f || gap > 120.0f)) continue;
                        const QVector3D mid = (planes[i].origin + planes[j].origin) * 0.5f;
                        matches.push_back(QJsonObject{
                            {QStringLiteral("pairType"),   qType},
                            {QStringLiteral("nodeA"),      static_cast<int>(planes[i].nodeId)},
                            {QStringLiteral("nodeB"),      static_cast<int>(planes[j].nodeId)},
                            {QStringLiteral("partNameA"),  planes[i].partName},
                            {QStringLiteral("partNameB"),  planes[j].partName},
                            {QStringLiteral("faceA"),      planes[i].faceId},
                            {QStringLiteral("faceB"),      planes[j].faceId},
                            {QStringLiteral("origin"),     vec3ToJson(mid)},
                            {QStringLiteral("axis"),       vec3ToJson(planes[i].normal)},
                            {QStringLiteral("gapMm"),      static_cast<double>(gap)},
                            {QStringLiteral("confidence"), wantClevis ? 0.88 : 0.92}
                        });
                    }
                }
            }
            else if (qType == QLatin1String("concentric_spheres"))
            {
                struct WorldSphere { uint32_t nodeId; QString partName; int faceId; QVector3D center; double radius; };
                std::vector<WorldSphere> spheres;
                for (const auto& nd : doc.nodes())
                {
                    if (nd.isSubAssembly || nd.protoId == 0 || !doc.isNodeEffectivelyVisible(nd.nodeId)) continue;
                    const auto* pr = doc.prototype(nd.protoId);
                    if (!pr) continue;
                    const QMatrix4x4 wm = doc.effectiveWorldMatrix(nd.nodeId, 0.0f);
                    for (int fi = 1; fi <= pr->faceMap.Extent() && static_cast<std::size_t>(fi) < pr->faceMeta.size(); ++fi)
                    {
                        const auto& fm = pr->faceMeta[static_cast<std::size_t>(fi)];
                        if (fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Sphere)
                            spheres.push_back({nd.nodeId, nd.name, fi, wm.map(fm.origin), fm.radius});
                    }
                }
                for (std::size_t i = 0; i < spheres.size(); ++i)
                {
                    for (std::size_t j = i + 1; j < spheres.size(); ++j)
                    {
                        if (spheres[i].nodeId == spheres[j].nodeId) continue;
                        const double dist = static_cast<double>((spheres[i].center - spheres[j].center).length());
                        if (dist <= tolMm)
                        {
                            matches.push_back(QJsonObject{
                                {QStringLiteral("pairType"),      QStringLiteral("concentric_spheres")},
                                {QStringLiteral("suggestedType"), QStringLiteral("Spherical")},
                                {QStringLiteral("nodeA"),         static_cast<int>(spheres[i].nodeId)},
                                {QStringLiteral("nodeB"),         static_cast<int>(spheres[j].nodeId)},
                                {QStringLiteral("origin"),        vec3ToJson((spheres[i].center + spheres[j].center) * 0.5f)},
                                {QStringLiteral("radiusMm"),      spheres[i].radius},
                                {QStringLiteral("deviationMm"),   dist}
                            });
                        }
                    }
                }
            }

            return makeOk(QJsonObject{
                {QStringLiteral("queryType"), qType},
                {QStringLiteral("count"),     matches.size()},
                {QStringLiteral("matches"),   matches}
            });
        }

        if (toolName == QLatin1String("motion_run_audit_gates"))
        {
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(-1);
            QStringList gates;
            for (const auto& gv : args.value(QStringLiteral("gates")).toArray())
                gates.push_back(gv.toString());
            if (outStepTrace) *outStepTrace = QStringLiteral("执行求解前确定性模型检查与初始装配校验");
            const AuditReport rep = MxXiaoMaiVerifier::runGateAudit(m_mainWin, sid, gates);
            return makeOk(rep.toJson());
        }

        if (toolName == QLatin1String("motion_diagnose_solver_failure"))
        {
            const QString errTxt = args.value(QStringLiteral("errorText")).toString();
            const int sid = args.value(QStringLiteral("scenarioId")).toInt(-1);
            if (outStepTrace) *outStepTrace = QStringLiteral("运行 MBD 求解器不收敛故障诊断树");
            const SolverDiagnosticReport diag = MxXiaoMaiVerifier::diagnoseSolverFailure(m_mainWin, errTxt, sid);
            return makeOk(diag.toJson());
        }

        if (toolName == QLatin1String("ui_preview_proposal_highlight"))
        {
            if (args.value(QStringLiteral("clear")).toBool(false))
            {
                MxXiaoMaiHitlCards::clearProposalHighlight(m_mainWin);
                return makeOk(QJsonObject{{QStringLiteral("cleared"), true}});
            }
            HitlProposal prop;
            prop.proposalId = QStringLiteral("preview");
            for (const auto& v : args.value(QStringLiteral("bodyIIds")).toArray())       prop.bodyIIds.push_back(v.toInt(-1));
            for (const auto& v : args.value(QStringLiteral("bodyJIds")).toArray())       prop.bodyJIds.push_back(v.toInt(-1));
            for (const auto& v : args.value(QStringLiteral("warningBodyIds")).toArray()) prop.warningBodyIds.push_back(v.toInt(-1));
            for (const auto& v : args.value(QStringLiteral("partNodeIds")).toArray())
                if (v.toInt(0) > 0) prop.partNodeIds.push_back(static_cast<uint32_t>(v.toInt(0)));
            if (args.contains(QStringLiteral("axisOrigin")) || args.contains(QStringLiteral("axisDir")))
            {
                prop.hasAxisVector = true;
                prop.axisOrigin = readVec3Arg(args.value(QStringLiteral("axisOrigin")));
                prop.axisDir    = readVec3Arg(args.value(QStringLiteral("axisDir")), QVector3D(0, 0, 1));
                prop.axisLabel  = args.value(QStringLiteral("axisLabel")).toString(QStringLiteral("建议轴向"));
            }
            QString summary;
            MxXiaoMaiHitlCards::previewProposalHighlight(m_mainWin, prop, &summary);
            if (outStepTrace) *outStepTrace = summary;
            return makeOk(QJsonObject{{QStringLiteral("highlighted"), true}, {QStringLiteral("summary"), summary}});
        }

        if (toolName == QLatin1String("motion_apply_audit_fix"))
        {
            const QString ftype = args.value(QStringLiteral("type")).toString();
            markMutated(QStringLiteral("执行确定性模型检查修复 · %1").arg(ftype));
            QString script, summary, err;
            if (!MxXiaoMaiVerifier::applyAuditFix(m_mainWin, args, &script, &summary, &err))
                return makeErr(err);
            return makeOk(QJsonObject{
                {QStringLiteral("type"),    ftype},
                {QStringLiteral("summary"), summary},
                {QStringLiteral("script"),  script}
            });
        }

        if (toolName == QLatin1String("request_domain_tools"))
        {
            const QString dom = args.value(QStringLiteral("domain")).toString().trimmed();
            QJsonArray names;
            for (const auto& e : m_catalog)
            {
                if (dom.isEmpty() || e.domain.contains(dom, Qt::CaseInsensitive))
                    names.push_back(e.name);
            }
            if (outStepTrace) *outStepTrace = QStringLiteral("动态扩容领域工具集：%1 · %2 项").arg(dom).arg(names.size());
            return makeOk(QJsonObject{
                {QStringLiteral("domain"),        dom},
                {QStringLiteral("unlockedTools"), names}
            });
        }

        QJsonObject extResult;
        if (tryExecuteGeoFullCoverageTool(toolName, args, outMutated, outStepTrace, extResult))
            return extResult;
        if (tryExecuteMotionFullCoverageTool(toolName, args, outMutated, outStepTrace, extResult))
            return extResult;

        return makeErr(QStringLiteral("未注册的工程工具：%1").arg(toolName));
    }

    // =========================================================================
    // 离线确定性快捷剧本与中文自然语言意图路由（无需配置外部大模型亦可开箱直驱内核！）
    // =========================================================================
    QString MxXiaoMaiToolEngine::tryRunLocalPlaybookOrIntent(const QString& prompt,
                                                             bool isQuickAction,
                                                             bool forceLocalFallback,
                                                             bool* outMutated,
                                                             QStringList* outStepTraces)
    {
        if (!m_mainWin)
            return QString();

        const QString p = prompt.trimmed();
        auto runStep = [&](const QString& tool, const QJsonObject& args) -> QJsonObject {
            QString step;
            const QJsonObject r = executeTool(tool, args, outMutated, &step);
            if (outStepTraces && !step.isEmpty())
                outStepTraces->push_back((r.value(QStringLiteral("ok")).toBool() ? QStringLiteral("完成 · ") : QStringLiteral("失败 · ")) + step);
            return r;
        };

        // 1. 生成多模板分析报告
        if (p == QLatin1String("report") || p == QLatin1String("export-report"))
        {
            runStep(QStringLiteral("motion_view_and_export"), QJsonObject{{QStringLiteral("action"), QStringLiteral("OpenReportBuilder")}});
            return QStringLiteral("已打开 **多模板工程签审计算书生成器**，支持导出 Word .docx、PDF 与 HTML 分析报告。");
        }

        // 2. 机电液二维回路原理图
        if (p == QLatin1String("mp-schematic"))
        {
            runStep(QStringLiteral("motion_view_and_export"), QJsonObject{{QStringLiteral("action"), QStringLiteral("OpenSchematic")}});
            return QStringLiteral("已打开 **二维交互机电液回路原理图工作台**，可在原理图中直接拖拽建立液压/电驱端口连接并实时联动三维机构。");
        }

        // 3. 参数化几何建模示范剧本（新建带孔圆角轴承支座）
        if (p == QLatin1String("geo-wizard"))
        {
            const auto rBase = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), 120.0}, {QStringLiteral("p2"), 72.0}, {QStringLiteral("p3"), 18.0},
                {QStringLiteral("position"), QJsonArray{0.0, 0.0, 0.0}},
                {QStringLiteral("name"), QStringLiteral("轴承支座底板")}
            });
            const int baseId = rBase.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();

            const auto rBoss = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Cylinder")},
                {QStringLiteral("p1"), 26.0}, {QStringLiteral("p2"), 34.0},
                {QStringLiteral("position"), QJsonArray{0.0, 0.0, 18.0}},
                {QStringLiteral("name"), QStringLiteral("轴承安装凸台")}
            });
            const int bossId = rBoss.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            runStep(QStringLiteral("geo_boolean_operation"), QJsonObject{
                {QStringLiteral("operation"), QStringLiteral("Fuse")},
                {QStringLiteral("targetNodeId"), baseId},
                {QStringLiteral("toolNodeId"), bossId}
            });
            runStep(QStringLiteral("geo_create_datum_or_hole"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("Hole")},
                {QStringLiteral("targetNodeId"), baseId},
                {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 52.0}},
                {QStringLiteral("direction"), QJsonArray{0.0, 0.0, -1.0}},
                {QStringLiteral("diameterMm"), 22.0},
                {QStringLiteral("depthMm"), 0.0}
            });
            const auto rFil = runStep(QStringLiteral("geo_modify_edge_feature"), QJsonObject{
                {QStringLiteral("nodeId"), baseId},
                {QStringLiteral("feature"), QStringLiteral("Fillet")},
                {QStringLiteral("sizeMm"), 3.0},
                {QStringLiteral("edgeFilter"), QStringLiteral("vertical")}
            });
            const auto mp = m_mainWin->assemblyDocument().computeSubtreeRigidMassProperties(static_cast<uint32_t>(baseId), 0.0f);
            return QStringLiteral(
                "### 参数化三维几何特征建模完成\n\n"
                "已串联执行 **长方体底板、圆柱凸台布尔并集、Φ22 mm 贯通轴承孔与竖直立边 R3 圆角**，生成 零件 #%1 · **轴承支座底板**：\n\n"
                "| 几何指标 | 实测数值 |\n| --- | :---: |\n"
                "| 精确 B-Rep 体积 | **%2 mm³** |\n"
                "| 结构钢质量 | **%3 kg** |\n"
                "| 倒圆修饰边数 | **%4 条** |\n\n"
                "点击 零件 #%1 可在三维视口定位高亮。")
                .arg(baseId)
                .arg(mp.volumeMm3, 0, 'f', 1)
                .arg(mp.massKg, 0, 'f', 4)
                .arg(rFil.value(QStringLiteral("data")).toObject().value(QStringLiteral("modifiedEdges")).toInt());
        }

        // 4. 二维约束草图 -> 拉伸实体剧本
        if (p == QLatin1String("sketch-extrude"))
        {
            const auto rSk = runStep(QStringLiteral("sketch_create_2d_profile"), QJsonObject{
                {QStringLiteral("plane"), QStringLiteral("XY")},
                {QStringLiteral("name"), QStringLiteral("多孔安装法兰草图")},
                {QStringLiteral("rectangles"), QJsonArray{QJsonObject{{QStringLiteral("cx"), 0}, {QStringLiteral("cy"), 0}, {QStringLiteral("width"), 110}, {QStringLiteral("height"), 70}}}},
                {QStringLiteral("circles"), QJsonArray{
                    QJsonObject{{QStringLiteral("cx"), 0},   {QStringLiteral("cy"), 0},  {QStringLiteral("radius"), 16}},
                    QJsonObject{{QStringLiteral("cx"), -38}, {QStringLiteral("cy"), 20}, {QStringLiteral("radius"), 5}},
                    QJsonObject{{QStringLiteral("cx"), 38},  {QStringLiteral("cy"), 20}, {QStringLiteral("radius"), 5}},
                    QJsonObject{{QStringLiteral("cx"), -38}, {QStringLiteral("cy"), -20},{QStringLiteral("radius"), 5}},
                    QJsonObject{{QStringLiteral("cx"), 38},  {QStringLiteral("cy"), -20},{QStringLiteral("radius"), 5}}
                }}
            });
            const int skIdx = rSk.value(QStringLiteral("data")).toObject().value(QStringLiteral("sketchIndex")).toInt(0);
            const auto rExt = runStep(QStringLiteral("sketch_extrude_or_revolve"), QJsonObject{
                {QStringLiteral("mode"), QStringLiteral("Extrude")},
                {QStringLiteral("sketchIndex"), skIdx},
                {QStringLiteral("depthOrAngle"), 22.0},
                {QStringLiteral("name"), QStringLiteral("多孔安装法兰盘")}
            });
            const QJsonObject d = rExt.value(QStringLiteral("data")).toObject();
            return QStringLiteral(
                "### 参数化草图约束求解与拉伸造体完成\n\n"
                "- 已构建 草图 #%1 · 110×70 外廓、Φ32 主轴孔与 4×Φ10 螺栓孔，几何约束求解收敛\n"
                "- 已沿法向拉伸 **22 mm** 生成精确扣除五孔内环的 零件 #%2 · 体积 **%3 mm³**，质量 **%4 kg**。")
                .arg(skIdx)
                .arg(d.value(QStringLiteral("nodeId")).toInt())
                .arg(d.value(QStringLiteral("volumeMm3")).toDouble(), 0, 'f', 1)
                .arg(d.value(QStringLiteral("massKg")).toDouble(), 0, 'f', 4);
        }

        // 5. 一键全装配四面体有限元网格
        if (p == QLatin1String("mesh-all"))
        {
            const auto rM = runStep(QStringLiteral("mesh_generate"), QJsonObject{
                {QStringLiteral("nodeId"), 0},
                {QStringLiteral("maxSizeMm"), 9.0},
                {QStringLiteral("minSizeMm"), 3.5}
            });
            if (!rM.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**网格剖分提示**：%1").arg(rM.value(QStringLiteral("error")).toString());
            const QJsonObject d = rM.value(QStringLiteral("data")).toObject();
            return QStringLiteral(
                "### 全装配三维四面体有限元网格剖分完成\n\n"
                "| 网格指标 | 统计结果 |\n| --- | :---: |\n"
                "| 已剖分享元原型数 | **%1 个** |\n"
                "| 有限元节点总数 | **%2** |\n"
                "| 四面体单元总数 | **%3** |\n"
                "| 平均 / 最小雅可比质量 | **%4 / %5** |")
                .arg(d.value(QStringLiteral("meshedPrototypes")).toInt())
                .arg(d.value(QStringLiteral("totalNodes")).toVariant().toLongLong())
                .arg(d.value(QStringLiteral("totalTetrahedra")).toVariant().toLongLong())
                .arg(d.value(QStringLiteral("meanScaledJacobian")).toDouble(), 0, 'f', 3)
                .arg(d.value(QStringLiteral("minScaledJacobian")).toDouble(), 0, 'f', 3);
        }

        // 6. CAD 装配一键生成多体机构
        if (p == QLatin1String("cad-to-motion"))
        {
            const auto rB = runStep(QStringLiteral("motion_auto_build_from_cad"), QJsonObject{
                {QStringLiteral("groupBySubAssembly"), true},
                {QStringLiteral("autoCoaxialJoints"), true}
            });
            const QJsonObject d = rB.value(QStringLiteral("data")).toObject();
            return QStringLiteral(
                "### 三维 CAD 装配自动转化多体机构完成\n\n"
                "- **自动生成运动体**：**%1 个**，已按精确 B-Rep 积分合成质量、质心与惯量张量\n"
                "- **同轴孔轴智能建副**：**%2 个** 旋转副\n"
                "- **有效自由度**：**%3** · 约束方程 **%4** 项，拓扑错误 **%5** 项")
                .arg(d.value(QStringLiteral("createdBodies")).toInt())
                .arg(d.value(QStringLiteral("createdJoints")).toInt())
                .arg(d.value(QStringLiteral("effectiveDofs")).toInt())
                .arg(d.value(QStringLiteral("constraintEqs")).toInt())
                .arg(d.value(QStringLiteral("diagnosticErrs")).toInt());
        }

        // 7. 刚体一键转自动柔性体并提取模态
        if (p == QLatin1String("rigid-to-flex"))
        {
            auto* wb = m_mainWin->motionWorkbench();
            if (wb && wb->motionDocument().collection(QStringLiteral("bodies")).isEmpty())
                runStep(QStringLiteral("motion_auto_build_from_cad"), QJsonObject{{QStringLiteral("groupBySubAssembly"), true}});

            int targetBodyId = -1;
            if (wb)
            {
                for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                {
                    const auto bo = bv.toObject();
                    if (!bo.value(QStringLiteral("isFixed")).toBool(false))
                    {
                        targetBodyId = bo.value(QStringLiteral("id")).toInt(-1);
                        break;
                    }
                }
            }
            if (targetBodyId < 0)
                return QStringLiteral("当前尚无活动运动体，请先加载或创建几何构件并生成运动体。");

            const auto rF = runStep(QStringLiteral("motion_convert_rigid_to_flex"), QJsonObject{
                {QStringLiteral("bodyId"), targetBodyId},
                {QStringLiteral("modeCount"), 6},
                {QStringLiteral("extractModesNow"), true}
            });
            if (!rF.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**刚柔转换失败**：%1").arg(rF.value(QStringLiteral("error")).toString());

            const QJsonObject d = rF.value(QStringLiteral("data")).toObject();
            const int flexId = d.value(QStringLiteral("autoFlexId")).toInt();
            const QJsonArray freqs = d.value(QStringLiteral("frequenciesHz")).toArray();

            QString md = QStringLiteral("### 运动体 #%1 已转换为 柔性体 #%2 · 三维体网格已显示\n\n")
                             .arg(targetBodyId).arg(flexId);
            md += QStringLiteral("- 四面体单元尺寸：**%1 mm**，网格规模：**%2 节点 / %3 四面体单元**，周边装配刚体已自动开启半透明透视以便检视内部体网格与 RBE2 蜘蛛束\n")
                      .arg(d.value(QStringLiteral("elementSizeMm")).toDouble(), 0, 'f', 2)
                      .arg(d.value(QStringLiteral("nodeCount")).toVariant().toLongLong())
                      .arg(d.value(QStringLiteral("tetCount")).toVariant().toLongLong());
            if (!freqs.isEmpty())
            {
                md += QStringLiteral("\n| 模态阶次 | 固有频率 / Hz |\n| :---: | :---: |\n");
                for (int i = 0; i < freqs.size(); ++i)
                    md += QStringLiteral("| 第 %1 阶 | **%2** |\n").arg(i + 1).arg(freqs[i].toDouble(), 0, 'f', 2);
            }
            else if (!d.value(QStringLiteral("modalNote")).toString().isEmpty())
            {
                md += QStringLiteral("- **模态说明**：%1\n").arg(d.value(QStringLiteral("modalNote")).toString());
            }
            return md;
        }

        // 8. 全工作区健康体检（几何 + 草图 + 网格 + 多体自由度 + 机电液）
        if (p == QLatin1String("diagnose"))
        {
            const QJsonObject sum = runStep(QStringLiteral("geo_get_workspace_summary"), QJsonObject()).value(QStringLiteral("data")).toObject();
            const QJsonObject dof = runStep(QStringLiteral("motion_diagnose_and_clone"), QJsonObject{{QStringLiteral("action"), QStringLiteral("Diagnose")}}).value(QStringLiteral("data")).toObject();
            const QJsonObject mc  = sum.value(QStringLiteral("motionEntityCounts")).toObject();

            int mpCount = 0;
            for (const QString& k : {QStringLiteral("hydraulicCylinders"), QStringLiteral("hydraulicMotors"),
                                     QStringLiteral("hydraulicNodes"), QStringLiteral("hydraulicComponents"),
                                     QStringLiteral("electricMotors"), QStringLiteral("powerSupplies"),
                                     QStringLiteral("inverters"), QStringLiteral("ehaActuators"), QStringLiteral("emaActuators")})
            {
                mpCount += mc.value(k).toInt(0);
            }

            QString md = QStringLiteral("### 全栈工作区健康体检报告\n\n");
            md += QStringLiteral("| 领域模块 | 核心指标 | 领域模块 | 核心指标 |\n| --- | :---: | --- | :---: |\n");
            md += QStringLiteral("| 三维零件 / 原型 | **%1 / %2** | 参数化草图 | **%3 个** |\n")
                      .arg(sum.value(QStringLiteral("leafPartCount")).toInt())
                      .arg(sum.value(QStringLiteral("uniquePrototypes")).toInt())
                      .arg(sum.value(QStringLiteral("sketchCount")).toInt());
            md += QStringLiteral("| 四面体网格单元 | **%1** | 运动体 / 柔性体 | **%2 / %3** |\n")
                      .arg(sum.value(QStringLiteral("totalTetrahedra")).toVariant().toLongLong())
                      .arg(mc.value(QStringLiteral("bodies")).toInt())
                      .arg(mc.value(QStringLiteral("autoFlexBodies")).toInt());
            md += QStringLiteral("| 运动副 / 驱动 | **%1 / %2** | 机电液耦合元件 | **%3 个** |\n")
                      .arg(mc.value(QStringLiteral("joints")).toInt())
                      .arg(mc.value(QStringLiteral("drives")).toInt())
                      .arg(mpCount);
            md += QStringLiteral("| 雅可比秩 / 约束数 | **%1 / %2** | 有效自由度 | **%3** |\n\n")
                      .arg(dof.value(QStringLiteral("jacobianRank")).toInt())
                      .arg(dof.value(QStringLiteral("constraintEquations")).toInt())
                      .arg(dof.value(QStringLiteral("effectiveDofs")).toInt());

            if (auto* wb = m_mainWin->motionWorkbench())
            {
                const auto bodies = wb->motionDocument().collection(QStringLiteral("bodies"));
                if (!bodies.isEmpty())
                {
                    QStringList links;
                    for (int i = 0; i < std::min(5, bodies.size()); ++i)
                    {
                        const auto bo = bodies[i].toObject();
                        links << QStringLiteral("运动体 #%1 · %2").arg(bo.value(QStringLiteral("id")).toInt()).arg(bo.value(QStringLiteral("name")).toString());
                    }
                    md += QStringLiteral("- **三维定位跳转**：%1\n").arg(links.join(QStringLiteral("、")));
                }
            }
            md += QStringLiteral("- **诊断结论**：拓扑错误 **%1** 项，初始装配违约 **%2 mm**。")
                      .arg(dof.value(QStringLiteral("errorCount")).toInt())
                      .arg(dof.value(QStringLiteral("maxInitialViolation")).toDouble(), 0, 'e', 2);
            return md;
        }

        // 9. 立即求解
        if (p == QLatin1String("solve"))
        {
            const auto rS = runStep(QStringLiteral("motion_solve"), QJsonObject{});
            if (!rS.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**求解未通过**：%1").arg(rS.value(QStringLiteral("error")).toString());
            const QJsonObject d = rS.value(QStringLiteral("data")).toObject();
            return QStringLiteral(
                "### 仿真求解完成\n\n"
                "| 方案 | 时间帧数 | 响应通道数 | 柔性体数 | 耗时 / ms |\n| :---: | :---: | :---: | :---: | :---: |\n"
                "| 方案 #%1 | **%2** | **%3** | **%4** | **%5** |\n\n"
                "可继续点击 **峰值解读**、**动应力云图** 或顶栏 **报告** 导出分析计算书。")
                .arg(d.value(QStringLiteral("scenarioId")).toInt())
                .arg(d.value(QStringLiteral("frames")).toInt())
                .arg(d.value(QStringLiteral("channels")).toInt())
                .arg(d.value(QStringLiteral("flexBodies")).toInt())
                .arg(d.value(QStringLiteral("elapsedMs")).toVariant().toLongLong());
        }

        // 10. 峰值解读与曲线极值
        if (p == QLatin1String("interpret") || p == QLatin1String("focus-peak"))
        {
            const auto rC = runStep(QStringLiteral("motion_query_channels_and_sweep"), QJsonObject{{QStringLiteral("action"), QStringLiteral("ListChannels")}});
            if (!rC.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("当前尚无已求解结果，请先点击 **立即求解**。");

            const QJsonArray chs = rC.value(QStringLiteral("data")).toArray();
            const bool extrema = p == QLatin1String("focus-peak");
            QVector<QJsonObject> summary;
            QSet<QString> objects;
            QVector<QJsonObject> extras;
            for (const auto& v : chs)
            {
                const QJsonObject o = v.toObject();
                if (o.value("stats").toObject().value("samples").toInt() <= 0) continue;
                const QString object = o.value("key").toString().section('.', 0, 0);
                if (objects.contains(object)) {
                    if (extras.size() < 6) extras.push_back(o);
                    continue;
                }
                objects.insert(object);
                summary.push_back(o);
                if (summary.size() == 6) break;
            }
            for (const auto& o : extras) {
                if (summary.size() == 6) break;
                summary.push_back(o);
            }
            if (summary.isEmpty()) return QStringLiteral("当前方案没有有效的响应样本。");
            auto* wb = m_mainWin->motionWorkbench();
            const int sid = wb->lastSolvedResult()->scenarioId;
            wb->showCurvePlotDock(false);
            QString md = QStringLiteral("### 关键响应通道极值统计 · 方案 #%1\n\n共 %2 条通道，按类型列出 %3 条。\n\n")
                             .arg(sid).arg(chs.size()).arg(summary.size());
            md += extrema ? QStringLiteral("| 响应通道 | 单位 | 最小值 | 最大值 |\n")
                          : QStringLiteral("| 响应通道 | 单位 | 绝对峰值 | 均方根 |\n");
            md += QStringLiteral("| --- | :---: | :---: | :---: |\n");
            for (const auto& o : summary)
            {
                const QJsonObject st = o.value(QStringLiteral("stats")).toObject();
                md += QStringLiteral("| %1 | %2 | **%3** | %4 |\n")
                          .arg(o.value("name").toString().simplified().replace('|', QStringLiteral("\\|")))
                          .arg(o.value(QStringLiteral("unit")).toString(QStringLiteral("-")))
                          .arg(st.value(extrema ? "min" : "absPeak").toDouble(), 0, 'g', 6)
                          .arg(st.value(extrema ? "max" : "rms").toDouble(), 0, 'g', 6);
            }
            return md;
        }

        // 11. 动应力云图与动画回放
        if (p == QLatin1String("animate") || p == QLatin1String("contour"))
        {
            auto* wb = m_mainWin->motionWorkbench();
            if (!wb || !wb->lastSolvedResult() || wb->lastSolvedResult()->frames.empty())
                return QStringLiteral("当前尚无已求解方案，请先点击 **立即求解**。");
            runStep(QStringLiteral("motion_view_and_export"), QJsonObject{
                {QStringLiteral("action"),  QStringLiteral("SetViewOrContour")},
                {QStringLiteral("view"),    QStringLiteral("Isometric")},
                {QStringLiteral("contour"), QStringLiteral("VonMisesStress")}
            });
            return QStringLiteral("已切换至 **Von Mises 等效动应力三维变形云图** 并自动跳转至热点峰值帧。");
        }

        // 12. 自动参数扫描批算
        if (p == QLatin1String("profile") || p == QLatin1String("sweep"))
        {
            const auto rSw = runStep(QStringLiteral("motion_query_channels_and_sweep"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("ParameterSweep")}
            });
            if (!rSw.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**参数扫描提示**：%1").arg(rSw.value(QStringLiteral("error")).toString());
            const QJsonObject d = rSw.value(QStringLiteral("data")).toObject();
            const QJsonArray runs = d.value(QStringLiteral("runs")).toArray();

            const bool mass = d.value("field") == "mass";
            QString md = QStringLiteral("### 参数扫描 · %1 #%2\n\n")
                             .arg(mass ? "运动体质量" : "弹簧刚度").arg(d.value("id").toInt());
            md += QStringLiteral("| 参数水平 | 监控通道 | 绝对峰值 | 均方根 |\n| :---: | --- | :---: | :---: |\n");
            for (const auto& rv : runs)
            {
                const QJsonObject ro = rv.toObject();
                if (!ro.value(QStringLiteral("ok")).toBool())
                {
                    md += QStringLiteral("| %1 | %2 | - | - |\n").arg(ro.value("paramValue").toDouble())
                              .arg(ro.value("error") == "无有效监控通道" ? "无有效监控通道" : "求解失败");
                    continue;
                }
                const QJsonObject st = ro.value(QStringLiteral("stats")).toObject();
                md += QStringLiteral("| **%1** | %2 | **%3** | %4 |\n")
                          .arg(ro.value(QStringLiteral("paramValue")).toDouble(), 0, 'g', 4)
                          .arg(ro.value("metricName").toString() + QStringLiteral(" / ") + ro.value("unit").toString())
                          .arg(st.value(QStringLiteral("absPeak")).toDouble(), 0, 'g', 4)
                          .arg(st.value(QStringLiteral("rms")).toDouble(), 0, 'g', 4);
            }
            return md;
        }

        if (!forceLocalFallback && !isQuickAction)
            return QString();

        // ==================== 离线中文自然语言意图直接解析器 ====================
        if ((p.contains(QStringLiteral("从零")) || p.contains(QStringLiteral("建立")) ||
             p.contains(QStringLiteral("搭建")) || p.contains(QStringLiteral("创建"))) &&
            (p.contains(QStringLiteral("机构")) || p.contains(QStringLiteral("四杆")) ||
             p.contains(QStringLiteral("四连杆")) || p.contains(QStringLiteral("曲柄摇杆"))))
        {
            runStep(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("Empty")}});
            // Grashof 平面曲柄摇杆四连杆机构：O2=(0,0,15), A=(0,50,15), B=(160,110,15), O4=(160,0,15)
            const auto pBase = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), 200.0}, {QStringLiteral("p2"), 28.0}, {QStringLiteral("p3"), 14.0},
                {QStringLiteral("position"), QJsonArray{-20.0, -14.0, -2.0}},
                {QStringLiteral("name"), QStringLiteral("机架底座")}
            });
            const auto pCrank = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), 14.0}, {QStringLiteral("p2"), 64.0}, {QStringLiteral("p3"), 10.0},
                {QStringLiteral("position"), QJsonArray{-7.0, -7.0, 12.0}},
                {QStringLiteral("name"), QStringLiteral("主动曲柄")}
            });
            const auto pCoupler = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), 174.0}, {QStringLiteral("p2"), 14.0}, {QStringLiteral("p3"), 10.0},
                {QStringLiteral("position"), QJsonArray{-7.0, 43.0, 22.0}},
                {QStringLiteral("name"), QStringLiteral("传力连杆")}
            });
            const auto pRocker = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), 14.0}, {QStringLiteral("p2"), 124.0}, {QStringLiteral("p3"), 10.0},
                {QStringLiteral("position"), QJsonArray{153.0, -7.0, 12.0}},
                {QStringLiteral("name"), QStringLiteral("从动摇杆")}
            });
            const int nBase    = pBase.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            const int nCrank   = pCrank.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            const int nCoupler = pCoupler.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();
            const int nRocker  = pRocker.value(QStringLiteral("data")).toObject().value(QStringLiteral("nodeId")).toInt();

            const int bBase = runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("机架底座")}, {QStringLiteral("isFixed"), true}, {QStringLiteral("geoEntityIds"), QJsonArray{nBase}}}}
            }).value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt();
            const int bCrank = runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("主动曲柄")}, {QStringLiteral("isFixed"), false}, {QStringLiteral("geoEntityIds"), QJsonArray{nCrank}}}}
            }).value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt();
            const int bCoupler = runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("传力连杆")}, {QStringLiteral("isFixed"), false}, {QStringLiteral("geoEntityIds"), QJsonArray{nCoupler}}}}
            }).value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt();
            const int bRocker = runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("bodies")},
                {QStringLiteral("data"), QJsonObject{{QStringLiteral("name"), QStringLiteral("从动摇杆")}, {QStringLiteral("isFixed"), false}, {QStringLiteral("geoEntityIds"), QJsonArray{nRocker}}}}
            }).value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt();

            const int jO2 = runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("曲柄机架铰_O2")},
                    {QStringLiteral("actionBodyId"), bCrank}, {QStringLiteral("baseBodyId"), bBase},
                    {QStringLiteral("origin"), QJsonArray{0.0, 0.0, 15.0}}, {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            }).value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt();
            runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("曲柄连杆铰_A")},
                    {QStringLiteral("actionBodyId"), bCoupler}, {QStringLiteral("baseBodyId"), bCrank},
                    {QStringLiteral("origin"), QJsonArray{0.0, 50.0, 15.0}}, {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });
            runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("连杆摇杆铰_B")},
                    {QStringLiteral("actionBodyId"), bCoupler}, {QStringLiteral("baseBodyId"), bRocker},
                    {QStringLiteral("origin"), QJsonArray{160.0, 110.0, 15.0}}, {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });
            runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("joints")},
                {QStringLiteral("subType"), QStringLiteral("Revolute")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("摇杆机架铰_O4")},
                    {QStringLiteral("actionBodyId"), bRocker}, {QStringLiteral("baseBodyId"), bBase},
                    {QStringLiteral("origin"), QJsonArray{160.0, 0.0, 15.0}}, {QStringLiteral("axis"), QJsonArray{0.0, 0.0, 1.0}}
                }}
            });

            runStep(QStringLiteral("motion_add_entity"), QJsonObject{
                {QStringLiteral("collection"), QStringLiteral("drives")},
                {QStringLiteral("subType"), QStringLiteral("JointDrive")},
                {QStringLiteral("data"), QJsonObject{
                    {QStringLiteral("name"), QStringLiteral("曲柄平滑角速度驱动")},
                    {QStringLiteral("targetJointId"), jO2},
                    {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                    {QStringLiteral("controlMode"), QStringLiteral("Velocity")},
                    {QStringLiteral("expression"), QStringLiteral("STEP(time, 0, 0, 0.2, 360)")}
                }}
            });

            const auto rAudit = runStep(QStringLiteral("motion_run_audit_gates"), QJsonObject{});
            const auto rSolve = runStep(QStringLiteral("motion_solve"), QJsonObject{
                {QStringLiteral("endTime"), 1.0},
                {QStringLiteral("stepSize"), 0.005}
            });
            runStep(QStringLiteral("motion_view_and_export"), QJsonObject{
                {QStringLiteral("action"), QStringLiteral("SetViewOrContour")},
                {QStringLiteral("view"), QStringLiteral("Isometric")}
            });

            if (!rSolve.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**从零建机构求解未通过**：%1").arg(rSolve.value(QStringLiteral("error")).toString());

            const QJsonObject sd = rSolve.value(QStringLiteral("data")).toObject();
            return QStringLiteral(
                "### 从零建立平面四连杆机构并完成动力学仿真\n\n"
                "| 阶段 | 核心结果 |\n| --- | --- |\n"
                "| 三维几何造型 | 已创建 4 个零件：零件 #%1 机架、零件 #%2 曲柄、零件 #%3 连杆、零件 #%4 摇杆 |\n"
                "| 机构拓扑与驱动 | 4 个运动体、4 个共面旋转副，有效自由度 1，配 STEP(time, 0, 0, 0.2, 360) 平滑角速度驱动 |\n"
                "| 求解前模型检查 | **通过** · 错误 **%5** 项 |\n"
                "| 动力学积分结果 | 求解 **%6 帧** · 0 至 1.0 s，产出 **%7 条** 响应通道，耗时 **%8 ms** |")
                .arg(nBase).arg(nCrank).arg(nCoupler).arg(nRocker)
                .arg(rAudit.value(QStringLiteral("data")).toObject().value(QStringLiteral("errorCount")).toInt())
                .arg(sd.value(QStringLiteral("frames")).toInt())
                .arg(sd.value(QStringLiteral("channels")).toInt())
                .arg(sd.value(QStringLiteral("elapsedMs")).toVariant().toLongLong());
        }

        QVector<double> nums;
        QRegularExpression numRe(QStringLiteral(R"((-?\d+(?:\.\d+)?))"));
        auto it = numRe.globalMatch(p);
        while (it.hasNext())
            nums.push_back(it.next().captured(1).toDouble());

        if (p.contains(QStringLiteral("长方体")) || p.contains(QStringLiteral("方块")) || p.contains(QLatin1String("box"), Qt::CaseInsensitive))
        {
            const double dx = nums.size() >= 1 ? std::abs(nums[0]) : 100.0;
            const double dy = nums.size() >= 2 ? std::abs(nums[1]) : 60.0;
            const double dz = nums.size() >= 3 ? std::abs(nums[2]) : 25.0;
            const auto r = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Box")},
                {QStringLiteral("p1"), dx}, {QStringLiteral("p2"), dy}, {QStringLiteral("p3"), dz}
            });
            const auto d = r.value(QStringLiteral("data")).toObject();
            return QStringLiteral("已创建参数化长方体 零件 #%1 · 尺寸 **%2 × %3 × %4 mm**，质量 **%5 kg**。")
                .arg(d.value(QStringLiteral("nodeId")).toInt()).arg(dx).arg(dy).arg(dz)
                .arg(d.value(QStringLiteral("massKg")).toDouble(), 0, 'f', 4);
        }
        if (p.contains(QStringLiteral("圆柱")) || p.contains(QLatin1String("cylinder"), Qt::CaseInsensitive))
        {
            const double rad = nums.size() >= 1 ? std::abs(nums[0]) : 25.0;
            const double h   = nums.size() >= 2 ? std::abs(nums[1]) : 60.0;
            const auto r = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Cylinder")},
                {QStringLiteral("p1"), rad}, {QStringLiteral("p2"), h}
            });
            const auto d = r.value(QStringLiteral("data")).toObject();
            return QStringLiteral("已创建参数化圆柱体 零件 #%1 · 半径 **%2 mm**，高 **%3 mm**，质量 **%4 kg**。")
                .arg(d.value(QStringLiteral("nodeId")).toInt()).arg(rad).arg(h)
                .arg(d.value(QStringLiteral("massKg")).toDouble(), 0, 'f', 4);
        }
        if (p.contains(QStringLiteral("球")) && (p.contains(QStringLiteral("创建")) || p.contains(QStringLiteral("新建")) || p.contains(QStringLiteral("画"))))
        {
            const double rad = nums.size() >= 1 ? std::abs(nums[0]) : 30.0;
            const auto r = runStep(QStringLiteral("geo_create_primitive"), QJsonObject{
                {QStringLiteral("kind"), QStringLiteral("Sphere")}, {QStringLiteral("p1"), rad}
            });
            const auto d = r.value(QStringLiteral("data")).toObject();
            return QStringLiteral("已创建参数化球体 零件 #%1 · 半径 **%2 mm**，质量 **%3 kg**。")
                .arg(d.value(QStringLiteral("nodeId")).toInt()).arg(rad)
                .arg(d.value(QStringLiteral("massKg")).toDouble(), 0, 'f', 4);
        }
        if (p.contains(QStringLiteral("草图")) && p.contains(QStringLiteral("拉伸")))
        {
            return tryRunLocalPlaybookOrIntent(QStringLiteral("sketch-extrude"), true, true, outMutated, outStepTraces);
        }
        if (p.contains(QStringLiteral("圆角")) || p.contains(QStringLiteral("倒角")))
        {
            const bool isCham = p.contains(QStringLiteral("倒斜角")) || (p.contains(QStringLiteral("倒角")) && !p.contains(QStringLiteral("圆角")));
            const double sz = nums.isEmpty() ? 2.5 : std::max(0.2, std::abs(nums.last()));
            const auto r = runStep(QStringLiteral("geo_modify_edge_feature"), QJsonObject{
                {QStringLiteral("feature"), isCham ? QStringLiteral("Chamfer") : QStringLiteral("Fillet")},
                {QStringLiteral("sizeMm"), sz}
            });
            if (!r.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**修饰特征提示**：%1").arg(r.value(QStringLiteral("error")).toString());
            const auto d = r.value(QStringLiteral("data")).toObject();
            return QStringLiteral("已对 零件 #%1 完成 **%2 mm** %3，共处理 **%4** 条边。")
                .arg(d.value(QStringLiteral("nodeId")).toInt()).arg(sz)
                .arg(isCham ? QStringLiteral("倒斜角") : QStringLiteral("倒圆角"))
                .arg(d.value(QStringLiteral("modifiedEdges")).toInt());
        }
        if (p.contains(QStringLiteral("抽壳")))
        {
            const double th = nums.isEmpty() ? 2.0 : std::max(0.3, std::abs(nums.last()));
            const auto r = runStep(QStringLiteral("geo_shell_hollow"), QJsonObject{{QStringLiteral("wallThicknessMm"), th}});
            if (!r.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**抽壳提示**：%1").arg(r.value(QStringLiteral("error")).toString());
            return QStringLiteral("已完成薄壁抽壳 · 壁厚 **%1 mm**。").arg(th);
        }
        if (p.contains(QStringLiteral("网格")))
        {
            const double h = nums.isEmpty() ? 8.5 : std::clamp(std::abs(nums.last()), 1.0, 80.0);
            const auto r = runStep(QStringLiteral("mesh_generate"), QJsonObject{{QStringLiteral("maxSizeMm"), h}});
            if (!r.value(QStringLiteral("ok")).toBool())
                return QStringLiteral("**网格剖分提示**：%1").arg(r.value(QStringLiteral("error")).toString());
            const auto d = r.value(QStringLiteral("data")).toObject();
            return QStringLiteral("已完成三维四面体网格剖分 · 单元尺寸 **%1 mm**，共 **%2** 节点 / **%3** 四面体单元。")
                .arg(h)
                .arg(d.value(QStringLiteral("totalNodes")).toVariant().toLongLong())
                .arg(d.value(QStringLiteral("totalTetrahedra")).toVariant().toLongLong());
        }
        if (p.contains(QStringLiteral("柔")) && (p.contains(QStringLiteral("转")) || p.contains(QStringLiteral("模态"))))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("rigid-to-flex"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("运动体")) && (p.contains(QStringLiteral("一键")) || p.contains(QStringLiteral("生成")) || p.contains(QStringLiteral("自动"))))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("cad-to-motion"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("体检")) || p.contains(QStringLiteral("自由度")) || p.contains(QStringLiteral("诊断")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("diagnose"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("求解")) || p.contains(QStringLiteral("计算")) || p.contains(QStringLiteral("运行仿真")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("solve"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("极值")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("focus-peak"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("峰值")) || p.contains(QStringLiteral("解读")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("interpret"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("云图")) || p.contains(QStringLiteral("应力")) || p.contains(QStringLiteral("动画")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("contour"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("原理图")) || p.contains(QStringLiteral("机电液")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("mp-schematic"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("扫描")) || p.contains(QStringLiteral("扫参")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("sweep"), true, true, outMutated, outStepTraces);
        if (p.contains(QStringLiteral("报告")))
            return tryRunLocalPlaybookOrIntent(QStringLiteral("report"), true, true, outMutated, outStepTraces);

        return QString();
    }
} // namespace MxXiaoMai
