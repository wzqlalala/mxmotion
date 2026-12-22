#include "XiaoMai/MxXiaoMaiToolEngine.h"

#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxMainWindow.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace MxXiaoMai
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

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
        QJsonObject pObj(const QString& d)  { return {{QStringLiteral("type"), QStringLiteral("object")},  {QStringLiteral("description"), d}}; }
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

        QJsonArray vec3Arr(const QVector3D& v)
        {
            return QJsonArray{static_cast<double>(v.x()), static_cast<double>(v.y()), static_cast<double>(v.z())};
        }

        std::vector<int> readIntVec(const QJsonValue& v)
        {
            std::vector<int> out;
            for (const auto& iv : v.toArray())
                out.push_back(iv.toInt(-1));
            return out;
        }

        MxMotionCore::FlexDynamicQuantity parseFlexQuantity(const QString& raw)
        {
            const QString k = raw.trimmed().toLower();
            using Q = MxMotionCore::FlexDynamicQuantity;
            if (k == QLatin1String("displacementelastic") || k == QLatin1String("dispelastic")) return Q::DisplacementElastic;
            if (k == QLatin1String("displacementlocal"))     return Q::DisplacementLocal;
            if (k == QLatin1String("displacementtotal") || k == QLatin1String("displacementmag")) return Q::DisplacementTotal;
            if (k == QLatin1String("maxshearstress"))        return Q::MaxShearStress;
            if (k == QLatin1String("maxprincipalstress"))    return Q::MaxPrincipalStress;
            if (k == QLatin1String("minprincipalstress"))    return Q::MinPrincipalStress;
            if (k == QLatin1String("stressxx"))              return Q::StressXX;
            if (k == QLatin1String("stressyy"))              return Q::StressYY;
            if (k == QLatin1String("stresszz"))              return Q::StressZZ;
            if (k == QLatin1String("stressxy"))              return Q::StressXY;
            if (k == QLatin1String("stressyz"))              return Q::StressYZ;
            if (k == QLatin1String("stressxz"))              return Q::StressXZ;
            if (k == QLatin1String("equivalentstrain"))      return Q::EquivalentStrain;
            if (k == QLatin1String("strainxx"))              return Q::StrainXX;
            if (k == QLatin1String("strainyy"))              return Q::StrainYY;
            if (k == QLatin1String("strainzz"))              return Q::StrainZZ;
            if (k == QLatin1String("strainxy"))              return Q::StrainXY;
            if (k == QLatin1String("strainyz"))              return Q::StrainYZ;
            if (k == QLatin1String("strainxz"))              return Q::StrainXZ;
            return Q::VonMisesStress;
        }

        // 从已求解结果中按关键词查找通道并提取时程与统计指标
        bool extractSolvedChannelSeries(const MotionOcc::RigidResult& res,
                                        const QString& query,
                                        QString& outKey,
                                        QString& outUnit,
                                        std::vector<double>& outTimes,
                                        std::vector<double>& outVals,
                                        double& outAbsPeak,
                                        double& outRms,
                                        bool exactKey = false)
        {
            outTimes.clear();
            outVals.clear();
            outAbsPeak = 0.0;
            outRms = 0.0;
            if (res.frames.empty())
                return false;

            const QString q = query.trimmed().toLower();
            struct Cand { QString key; QString unit; std::vector<double> vals; };
            std::vector<Cand> cands;

            for (const auto& ch : res.channels)
            {
                const int comps = std::max(1, ch.components);
                const int rows = static_cast<int>(ch.values.size()) / comps;
                if (rows < 2) continue;
                static const char* kAx[3] = {".X", ".Y", ".Z"};
                for (int c = 0; c < comps; ++c)
                {
                    const QString suf = (comps == 3) ? QString::fromLatin1(kAx[c]) : (comps > 1 ? QStringLiteral("[%1]").arg(c + 1) : QString());
                    Cand cd;
                    cd.key  = QStringLiteral("%1#%2.%3%4").arg(ch.sourceType).arg(ch.sourceId).arg(ch.variable, suf);
                    cd.unit = ch.unit;
                    cd.vals.reserve(static_cast<std::size_t>(rows));
                    for (int r = 0; r < rows; ++r)
                        cd.vals.push_back(ch.values[static_cast<std::size_t>(r * comps + c)]);
                    cands.push_back(std::move(cd));
                }
            }
            for (std::size_t j = 0; j < res.frames.front().joints.size(); ++j)
            {
                const int jid = res.frames.front().joints[j].jointId;
                Cand cp{QStringLiteral("joints#%1.Position").arg(jid), QStringLiteral("deg/mm"), {}};
                Cand cv{QStringLiteral("joints#%1.Velocity").arg(jid), QStringLiteral("deg/s 或 mm/s"), {}};
                for (const auto& fr : res.frames)
                {
                    if (j < fr.joints.size())
                    {
                        cp.vals.push_back(fr.joints[j].position);
                        cv.vals.push_back(fr.joints[j].speed);
                    }
                }
                cands.push_back(std::move(cp));
                cands.push_back(std::move(cv));
            }
            if (cands.empty())
                return false;

            const Cand* picked = &cands.front();
            if (!q.isEmpty())
            {
                picked = nullptr;
                for (const auto& c : cands)
                {
                    if (c.key.compare(q, Qt::CaseInsensitive) == 0) { picked = &c; break; }
                    if (!exactKey && !picked && c.key.contains(q, Qt::CaseInsensitive)) picked = &c;
                }
                if (!picked) return false;
            }
            outKey  = picked->key;
            outUnit = picked->unit;
            const std::size_t n = std::min(res.frames.size(), picked->vals.size());
            outTimes.reserve(n);
            outVals.reserve(n);
            double sq = 0.0;
            std::size_t finiteCount = 0;
            for (std::size_t i = 0; i < n; ++i)
            {
                const double v = picked->vals[i];
                outTimes.push_back(res.frames[i].seconds);
                outVals.push_back(v);
                if (std::isfinite(v))
                {
                    ++finiteCount;
                    outAbsPeak = std::max(outAbsPeak, std::abs(v));
                    sq += v * v;
                }
            }
            outRms = finiteCount ? std::sqrt(sq / static_cast<double>(finiteCount)) : 0.0;
            return finiteCount > 0;
        }
    } // namespace

    void MxXiaoMaiToolEngine::registerMotionFullCoverageTools()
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

        const QString dMot = QStringLiteral("多体与机电液");

        // 11. 实体生命周期、批量接触、全局油液属性与刚柔切换
        reg(dMot, QStringLiteral("motion_entity_lifecycle"),
            QStringLiteral("多体实体高级生命周期管理：Clone 克隆实体、Rename 防重重命名、SetEnabled 启停实体、BatchContacts 批量创建多体接触对、GetHydraulicFluid 与 SetHydraulicFluid 读写全局液压油液物性及油源边界压力、SwitchFlexCoupling 切换指定运动体刚柔耦合激活态"),
            QJsonObject{
                {QStringLiteral("action"),       pStr(QStringLiteral("Clone | Rename | SetEnabled | BatchContacts | GetHydraulicFluid | SetHydraulicFluid | SwitchFlexCoupling"))},
                {QStringLiteral("collection"),   pStr(QStringLiteral("集合名，含 bodies, markers, joints, couplings, drives, bodyDrives, springs, softStops, tensionCables, flexibleCables, pulleyCables, vectorForces, contacts, autoFlexBodies, importedMnfBodies, sensors, controllers, controlInputs, hydraulicCylinders, hydraulicMotors, hydraulicNodes, hydraulicComponents, electricMotors, powerSupplies, inverters, ehaActuators, emaActuators, scenarios"))},
                {QStringLiteral("id"),           pInt(QStringLiteral("实体 ID 或 bodyId"))},
                {QStringLiteral("newName"),      pStr(QStringLiteral("Rename 新名称"))},
                {QStringLiteral("enabled"),      pBool(QStringLiteral("SetEnabled 或 SwitchFlexCoupling 开关状态"))},
                {QStringLiteral("bodyPairs"),    pArr(QStringLiteral("BatchContacts 运动体配对二维数组"), QStringLiteral("array"))},
                {QStringLiteral("stiffness"),    pNum(QStringLiteral("BatchContacts 默认接触刚度 / N/mm，默认 50000"))},
                {QStringLiteral("damping"),      pNum(QStringLiteral("BatchContacts 默认材料阻尼，默认 100"))},
                {QStringLiteral("fluid"),        pObj(QStringLiteral("SetHydraulicFluid 油液参数对象，含 bulkModulus, density, kinematicViscosity, vaporPressure, supplyPressure, tankPressure"))}
            },
            {QStringLiteral("action")});

        // 12. 柔性体 MNF / 外部 FE 网格导入导出、模态检查与全格式 FEA 载荷接口
        reg(dMot, QStringLiteral("motion_flex_and_fea_io"),
            QStringLiteral("柔性体与有限元全接口：ImportMnf 导入模态中性文件 .mnf、ExportMnf 导出自动柔性体为 .mnf、ImportFeMesh 导入外部 .inp 或 .cdb 或 .bdf 有限元网格建柔、InspectModes 提取自动柔性体各阶固有频率、ExportLoadsAllFormats 导出 .mx 或 .inp 或 .cdb 或 .bdf 或 .csv 载荷"),
            QJsonObject{
                {QStringLiteral("action"),     pStr(QStringLiteral("ImportMnf | ExportMnf | ImportFeMesh | InspectModes | ExportLoadsAllFormats"))},
                {QStringLiteral("filePath"),   pStr(QStringLiteral("导入或导出文件路径"))},
                {QStringLiteral("bodyId"),     pInt(QStringLiteral("目标运动体 ID，-1 自动匹配"))},
                {QStringLiteral("autoFlexId"), pInt(QStringLiteral("自动柔性体 ID"))},
                {QStringLiteral("jointId"),    pInt(QStringLiteral("导出关节载荷时的运动副 ID"))},
                {QStringLiteral("format"),     pStr(QStringLiteral("ExportLoadsAllFormats 格式: mx | inp | cdb | bdf | csv"))}
            },
            {QStringLiteral("action")});

        // 13. 多体模型/结果归档与 FMI / Simulink 联合仿真包读写
        reg(dMot, QStringLiteral("motion_archive_and_cosim_io"),
            QStringLiteral("多体工程与联合仿真交换接口：ImportModel 与 ExportModel 多体原生 JSON 模型读写、ExportResultArchive 与 ImportResultArchive .mxmres 仿真结果包归档、ExportFmiSimulink 导出 FMI 2.0 FMU 与联合仿真接口包"),
            QJsonObject{
                {QStringLiteral("action"),     pStr(QStringLiteral("ImportModel | ExportModel | ExportResultArchive | ImportResultArchive | ExportFmiSimulink"))},
                {QStringLiteral("filePath"),   pStr(QStringLiteral("文件路径或 FMI 输出目录"))},
                {QStringLiteral("scenarioId"), pInt(QStringLiteral("导出结果归档时的方案 ID，-1 为当前方案"))},
                {QStringLiteral("exportSpec"), pObj(QStringLiteral("ExportFmiSimulink 导出配置 JSON，含 modelName, stepSize, inputs, outputs"))}
            },
            {QStringLiteral("action"), QStringLiteral("filePath")});

        // 14. 系统状态空间线性化、复模态与频率响应 FRF
        reg(dMot, QStringLiteral("motion_linearization_and_frf"),
            QStringLiteral("执行多体与机电液系统状态空间线性化矩阵、系统复模态特征值固有频率阻尼比稳定性与主导状态，以及多点频率响应函数 FRF 谐振峰频率与隔振起始频率"),
            QJsonObject{
                {QStringLiteral("exportJsonPath"),   pStr(QStringLiteral("可选：将状态空间导出为 JSON 文件路径"))},
                {QStringLiteral("exportMatlabPath"), pStr(QStringLiteral("可选：将状态空间导出为 MATLAB .m 脚本路径"))},
                {QStringLiteral("exportFrfCsvPath"), pStr(QStringLiteral("可选：将 FRF 频响表导出为 CSV 路径"))}
            });

        // 15. 运动过程动态表面三角网格最小间隙与穿透干涉时程扫描
        reg(dMot, QStringLiteral("motion_dynamic_clearance_scan"),
            QStringLiteral("对已求解运动轨迹执行真实三维表面三角网格动态干涉与最小净空距离时程扫描，返回最险帧、最小净空 / mm、最大穿透深度 / mm、最近点坐标，并可在三维视口叠加最近点连线"),
            QJsonObject{
                {QStringLiteral("groupABodyIds"), pArr(QStringLiteral("A 组运动体 ID 列表，留空取首个活动体"), QStringLiteral("integer"))},
                {QStringLiteral("groupBBodyIds"), pArr(QStringLiteral("B 组运动体 ID 列表，留空取其余运动体"), QStringLiteral("integer"))},
                {QStringLiteral("frameStride"),   pInt(QStringLiteral("采样帧步长，默认 1"))},
                {QStringLiteral("showOverlay"),   pBool(QStringLiteral("是否在三维视口叠加显示最险帧最近点连线，默认 true"))}
            });

        // 16. 柔性体虚拟应变片节点动应力/应变时程与信号 FFT 频谱分析
        reg(dMot, QStringLiteral("motion_strain_gauge_and_fft"),
            QStringLiteral("振动与耐久后处理：VirtualStrainGauge 提取柔性体指定节点 20 类动应力应变时程并在三维视口标注虚拟应变片探针、ChannelFftSpectrum 对任意已求解响应通道执行频谱分解并返回主频与幅值排行"),
            QJsonObject{
                {QStringLiteral("action"),        pStr(QStringLiteral("VirtualStrainGauge | ChannelFftSpectrum"))},
                {QStringLiteral("flexBodyIndex"), pInt(QStringLiteral("VirtualStrainGauge 柔性体序号，从 0 开始"))},
                {QStringLiteral("nodeIndex"),     pInt(QStringLiteral("VirtualStrainGauge 有限元节点序号，从 0 开始"))},
                {QStringLiteral("quantity"),      pStr(QStringLiteral("20类物理量：VonMisesStress|MaxShearStress|MaxPrincipalStress|MinPrincipalStress|StressXX..XZ|EquivalentStrain|StrainXX..XZ|DisplacementElastic|DisplacementLocal|DisplacementTotal"))},
                {QStringLiteral("showProbe"),     pBool(QStringLiteral("是否在三维视口标注虚拟应变片探针，默认 true"))},
                {QStringLiteral("channelQuery"),  pStr(QStringLiteral("ChannelFftSpectrum 目标响应通道关键词"))},
                {QStringLiteral("topPeaks"),      pInt(QStringLiteral("ChannelFftSpectrum 返回前 K 个主频峰，默认 6"))},
                {QStringLiteral("openFftDock"),   pBool(QStringLiteral("是否同步展开频谱曲线停靠窗，默认 false"))}
            },
            {QStringLiteral("action")});

        // 17. 后处理动画帧控制、20 物理量云图色标、变形倍率、轨迹与高清截图
        reg(dMot, QStringLiteral("motion_animation_and_media"),
            QStringLiteral("后处理动画与媒体控制：SeekFrame 与 SeekTime 定位帧或时刻、JumpToPeakHotspot 跳转动应力峰值帧、SetContourAndColormap 切换全部 20 类柔性物理量及 5 种色标、SetDeformationScale 变形放大倍率、SetPlayback 播停循环倍速相机跟随与轨迹线、CaptureViewportPng 导出高清视图 PNG"),
            QJsonObject{
                {QStringLiteral("action"),        pStr(QStringLiteral("SeekFrame | SeekTime | JumpToPeakHotspot | SetContourAndColormap | SetDeformationScale | SetPlayback | CaptureViewportPng"))},
                {QStringLiteral("frameIndex"),    pInt(QStringLiteral("SeekFrame 目标帧索引"))},
                {QStringLiteral("timeSec"),       pNum(QStringLiteral("SeekTime 目标时刻 / s"))},
                {QStringLiteral("quantity"),      pStr(QStringLiteral("20 类柔性物理量名称"))},
                {QStringLiteral("colormap"),      pStr(QStringLiteral("CaeRainbow | Turbo | Viridis | CoolWarm | MeshQuality"))},
                {QStringLiteral("discreteBands"), pBool(QStringLiteral("是否离散等值色带，默认 true"))},
                {QStringLiteral("scale"),         pNum(QStringLiteral("变形放大倍率，默认 20.0"))},
                {QStringLiteral("playing"),       pBool(QStringLiteral("SetPlayback 是否播放"))},
                {QStringLiteral("loop"),          pBool(QStringLiteral("SetPlayback 是否循环"))},
                {QStringLiteral("speed"),         pNum(QStringLiteral("SetPlayback 播放倍速"))},
                {QStringLiteral("followBodyId"),  pInt(QStringLiteral("SetPlayback 相机跟随体 ID，-1 取消"))},
                {QStringLiteral("showTrajectories"), pBool(QStringLiteral("是否显示运动轨迹线"))},
                {QStringLiteral("filePath"),      pStr(QStringLiteral("CaptureViewportPng 输出 PNG 路径"))}
            },
            {QStringLiteral("action")});

        // 18. 多工况管理、激活切换与批量求解对比
        reg(dMot, QStringLiteral("motion_batch_scenarios"),
            QStringLiteral("多工况批处理与对比：ListScenarios 列出全部方案及已求解状态、ActivateScenario 切换当前激活结果方案、RunBatchSolve 批量求解指定或全部方案并汇总跨工况通道极值对比表"),
            QJsonObject{
                {QStringLiteral("action"),       pStr(QStringLiteral("ListScenarios | ActivateScenario | RunBatchSolve"))},
                {QStringLiteral("scenarioId"),   pInt(QStringLiteral("ActivateScenario 目标方案 ID"))},
                {QStringLiteral("scenarioIds"),  pArr(QStringLiteral("RunBatchSolve 指定方案 ID 列表，省略时仅计算当前或唯一方案"), QStringLiteral("integer"))},
                {QStringLiteral("allScenarios"), pBool(QStringLiteral("明确要求全部方案时设为 true，不能同时指定方案列表"))},
                {QStringLiteral("metricQuery"),  pStr(QStringLiteral("可选：RunBatchSolve 重点对比的响应通道关键词"))}
            },
            {QStringLiteral("action")});

        // 19. 多变量灵敏度分析、全因子 DOE 试验设计与自动设计优化
        reg(dMot, QStringLiteral("motion_doe_and_optimize"),
            QStringLiteral("设计分析与自动寻优：SensitivityAnalysis 多变量中心差分灵敏度与归一化贡献排行、DoeFullFactorial 多因素试验设计矩阵求解、OptimizeDesign 在给定上下界内自动坐标寻优最小化或最大化目标通道指标并可选写回模型"),
            QJsonObject{
                {QStringLiteral("action"),        pStr(QStringLiteral("SensitivityAnalysis | DoeFullFactorial | OptimizeDesign"))},
                {QStringLiteral("variables"),     pArr(QStringLiteral("设计变量对象数组，每项含 collection, id, field, min, max, levels"), QStringLiteral("object"))},
                {QStringLiteral("metricQuery"),   pStr(QStringLiteral("目标监控通道关键词，如 Position、Velocity、Force"))},
                {QStringLiteral("objective"),     pStr(QStringLiteral("min_peak | max_peak | min_rms，默认 min_peak"))},
                {QStringLiteral("scenarioId"),    pInt(QStringLiteral("评估方案 ID，默认 0"))},
                {QStringLiteral("maxEvals"),      pInt(QStringLiteral("最大求解评估次数上限，默认 16"))},
                {QStringLiteral("applyBest"),     pBool(QStringLiteral("OptimizeDesign 完成后是否直接应用最优参数，默认 false"))}
            },
            {QStringLiteral("action"), QStringLiteral("variables")});

        // 20. 工业机构与传动模板向导
        reg(dMot, QStringLiteral("motion_mechanism_templates"),
            QStringLiteral("一键构建标准机构与传动参数化模板：ListTemplates、BuildTemplate 支持 GearPair 齿轮副、GearRack 齿轮齿条、PlanetaryGearTrain 行星轮系、CrankSlider 曲柄滑块、HydraulicLift 液压举升机构，自动生成实体、运动体、约束副、耦合副与驱动"),
            QJsonObject{
                {QStringLiteral("action"),     pStr(QStringLiteral("ListTemplates | BuildTemplate"))},
                {QStringLiteral("template"),   pStr(QStringLiteral("GearPair | GearRack | PlanetaryGearTrain | CrankSlider | HydraulicLift"))},
                {QStringLiteral("moduleMm"),   pNum(QStringLiteral("齿轮模数 / mm，默认 2.5"))},
                {QStringLiteral("z1"),         pInt(QStringLiteral("主动轮齿数，默认 20"))},
                {QStringLiteral("z2"),         pInt(QStringLiteral("从动轮齿数，默认 40"))},
                {QStringLiteral("crankMm"),    pNum(QStringLiteral("曲柄长度 / mm，默认 60"))},
                {QStringLiteral("rodMm"),      pNum(QStringLiteral("连杆长度 / mm，默认 150"))}
            },
            {QStringLiteral("action")});
    }

    bool MxXiaoMaiToolEngine::tryExecuteMotionFullCoverageTool(const QString& toolName,
                                                               const QJsonObject& args,
                                                               bool* outMutated,
                                                               QString* outStepTrace,
                                                               QJsonObject& outResult)
    {
        auto* wb = m_mainWin->motionWorkbench();
        if (!wb)
        {
            if (toolName.startsWith(QLatin1String("motion_")))
            {
                outResult = errRes(QStringLiteral("多体工作台尚未初始化"));
                return true;
            }
            return false;
        }

        auto markMutated = [&](const QString& label) {
            const SnapshotTier tier = MxXiaoMaiUndoAndAudit::tierForToolName(toolName);
            const QString script = MxXiaoMaiUndoAndAudit::formatToolCallScript(toolName, args);
            m_undoAudit.captureSnapshot(m_mainWin, tier, label, m_activeStageId, script, label);
            if (outMutated) *outMutated = true;
            if (outStepTrace && outStepTrace->isEmpty()) *outStepTrace = label;
        };

        // ==================== 11. motion_entity_lifecycle ====================
        if (toolName == QLatin1String("motion_entity_lifecycle"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const QString col = args.value(QStringLiteral("collection")).toString();
            const int id      = args.value(QStringLiteral("id")).toInt(-1);

            if (act.compare(QLatin1String("Clone"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("克隆 %1 #%2").arg(col).arg(id));
                const int newId = wb->cloneMotionEntity(col, id, false);
                outResult = (newId >= 0) ? okRes(QJsonObject{{QStringLiteral("collection"), col}, {QStringLiteral("sourceId"), id}, {QStringLiteral("clonedId"), newId}})
                                         : errRes(QStringLiteral("克隆实体失败：%1 #%2").arg(col).arg(id));
                return true;
            }
            if (act.compare(QLatin1String("Rename"), Qt::CaseInsensitive) == 0)
            {
                const QString nm = args.value(QStringLiteral("newName")).toString().trimmed();
                markMutated(QStringLiteral("重命名 %1 #%2 -> %3").arg(col).arg(id).arg(nm));
                QString err;
                const bool ok = wb->renameMotionEntity(col, id, nm, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("collection"), col}, {QStringLiteral("id"), id}, {QStringLiteral("name"), nm}})
                               : errRes(err.isEmpty() ? QStringLiteral("重命名失败") : err);
                return true;
            }
            if (act.compare(QLatin1String("SetEnabled"), Qt::CaseInsensitive) == 0)
            {
                QJsonObject row = wb->motionDocument().entity(col, id);
                if (row.isEmpty()) { outResult = errRes(QStringLiteral("未找到实体 %1 #%2").arg(col).arg(id)); return true; }
                const bool en = args.value(QStringLiteral("enabled")).toBool(true);
                row[QStringLiteral("enabled")] = en;
                markMutated(QStringLiteral("设置 %1 #%2 enabled=%3").arg(col).arg(id).arg(en));
                wb->upsertMotionEntityLive(col, row, QStringLiteral("启停多体实体"));
                outResult = okRes(QJsonObject{{QStringLiteral("collection"), col}, {QStringLiteral("id"), id}, {QStringLiteral("enabled"), en}});
                return true;
            }
            if (act.compare(QLatin1String("BatchContacts"), Qt::CaseInsensitive) == 0)
            {
                const double k = args.value(QStringLiteral("stiffness")).toDouble(50000.0);
                const double c = args.value(QStringLiteral("damping")).toDouble(100.0);
                std::vector<std::pair<int, int>> pairs;
                for (const auto& pv : args.value(QStringLiteral("bodyPairs")).toArray())
                {
                    const auto pa = pv.toArray();
                    if (pa.size() >= 2) pairs.emplace_back(pa[0].toInt(-1), pa[1].toInt(-1));
                }
                if (pairs.empty())
                {
                    std::vector<int> bids;
                    for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                        bids.push_back(bv.toObject().value(QStringLiteral("id")).toInt(-1));
                    for (std::size_t i = 0; i < bids.size(); ++i)
                        for (std::size_t j = i + 1; j < bids.size() && pairs.size() < 12; ++j)
                            pairs.emplace_back(bids[i], bids[j]);
                }
                markMutated(QStringLiteral("批量创建 %1 对接触力").arg(pairs.size()));
                QJsonArray createdIds;
                for (const auto& pr : pairs)
                {
                    const int cid = wb->createDefaultEntity(QStringLiteral("contacts"), QString(), false);
                    if (cid >= 0)
                    {
                        QJsonObject row = wb->motionDocument().entity(QStringLiteral("contacts"), cid);
                        row[QStringLiteral("actionBodyId")]    = pr.first;
                        row[QStringLiteral("baseBodyId")]      = pr.second;
                        row[QStringLiteral("stiffness")]       = k;
                        row[QStringLiteral("materialDamping")] = c;
                        row[QStringLiteral("name")]            = QStringLiteral("Contact_B%1_B%2").arg(pr.first).arg(pr.second);
                        wb->upsertMotionEntityLive(QStringLiteral("contacts"), row);
                        createdIds.push_back(cid);
                    }
                }
                outResult = okRes(QJsonObject{{QStringLiteral("createdContactIds"), createdIds}, {QStringLiteral("count"), createdIds.size()}});
                return true;
            }
            if (act.compare(QLatin1String("GetHydraulicFluid"), Qt::CaseInsensitive) == 0)
            {
                const QJsonObject fl = wb->motionDocument().root.value(QStringLiteral("motionData")).toObject()
                                           .value(QStringLiteral("hydraulicFluid")).toObject();
                outResult = okRes(fl);
                return true;
            }
            if (act.compare(QLatin1String("SetHydraulicFluid"), Qt::CaseInsensitive) == 0)
            {
                auto next = wb->motionDocument();
                QJsonObject md = next.root.value(QStringLiteral("motionData")).toObject();
                QJsonObject fl = md.value(QStringLiteral("hydraulicFluid")).toObject();
                const QJsonObject patch = args.value(QStringLiteral("fluid")).toObject();
                for (auto it = patch.begin(); it != patch.end(); ++it)
                    fl[it.key()] = it.value();
                md[QStringLiteral("hydraulicFluid")] = fl;
                next.root[QStringLiteral("motionData")] = md;
                markMutated(QStringLiteral("更新全局液压油液物性参数"));
                wb->commitMotionDocument(std::move(next), QStringLiteral("更新液压油液物性"));
                outResult = okRes(fl);
                return true;
            }
            if (act.compare(QLatin1String("SwitchFlexCoupling"), Qt::CaseInsensitive) == 0)
            {
                const bool en = args.value(QStringLiteral("enabled")).toBool(true);
                markMutated(QStringLiteral("切换运动体 #%1 刚柔耦合状态=%2").arg(id).arg(en));
                const bool ok = wb->switchBodyFlexCouplingState(id, en);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("bodyId"), id}, {QStringLiteral("flexEnabled"), en}})
                               : errRes(QStringLiteral("运动体 #%1 未绑定柔性体或切换失败").arg(id));
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的生命周期动作：%1").arg(act));
            return true;
        }

        // ==================== 12. motion_flex_and_fea_io ====================
        if (toolName == QLatin1String("motion_flex_and_fea_io"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const QString fp  = args.value(QStringLiteral("filePath")).toString().trimmed();
            const int bid     = args.value(QStringLiteral("bodyId")).toInt(-1);
            const int afId    = args.value(QStringLiteral("autoFlexId")).toInt(-1);
            QString err;

            if (act.compare(QLatin1String("ImportMnf"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("导入 MNF 模态中性文件 %1").arg(QFileInfo(fp).fileName()));
                const int mid = wb->importMnfFlexBodyFile(fp, bid, false, &err);
                outResult = (mid >= 0) ? okRes(QJsonObject{{QStringLiteral("importedMnfId"), mid}, {QStringLiteral("filePath"), fp}})
                                       : errRes(err.isEmpty() ? QStringLiteral("导入 MNF 失败") : err);
                return true;
            }
            if (act.compare(QLatin1String("ExportMnf"), Qt::CaseInsensitive) == 0)
            {
                int targetAf = afId;
                if (targetAf < 0 && !wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).isEmpty())
                    targetAf = wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).first().toObject().value(QStringLiteral("id")).toInt(-1);
                QDir().mkpath(QFileInfo(fp).absolutePath());
                const bool ok = wb->exportAutoFlexToMnfFile(targetAf, fp, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("autoFlexId"), targetAf}, {QStringLiteral("path"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}})
                               : errRes(err.isEmpty() ? QStringLiteral("导出 MNF 失败") : err);
                return true;
            }
            if (act.compare(QLatin1String("ImportFeMesh"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("导入外部有限元网格建柔 %1").arg(QFileInfo(fp).fileName()));
                const int newAf = wb->importExternalFeMeshToAutoFlex(fp, bid, false, &err);
                outResult = (newAf >= 0) ? okRes(QJsonObject{{QStringLiteral("autoFlexId"), newAf}, {QStringLiteral("filePath"), fp}})
                                         : errRes(err.isEmpty() ? QStringLiteral("导入外部 FE 网格失败") : err);
                return true;
            }
            if (act.compare(QLatin1String("InspectModes"), Qt::CaseInsensitive) == 0)
            {
                int targetAf = afId;
                if (targetAf < 0 && !wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).isEmpty())
                    targetAf = wb->motionDocument().collection(QStringLiteral("autoFlexBodies")).first().toObject().value(QStringLiteral("id")).toInt(-1);
                MotionOcc::RigidFlexResult mres;
                if (!wb->inspectAutoFlexModes(targetAf, mres, &err))
                {
                    outResult = errRes(err.isEmpty() ? QStringLiteral("提取自动柔性体模态失败") : err);
                    return true;
                }
                QJsonArray freqs;
                for (double f : mres.modalBasis.frequenciesHz)
                    freqs.push_back(f);
                if (outStepTrace) *outStepTrace = QStringLiteral("提取自动柔性体 #%1 固有模态 · %2 阶").arg(targetAf).arg(freqs.size());
                outResult = okRes(QJsonObject{{QStringLiteral("autoFlexId"), targetAf}, {QStringLiteral("naturalFrequenciesHz"), freqs}});
                return true;
            }
            if (act.compare(QLatin1String("ExportLoadsAllFormats"), Qt::CaseInsensitive) == 0)
            {
                if (fp.isEmpty()) { outResult = errRes(QStringLiteral("请提供 filePath 导出路径")); return true; }
                QDir().mkpath(QFileInfo(fp).absolutePath());
                const QString fmt = args.value(QStringLiteral("format")).toString(QStringLiteral("mx")).trimmed().toLower();
                int jid = args.value(QStringLiteral("jointId")).toInt(-1);
                if (jid < 0 && !wb->motionDocument().collection(QStringLiteral("joints")).isEmpty())
                    jid = wb->motionDocument().collection(QStringLiteral("joints")).first().toObject().value(QStringLiteral("id")).toInt(0);
                bool ok = false;
                if (fmt == QLatin1String("mx"))
                {
                    const int targetBody = bid >= 0 ? bid : 1;
                    ok = wb->exportMxStructuralLoadCases(fp, targetBody, &err);
                }
                else
                {
                    MotionOcc::NativeLoadFormat nf = MotionOcc::NativeLoadFormat::Csv;
                    if (fmt == QLatin1String("inp") || fmt == QLatin1String("abaqus"))      nf = MotionOcc::NativeLoadFormat::AbaqusInp;
                    else if (fmt == QLatin1String("cdb") || fmt == QLatin1String("ansys")) nf = MotionOcc::NativeLoadFormat::AnsysCdb;
                    else if (fmt == QLatin1String("bdf") || fmt == QLatin1String("nastran")) nf = MotionOcc::NativeLoadFormat::NastranBdf;
                    ok = wb->exportJointLoadsToFile(fp, jid, nf, &err);
                }
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("format"), fmt}, {QStringLiteral("path"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}})
                               : errRes(err.isEmpty() ? QStringLiteral("载荷导出失败") : err);
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的柔性体/FEA 接口动作：%1").arg(act));
            return true;
        }

        // ==================== 13. motion_archive_and_cosim_io ====================
        if (toolName == QLatin1String("motion_archive_and_cosim_io"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const QString fp  = args.value(QStringLiteral("filePath")).toString().trimmed();
            QString err;
            if (act.compare(QLatin1String("ImportModel"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("导入多体模型文件 %1").arg(QFileInfo(fp).fileName()));
                const bool ok = wb->importMotionModelFile(fp, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("imported"), fp}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("ExportModel"), Qt::CaseInsensitive) == 0)
            {
                QDir().mkpath(QFileInfo(fp).absolutePath());
                const bool ok = wb->exportMotionModelFile(fp, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("path"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("ExportResultArchive"), Qt::CaseInsensitive) == 0)
            {
                QDir().mkpath(QFileInfo(fp).absolutePath());
                const int sid = args.value(QStringLiteral("scenarioId")).toInt(-1);
                const bool ok = wb->exportMotionResultArchive(fp, sid, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("path"), fp}, {QStringLiteral("bytes"), QFileInfo(fp).size()}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("ImportResultArchive"), Qt::CaseInsensitive) == 0)
            {
                markMutated(QStringLiteral("导入仿真结果包 %1").arg(QFileInfo(fp).fileName()));
                const bool ok = wb->importMotionResultArchive(fp, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("imported"), fp}}) : errRes(err);
                return true;
            }
            if (act.compare(QLatin1String("ExportFmiSimulink"), Qt::CaseInsensitive) == 0)
            {
                QDir().mkpath(fp);
                QJsonObject spec = args.value(QStringLiteral("exportSpec")).toObject();
                if (!spec.contains(QStringLiteral("modelName"))) spec[QStringLiteral("modelName")] = QStringLiteral("MxSimMotionPlant");
                if (!spec.contains(QStringLiteral("stepSize")))  spec[QStringLiteral("stepSize")]  = 0.001;
                const bool ok = wb->exportFmiAndSimulinkCoSimBundle(fp, spec, &err);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("outputDir"), fp}, {QStringLiteral("exported"), true}}) : errRes(err);
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的归档/联合仿真动作：%1").arg(act));
            return true;
        }

        // ==================== 14. motion_linearization_and_frf ====================
        if (toolName == QLatin1String("motion_linearization_and_frf"))
        {
            MotionOcc::LinearizedStateSpaceResult ss;
            MotionOcc::FrequencyResponseResult frf;
            QString err;
            if (!wb->runLinearizationAndFrf(ss, frf, &err))
            {
                outResult = errRes(err.isEmpty() ? QStringLiteral("系统状态空间线性化或 FRF 计算失败") : err);
                return true;
            }
            if (const QString jp = args.value(QStringLiteral("exportJsonPath")).toString().trimmed(); !jp.isEmpty())
            {
                QDir().mkpath(QFileInfo(jp).absolutePath());
                ss.exportToJson(jp, err);
            }
            if (const QString mp = args.value(QStringLiteral("exportMatlabPath")).toString().trimmed(); !mp.isEmpty())
            {
                QDir().mkpath(QFileInfo(mp).absolutePath());
                ss.exportToMatlabScript(mp, err);
            }
            if (const QString cp = args.value(QStringLiteral("exportFrfCsvPath")).toString().trimmed(); !cp.isEmpty())
            {
                QDir().mkpath(QFileInfo(cp).absolutePath());
                frf.exportToCsv(cp, err);
            }

            QJsonArray modeArr;
            for (const auto& m : ss.modes)
            {
                modeArr.push_back(QJsonObject{
                    {QStringLiteral("modeIndex"),      m.modeIndex},
                    {QStringLiteral("undampedFreqHz"), m.undampedFreqHz},
                    {QStringLiteral("dampedFreqHz"),   m.dampedFreqHz},
                    {QStringLiteral("dampingRatioPct"),m.dampingRatioPct},
                    {QStringLiteral("stability"),      m.stabilityStatus},
                    {QStringLiteral("dominantState"),  m.dominantStateName}
                });
            }
            QJsonArray frfArr;
            for (const auto& cm : frf.channelMetrics)
            {
                frfArr.push_back(QJsonObject{
                    {QStringLiteral("inputIndex"),  cm.inputIndex},
                    {QStringLiteral("outputIndex"), cm.outputIndex},
                    {QStringLiteral("dcGainDb"),    cm.dcGainDb},
                    {QStringLiteral("peakGainDb"),  cm.peakGainDb},
                    {QStringLiteral("peakFreqHz"),  cm.peakFreqHz},
                    {QStringLiteral("isolationStartFreqHz"), cm.isolationStartFreqHz}
                });
            }
            if (outStepTrace) *outStepTrace = QStringLiteral("状态空间线性化完成 · %1 阶状态，%2 阶复模态").arg(static_cast<int>(ss.A.rows())).arg(modeArr.size());
            outResult = okRes(QJsonObject{
                {QStringLiteral("stateCount"),     static_cast<int>(ss.A.rows())},
                {QStringLiteral("inputCount"),     static_cast<int>(ss.B.cols())},
                {QStringLiteral("outputCount"),    static_cast<int>(ss.C.rows())},
                {QStringLiteral("independentDofs"),ss.independentMechanicalDofs},
                {QStringLiteral("modes"),          modeArr},
                {QStringLiteral("frfChannels"),    frfArr},
                {QStringLiteral("frfPoints"),      static_cast<int>(frf.frequenciesHz.size())}
            });
            return true;
        }

        // ==================== 15. motion_dynamic_clearance_scan ====================
        if (toolName == QLatin1String("motion_dynamic_clearance_scan"))
        {
            std::vector<int> grpA = readIntVec(args.value(QStringLiteral("groupABodyIds")));
            std::vector<int> grpB = readIntVec(args.value(QStringLiteral("groupBBodyIds")));
            if (grpA.empty() || grpB.empty())
            {
                std::vector<int> allBids;
                for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                    allBids.push_back(bv.toObject().value(QStringLiteral("id")).toInt(-1));
                if (allBids.size() >= 2)
                {
                    if (grpA.empty()) grpA.push_back(allBids[0]);
                    if (grpB.empty())
                    {
                        for (std::size_t i = 1; i < allBids.size(); ++i)
                            grpB.push_back(allBids[i]);
                    }
                }
            }
            const int stride = std::max(1, args.value(QStringLiteral("frameStride")).toInt(1));
            const auto cs = wb->computeSurfaceMeshClearanceSeries(grpA, grpB, stride);
            if (!cs.valid)
            {
                outResult = errRes(QStringLiteral("动态表面间隙扫描无有效结果，请确保已求解且两组运动体均绑定了三维几何"));
                return true;
            }
            if (args.value(QStringLiteral("showOverlay")).toBool(true))
                wb->setClearanceClosestSegmentOverlay(true, cs.worldPtA, cs.worldPtB, cs.minDistanceMm);
            if (outStepTrace) *outStepTrace = QStringLiteral("动态表面间隙扫描完成 · 最小净空 %1 mm，最大穿透 %2 mm").arg(cs.minDistanceMm, 0, 'f', 3).arg(cs.maxPenetrationMm, 0, 'f', 3);
            outResult = okRes(QJsonObject{
                {QStringLiteral("worstFrame"),       cs.worstFrame},
                {QStringLiteral("worstTimeSec"),     cs.worstTimeSec},
                {QStringLiteral("minDistanceMm"),    cs.minDistanceMm},
                {QStringLiteral("maxPenetrationMm"), cs.maxPenetrationMm},
                {QStringLiteral("bodyAId"),          cs.bodyAId},
                {QStringLiteral("bodyBId"),          cs.bodyBId},
                {QStringLiteral("worldPtA"),         vec3Arr(cs.worldPtA)},
                {QStringLiteral("worldPtB"),         vec3Arr(cs.worldPtB)},
                {QStringLiteral("sampledFrames"),    cs.timesSec.size()}
            });
            return true;
        }

        // ==================== 16. motion_strain_gauge_and_fft ====================
        if (toolName == QLatin1String("motion_strain_gauge_and_fft"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("VirtualStrainGauge"), Qt::CaseInsensitive) == 0)
            {
                const int fbIdx = std::max(0, args.value(QStringLiteral("flexBodyIndex")).toInt(0));
                const int nIdx  = std::max(0, args.value(QStringLiteral("nodeIndex")).toInt(0));
                const auto q    = parseFlexQuantity(args.value(QStringLiteral("quantity")).toString(QStringLiteral("VonMisesStress")));
                QVector<double> ts, vs;
                QString unit;
                int peakFrame = 0;
                if (!wb->evaluateFlexNodeTimeSeries(fbIdx, nIdx, q, ts, vs, &unit, &peakFrame))
                {
                    outResult = errRes(QStringLiteral("提取虚拟应变片时程失败，请先完成含柔性体的动力学求解"));
                    return true;
                }
                double mn = vs.isEmpty() ? 0.0 : vs.first(), mx = mn, absPk = 0.0, sq = 0.0;
                for (double v : vs)
                {
                    mn = std::min(mn, v); mx = std::max(mx, v);
                    absPk = std::max(absPk, std::abs(v));
                    sq += v * v;
                }
                const double rms = vs.isEmpty() ? 0.0 : std::sqrt(sq / static_cast<double>(vs.size()));
                if (args.value(QStringLiteral("showProbe")).toBool(true))
                    wb->setVirtualStrainGaugeProbeOverlay(true, fbIdx, nIdx, QVector3D(0, 0, 0));
                if (outStepTrace) *outStepTrace = QStringLiteral("虚拟应变片节点 #%1 峰值=%2 %3").arg(nIdx).arg(absPk, 0, 'f', 3).arg(unit);
                outResult = okRes(QJsonObject{
                    {QStringLiteral("flexBodyIndex"), fbIdx},
                    {QStringLiteral("nodeIndex"),     nIdx},
                    {QStringLiteral("unit"),          unit},
                    {QStringLiteral("samples"),       vs.size()},
                    {QStringLiteral("peakFrame"),     peakFrame},
                    {QStringLiteral("min"),           mn},
                    {QStringLiteral("max"),           mx},
                    {QStringLiteral("absPeak"),       absPk},
                    {QStringLiteral("rms"),           rms}
                });
                return true;
            }
            if (act.compare(QLatin1String("ChannelFftSpectrum"), Qt::CaseInsensitive) == 0)
            {
                const auto* res = wb->lastSolvedResult();
                if (!res || res->frames.size() < 4)
                {
                    outResult = errRes(QStringLiteral("FFT 频谱分析至少需要 4 帧已求解结果"));
                    return true;
                }
                QString key, unit;
                std::vector<double> ts, vs;
                double absPk = 0.0, rms = 0.0;
                if (!extractSolvedChannelSeries(*res, args.value(QStringLiteral("channelQuery")).toString(), key, unit, ts, vs, absPk, rms) || ts.size() < 4)
                {
                    outResult = errRes(QStringLiteral("未找到可做 FFT 的响应通道"));
                    return true;
                }
                const int N = static_cast<int>(vs.size());
                const double dt = (ts.back() - ts.front()) / static_cast<double>(std::max(1, N - 1));
                const double fs = (dt > 1.0e-12) ? (1.0 / dt) : 100.0;
                double mean = 0.0;
                for (double v : vs) mean += v;
                mean /= static_cast<double>(N);

                struct Bin { double freqHz; double amp; };
                std::vector<Bin> bins;
                const int halfN = N / 2;
                bins.reserve(static_cast<std::size_t>(halfN));
                for (int k = 1; k <= halfN; ++k)
                {
                    double re = 0.0, im = 0.0;
                    const double angStep = -2.0 * kPi * static_cast<double>(k) / static_cast<double>(N);
                    for (int n = 0; n < N; ++n)
                    {
                        const double w = 0.5 * (1.0 - std::cos(2.0 * kPi * n / std::max(1, N - 1))); // Hann window
                        const double x = (vs[static_cast<std::size_t>(n)] - mean) * w;
                        re += x * std::cos(angStep * n);
                        im += x * std::sin(angStep * n);
                    }
                    const double amp = 4.0 * std::hypot(re, im) / static_cast<double>(N);
                    bins.push_back({static_cast<double>(k) * fs / static_cast<double>(N), amp});
                }
                std::sort(bins.begin(), bins.end(), [](const Bin& a, const Bin& b) { return a.amp > b.amp; });
                const int topK = std::clamp(args.value(QStringLiteral("topPeaks")).toInt(6), 1, 20);
                QJsonArray peakArr;
                for (int i = 0; i < std::min<int>(topK, static_cast<int>(bins.size())); ++i)
                {
                    peakArr.push_back(QJsonObject{
                        {QStringLiteral("rank"),      i + 1},
                        {QStringLiteral("freqHz"),    bins[static_cast<std::size_t>(i)].freqHz},
                        {QStringLiteral("amplitude"), bins[static_cast<std::size_t>(i)].amp}
                    });
                }
                if (args.value(QStringLiteral("openFftDock")).toBool(false))
                    wb->showCurvePlotDock(true);
                if (outStepTrace) *outStepTrace = QStringLiteral("通道 %1 频谱分析完成 · 采样率 %2 Hz").arg(key).arg(fs, 0, 'f', 1);
                outResult = okRes(QJsonObject{
                    {QStringLiteral("channel"),      key},
                    {QStringLiteral("unit"),         unit},
                    {QStringLiteral("sampleRateHz"), fs},
                    {QStringLiteral("samples"),      N},
                    {QStringLiteral("dominantPeaks"),peakArr}
                });
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的振动耐久动作：%1").arg(act));
            return true;
        }

        // ==================== 17. motion_animation_and_media ====================
        if (toolName == QLatin1String("motion_animation_and_media"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("SeekFrame"), Qt::CaseInsensitive) == 0)
            {
                const int fr = std::max(0, args.value(QStringLiteral("frameIndex")).toInt(0));
                wb->seekAnimationFrame(fr);
                outResult = okRes(QJsonObject{{QStringLiteral("frameIndex"), wb->currentAnimationFrameIndex()}, {QStringLiteral("timeSec"), wb->currentAnimationTimeSec()}});
                return true;
            }
            if (act.compare(QLatin1String("SeekTime"), Qt::CaseInsensitive) == 0)
            {
                wb->seekAnimationTime(args.value(QStringLiteral("timeSec")).toDouble(0.0));
                outResult = okRes(QJsonObject{{QStringLiteral("frameIndex"), wb->currentAnimationFrameIndex()}, {QStringLiteral("timeSec"), wb->currentAnimationTimeSec()}});
                return true;
            }
            if (act.compare(QLatin1String("JumpToPeakHotspot"), Qt::CaseInsensitive) == 0)
            {
                const bool ok = wb->jumpToPeakFlexHotspotFrame();
                outResult = okRes(QJsonObject{{QStringLiteral("jumped"), ok}, {QStringLiteral("frameIndex"), wb->currentAnimationFrameIndex()}});
                return true;
            }
            if (act.compare(QLatin1String("SetContourAndColormap"), Qt::CaseInsensitive) == 0)
            {
                if (args.contains(QStringLiteral("quantity")))
                    wb->setContourQuantity(parseFlexQuantity(args.value(QStringLiteral("quantity")).toString()));
                const QString cm = args.value(QStringLiteral("colormap")).toString(QStringLiteral("CaeRainbow")).toLower();
                MxRender::ContourColormapKind ck = MxRender::ContourColormapKind::CaeRainbow;
                if (cm == QLatin1String("turbo"))            ck = MxRender::ContourColormapKind::Turbo;
                else if (cm == QLatin1String("viridis"))     ck = MxRender::ContourColormapKind::Viridis;
                else if (cm == QLatin1String("coolwarm"))    ck = MxRender::ContourColormapKind::CoolWarm;
                else if (cm == QLatin1String("meshquality")) ck = MxRender::ContourColormapKind::MeshQuality;
                wb->setContourColormap(ck, args.value(QStringLiteral("discreteBands")).toBool(true));
                outResult = okRes(QJsonObject{{QStringLiteral("quantity"), MxMotionCore::flexQuantityDisplayName(wb->contourQuantity())}, {QStringLiteral("colormap"), cm}});
                return true;
            }
            if (act.compare(QLatin1String("SetDeformationScale"), Qt::CaseInsensitive) == 0)
            {
                const double sc = std::clamp(args.value(QStringLiteral("scale")).toDouble(20.0), 0.0, 5000.0);
                wb->setDeformationScale(sc);
                outResult = okRes(QJsonObject{{QStringLiteral("deformationScale"), wb->deformationScale()}});
                return true;
            }
            if (act.compare(QLatin1String("SetPlayback"), Qt::CaseInsensitive) == 0)
            {
                if (args.contains(QStringLiteral("loop")))             wb->setAnimationLoopEnabled(args.value(QStringLiteral("loop")).toBool());
                if (args.contains(QStringLiteral("speed")))            wb->setAnimationPlaySpeed(args.value(QStringLiteral("speed")).toDouble(1.0));
                if (args.contains(QStringLiteral("followBodyId")))     wb->setAnimationFollowBodyId(args.value(QStringLiteral("followBodyId")).toInt(-1));
                if (args.contains(QStringLiteral("showTrajectories"))) wb->setShowTrajectories(args.value(QStringLiteral("showTrajectories")).toBool());
                if (args.contains(QStringLiteral("playing")))          wb->setAnimationPlaying(args.value(QStringLiteral("playing")).toBool());
                outResult = okRes(QJsonObject{
                    {QStringLiteral("playing"), wb->isAnimationPlaying()},
                    {QStringLiteral("loop"),    wb->isAnimationLoopEnabled()},
                    {QStringLiteral("speed"),   wb->animationPlaySpeed()},
                    {QStringLiteral("showTrajectories"), wb->showTrajectories()}
                });
                return true;
            }
            if (act.compare(QLatin1String("CaptureViewportPng"), Qt::CaseInsensitive) == 0)
            {
                const QString fp = args.value(QStringLiteral("filePath")).toString().trimmed();
                if (fp.isEmpty()) { outResult = errRes(QStringLiteral("请提供 filePath 截图输出路径")); return true; }
                QDir().mkpath(QFileInfo(fp).absolutePath());
                const QImage img = m_mainWin->captureCompositeScreenshot();
                if (img.isNull() || !img.save(fp))
                {
                    outResult = errRes(QStringLiteral("保存高清视图 PNG 失败：%1").arg(fp));
                    return true;
                }
                outResult = okRes(QJsonObject{{QStringLiteral("path"), fp}, {QStringLiteral("width"), img.width()}, {QStringLiteral("height"), img.height()}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的动画媒体动作：%1").arg(act));
            return true;
        }

        // ==================== 18. motion_batch_scenarios ====================
        if (toolName == QLatin1String("motion_batch_scenarios"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListScenarios"), Qt::CaseInsensitive) == 0)
            {
                QJsonArray arr;
                for (const auto& sv : wb->motionDocument().collection(QStringLiteral("scenarios")))
                {
                    const auto so = sv.toObject();
                    const int sid = so.value(QStringLiteral("id")).toInt(0);
                    arr.push_back(QJsonObject{
                        {QStringLiteral("id"),           sid},
                        {QStringLiteral("name"),         so.value(QStringLiteral("name")).toString()},
                        {QStringLiteral("analysisType"), so.value(QStringLiteral("analysisType")).toString()},
                        {QStringLiteral("endTime"),      so.value(QStringLiteral("endTime")).toDouble()},
                        {QStringLiteral("solved"),       wb->hasScenarioSolvedResult(sid)},
                        {QStringLiteral("active"),       wb->activeScenarioId() == sid}
                    });
                }
                outResult = okRes(arr);
                return true;
            }
            if (act.compare(QLatin1String("ActivateScenario"), Qt::CaseInsensitive) == 0)
            {
                const int sid = args.value(QStringLiteral("scenarioId")).toInt(0);
                const bool ok = wb->activateScenarioResult(sid);
                outResult = ok ? okRes(QJsonObject{{QStringLiteral("activeScenarioId"), sid}})
                               : errRes(QStringLiteral("方案 #%1 尚未求解或不存在").arg(sid));
                return true;
            }
            if (act.compare(QLatin1String("RunBatchSolve"), Qt::CaseInsensitive) == 0)
            {
                std::vector<int> sids = readIntVec(args.value(QStringLiteral("scenarioIds")));
                const auto& doc = wb->motionDocument();
                const auto scenarios = doc.collection("scenarios");
                if (args.value("allScenarios").toBool())
                {
                    if (!sids.empty()) {
                        outResult = errRes(QStringLiteral("请选择全部方案或指定方案列表，不能同时使用。"));
                        return true;
                    }
                    for (const auto& sv : scenarios)
                        sids.push_back(sv.toObject().value("id").toInt(-1));
                } else if (sids.empty()) {
                    const int active = wb->activeScenarioId();
                    if (active >= 0) sids.push_back(active);
                    else if (scenarios.size() == 1) sids.push_back(scenarios.first().toObject().value("id").toInt(-1));
                }
                if (sids.empty() || std::any_of(sids.begin(), sids.end(), [&](int id) {
                        return id < 0 || doc.entity("scenarios", id).isEmpty();
                    })) {
                    outResult = errRes(QStringLiteral("请指定有效的方案编号，或明确选择全部方案。"));
                    return true;
                }
                const QString mq = args.value(QStringLiteral("metricQuery")).toString();
                QString metricKey, metricUnit;
                QJsonArray runs;
                int okCnt = 0;
                for (int sid : sids)
                {
                    QString err;
                    const bool ok = wb->runSolveScenario(sid, &err);
                    QJsonObject item{{QStringLiteral("scenarioId"), sid}, {QStringLiteral("ok"), ok}};
                    if (!ok) item[QStringLiteral("error")] = err;
                    else
                    {
                        ++okCnt;
                        if (const auto* r = wb->solvedResultForScenario(sid))
                        {
                            item[QStringLiteral("frames")] = static_cast<int>(r->frames.size());
                            QString k, u; std::vector<double> ts, vs; double pk = 0.0, rms = 0.0;
                            if (extractSolvedChannelSeries(*r, metricKey.isEmpty() ? mq : metricKey, k, u,
                                                           ts, vs, pk, rms, !metricKey.isEmpty()) &&
                                (metricKey.isEmpty() || u == metricUnit))
                            {
                                metricKey = k;
                                metricUnit = u;
                                item[QStringLiteral("channel")] = k;
                                item[QStringLiteral("unit")] = u;
                                item[QStringLiteral("absPeak")] = pk;
                                item[QStringLiteral("rms")]     = rms;
                            } else item["metricError"] = QStringLiteral("未找到同一通道和单位的有效结果。");
                        }
                    }
                    runs.push_back(item);
                }
                if (outStepTrace) *outStepTrace = QStringLiteral("多工况批量求解完成 · %1/%2 成功").arg(okCnt).arg(sids.size());
                outResult = okRes(QJsonObject{{QStringLiteral("solvedCount"), okCnt}, {QStringLiteral("totalCount"), static_cast<int>(sids.size())}, {QStringLiteral("runs"), runs}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的多工况动作：%1").arg(act));
            return true;
        }

        // ==================== 19. motion_doe_and_optimize ====================
        if (toolName == QLatin1String("motion_doe_and_optimize"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            const QString mq  = args.value(QStringLiteral("metricQuery")).toString();
            const QString obj = args.value(QStringLiteral("objective")).toString(QStringLiteral("min_peak")).toLower();
            const int sid     = args.value(QStringLiteral("scenarioId")).toInt(0);
            const int maxEvals= std::clamp(args.value(QStringLiteral("maxEvals")).toInt(16), 2, 48);

            struct DesignVar { QString col; int id; QString field; double lo; double hi; int levels; double baseVal; QJsonObject origRow; };
            std::vector<DesignVar> vars;
            for (const auto& vv : args.value(QStringLiteral("variables")).toArray())
            {
                const auto vo = vv.toObject();
                DesignVar dv;
                dv.col    = vo.value(QStringLiteral("collection")).toString();
                dv.id     = vo.value(QStringLiteral("id")).toInt(-1);
                dv.field  = vo.value(QStringLiteral("field")).toString();
                dv.origRow= wb->motionDocument().entity(dv.col, dv.id);
                if (dv.origRow.isEmpty() || dv.field.isEmpty()) continue;
                dv.baseVal= dv.origRow.value(dv.field).toDouble(1.0);
                dv.lo     = vo.value(QStringLiteral("min")).toDouble(dv.baseVal * 0.8);
                dv.hi     = vo.value(QStringLiteral("max")).toDouble(dv.baseVal * 1.2);
                dv.levels = std::clamp(vo.value(QStringLiteral("levels")).toInt(3), 2, 5);
                vars.push_back(dv);
            }
            if (vars.empty())
            {
                outResult = errRes(QStringLiteral("未提供有效的设计变量 collection、id 与 field"));
                return true;
            }

            auto restoreAll = [&]() {
                for (const auto& dv : vars)
                    wb->upsertMotionEntityLive(dv.col, dv.origRow);
            };
            auto evalPoint = [&](const std::vector<double>& x, double& outMetric, QString& outChKey) -> bool {
                for (std::size_t i = 0; i < vars.size(); ++i)
                {
                    QJsonObject r = wb->motionDocument().entity(vars[i].col, vars[i].id);
                    r[vars[i].field] = x[i];
                    if (vars[i].col == QLatin1String("bodies") && vars[i].field == QLatin1String("mass"))
                        r[QStringLiteral("useCustomMass")] = true;
                    wb->upsertMotionEntityLive(vars[i].col, r);
                }
                QString err;
                if (!wb->runSolveScenario(sid, &err)) return false;
                const auto* res = wb->solvedResultForScenario(sid);
                if (!res) return false;
                QString u; std::vector<double> ts, vs; double pk = 0.0, rms = 0.0;
                if (!extractSolvedChannelSeries(*res, mq, outChKey, u, ts, vs, pk, rms)) return false;
                outMetric = (obj == QLatin1String("min_rms")) ? rms : pk;
                return true;
            };

            if (act.compare(QLatin1String("SensitivityAnalysis"), Qt::CaseInsensitive) == 0)
            {
                std::vector<double> x0;
                for (const auto& dv : vars) x0.push_back(dv.baseVal);
                double f0 = 0.0; QString chKey;
                evalPoint(x0, f0, chKey);
                QJsonArray sensArr;
                double maxAbsSens = 1.0e-12;
                struct SRow { QString label; double grad; double normSens; double fLo; double fHi; };
                std::vector<SRow> srows;
                for (std::size_t i = 0; i < vars.size(); ++i)
                {
                    const double span = std::max(1.0e-6, vars[i].hi - vars[i].lo);
                    const double delta = 0.1 * span;
                    auto xLo = x0; xLo[i] = std::max(vars[i].lo, x0[i] - delta);
                    auto xHi = x0; xHi[i] = std::min(vars[i].hi, x0[i] + delta);
                    double fLo = f0, fHi = f0;
                    evalPoint(xLo, fLo, chKey);
                    evalPoint(xHi, fHi, chKey);
                    const double dx = std::max(1.0e-9, xHi[i] - xLo[i]);
                    const double grad = (fHi - fLo) / dx;
                    const double ns = grad * span;
                    maxAbsSens = std::max(maxAbsSens, std::abs(ns));
                    srows.push_back({QStringLiteral("%1#%2.%3").arg(vars[i].col).arg(vars[i].id).arg(vars[i].field), grad, ns, fLo, fHi});
                }
                restoreAll();
                for (const auto& sr : srows)
                {
                    sensArr.push_back(QJsonObject{
                        {QStringLiteral("variable"),     sr.label},
                        {QStringLiteral("gradient"),     sr.grad},
                        {QStringLiteral("normalizedPct"),100.0 * sr.normSens / maxAbsSens},
                        {QStringLiteral("fMinus"),       sr.fLo},
                        {QStringLiteral("fPlus"),        sr.fHi}
                    });
                }
                if (outStepTrace) *outStepTrace = QStringLiteral("灵敏度分析完成 · %1 个变量，指标 %2").arg(vars.size()).arg(chKey);
                outResult = okRes(QJsonObject{{QStringLiteral("channel"), chKey}, {QStringLiteral("baselineMetric"), f0}, {QStringLiteral("sensitivities"), sensArr}});
                return true;
            }
            if (act.compare(QLatin1String("DoeFullFactorial"), Qt::CaseInsensitive) == 0)
            {
                std::vector<std::vector<double>> grid{{}};
                for (const auto& dv : vars)
                {
                    std::vector<std::vector<double>> nextGrid;
                    for (const auto& row : grid)
                    {
                        for (int lv = 0; lv < dv.levels; ++lv)
                        {
                            const double t = (dv.levels > 1) ? static_cast<double>(lv) / static_cast<double>(dv.levels - 1) : 0.5;
                            auto nr = row;
                            nr.push_back(dv.lo + t * (dv.hi - dv.lo));
                            nextGrid.push_back(std::move(nr));
                            if (static_cast<int>(nextGrid.size()) >= maxEvals) break;
                        }
                        if (static_cast<int>(nextGrid.size()) >= maxEvals) break;
                    }
                    grid = std::move(nextGrid);
                }
                QJsonArray trials;
                QString chKey;
                for (std::size_t ti = 0; ti < grid.size(); ++ti)
                {
                    double met = 0.0;
                    const bool ok = evalPoint(grid[ti], met, chKey);
                    QJsonArray xv; for (double v : grid[ti]) xv.push_back(v);
                    trials.push_back(QJsonObject{{QStringLiteral("trial"), static_cast<int>(ti + 1)}, {QStringLiteral("values"), xv}, {QStringLiteral("ok"), ok}, {QStringLiteral("metric"), met}});
                }
                restoreAll();
                if (outStepTrace) *outStepTrace = QStringLiteral("试验设计完成 · %1 组工况").arg(trials.size());
                outResult = okRes(QJsonObject{{QStringLiteral("channel"), chKey}, {QStringLiteral("trials"), trials}});
                return true;
            }
            if (act.compare(QLatin1String("OptimizeDesign"), Qt::CaseInsensitive) == 0)
            {
                const bool maximize = (obj == QLatin1String("max_peak"));
                auto isBetter = [maximize](double cand, double best) { return maximize ? (cand > best) : (cand < best); };
                std::vector<double> xBest;
                for (const auto& dv : vars) xBest.push_back(dv.baseVal);
                double fBest = maximize ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
                QString chKey;
                int evals = 0;
                double f0 = 0.0;
                if (evalPoint(xBest, f0, chKey)) { fBest = f0; ++evals; }

                // 确定性坐标黄金步长寻优（受 maxEvals 严格预算约束）
                for (int iter = 0; iter < 3 && evals < maxEvals; ++iter)
                {
                    const double stepFrac = (iter == 0) ? 0.35 : (iter == 1 ? 0.15 : 0.06);
                    for (std::size_t i = 0; i < vars.size() && evals < maxEvals; ++i)
                    {
                        const double step = (vars[i].hi - vars[i].lo) * stepFrac;
                        for (double sgn : {-1.0, 1.0})
                        {
                            if (evals >= maxEvals) break;
                            auto xTry = xBest;
                            xTry[i] = std::clamp(xBest[i] + sgn * step, vars[i].lo, vars[i].hi);
                            double fTry = 0.0;
                            ++evals;
                            if (evalPoint(xTry, fTry, chKey) && isBetter(fTry, fBest))
                            {
                                fBest = fTry;
                                xBest = xTry;
                            }
                        }
                    }
                }
                if (args.value(QStringLiteral("applyBest")).toBool(false))
                {
                    markMutated(QStringLiteral("应用自动寻优最优设计参数"));
                    for (std::size_t i = 0; i < vars.size(); ++i)
                    {
                        QJsonObject r = wb->motionDocument().entity(vars[i].col, vars[i].id);
                        r[vars[i].field] = xBest[i];
                        wb->upsertMotionEntityLive(vars[i].col, r);
                    }
                }
                else
                {
                    restoreAll();
                }
                QJsonArray bestArr;
                for (std::size_t i = 0; i < vars.size(); ++i)
                {
                    bestArr.push_back(QJsonObject{
                        {QStringLiteral("variable"), QStringLiteral("%1#%2.%3").arg(vars[i].col).arg(vars[i].id).arg(vars[i].field)},
                        {QStringLiteral("baseValue"), vars[i].baseVal},
                        {QStringLiteral("bestValue"), xBest[i]}
                    });
                }
                if (outStepTrace) *outStepTrace = QStringLiteral("设计优化完成 · %1 次评估，最优指标 %2").arg(evals).arg(fBest, 0, 'f', 4);
                outResult = okRes(QJsonObject{
                    {QStringLiteral("channel"),        chKey},
                    {QStringLiteral("evaluations"),    evals},
                    {QStringLiteral("baselineMetric"), f0},
                    {QStringLiteral("bestMetric"),     fBest},
                    {QStringLiteral("bestVariables"),  bestArr},
                    {QStringLiteral("applied"),        args.value(QStringLiteral("applyBest")).toBool(false)}
                });
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的设计分析动作：%1").arg(act));
            return true;
        }

        // ==================== 20. motion_mechanism_templates ====================
        if (toolName == QLatin1String("motion_mechanism_templates"))
        {
            const QString act = args.value(QStringLiteral("action")).toString();
            if (act.compare(QLatin1String("ListTemplates"), Qt::CaseInsensitive) == 0)
            {
                outResult = okRes(QJsonArray{
                    QStringLiteral("GearPair"),
                    QStringLiteral("GearRack"),
                    QStringLiteral("PlanetaryGearTrain"),
                    QStringLiteral("CrankSlider"),
                    QStringLiteral("HydraulicLift")
                });
                return true;
            }
            if (act.compare(QLatin1String("BuildTemplate"), Qt::CaseInsensitive) == 0)
            {
                const QString tpl = args.value(QStringLiteral("template")).toString(QStringLiteral("GearPair"));
                markMutated(QStringLiteral("一键构建标准传动与机构模板 · %1").arg(tpl));
                if (tpl.compare(QLatin1String("PlanetaryGearTrain"), Qt::CaseInsensitive) == 0)
                {
                    executeTool(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("PlanetaryGearbox")}});
                    const QJsonObject r = executeTool(QStringLiteral("motion_auto_build_from_cad"), QJsonObject{{QStringLiteral("groupBySubAssembly"), false}, {QStringLiteral("autoCoaxialJoints"), true}});
                    outResult = okRes(QJsonObject{{QStringLiteral("template"), tpl}, {QStringLiteral("build"), r.value(QStringLiteral("data"))}});
                    return true;
                }

                // 通用参数化模板构建：清空 -> 建 CAD 基本体 -> 建体/副/耦合副/驱动
                executeTool(QStringLiteral("workspace_reset_or_showcase"), QJsonObject{{QStringLiteral("preset"), QStringLiteral("Empty")}});
                const double m  = std::max(0.5, args.value(QStringLiteral("moduleMm")).toDouble(2.5));
                const int z1    = std::clamp(args.value(QStringLiteral("z1")).toInt(20), 8, 120);
                const int z2    = std::clamp(args.value(QStringLiteral("z2")).toInt(40), 8, 160);
                const double r1 = 0.5 * m * z1;
                const double r2 = 0.5 * m * z2;

                if (tpl.compare(QLatin1String("GearPair"), Qt::CaseInsensitive) == 0 ||
                    tpl.compare(QLatin1String("GearRack"), Qt::CaseInsensitive) == 0)
                {
                    const bool isRack = (tpl.compare(QLatin1String("GearRack"), Qt::CaseInsensitive) == 0);
                    executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), r1 + r2 + 80.0}, {QStringLiteral("p2"), 40.0}, {QStringLiteral("p3"), 12.0}, {QStringLiteral("position"), QJsonArray{0.0, 0.0, -14.0}}, {QStringLiteral("name"), QStringLiteral("机架底座")}});
                    executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Cylinder")}, {QStringLiteral("p1"), r1}, {QStringLiteral("p2"), 16.0}, {QStringLiteral("position"), QJsonArray{0.0, 0.0, 0.0}}, {QStringLiteral("name"), QStringLiteral("主动齿轮")}});
                    if (isRack)
                        executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 160.0}, {QStringLiteral("p2"), 18.0}, {QStringLiteral("p3"), 16.0}, {QStringLiteral("position"), QJsonArray{0.0, r1 + 9.0, 0.0}}, {QStringLiteral("name"), QStringLiteral("齿条滑块")}});
                    else
                        executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Cylinder")}, {QStringLiteral("p1"), r2}, {QStringLiteral("p2"), 16.0}, {QStringLiteral("position"), QJsonArray{r1 + r2, 0.0, 0.0}}, {QStringLiteral("name"), QStringLiteral("从动齿轮")}});

                    wb->createBodiesOneKey(false);
                    const auto bArr = wb->motionDocument().collection(QStringLiteral("bodies"));
                    if (bArr.size() >= 3)
                    {
                        const int b0 = bArr[0].toObject().value(QStringLiteral("id")).toInt(0);
                        const int b1 = bArr[1].toObject().value(QStringLiteral("id")).toInt(1);
                        const int b2 = bArr[2].toObject().value(QStringLiteral("id")).toInt(2);
                        QJsonObject baseRow = wb->motionDocument().entity(QStringLiteral("bodies"), b0);
                        baseRow[QStringLiteral("isFixed")] = true;
                        wb->upsertMotionEntityLive(QStringLiteral("bodies"), baseRow);

                        const int j1 = wb->createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute"), false);
                        QJsonObject jr1 = wb->motionDocument().entity(QStringLiteral("joints"), j1);
                        jr1[QStringLiteral("actionBodyId")] = b1; jr1[QStringLiteral("baseBodyId")] = b0;
                        jr1[QStringLiteral("origin")] = QJsonArray{0.0, 0.0, 8.0}; jr1[QStringLiteral("axis")] = QJsonArray{0.0, 0.0, 1.0};
                        wb->upsertMotionEntityLive(QStringLiteral("joints"), jr1);

                        const int j2 = wb->createDefaultEntity(QStringLiteral("joints"), isRack ? QStringLiteral("Translational") : QStringLiteral("Revolute"), false);
                        QJsonObject jr2 = wb->motionDocument().entity(QStringLiteral("joints"), j2);
                        jr2[QStringLiteral("actionBodyId")] = b2; jr2[QStringLiteral("baseBodyId")] = b0;
                        jr2[QStringLiteral("origin")] = isRack ? QJsonArray{0.0, r1 + 9.0, 8.0} : QJsonArray{r1 + r2, 0.0, 8.0};
                        jr2[QStringLiteral("axis")]   = isRack ? QJsonArray{1.0, 0.0, 0.0}      : QJsonArray{0.0, 0.0, 1.0};
                        wb->upsertMotionEntityLive(QStringLiteral("joints"), jr2);

                        const int cp = wb->createDefaultEntity(QStringLiteral("couplings"), isRack ? QStringLiteral("GearRack") : QStringLiteral("Gear"), false);
                        QJsonObject cpr = wb->motionDocument().entity(QStringLiteral("couplings"), cp);
                        cpr[QStringLiteral("joint1Id")] = j1; cpr[QStringLiteral("joint2Id")] = j2;
                        cpr[QStringLiteral("ratio")]    = isRack ? r1 : (-static_cast<double>(z1) / static_cast<double>(z2));
                        wb->upsertMotionEntityLive(QStringLiteral("couplings"), cpr);

                        const int dr = wb->createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity"), false);
                        QJsonObject drr = wb->motionDocument().entity(QStringLiteral("drives"), dr);
                        drr[QStringLiteral("targetJointId")] = j1;
                        drr[QStringLiteral("expression")]    = QStringLiteral("STEP(time, 0.0, 0.0, 0.2, 180.0)");
                        wb->upsertMotionEntityLive(QStringLiteral("drives"), drr);
                    }
                    outResult = okRes(QJsonObject{{QStringLiteral("template"), tpl}, {QStringLiteral("z1"), z1}, {QStringLiteral("z2"), z2}, {QStringLiteral("moduleMm"), m}});
                    return true;
                }

                // CrankSlider / HydraulicLift
                const double L1 = std::max(20.0, args.value(QStringLiteral("crankMm")).toDouble(60.0));
                const double L2 = std::max(40.0, args.value(QStringLiteral("rodMm")).toDouble(150.0));
                executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), L1 + L2 + 60.0}, {QStringLiteral("p2"), 36.0}, {QStringLiteral("p3"), 12.0}, {QStringLiteral("position"), QJsonArray{0.0, 0.0, -14.0}}, {QStringLiteral("name"), QStringLiteral("底座导轨")}});
                executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), L1}, {QStringLiteral("p2"), 14.0}, {QStringLiteral("p3"), 12.0}, {QStringLiteral("position"), QJsonArray{L1 * 0.5, 0.0, 0.0}}, {QStringLiteral("name"), QStringLiteral("曲柄/举升臂")}});
                executeTool(QStringLiteral("geo_create_primitive"), QJsonObject{{QStringLiteral("kind"), QStringLiteral("Box")}, {QStringLiteral("p1"), 32.0}, {QStringLiteral("p2"), 24.0}, {QStringLiteral("p3"), 20.0}, {QStringLiteral("position"), QJsonArray{L1 + L2 * 0.5, 0.0, 0.0}}, {QStringLiteral("name"), QStringLiteral("执行滑块")}});
                wb->createBodiesOneKey(false);
                const auto bArr = wb->motionDocument().collection(QStringLiteral("bodies"));
                if (bArr.size() >= 3)
                {
                    const int b0 = bArr[0].toObject().value(QStringLiteral("id")).toInt(0);
                    const int b1 = bArr[1].toObject().value(QStringLiteral("id")).toInt(1);
                    const int b2 = bArr[2].toObject().value(QStringLiteral("id")).toInt(2);
                    QJsonObject baseRow = wb->motionDocument().entity(QStringLiteral("bodies"), b0);
                    baseRow[QStringLiteral("isFixed")] = true;
                    wb->upsertMotionEntityLive(QStringLiteral("bodies"), baseRow);

                    const int j1 = wb->createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute"), false);
                    QJsonObject jr1 = wb->motionDocument().entity(QStringLiteral("joints"), j1);
                    jr1[QStringLiteral("actionBodyId")] = b1; jr1[QStringLiteral("baseBodyId")] = b0;
                    jr1[QStringLiteral("origin")] = QJsonArray{0.0, 0.0, 6.0}; jr1[QStringLiteral("axis")] = QJsonArray{0.0, 0.0, 1.0};
                    wb->upsertMotionEntityLive(QStringLiteral("joints"), jr1);

                    const int j2 = wb->createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Translational"), false);
                    QJsonObject jr2 = wb->motionDocument().entity(QStringLiteral("joints"), j2);
                    jr2[QStringLiteral("actionBodyId")] = b2; jr2[QStringLiteral("baseBodyId")] = b0;
                    jr2[QStringLiteral("origin")] = QJsonArray{L1 + L2 * 0.5, 0.0, 6.0}; jr2[QStringLiteral("axis")] = QJsonArray{1.0, 0.0, 0.0};
                    wb->upsertMotionEntityLive(QStringLiteral("joints"), jr2);

                    if (tpl.compare(QLatin1String("HydraulicLift"), Qt::CaseInsensitive) == 0)
                    {
                        wb->createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("PressureSource"), false);
                        wb->createDefaultEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Tank"), false);
                        wb->createDefaultEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ServoValve"), false);
                        wb->createDefaultEntity(QStringLiteral("hydraulicCylinders"), QString(), false);
                    }
                    else
                    {
                        const int dr = wb->createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity"), false);
                        QJsonObject drr = wb->motionDocument().entity(QStringLiteral("drives"), dr);
                        drr[QStringLiteral("targetJointId")] = j1;
                        drr[QStringLiteral("expression")]    = QStringLiteral("STEP(time, 0.0, 0.0, 0.2, 180.0)");
                        wb->upsertMotionEntityLive(QStringLiteral("drives"), drr);
                    }
                }
                outResult = okRes(QJsonObject{{QStringLiteral("template"), tpl}, {QStringLiteral("crankMm"), L1}, {QStringLiteral("rodMm"), L2}});
                return true;
            }
            outResult = errRes(QStringLiteral("不支持的模板动作：%1").arg(act));
            return true;
        }

        return false;
    }
} // namespace MxXiaoMai
