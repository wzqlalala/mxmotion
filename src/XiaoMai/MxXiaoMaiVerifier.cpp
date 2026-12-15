#include "XiaoMai/MxXiaoMaiVerifier.h"

#include "GeoKernel/MxAssemblyDocument.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "UiShell/MxMainWindow.h"

#include <QJsonDocument>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace MxXiaoMai
{
    namespace
    {
        QVector3D readVec3(const QJsonValue& v, const QVector3D& fallback = QVector3D(0, 0, 0))
        {
            if (v.isObject())
            {
                const QJsonObject o = v.toObject();
                return QVector3D(static_cast<float>(o.value(QStringLiteral("x")).toDouble(fallback.x())),
                                 static_cast<float>(o.value(QStringLiteral("y")).toDouble(fallback.y())),
                                 static_cast<float>(o.value(QStringLiteral("z")).toDouble(fallback.z())));
            }
            if (v.isArray())
            {
                const QJsonArray a = v.toArray();
                if (a.size() >= 3)
                    return QVector3D(static_cast<float>(a[0].toDouble()),
                                     static_cast<float>(a[1].toDouble()),
                                     static_cast<float>(a[2].toDouble()));
            }
            return fallback;
        }

        QJsonObject makeEntityRef(const QString& collection, int id)
        {
            return QJsonObject{{QStringLiteral("collection"), collection}, {QStringLiteral("id"), id}};
        }

        bool isSmoothDriveExpression(const QString& exprRaw)
        {
            const QString e = exprRaw.trimmed();
            if (e.isEmpty())
                return true;
            const QString low = e.toLower();
            if (low.contains(QLatin1String("step(")) ||
                low.contains(QLatin1String("havsin(")) ||
                low.contains(QLatin1String("sin(")) ||
                low.contains(QLatin1String("cos(")) ||
                low.contains(QLatin1String("ramp(")) ||
                low.contains(QLatin1String("smooth")))
            {
                return true;
            }
            return false;
        }

        bool isDiscontinuousStepExpression(const QString& exprRaw, const QString& controlMode)
        {
            const QString e = exprRaw.trimmed();
            if (e.isEmpty())
                return false;
            const QString low = e.toLower();
            if (low.contains(QLatin1String("discontinuous")) ||
                low.contains(QLatin1String("if(")) ||
                low.contains(QLatin1String("heaviside")))
            {
                return true;
            }
            // 纯非零阶跃速度常量（如直接写 "180.0" 或 "360" 且无 STEP 平滑启动）在严格检测时作为告警/风险
            bool okNum = false;
            const double val = e.toDouble(&okNum);
            if (okNum && std::abs(val) > 1.0e-6 &&
                controlMode.compare(QLatin1String("Velocity"), Qt::CaseInsensitive) == 0)
            {
                return true;
            }
            return false;
        }
    } // namespace

    QJsonObject AuditIssue::toJson() const
    {
        return QJsonObject{
            {QStringLiteral("code"),          code},
            {QStringLiteral("gate"),          gate},
            {QStringLiteral("severity"),      severity},
            {QStringLiteral("title"),         title},
            {QStringLiteral("message"),       message},
            {QStringLiteral("measuredValue"), measuredValue},
            {QStringLiteral("threshold"),     threshold},
            {QStringLiteral("suggestedFix"),  suggestedFix},
            {QStringLiteral("entities"),      entities},
            {QStringLiteral("autoFix"),       autoFix}
        };
    }

    QJsonObject AuditReport::toJson() const
    {
        QJsonArray arr;
        for (const auto& i : issues)
            arr.push_back(i.toJson());
        return QJsonObject{
            {QStringLiteral("passed"),       passed},
            {QStringLiteral("icConverged"),  icConverged},
            {QStringLiteral("errorCount"),   errorCount},
            {QStringLiteral("warningCount"), warningCount},
            {QStringLiteral("dofSummary"),   dofSummary},
            {QStringLiteral("issues"),       arr},
            {QStringLiteral("icLog"),        QJsonArray::fromStringList(icLog)}
        };
    }

    QJsonObject DiagnosticRepairOption::toJson() const
    {
        return QJsonObject{
            {QStringLiteral("id"),      id},
            {QStringLiteral("label"),   label},
            {QStringLiteral("autoFix"), autoFix}
        };
    }

    QJsonObject SolverDiagnosticReport::toJson() const
    {
        QJsonArray opts;
        for (const auto& o : repairOptions)
            opts.push_back(o.toJson());
        return QJsonObject{
            {QStringLiteral("rootCauseId"),   rootCauseId},
            {QStringLiteral("summary"),       summary},
            {QStringLiteral("evidence"),      QJsonArray::fromStringList(evidence)},
            {QStringLiteral("repairOptions"), opts}
        };
    }

    AuditReport MxXiaoMaiVerifier::runGateAudit(MxUi::MxMainWindow* mainWin,
                                                int scenarioId,
                                                const QStringList& enabledGates)
    {
        AuditReport rep;
        if (!mainWin || !mainWin->motionWorkbench())
        {
            rep.passed = false;
            rep.icConverged = false;
            return rep;
        }

        auto* wb = mainWin->motionWorkbench();
        const auto& md = wb->motionDocument();
        const auto& doc = mainWin->assemblyDocument();

        QSet<QString> gates;
        if (enabledGates.isEmpty())
        {
            gates = {QStringLiteral("physics"), QStringLiteral("dof_topology"),
                     QStringLiteral("marker_alignment"), QStringLiteral("contact_and_motion")};
        }
        else
        {
            for (const QString& g : enabledGates)
                gates.insert(g.trimmed().toLower());
        }

        const QJsonArray bodies   = md.collection(QStringLiteral("bodies"));
        const QJsonArray joints   = md.collection(QStringLiteral("joints"));
        const QJsonArray drives   = md.collection(QStringLiteral("drives"));
        const QJsonArray bDrives  = md.collection(QStringLiteral("bodyDrives"));
        const QJsonArray contacts = md.collection(QStringLiteral("contacts"));
        const QJsonArray springs  = md.collection(QStringLiteral("springs"));
        const QJsonArray scenarios= md.collection(QStringLiteral("scenarios"));

        QMap<int, QJsonObject> bodyById;
        for (const auto& v : bodies)
        {
            const auto o = v.toObject();
            if (o.value(QStringLiteral("enabled")).toBool(true))
                bodyById.insert(o.value(QStringLiteral("id")).toInt(-1), o);
        }

        // =====================================================================
        // Gate A: 物理属性与单位制体检（质量 > 0、惯量正定与三角不等式、重力单位制）
        // =====================================================================
        if (gates.contains(QStringLiteral("physics")))
        {
            for (auto it = bodyById.begin(); it != bodyById.end(); ++it)
            {
                const int bid = it.key();
                const QJsonObject& bo = it.value();
                if (bo.value(QStringLiteral("isFixed")).toBool(false))
                    continue;

                const QString bName = bo.value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid));
                const double mass = bo.value(QStringLiteral("mass")).toDouble(0.0);
                if (!std::isfinite(mass) || mass <= 1.0e-9)
                {
                    AuditIssue iss;
                    iss.code          = QStringLiteral("GATE_A_ZERO_MASS");
                    iss.gate          = QStringLiteral("physics");
                    iss.severity      = QStringLiteral("error");
                    iss.title         = QStringLiteral("运动体 %1 质量为零或非法").arg(bName);
                    iss.message       = QStringLiteral("非固定运动体 #%1 · %2 质量为 %3 kg，将导致质量矩阵奇异无法求解。").arg(bid).arg(bName).arg(mass);
                    iss.measuredValue = QStringLiteral("%1 kg").arg(mass);
                    iss.threshold     = QStringLiteral("> 0.0 kg");
                    iss.suggestedFix  = QStringLiteral("按绑定几何体与结构钢密度重算或补赋合理正质量");
                    iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("bodies"), bid)};
                    iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("set_body_mass")},
                                                    {QStringLiteral("bodyId"), bid},
                                                    {QStringLiteral("mass"), 1.5}};
                    rep.issues.push_back(std::move(iss));
                }

                const QJsonArray iner = bo.value(QStringLiteral("inertia")).toArray();
                if (iner.size() >= 3)
                {
                    const double ixx = iner[0].toDouble(0.0);
                    const double iyy = iner[1].toDouble(0.0);
                    const double izz = iner[2].toDouble(0.0);
                    const bool badDiag = (ixx <= 0.0 || iyy <= 0.0 || izz <= 0.0);
                    const bool badTri  = !badDiag && ((ixx + iyy < izz * 0.98) || (ixx + izz < iyy * 0.98) || (iyy + izz < ixx * 0.98));
                    if (badDiag || badTri)
                    {
                        AuditIssue iss;
                        iss.code          = QStringLiteral("GATE_A_INVALID_INERTIA");
                        iss.gate          = QStringLiteral("physics");
                        iss.severity      = badDiag ? QStringLiteral("error") : QStringLiteral("warn");
                        iss.title         = QStringLiteral("运动体 %1 主惯量异常").arg(bName);
                        iss.message       = badDiag
                            ? QStringLiteral("运动体 #%1 主转动惯量包含非正值 %2, %3, %4 kg·mm²。").arg(bid).arg(ixx).arg(iyy).arg(izz)
                            : QStringLiteral("运动体 #%1 主转动惯量 %2, %3, %4 不满足刚体惯量三角不等式。").arg(bid).arg(ixx).arg(iyy).arg(izz);
                        iss.measuredValue = QStringLiteral("%1, %2, %3").arg(ixx).arg(iyy).arg(izz);
                        iss.threshold     = QStringLiteral("Ixx,Iyy,Izz > 0 且满足三角不等式");
                        iss.suggestedFix  = QStringLiteral("按几何包围盒重算惯量张量或修正主惯量");
                        iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("bodies"), bid)};
                        iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("fix_body_inertia")},
                                                        {QStringLiteral("bodyId"), bid}};
                        rep.issues.push_back(std::move(iss));
                    }
                }
            }

            // 重力单位制核对（mm-kg-s 下标准重力应约 9806.65 mm/s²，若开启重力且量级约 9.81 则提示单位错配）
            for (const auto& sv : scenarios)
            {
                const auto so = sv.toObject();
                if (scenarioId >= 0 && so.value(QStringLiteral("id")).toInt(-1) != scenarioId)
                    continue;
                if (so.contains(QStringLiteral("gravity")) && so.value(QStringLiteral("enableGravity")).toBool(true))
                {
                    const QVector3D g = readVec3(so.value(QStringLiteral("gravity")));
                    const float gMag = g.length();
                    if (gMag > 1.0f && gMag < 100.0f)
                    {
                        AuditIssue iss;
                        iss.code          = QStringLiteral("GATE_A_GRAVITY_UNIT_MISMATCH");
                        iss.gate          = QStringLiteral("physics");
                        iss.severity      = QStringLiteral("error");
                        iss.title         = QStringLiteral("求解方案重力加速度单位错配");
                        iss.message       = QStringLiteral("当前单位制为 mm-kg-s，但重力模长为 %1，疑似按 m/s² 输入，应为 9806.65 mm/s²。").arg(gMag, 0, 'f', 2);
                        iss.measuredValue = QStringLiteral("%1").arg(gMag, 0, 'f', 2);
                        iss.threshold     = QStringLiteral("9806.65 mm/s²");
                        iss.suggestedFix  = QStringLiteral("将重力分量缩放 1000 倍对齐至 mm/s²");
                        iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("scenarios"), so.value(QStringLiteral("id")).toInt(0))};
                        iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("fix_gravity")},
                                                        {QStringLiteral("scenarioId"), so.value(QStringLiteral("id")).toInt(0)}};
                        rep.issues.push_back(std::move(iss));
                    }
                }
                break;
            }
        }

        // =====================================================================
        // 调用内核完整雅可比诊断（供 Gate B 和 Gate C 复用）
        // =====================================================================
        const auto nativeDiag = wb->runFullDiagnostics(scenarioId);

        // =====================================================================
        // Gate B: 拓扑连通性 BFS + 悬空刚体检测 + 雅可比自由度与冗余约束
        // =====================================================================
        std::map<int, std::set<int>> adj;
        constexpr int kGroundVirtualNode = -99999;
        for (auto it = bodyById.begin(); it != bodyById.end(); ++it)
        {
            adj[it.key()] = {};
            if (it.value().value(QStringLiteral("isFixed")).toBool(false))
            {
                adj[kGroundVirtualNode].insert(it.key());
                adj[it.key()].insert(kGroundVirtualNode);
            }
        }
        auto connectEdge = [&](int a, int b) {
            const int na = (a < 0) ? kGroundVirtualNode : a;
            const int nb = (b < 0) ? kGroundVirtualNode : b;
            if (na == nb) return;
            adj[na].insert(nb);
            adj[nb].insert(na);
        };
        for (const auto& jv : joints)
        {
            const auto jo = jv.toObject();
            if (!jo.value(QStringLiteral("enabled")).toBool(true)) continue;
            connectEdge(jo.value(QStringLiteral("actionBodyId")).toInt(-1),
                        jo.value(QStringLiteral("baseBodyId")).toInt(-1));
        }
        for (const auto& spv : springs)
        {
            const auto so = spv.toObject();
            if (!so.value(QStringLiteral("enabled")).toBool(true)) continue;
            connectEdge(so.value(QStringLiteral("bodyIId")).toInt(-1),
                        so.value(QStringLiteral("bodyJId")).toInt(-1));
        }

        QSet<int> grounded;
        QQueue<int> q;
        q.enqueue(kGroundVirtualNode);
        grounded.insert(kGroundVirtualNode);
        while (!q.isEmpty())
        {
            const int cur = q.dequeue();
            for (int nxt : adj[cur])
            {
                if (!grounded.contains(nxt))
                {
                    grounded.insert(nxt);
                    q.enqueue(nxt);
                }
            }
        }

        QJsonArray floatingArr;
        for (auto it = bodyById.begin(); it != bodyById.end(); ++it)
        {
            if (it.value().value(QStringLiteral("isFixed")).toBool(false))
                continue;
            if (!grounded.contains(it.key()))
                floatingArr.push_back(it.key());
        }

        rep.dofSummary = QJsonObject{
            {QStringLiteral("totalBodies"),          nativeDiag.totalBodies},
            {QStringLiteral("movingBodies"),         nativeDiag.movingBodies},
            {QStringLiteral("activeJoints"),         nativeDiag.activeJoints},
            {QStringLiteral("activeDrives"),         nativeDiag.activeDrives},
            {QStringLiteral("velocityDofs"),         nativeDiag.velocityDofs},
            {QStringLiteral("constraintEquations"),  nativeDiag.constraintEquations},
            {QStringLiteral("jacobianRank"),         nativeDiag.jacobianRank},
            {QStringLiteral("effectiveDofs"),        nativeDiag.effectiveDofs},
            {QStringLiteral("redundantConstraints"), nativeDiag.redundantEquations},
            {QStringLiteral("maxInitialViolation"),  nativeDiag.maxInitialViolation},
            {QStringLiteral("floatingBodies"),       floatingArr}
        };

        if (gates.contains(QStringLiteral("dof_topology")))
        {
            for (const auto& fv : floatingArr)
            {
                const int bid = fv.toInt(-1);
                const QString bName = bodyById.value(bid).value(QStringLiteral("name")).toString(QStringLiteral("运动体_%1").arg(bid));
                AuditIssue iss;
                iss.code          = QStringLiteral("GATE_B_FLOATING_BODY");
                iss.gate          = QStringLiteral("dof_topology");
                iss.severity      = QStringLiteral("error");
                iss.title         = QStringLiteral("检测到未约束悬空运动体 %1").arg(bName);
                iss.message       = QStringLiteral("运动体 #%1 · %2 未与机架连通且无任何运动副或弹簧约束，求解时将发生刚体自由飞逸。").arg(bid).arg(bName);
                iss.measuredValue = QStringLiteral("0 约束路径");
                iss.threshold     = QStringLiteral(">= 1 连通至机架路径");
                iss.suggestedFix  = QStringLiteral("将悬空运动体设为固定机架或为其补充运动副约束");
                iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("bodies"), bid)};
                iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("fix_floating_body")},
                                                {QStringLiteral("bodyId"), bid}};
                rep.issues.push_back(std::move(iss));
            }

            if (nativeDiag.redundantEquations > 0)
            {
                AuditIssue iss;
                iss.code          = QStringLiteral("GATE_B_REDUNDANT_CONSTRAINTS");
                iss.gate          = QStringLiteral("dof_topology");
                iss.severity      = QStringLiteral("warn");
                iss.title         = QStringLiteral("闭环机构存在 %1 个冗余约束方程").arg(nativeDiag.redundantEquations);
                iss.message       = QStringLiteral("约束方程数 %1，雅可比秩 %2，有效自由度 %3；闭环运动学可求解，但精确铰链反力建议核查非关键副容差或放宽为圆柱副与球副。")
                                        .arg(nativeDiag.constraintEquations)
                                        .arg(nativeDiag.jacobianRank)
                                        .arg(nativeDiag.effectiveDofs);
                iss.measuredValue = QStringLiteral("%1 冗余方程").arg(nativeDiag.redundantEquations);
                iss.threshold     = QStringLiteral("0 冗余方程");
                iss.suggestedFix  = QStringLiteral("启用 SPARSE_QR 冗余约束容错求解，或将闭环末副放宽为球副/圆柱副");
                rep.issues.push_back(std::move(iss));
            }
        }

        // =====================================================================
        // Gate C: Marker 与运动副初始对齐检查 + 初始装配残差 (IC Check)
        // =====================================================================
        bool anyMarkerMisaligned = false;
        if (gates.contains(QStringLiteral("marker_alignment")))
        {
            for (const auto& jv : joints)
            {
                const auto jo = jv.toObject();
                if (!jo.value(QStringLiteral("enabled")).toBool(true)) continue;
                const int jid = jo.value(QStringLiteral("id")).toInt(-1);
                const QString jName = jo.value(QStringLiteral("name")).toString(QStringLiteral("运动副_%1").arg(jid));

                double offsetMm = jo.value(QStringLiteral("markerOffsetMm")).toDouble(0.0);
                if (offsetMm <= 0.0 && jo.contains(QStringLiteral("originI")) && jo.contains(QStringLiteral("originJ")))
                {
                    offsetMm = static_cast<double>((readVec3(jo.value(QStringLiteral("originI"))) -
                                                    readVec3(jo.value(QStringLiteral("originJ")))).length());
                }
                double axisAngleDeg = 0.0;
                if (jo.contains(QStringLiteral("axisI")) && jo.contains(QStringLiteral("axisJ")))
                {
                    const QVector3D aI = readVec3(jo.value(QStringLiteral("axisI")), QVector3D(0, 0, 1)).normalized();
                    const QVector3D aJ = readVec3(jo.value(QStringLiteral("axisJ")), QVector3D(0, 0, 1)).normalized();
                    const double dot = std::clamp(static_cast<double>(std::abs(QVector3D::dotProduct(aI, aJ))), 0.0, 1.0);
                    axisAngleDeg = std::acos(dot) * 180.0 / 3.14159265358979323846;
                }

                if (offsetMm > 0.20 || axisAngleDeg > 1.0)
                {
                    anyMarkerMisaligned = true;
                    AuditIssue iss;
                    iss.code          = QStringLiteral("GATE_C_MARKER_MISALIGNED");
                    iss.gate          = QStringLiteral("marker_alignment");
                    iss.severity      = QStringLiteral("error");
                    iss.title         = QStringLiteral("运动副 %1 两侧坐标系初始偏心").arg(jName);
                    iss.message       = QStringLiteral("运动副 #%1 · %2 初始原点偏差 %3 mm、轴线夹角 %4°，超出装配容限，将引发初始装配撕裂。")
                                            .arg(jid).arg(jName).arg(offsetMm, 0, 'f', 2).arg(axisAngleDeg, 0, 'f', 2);
                    iss.measuredValue = QStringLiteral("%1 mm / %2°").arg(offsetMm, 0, 'f', 2).arg(axisAngleDeg, 0, 'f', 2);
                    iss.threshold     = QStringLiteral("<= 0.20 mm 且 <= 1.0°");
                    iss.suggestedFix  = QStringLiteral("将 J-Marker 重对齐至 I-Marker 同轴心与主轴方向");
                    iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("joints"), jid)};
                    iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("align_joint_marker")},
                                                    {QStringLiteral("jointId"), jid}};
                    rep.issues.push_back(std::move(iss));
                }
            }

            if (nativeDiag.hasJacobianAnalysis && nativeDiag.maxInitialViolation > 0.5 && !anyMarkerMisaligned)
            {
                anyMarkerMisaligned = true;
                AuditIssue iss;
                iss.code          = QStringLiteral("GATE_C_INITIAL_VIOLATION");
                iss.gate          = QStringLiteral("marker_alignment");
                iss.severity      = QStringLiteral("warn");
                iss.title         = QStringLiteral("初始约束位置残差偏大 · %1 mm").arg(nativeDiag.maxInitialViolation, 0, 'f', 3);
                iss.message       = QStringLiteral("雅可比初始装配检查测得最大约束违约 %1 mm，建议核查闭环运动副原点与轴向对齐。").arg(nativeDiag.maxInitialViolation, 0, 'f', 3);
                iss.measuredValue = QStringLiteral("%1 mm").arg(nativeDiag.maxInitialViolation, 0, 'f', 3);
                iss.threshold     = QStringLiteral("<= 0.50 mm");
                iss.suggestedFix  = QStringLiteral("检查运动副原点及初始位姿，或开启求解器初始装配投影");
                rep.issues.push_back(std::move(iss));
            }
        }

        // =====================================================================
        // Gate D: 接触初始穿透/过高刚度 & 驱动表达式平滑性检查
        // =====================================================================
        if (gates.contains(QStringLiteral("contact_and_motion")))
        {
            // 若存在接触对，结合 OCCT 装配干涉结果校验初始穿透
            std::vector<MxGeo::InterferencePair> cadOverlaps;
            if (!contacts.isEmpty())
                cadOverlaps = doc.checkAssemblyInterferences(0.0f);

            for (const auto& cv : contacts)
            {
                const auto co = cv.toObject();
                if (!co.value(QStringLiteral("enabled")).toBool(true)) continue;
                const int cid = co.value(QStringLiteral("id")).toInt(-1);
                const QString cName = co.value(QStringLiteral("name")).toString(QStringLiteral("接触对_%1").arg(cid));
                const int bA = co.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int bB = co.value(QStringLiteral("baseBodyId")).toInt(-1);

                double initPen = co.value(QStringLiteral("initialPenetrationMm")).toDouble(0.0);
                if (initPen <= 0.0 && !cadOverlaps.empty())
                {
                    const auto partsA = md.bodyPartBindings.value(bA);
                    const auto partsB = md.bodyPartBindings.value(bB);
                    for (const auto& ov : cadOverlaps)
                    {
                        const bool hitAB = partsA.contains(static_cast<int>(ov.nodeA)) && partsB.contains(static_cast<int>(ov.nodeB));
                        const bool hitBA = partsA.contains(static_cast<int>(ov.nodeB)) && partsB.contains(static_cast<int>(ov.nodeA));
                        if ((hitAB || hitBA) && ov.overlapVolumeMm3 > 1.0e-2)
                        {
                            initPen = std::cbrt(ov.overlapVolumeMm3);
                            break;
                        }
                    }
                }
                if (initPen > 0.05)
                {
                    AuditIssue iss;
                    iss.code          = QStringLiteral("GATE_D_INITIAL_PENETRATION");
                    iss.gate          = QStringLiteral("contact_and_motion");
                    iss.severity      = QStringLiteral("error");
                    iss.title         = QStringLiteral("接触对 %1 存在初始几何穿透").arg(cName);
                    iss.message       = QStringLiteral("接触对 #%1 · %2 测得初始穿透约 %3 mm，第 0 步将产生巨大反弹冲击力导致发散。").arg(cid).arg(cName).arg(initPen, 0, 'f', 3);
                    iss.measuredValue = QStringLiteral("%1 mm").arg(initPen, 0, 'f', 3);
                    iss.threshold     = QStringLiteral("<= 0.05 mm");
                    iss.suggestedFix  = QStringLiteral("消除初始干涉偏置或调整接触初始间隙补偿");
                    iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("contacts"), cid)};
                    iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("clear_contact_penetration")},
                                                    {QStringLiteral("contactId"), cid}};
                    rep.issues.push_back(std::move(iss));
                }

                const double stiff = co.value(QStringLiteral("stiffness")).toDouble(0.0);
                if (stiff > 5.0e5)
                {
                    AuditIssue iss;
                    iss.code          = QStringLiteral("GATE_D_HIGH_CONTACT_STIFFNESS");
                    iss.gate          = QStringLiteral("contact_and_motion");
                    iss.severity      = QStringLiteral("warn");
                    iss.title         = QStringLiteral("接触对 %1 刚度过高 · %2").arg(cName).arg(stiff, 0, 'e', 1);
                    iss.message       = QStringLiteral("接触刚度 %1 N/mm 超过常规调试建议上限 5.0e5 N/mm，易导致积分步长骤降。").arg(stiff, 0, 'e', 1);
                    iss.measuredValue = QStringLiteral("%1 N/mm").arg(stiff, 0, 'e', 1);
                    iss.threshold     = QStringLiteral("<= 5.0e5 N/mm");
                    iss.suggestedFix  = QStringLiteral("将初始接触刚度下调至 1.0e5 N/mm 并适当提高阻尼与限制最大步长");
                    iss.entities      = QJsonArray{makeEntityRef(QStringLiteral("contacts"), cid)};
                    iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("tune_contact_stiffness")},
                                                    {QStringLiteral("contactId"), cid},
                                                    {QStringLiteral("stiffness"), 1.0e5}};
                    rep.issues.push_back(std::move(iss));
                }
            }

            auto inspectDrives = [&](const QJsonArray& arr, const QString& col) {
                for (const auto& dv : arr)
                {
                    const auto dobj = dv.toObject();
                    if (!dobj.value(QStringLiteral("enabled")).toBool(true)) continue;
                    const int did = dobj.value(QStringLiteral("id")).toInt(-1);
                    const QString dName = dobj.value(QStringLiteral("name")).toString(QStringLiteral("驱动_%1").arg(did));
                    const QString expr = dobj.value(QStringLiteral("expression")).toString();
                    const QString mode = dobj.value(QStringLiteral("controlMode")).toString(QStringLiteral("Velocity"));

                    if (!isSmoothDriveExpression(expr) && isDiscontinuousStepExpression(expr, mode))
                    {
                        const bool hardShock = expr.toLower().contains(QLatin1String("discontinuous")) ||
                                               expr.toLower().contains(QLatin1String("heaviside"));
                        AuditIssue iss;
                        iss.code          = QStringLiteral("GATE_D_DISCONTINUOUS_MOTION");
                        iss.gate          = QStringLiteral("contact_and_motion");
                        iss.severity      = hardShock ? QStringLiteral("error") : QStringLiteral("warn");
                        iss.title         = QStringLiteral("驱动 %1 存在初态速度阶跃风险").arg(dName);
                        iss.message       = QStringLiteral("驱动 #%1 · %2 表达式为 %3，未采用 STEP 或 HAVSIN 平滑启停过渡，初态可能引发瞬时加速度冲击。")
                                                .arg(did).arg(dName, expr);
                        iss.measuredValue = expr;
                        iss.threshold     = QStringLiteral("C1 平滑函数 STEP/HAVSIN");
                        iss.suggestedFix  = QStringLiteral("替换为 0.2s 平滑过渡的 STEP(time, 0, 0, 0.2, target) 函数");
                        iss.entities      = QJsonArray{makeEntityRef(col, did)};
                        iss.autoFix       = QJsonObject{{QStringLiteral("type"), QStringLiteral("smooth_motion")},
                                                        {QStringLiteral("collection"), col},
                                                        {QStringLiteral("driveId"), did}};
                        rep.issues.push_back(std::move(iss));
                    }
                }
            };
            inspectDrives(drives, QStringLiteral("drives"));
            inspectDrives(bDrives, QStringLiteral("bodyDrives"));
        }

        for (const auto& iss : rep.issues)
        {
            if (iss.severity == QLatin1String("error")) ++rep.errorCount;
            else ++rep.warningCount;
        }
        rep.passed = (rep.errorCount == 0);
        rep.icConverged = !anyMarkerMisaligned && (!nativeDiag.hasJacobianAnalysis || nativeDiag.maxInitialViolation <= 1.0);
        rep.icLog.push_back(rep.icConverged
            ? QStringLiteral("初始装配校验通过 · 雅可比秩 %1，有效自由度 %2，最大残差 %3 mm")
                  .arg(nativeDiag.jacobianRank).arg(nativeDiag.effectiveDofs).arg(nativeDiag.maxInitialViolation, 0, 'e', 2)
            : QStringLiteral("初始装配未通过 · 检测到坐标系偏心或约束违约 %1 mm").arg(nativeDiag.maxInitialViolation, 0, 'f', 3));

        return rep;
    }

    SolverDiagnosticReport MxXiaoMaiVerifier::diagnoseSolverFailure(MxUi::MxMainWindow* mainWin,
                                                                    const QString& solverErrorText,
                                                                    int scenarioId)
    {
        SolverDiagnosticReport out;
        const QString low = solverErrorText.toLower();
        const AuditReport audit = runGateAudit(mainWin, scenarioId);

        out.evidence.push_back(QStringLiteral("求解器日志 · %1").arg(solverErrorText.trimmed().isEmpty() ? QStringLiteral("无具体错误文本") : solverErrorText.trimmed()));
        out.evidence.push_back(QStringLiteral("当前模型检查 · 错误 %1，警告 %2，有效自由度 %3，最大违约 %4 mm")
            .arg(audit.errorCount)
            .arg(audit.warningCount)
            .arg(audit.dofSummary.value(QStringLiteral("effectiveDofs")).toInt())
            .arg(audit.dofSummary.value(QStringLiteral("maxInitialViolation")).toDouble(), 0, 'f', 3));

        auto hasAuditCode = [&](const QString& code) -> const AuditIssue* {
            for (const auto& i : audit.issues)
                if (i.code == code) return &i;
            return nullptr;
        };

        const auto* mIss        = hasAuditCode(QStringLiteral("GATE_C_MARKER_MISALIGNED"));
        const auto* penIss      = hasAuditCode(QStringLiteral("GATE_D_INITIAL_PENETRATION"));
        const auto* stiffIss    = hasAuditCode(QStringLiteral("GATE_D_HIGH_CONTACT_STIFFNESS"));
        const auto* zeroMassIss = hasAuditCode(QStringLiteral("GATE_A_ZERO_MASS"));
        const auto* floatIss    = hasAuditCode(QStringLiteral("GATE_B_FLOATING_BODY"));

        const bool logIsIc = low.contains(QLatin1String("assembly")) || low.contains(QLatin1String("initial")) || low.contains(QLatin1String("装配"));
        const bool logIsContact = low.contains(QLatin1String("contact")) || low.contains(QLatin1String("penetration")) ||
                                  low.contains(QLatin1String("接触")) || low.contains(QLatin1String("stiffness")) ||
                                  low.contains(QLatin1String("step")) || low.contains(QLatin1String("corrector"));
        const bool logIsSingular = low.contains(QLatin1String("mass")) || low.contains(QLatin1String("singular")) ||
                                   low.contains(QLatin1String("质量")) || low.contains(QLatin1String("奇异"));

        // 1. 优先响应求解器日志中的明确运行时特征；若日志较泛化再按静态体检兜底
        if (logIsIc || (!logIsContact && !logIsSingular && mIss))
        {
            out.rootCauseId = QStringLiteral("IC_MARKER_MISALIGNED");
            out.summary     = QStringLiteral("初始装配未收敛：存在运动副两侧坐标系偏心或闭环几何位姿冲突。");
            if (mIss && !mIss->autoFix.isEmpty())
            {
                out.repairOptions.push_back({QStringLiteral("align_marker"),
                                             QStringLiteral("推荐：自动重对齐偏心运动副 Marker 并重跑初始装配校验"),
                                             mIss->autoFix});
            }
            return out;
        }

        // 2. 接触刚度尖峰 / 初始穿透导致步长骤降
        if (logIsContact || (!logIsSingular && (penIss || stiffIss)))
        {
            out.rootCauseId = QStringLiteral("CONTACT_STIFFNESS_SPIKE");
            out.summary     = QStringLiteral("接触力高频尖峰或初始穿透导致积分器校正迭代超限、步长骤降。");
            if (penIss && !penIss->autoFix.isEmpty())
            {
                out.repairOptions.push_back({QStringLiteral("clear_penetration"),
                                             QStringLiteral("优先：清除接触对初始穿透并复算"),
                                             penIss->autoFix});
            }
            if (stiffIss && !stiffIss->autoFix.isEmpty())
            {
                out.repairOptions.push_back({QStringLiteral("tune_contact"),
                                             QStringLiteral("推荐：将接触刚度降至 1.0e5 N/mm 并限制最大积分步长为 0.001 s"),
                                             stiffIss->autoFix});
            }
            out.repairOptions.push_back({QStringLiteral("tune_integrator_stiff"),
                                         QStringLiteral("备选：切换为 SPARSE_QR 与隐式线性化刚性积分器，阻尼系数 -0.20"),
                                         QJsonObject{{QStringLiteral("type"), QStringLiteral("tune_integrator")},
                                                     {QStringLiteral("scenarioId"), scenarioId < 0 ? 0 : scenarioId},
                                                     {QStringLiteral("stepSize"), 0.001}}});
            return out;
        }

        // 3. 零质量 / 悬空件导致质量矩阵奇异
        if (logIsSingular || zeroMassIss || floatIss)
        {
            out.rootCauseId = QStringLiteral("SINGULAR_MASS_OR_FLOATING");
            out.summary     = QStringLiteral("检测到零质量构件或未约束悬空运动体，引发动力学质量矩阵/雅可比奇异。");
            if (zeroMassIss && !zeroMassIss->autoFix.isEmpty())
                out.repairOptions.push_back({QStringLiteral("fix_mass"), QStringLiteral("推荐：自动补赋零质量构件物理质量"), zeroMassIss->autoFix});
            if (floatIss && !floatIss->autoFix.isEmpty())
                out.repairOptions.push_back({QStringLiteral("fix_floating"), QStringLiteral("推荐：将悬空运动体固定至机架"), floatIss->autoFix});
            return out;
        }

        // 4. 刚柔耦合高频振荡 / 通用收敛调优
        out.rootCauseId = QStringLiteral("JACOBIAN_OR_INTEGRATOR_INSTABILITY");
        out.summary     = QStringLiteral("求解器在动力学积分阶段发散或接近死点，建议缩小步长并启用带数值阻尼的隐式求解器。");
        out.repairOptions.push_back({QStringLiteral("tune_integrator"),
                                     QStringLiteral("推荐：切换 SPARSE_QR 与隐式线性化积分器，阻尼系数 -0.20，并将步长减半至 0.002 s"),
                                     QJsonObject{{QStringLiteral("type"), QStringLiteral("tune_integrator")},
                                                 {QStringLiteral("scenarioId"), scenarioId < 0 ? 0 : scenarioId},
                                                 {QStringLiteral("stepSize"), 0.002}}});
        return out;
    }

    bool MxXiaoMaiVerifier::applyAuditFix(MxUi::MxMainWindow* mainWin,
                                          const QJsonObject& fix,
                                          QString* outScriptSnippet,
                                          QString* outSummary,
                                          QString* outError)
    {
        if (!mainWin || !mainWin->motionWorkbench())
        {
            if (outError) *outError = QStringLiteral("多体工作台尚未就绪");
            return false;
        }
        auto* wb = mainWin->motionWorkbench();
        const QString ftype = fix.value(QStringLiteral("type")).toString().trimmed();

        if (ftype == QLatin1String("set_body_mass"))
        {
            const int bid = fix.value(QStringLiteral("bodyId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("bodies"), bid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到运动体 #%1").arg(bid); return false; }

            double mass = fix.value(QStringLiteral("mass")).toDouble(1.5);
            const auto boundParts = wb->motionDocument().bodyPartBindings.value(bid);
            if (!boundParts.isEmpty())
            {
                std::vector<uint32_t> nids;
                for (int pid : boundParts) if (pid > 0) nids.push_back(static_cast<uint32_t>(pid));
                double calcMass = 0.0;
                QVector3D com;
                std::array<double, 6> iner{};
                if (wb->computeAssignedPartsMassProps(nids, calcMass, com, iner) && calcMass > 1.0e-6)
                    mass = calcMass;
            }
            row[QStringLiteral("mass")] = mass;
            row[QStringLiteral("useCustomMass")] = true;
            wb->upsertMotionEntityLive(QStringLiteral("bodies"), row, QStringLiteral("修复运动体质量"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_set_param\", {\"collection\":\"bodies\",\"id\":%1,\"field\":\"mass\",\"value\":%2})").arg(bid).arg(mass);
            if (outSummary) *outSummary = QStringLiteral("已为运动体 #%1 补赋物理质量 %2 kg").arg(bid).arg(mass, 0, 'f', 3);
            return true;
        }

        if (ftype == QLatin1String("fix_body_inertia"))
        {
            const int bid = fix.value(QStringLiteral("bodyId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("bodies"), bid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到运动体 #%1").arg(bid); return false; }
            row[QStringLiteral("inertia")] = QJsonArray{120.0, 120.0, 120.0, 0.0, 0.0, 0.0};
            wb->upsertMotionEntityLive(QStringLiteral("bodies"), row, QStringLiteral("修复运动体惯量"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_set_param\", {\"collection\":\"bodies\",\"id\":%1,\"field\":\"inertia\",\"value\":[120,120,120,0,0,0]})").arg(bid);
            if (outSummary) *outSummary = QStringLiteral("已修正运动体 #%1 主惯量张量为正定合法值").arg(bid);
            return true;
        }

        if (ftype == QLatin1String("fix_gravity"))
        {
            const int sid = fix.value(QStringLiteral("scenarioId")).toInt(0);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("scenarios"), sid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到求解方案 #%1").arg(sid); return false; }
            const QVector3D g = readVec3(row.value(QStringLiteral("gravity")), QVector3D(0, 0, -9.80665f));
            row[QStringLiteral("gravity")] = QJsonObject{
                {QStringLiteral("x"), g.x() * 1000.0},
                {QStringLiteral("y"), g.y() * 1000.0},
                {QStringLiteral("z"), g.z() * 1000.0}
            };
            wb->upsertMotionEntityLive(QStringLiteral("scenarios"), row, QStringLiteral("修正重力单位"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_apply_audit_fix\", {\"type\":\"fix_gravity\",\"scenarioId\":%1})").arg(sid);
            if (outSummary) *outSummary = QStringLiteral("已将方案 #%1 重力矢量换算对齐至 mm/s²").arg(sid);
            return true;
        }

        if (ftype == QLatin1String("fix_floating_body"))
        {
            const int bid = fix.value(QStringLiteral("bodyId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("bodies"), bid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到悬空运动体 #%1").arg(bid); return false; }
            row[QStringLiteral("isFixed")] = true;
            wb->upsertMotionEntityLive(QStringLiteral("bodies"), row, QStringLiteral("固定悬空运动体"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_set_param\", {\"collection\":\"bodies\",\"id\":%1,\"field\":\"isFixed\",\"value\":true})").arg(bid);
            if (outSummary) *outSummary = QStringLiteral("已将悬空运动体 #%1 设为固定机架约束，消除刚体飞逸风险").arg(bid);
            return true;
        }

        if (ftype == QLatin1String("align_joint_marker"))
        {
            const int jid = fix.value(QStringLiteral("jointId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("joints"), jid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到运动副 #%1").arg(jid); return false; }
            row[QStringLiteral("markerOffsetMm")] = 0.0;
            if (row.contains(QStringLiteral("originI")))
                row[QStringLiteral("originJ")] = row.value(QStringLiteral("originI"));
            if (row.contains(QStringLiteral("axisI")))
                row[QStringLiteral("axisJ")] = row.value(QStringLiteral("axisI"));
            wb->upsertMotionEntityLive(QStringLiteral("joints"), row, QStringLiteral("对齐运动副坐标系"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_apply_audit_fix\", {\"type\":\"align_joint_marker\",\"jointId\":%1})").arg(jid);
            if (outSummary) *outSummary = QStringLiteral("已将运动副 #%1 的 I/J 坐标系重新同轴对齐").arg(jid);
            return true;
        }

        if (ftype == QLatin1String("smooth_motion"))
        {
            const QString col = fix.value(QStringLiteral("collection")).toString(QStringLiteral("drives"));
            const int did = fix.value(QStringLiteral("driveId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(col, did);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到驱动 %1 #%2").arg(col).arg(did); return false; }
            const QString rawExpr = row.value(QStringLiteral("expression")).toString(QStringLiteral("180.0")).trimmed();
            bool okNum = false;
            double targetVal = rawExpr.toDouble(&okNum);
            if (!okNum || std::abs(targetVal) < 1.0e-6) targetVal = 180.0;
            const QString smoothExpr = QStringLiteral("STEP(time, 0.0, 0.0, 0.2, %1)").arg(targetVal);
            row[QStringLiteral("expression")] = smoothExpr;
            wb->upsertMotionEntityLive(col, row, QStringLiteral("平滑化驱动函数"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_set_param\", {\"collection\":\"%1\",\"id\":%2,\"field\":\"expression\",\"value\":\"%3\"})").arg(col).arg(did).arg(smoothExpr);
            if (outSummary) *outSummary = QStringLiteral("已将驱动 #%1 表达式平滑升级为 %2").arg(did).arg(smoothExpr);
            return true;
        }

        if (ftype == QLatin1String("clear_contact_penetration"))
        {
            const int cid = fix.value(QStringLiteral("contactId")).toInt(-1);
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("contacts"), cid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到接触对 #%1").arg(cid); return false; }
            row[QStringLiteral("initialPenetrationMm")] = 0.0;
            row[QStringLiteral("clearanceCompensationMm")] = 0.05;
            wb->upsertMotionEntityLive(QStringLiteral("contacts"), row, QStringLiteral("清除接触初始穿透"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_apply_audit_fix\", {\"type\":\"clear_contact_penetration\",\"contactId\":%1})").arg(cid);
            if (outSummary) *outSummary = QStringLiteral("已清除接触对 #%1 的初始穿透并启用间隙补偿").arg(cid);
            return true;
        }

        if (ftype == QLatin1String("tune_contact_stiffness"))
        {
            const int cid = fix.value(QStringLiteral("contactId")).toInt(-1);
            const double stiff = std::max(100.0, fix.value(QStringLiteral("stiffness")).toDouble(1.0e5));
            QJsonObject row = wb->motionDocument().entity(QStringLiteral("contacts"), cid);
            if (row.isEmpty()) { if (outError) *outError = QStringLiteral("未找到接触对 #%1").arg(cid); return false; }
            row[QStringLiteral("stiffness")] = stiff;
            row[QStringLiteral("materialDamping")] = std::max(0.10, row.value(QStringLiteral("materialDamping")).toDouble(0.05));
            wb->upsertMotionEntityLive(QStringLiteral("contacts"), row, QStringLiteral("诊断树调优接触刚度"));

            // 同步限制首个方案的最大步长，防止接触步长发散
            const auto scs = wb->motionDocument().collection(QStringLiteral("scenarios"));
            if (!scs.isEmpty())
            {
                QJsonObject sc = scs.first().toObject();
                sc[QStringLiteral("stepSize")] = std::min(0.001, sc.value(QStringLiteral("stepSize")).toDouble(0.005));
                wb->upsertMotionEntityLive(QStringLiteral("scenarios"), sc);
            }
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_apply_audit_fix\", {\"type\":\"tune_contact_stiffness\",\"contactId\":%1,\"stiffness\":%2})").arg(cid).arg(stiff);
            if (outSummary) *outSummary = QStringLiteral("已将接触对 #%1 刚度调优至 %2 N/mm 并限制最大步长 <= 0.001 s").arg(cid).arg(stiff, 0, 'e', 1);
            return true;
        }

        if (ftype == QLatin1String("tune_integrator"))
        {
            int sid = fix.value(QStringLiteral("scenarioId")).toInt(0);
            QJsonObject sc = wb->motionDocument().entity(QStringLiteral("scenarios"), sid);
            if (sc.isEmpty() && !wb->motionDocument().collection(QStringLiteral("scenarios")).isEmpty())
            {
                sc = wb->motionDocument().collection(QStringLiteral("scenarios")).first().toObject();
                sid = sc.value(QStringLiteral("id")).toInt(0);
            }
            if (sc.isEmpty()) { if (outError) *outError = QStringLiteral("未找到可调优的求解方案"); return false; }
            sc[QStringLiteral("usePreset")]       = false;
            sc[QStringLiteral("solverType")]      = QStringLiteral("SPARSE_QR");
            sc[QStringLiteral("integratorType")]  = QStringLiteral("EULER_IMPLICIT_LINEARIZED");
            sc[QStringLiteral("integratorAlpha")] = -0.20;
            sc[QStringLiteral("stepSize")]        = std::max(1.0e-4, fix.value(QStringLiteral("stepSize")).toDouble(0.002));
            wb->upsertMotionEntityLive(QStringLiteral("scenarios"), sc, QStringLiteral("诊断树调优求解积分器"));
            if (outScriptSnippet) *outScriptSnippet = QStringLiteral("xiaomai.call_tool(\"motion_apply_audit_fix\", {\"type\":\"tune_integrator\",\"scenarioId\":%1,\"stepSize\":%2})").arg(sid).arg(sc.value(QStringLiteral("stepSize")).toDouble());
            if (outSummary) *outSummary = QStringLiteral("已将方案 #%1 切换为 SPARSE_QR 与隐式线性化积分器，阻尼系数 -0.20，步长 %2 s").arg(sid).arg(sc.value(QStringLiteral("stepSize")).toDouble());
            return true;
        }

        if (outError) *outError = QStringLiteral("不支持的自动修复类型：%1").arg(ftype);
        return false;
    }
} // namespace MxXiaoMai
