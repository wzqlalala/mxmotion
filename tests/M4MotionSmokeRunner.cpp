#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#ifdef GetObject
#undef GetObject
#endif
#ifdef DrawText
#undef DrawText
#endif
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#endif

#include "M4MotionSmokeRunner.h"

#include "MotionCore/MxFlexStressRecovery.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionWorkbench/MxMotionWorkbench.h"
#include "PluginBridge/MxHostProviders.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxMainWindow.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QSet>
#include <QTextStream>

#include <cmath>
#include <set>

namespace MxTests
{
    namespace
    {
        QJsonObject makeVec3(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        int countDistinctRgbBuckets(const QImage& img)
        {
            if (img.isNull())
                return 0;
            std::set<uint32_t> buckets;
            const int stepX = std::max(1, img.width() / 160);
            const int stepY = std::max(1, img.height() / 120);
            for (int y = 0; y < img.height(); y += stepY)
            {
                for (int x = 0; x < img.width(); x += stepX)
                {
                    const QRgb c = img.pixel(x, y);
                    const uint32_t key = ((qRed(c) >> 4) << 8) | ((qGreen(c) >> 4) << 4) | (qBlue(c) >> 4);
                    buckets.insert(key);
                }
            }
            return static_cast<int>(buckets.size());
        }

        bool auditZeroLegacyBlackboxDlls(QStringList& outOffenders, bool& outHasMotionEngineDll)
        {
            outOffenders.clear();
            outHasMotionEngineDll = false;
#ifdef _WIN32
            HMODULE mods[1024]{};
            DWORD cbNeeded = 0;
            if (EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &cbNeeded))
            {
                const DWORD count = cbNeeded / sizeof(HMODULE);
                for (DWORD i = 0; i < count; ++i)
                {
                    wchar_t buf[MAX_PATH]{};
                    if (GetModuleBaseNameW(GetCurrentProcess(), mods[i], buf, MAX_PATH) == 0)
                        continue;
                    const QString modName = QString::fromWCharArray(buf);
                    if (modName.compare(QStringLiteral("motionengine.dll"), Qt::CaseInsensitive) == 0)
                        outHasMotionEngineDll = true;

                    if (modName.startsWith(QStringLiteral("Rebuild"), Qt::CaseInsensitive) ||
                        modName.startsWith(QStringLiteral("MeGrid"), Qt::CaseInsensitive) ||
                        modName.startsWith(QStringLiteral("SpatialPick"), Qt::CaseInsensitive) ||
                        modName.startsWith(QStringLiteral("osg"), Qt::CaseInsensitive) ||
                        modName.startsWith(QStringLiteral("qwt"), Qt::CaseInsensitive))
                    {
                        outOffenders.push_back(modName);
                    }
                }
            }
#endif
            return outOffenders.isEmpty();
        }
    }

    int runM4MotionSmokeSuite(MxUi::MxMainWindow& window, const QString& outputDirPath)
    {
        QDir outDir(outputDirPath);
        outDir.mkpath(QStringLiteral("."));

        // 锁定 2560x1600 整窗物理像素画布
        window.setSnapshotCanvasSize(2560, 1600);

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        auto recordCheck = [&](const QString& name, bool ok, const QString& detail) {
            if (ok) ++passCount; else ++failCount;
            const QString line = QStringLiteral("[%1] %2 — %3")
                .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), name, detail);
            reportLines.push_back(line);
            window.appendLog(line);
        };

        auto* wb = window.motionWorkbench();

        // =====================================================================
        // 01. 插件兼容门面桥接 (IRibbonHost / IPanelHost / IWorkbenchModule / 动态 MxExt_*.dll) 与零闭源黑盒审计
        // =====================================================================
        {
            QStringList offenders;
            bool hasMotionDll = false;
            const bool zeroBlackbox = auditZeroLegacyBlackboxDlls(offenders, hasMotionDll);

            const QStringList tabs = window.tabTexts();
            const QStringList requiredMotionTabs{
                QStringLiteral("体定义"), QStringLiteral("柔性体"), QStringLiteral("运动副与约束"),
                QStringLiteral("驱动"), QStringLiteral("连接与力元"), QStringLiteral("传感与控制"),
                QStringLiteral("机电液"), QStringLiteral("求解"), QStringLiteral("运动结果")
            };
            bool allTabsMounted = true;
            for (const QString& t : requiredMotionTabs)
            {
                if (!tabs.contains(t))
                    allTabsMounted = false;
            }

            const auto& plug = window.pluginSummary();
            const bool facadeOk = (wb != nullptr) &&
                                  (MechMainWindow::ribbonHostRef() == &window) &&
                                  (MechCommon::panelHostRef() == &window) &&
                                  plug.moduleIds.contains(QStringLiteral("MxSim.Motion.Unified")) &&
                                  plug.participantIds.contains(QStringLiteral("MxSim.Motion.NativeDocument.v2")) &&
                                  !plug.dynamicDllIds.isEmpty();

            recordCheck(QStringLiteral("01_M4_PluginFacadeBridgeAndZeroBlackboxAudit"),
                        zeroBlackbox && hasMotionDll && allTabsMounted && facadeOk,
                        QStringLiteral("blackboxDlls=%1, motionEngineDll=%2, ribbonTabs=%3, dynamicPlugins=[%4]")
                            .arg(offenders.size())
                            .arg(hasMotionDll ? 1 : 0)
                            .arg(tabs.size())
                            .arg(plug.dynamicDllIds.join(QStringLiteral(","))));
        }

        // =====================================================================
        // 02. 构建刚柔耦合摇臂作动机构几何、一键生成运动体、三维圆孔智能拾取建副与 MXEX 工程流往返校验
        // =====================================================================
        int baseBodyId = -1;
        int crankBodyId = -1;
        int rockerBodyId = -1;
        uint32_t crankHolePartId = 0;
        {
            auto& doc = window.assemblyDocument();
            doc.clear();
            window.prototypeMeshes().clear();
            if (wb)
                wb->clearModel(1);

            // 1) 机架安装底座（带圆孔轴承座特征；Box 在局部 X/Y 居中 [-dx/2..dx/2, -dy/2..dy/2, 0..dz]）
            QMatrix4x4 trBase;
            trBase.translate(65.0f, 0.0f, -18.0f);
            const uint32_t baseBox = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 215.0, 48.0, 22.0, trBase, QStringLiteral("伺服试验台机架底座"));

            QMatrix4x4 trBoss;
            trBoss.translate(0.0f, -15.0f, 4.0f);
            trBoss.rotate(-90.0f, 1.0f, 0.0f, 0.0f);
            const uint32_t pedCyl = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 18.0, 30.0, 0.0, trBoss, QStringLiteral("主轴承座凸台"));
            window.executeBooleanOnSelection(MxGeo::BooleanOp::Fuse, baseBox, pedCyl);

            QMatrix4x4 trPinHole;
            trPinHole.translate(0.0f, -20.0f, 25.0f);
            trPinHole.rotate(-90.0f, 1.0f, 0.0f, 0.0f);
            const uint32_t boreTool = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 7.0, 40.0, 0.0, trPinHole, QStringLiteral("主轴孔芯"));
            window.executeBooleanOnSelection(MxGeo::BooleanOp::Cut, baseBox, boreTool);

            // 2) 主动旋转驱动曲柄（绕 (0, 0, 25) Y 轴旋转，跨度 X=[-10..54], Y=[-10..10], Z=[16..34]）
            QMatrix4x4 trCrank;
            trCrank.translate(22.0f, 0.0f, 16.0f);
            const uint32_t crankNode = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 64.0, 20.0, 18.0, trCrank, QStringLiteral("主动驱动曲柄臂"));
            QMatrix4x4 trCrankBore;
            trCrankBore.translate(0.0f, -14.0f, 25.0f);
            trCrankBore.rotate(-90.0f, 1.0f, 0.0f, 0.0f);
            const uint32_t crankBoreTool = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Cylinder, 7.0, 28.0, 0.0, trCrankBore, QStringLiteral("曲柄轴孔芯"));
            window.executeBooleanOnSelection(MxGeo::BooleanOp::Cut, crankNode, crankBoreTool);
            crankHolePartId = crankNode;

            // 3) 柔性铝合金悬臂摇臂连杆（居中于 X=135, Y=0，下端铰接于 (135, 0, 25)，顶端受耦合弹簧与激振载荷）
            QMatrix4x4 trRocker;
            trRocker.translate(135.0f, 0.0f, 17.0f);
            const uint32_t rockerNode = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 16.0, 18.0, 108.0, trRocker, QStringLiteral("铝合金柔性摇臂梁"));
            if (auto* rn = doc.mutableNode(rockerNode))
                rn->densityKgPerMm3 = 2.70e-6; // 航空铝合金密度

            // 一键由几何装配自动生成全部运动体（自动识别固定“机架底座”并计算精确 BRepGProp 质量惯量）
            const int createdBodies = wb->createBodiesOneKey(false);
            for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
            {
                const auto b = bv.toObject();
                const int bid = b.value(QStringLiteral("id")).toInt(-1);
                const QString bName = b.value(QStringLiteral("name")).toString();
                if (b.value(QStringLiteral("isFixed")).toBool())
                    baseBodyId = bid;
                else if (bName.contains(QStringLiteral("曲柄")))
                    crankBodyId = bid;
                else if (bName.contains(QStringLiteral("摇臂")))
                    rockerBodyId = bid;
            }

            // 创建曲柄旋转副并打开其类型化参数面板，投递真实解析圆孔拾取结果验证自动回填 (0, 0, 25) 与 Y 轴向！
            const int revCrankId = wb->createDefaultEntity(QStringLiteral("joints"), QStringLiteral("Revolute"), true);
            bool borePickAutoFilled = false;
            if (const auto* crankNd = doc.node(crankHolePartId))
            {
                if (const auto* proto = doc.prototype(crankNd->protoId))
                {
                    for (std::size_t fi = 1; fi < proto->faceMeta.size(); ++fi)
                    {
                        if (proto->faceMeta[fi].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder)
                        {
                            MxGeo::SmartPickHit boreHit = doc.enrichGpuPickHit(
                                crankHolePartId, MxGeo::TopoKind::Face, static_cast<uint32_t>(fi),
                                QVector3D(0.0f, -60.0f, 25.0f), QVector3D(0.0f, 1.0f, 0.0f), 0.0f);
                            borePickAutoFilled = wb->onViewportPickForActivePanel(boreHit);
                            break;
                        }
                    }
                }
            }

            // 精确设定曲柄主轴旋转副、摇臂支座旋转副、主轴驱动、耦合螺旋弹簧与顶端激励载荷
            auto& mdoc = wb->motionDocument();
            MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("joints"), QJsonObject{
                {QStringLiteral("id"), revCrankId},
                {QStringLiteral("name"), QStringLiteral("曲柄主轴旋转副")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), crankBodyId},
                {QStringLiteral("baseBodyId"), baseBodyId},
                {QStringLiteral("origin"), makeVec3(0.0, 0.0, 25.0)},
                {QStringLiteral("axis"), makeVec3(0.0, 1.0, 0.0)}
            });

            const int revRockerId = MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("joints"), QJsonObject{
                {QStringLiteral("id"), 1},
                {QStringLiteral("name"), QStringLiteral("摇臂支座旋转副")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                {QStringLiteral("actionBodyId"), rockerBodyId},
                {QStringLiteral("baseBodyId"), baseBodyId},
                {QStringLiteral("origin"), makeVec3(135.0, 0.0, 25.0)},
                {QStringLiteral("axis"), makeVec3(0.0, 1.0, 0.0)}
            });
            (void)revRockerId;

            MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("drives"), QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("主轴平滑谐波位置驱动")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("driveType"), QStringLiteral("JointDrive")},
                {QStringLiteral("targetType"), QStringLiteral("Joint")},
                {QStringLiteral("targetJointId"), revCrankId},
                {QStringLiteral("motionType"), QStringLiteral("Rotation")},
                {QStringLiteral("controlMode"), QStringLiteral("Position")},
                {QStringLiteral("expression"), QStringLiteral("30.0*(1.0 - cos(6.28318530718*t))")} // t=0 零初速平滑启动，t=0.50s 精确转至 60°
            });

            MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("springs"), QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("曲柄-摇臂耦合螺旋弹簧")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("springType"), QStringLiteral("BodyPoint")},
                {QStringLiteral("bodyIId"), crankBodyId},
                {QStringLiteral("bodyJId"), rockerBodyId},
                {QStringLiteral("localI"), makeVec3(44.0, 0.0, 25.0)},
                {QStringLiteral("localJ"), makeVec3(135.0, 0.0, 115.0)},
                {QStringLiteral("stiffness"), 1.5},
                {QStringLiteral("damping"), 0.08},
                {QStringLiteral("freeValue"), 128.0}
            });

            MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("vectorForces"), QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("摇臂顶端横向激振力")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("loadType"), QStringLiteral("Force")},
                {QStringLiteral("bodyId"), rockerBodyId},
                {QStringLiteral("baseBodyId"), -1},
                {QStringLiteral("actionPoint"), makeVec3(135.0, 0.0, 118.0)},
                {QStringLiteral("direction"), makeVec3(-1.0, 0.0, -0.25)},
                {QStringLiteral("magnitude"), 24.0},
                {QStringLiteral("magnitudeMode"), QStringLiteral("Constant")},
                {QStringLiteral("directionMode"), QStringLiteral("GlobalFixed")}
            });

            MxMotionCore::MxNextMotionBridge::upsertEntity(mdoc, QStringLiteral("sensors"), QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("曲柄角速度传感器")},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("sensorType"), QStringLiteral("BodyVelocity")},
                {QStringLiteral("variable"), QStringLiteral("AngularVelocity")},
                {QStringLiteral("targetBodyId"), crankBodyId}
            });

            // 校验 IModelStreamParticipant (MXEX 二进制扩展流) 完整序列化与反序列化往返无损
            const QByteArray streamBytes = MxPlugin::serializeAllExtensionStreams(1);
            const int jointsBefore = wb->motionDocument().collection(QStringLiteral("joints")).size();
            const bool streamOk = !streamBytes.isEmpty() &&
                                  MxPlugin::deserializeAllExtensionStreams(streamBytes, 1) &&
                                  wb->motionDocument().collection(QStringLiteral("joints")).size() == jointsBefore &&
                                  !wb->motionDocument().bodyPartBindings.isEmpty();

            recordCheck(QStringLiteral("02_M4_OneKeyBodiesSmartBorePickAndStreamRoundTrip"),
                        createdBodies == 3 && baseBodyId >= 0 && crankBodyId >= 0 && rockerBodyId >= 0 &&
                        borePickAutoFilled && streamOk,
                        QStringLiteral("bodies=%1 (base=%2, crank=%3, rocker=%4), boreAutoPick=%5, mxexStreamBytes=%6")
                            .arg(createdBodies).arg(baseBodyId).arg(crankBodyId).arg(rockerBodyId)
                            .arg(borePickAutoFilled ? 1 : 0).arg(streamBytes.size()));
        }

        // =====================================================================
        // 03. 约束雅可比秩与全模型自由度诊断
        // =====================================================================
        {
            const auto diag = wb->runFullDiagnostics(-1);
            const bool diagOk = (diag.errorCount == 0) &&
                                diag.hasJacobianAnalysis &&
                                (diag.totalBodies == 3) &&
                                (diag.activeJoints == 2) &&
                                (diag.maxInitialViolation < 1.0e-3);
            recordCheck(QStringLiteral("03_M4_ConstraintJacobianDofAndFullDiagnostics"),
                        diagOk,
                        QStringLiteral("errors=%1, velDofs=%2, eqs=%3, rank=%4, effDofs=%5, maxViol=%6 mm")
                            .arg(diag.errorCount).arg(diag.velocityDofs).arg(diag.constraintEquations)
                            .arg(diag.jacobianRank).arg(diag.effectiveDofs)
                            .arg(diag.maxInitialViolation, 0, 'e', 2));
        }

        // =====================================================================
        // 04. 纯运动学分析 (Kinematics) 与准静态平衡分析 (QuasiStatic) 实算校验
        // =====================================================================
        {
            QString kinErr, qsErr;
            const bool kinSolved = wb->runKinematicScenario(0.50, 0.01, &kinErr);
            double crankRotEndDeg = 0.0;
            if (kinSolved && wb->lastSolvedResult() && !wb->lastSolvedResult()->frames.empty())
            {
                for (const auto& js : wb->lastSolvedResult()->frames.back().joints)
                {
                    if (js.jointId == 0)
                    {
                        crankRotEndDeg = std::abs(js.position);
                        break;
                    }
                }
            }

            const bool qsSolved = wb->runQuasiStaticScenario(0.25, 0.05, &qsErr);
            const int qsFrames = (qsSolved && wb->lastSolvedResult())
                ? static_cast<int>(wb->lastSolvedResult()->frames.size()) : 0;

            // 30*(1 - cos(2*pi*0.50)) = 60.00 deg 精确运动学转角
            const bool kinAngleAccurate = std::abs(crankRotEndDeg - 60.0) < 2.0;
            recordCheck(QStringLiteral("04_M4_PureKinematicsAndQuasiStaticSolves"),
                        kinSolved && kinAngleAccurate && qsSolved && qsFrames >= 4,
                        QStringLiteral("kinematicAngle(0.50s)=%1° (expected 60°), quasiStaticFrames=%2 (kinErr='%3', qsErr='%4')")
                            .arg(crankRotEndDeg, 0, 'f', 2).arg(qsFrames).arg(kinErr, qsErr));
        }

        // =====================================================================
        // 05. 内存直连自研 MxMeshEngine -> 自动柔性体 Craig-Bampton 模态缩减与振型检查器
        // =====================================================================
        int autoFlexId = -1;
        {
            autoFlexId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                wb->motionDocument(), QStringLiteral("autoFlexBodies"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("铝合金摇臂梁模态柔性体")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("targetBodyId"), rockerBodyId},
                    {QStringLiteral("elementSize"), 7.5},
                    {QStringLiteral("modeCount"), 6},
                    {QStringLiteral("connectionRadius"), 16.0},
                    {QStringLiteral("dampingType"), 1},
                    {QStringLiteral("modalDampingRatio"), 0.03},
                    {QStringLiteral("material"), QJsonObject{
                        {QStringLiteral("youngModulus"), 71000.0},
                        {QStringLiteral("poissonRatio"), 0.33},
                        {QStringLiteral("density"), 2.70e-6}
                    }}
                });

            QString modalErr;
            MotionOcc::RigidFlexResult modalRes;
            const bool modalOk = wb->inspectAutoFlexModes(autoFlexId, modalRes, &modalErr);
            const int nModes = static_cast<int>(modalRes.modalBasis.frequenciesHz.size());
            const double f1Hz = (nModes > 0) ? modalRes.modalBasis.frequenciesHz.front() : 0.0;
            const int tetCount = static_cast<int>(modalRes.tetrahedra.size() / 4);

            // 打开模态检查器面板测试交互式三维振型预览
            wb->openModalInspectorPanel(autoFlexId);
            QApplication::processEvents();

            recordCheck(QStringLiteral("05_M4_InMemoryAutoFlexCraigBamptonModalInspector"),
                        modalOk && nModes >= 4 && f1Hz > 20.0 && tetCount >= 50,
                        QStringLiteral("inMemoryTets=%1, extractedModes=%2, f1=%3 Hz (err='%4')")
                            .arg(tetCount).arg(nModes).arg(f1Hz, 0, 'f', 2).arg(modalErr));
        }

        // =====================================================================
        // 06. 刚柔耦合瞬态多体动力学求解 (HHT 积分 + 模态柔性梁弯曲振动 + 动态弹簧)
        // =====================================================================
        {
            const int dynScenId = MxMotionCore::MxNextMotionBridge::upsertEntity(
                wb->motionDocument(), QStringLiteral("scenarios"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("刚柔耦合瞬态动力学方案")},
                    {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                    {QStringLiteral("endTime"), 0.60},
                    {QStringLiteral("stepSize"), 0.002},
                    {QStringLiteral("gravity"), makeVec3(0.0, 0.0, -9806.65)},
                    {QStringLiteral("usePreset"), false},
                    {QStringLiteral("solverType"), QStringLiteral("SPARSE_QR")},
                    {QStringLiteral("integratorType"), QStringLiteral("EULER_IMPLICIT_LINEARIZED")},
                    {QStringLiteral("integratorAlpha"), -0.20},
                    {QStringLiteral("integratorMaxIters"), 50},
                    {QStringLiteral("integratorTol"), 1.0e-7}
                });

            QString dynErr;
            const bool dynOk = wb->runSolveScenario(dynScenId, &dynErr);
            const auto* res = wb->lastSolvedResult();
            const int nFrames = res ? static_cast<int>(res->frames.size()) : 0;
            const int nFlex   = res ? static_cast<int>(res->flexBodies.size()) : 0;
            double maxModalQ  = 0.0;
            if (res && !res->flexBodies.empty())
            {
                for (const auto& qVec : res->flexBodies.front().modalCoordinates)
                {
                    for (double qv : qVec)
                        maxModalQ = std::max(maxModalQ, std::abs(qv));
                }
            }

            recordCheck(QStringLiteral("06_M4_CoupledRigidFlexMultiphysicsTransientSolve"),
                        dynOk && nFrames >= 50 && nFlex == 1 && maxModalQ > 1.0e-8,
                        QStringLiteral("frames=%1, channels=%2, flexBodies=%3, peakModalCoord=%4 (err='%5')")
                            .arg(nFrames)
                            .arg(res ? res->channels.size() : 0)
                            .arg(nFlex)
                            .arg(maxModalQ, 0, 'e', 3)
                            .arg(dynErr));
        }

        // =====================================================================
        // 07. 20 种物理量动态位移/动应力/动应变恢复、模态参与度与热点虚拟应变片追踪
        // =====================================================================
        double observedPeakDispMm = 0.35;
        {
            const auto* res = wb->lastSolvedResult();
            bool stressOk = false;
            double peakVmMPa = 0.0;
            double peakDispMm = 0.0;
            double maxS1 = 0.0, minS3 = 0.0;
            int domMode = 0;
            double domPct = 0.0;

            if (res && !res->flexBodies.empty())
            {
                const auto& fb = res->flexBodies.front();
                MxMotionCore::MxFlexStressEvaluator evaluator;
                if (evaluator.build(fb, 71000.0, 0.33))
                {
                    const auto vmGauge = evaluator.evaluateVirtualGauge(
                        fb, res->frames, MxMotionCore::FlexDynamicQuantity::VonMisesStress, -1);
                    const auto dispGauge = evaluator.evaluateVirtualGauge(
                        fb, res->frames, MxMotionCore::FlexDynamicQuantity::DisplacementElastic, -1);
                    peakVmMPa  = vmGauge.maxValue;
                    peakDispMm = dispGauge.maxValue;
                    if (peakDispMm > 1.0e-6)
                        observedPeakDispMm = peakDispMm;

                    const std::size_t pf = static_cast<std::size_t>(std::max(0, vmGauge.peakFrameIndex));
                    std::vector<float> xyz, sc1, sc3, scStrain;
                    float mn = 0.0f, mx = 0.0f;
                    QVector3D hot;
                    evaluator.evaluateFrame(fb, pf, pf, 0.0, 25.0,
                                            MxMotionCore::FlexDynamicQuantity::MaxPrincipalStress,
                                            xyz, sc1, mn, mx, hot);
                    maxS1 = mx;
                    evaluator.evaluateFrame(fb, pf, pf, 0.0, 25.0,
                                            MxMotionCore::FlexDynamicQuantity::MinPrincipalStress,
                                            xyz, sc3, mn, mx, hot);
                    minS3 = mn;
                    evaluator.evaluateFrame(fb, pf, pf, 0.0, 25.0,
                                            MxMotionCore::FlexDynamicQuantity::EquivalentStrain,
                                            xyz, scStrain, mn, mx, hot);

                    const auto part = evaluator.computeModalParticipation(fb);
                    domMode = part.dominantModeNumber;
                    domPct  = part.dominantStressPct;

                    stressOk = vmGauge.valid && peakVmMPa > 1.0e-3 && peakDispMm > 1.0e-5 &&
                               (maxS1 > 0.0) && (minS3 < 0.0) && (mx > 0.0f) && (domMode >= 1);
                }
            }

            recordCheck(QStringLiteral("07_M4_20QuantityDynamicStressStrainRecoveryAndHotspotGauge"),
                        stressOk,
                        QStringLiteral("peakVonMises=%1 MPa, peakElasticDisp=%2 mm, sigma1=%3 MPa, sigma3=%4 MPa, dominantMode=#%5 (%6%%)")
                            .arg(peakVmMPa, 0, 'f', 3)
                            .arg(peakDispMm, 0, 'f', 4)
                            .arg(maxS1, 0, 'f', 3)
                            .arg(minS3, 0, 'f', 3)
                            .arg(domMode)
                            .arg(domPct, 0, 'f', 1));
        }

        // =====================================================================
        // 08. 状态空间线性化、FFT 频谱峰值提取与跨软件载荷导出 (.mx / .inp / .csv)
        // =====================================================================
        {
            MotionOcc::LinearizedStateSpaceResult ss;
            MotionOcc::FrequencyResponseResult frf;
            QString linErr;
            const bool linOk = wb->runLinearizationAndFrf(ss, frf, &linErr);

            wb->showCurvePlotDock(true); // 切换 FFT 频谱模式
            QApplication::processEvents();
            auto* plotW = wb->plotDockWidget();
            const bool fftOk = plotW && (plotW->availableChannelCount() >= 2) && plotW->currentFftResult().valid;

            const QString curveCsvPath = outDir.filePath(QStringLiteral("m4_hotspot_spectrum.csv"));
            const bool curveCsvOk = plotW && plotW->exportCurrentCsv(curveCsvPath) && QFileInfo(curveCsvPath).size() > 64;

            const QString mxLoadPath  = outDir.filePath(QStringLiteral("m4_rocker_loadcases.mx"));
            const QString inpLoadPath = outDir.filePath(QStringLiteral("m4_joint_loads.inp"));
            const QString csvLoadPath = outDir.filePath(QStringLiteral("m4_joint_loads.csv"));
            QString expErr;
            const bool mxOk  = wb->exportMxStructuralLoadCases(mxLoadPath, crankBodyId, &expErr) && QFileInfo(mxLoadPath).size() > 80;
            const bool inpOk = wb->exportJointLoadsToFile(inpLoadPath, 0, MotionOcc::NativeLoadFormat::AbaqusInp, &expErr) && QFileInfo(inpLoadPath).size() > 40;
            const bool csvOk = wb->exportJointLoadsToFile(csvLoadPath, 0, MotionOcc::NativeLoadFormat::Csv, &expErr) && QFileInfo(csvLoadPath).size() > 80;

            recordCheck(QStringLiteral("08_M4_StateSpaceLinearizationFftAndCrossSoftwareLoadExport"),
                        linOk && ss.valid && fftOk && curveCsvOk && mxOk && inpOk && csvOk,
                        QStringLiteral("stateOrder=%1, fftSamples=%2, exported=[.mx:%3B, .inp:%4B, .csv:%5B]")
                            .arg(ss.A.rows())
                            .arg(plotW ? plotW->currentFftResult().resampledCount : 0)
                            .arg(QFileInfo(mxLoadPath).size())
                            .arg(QFileInfo(inpLoadPath).size())
                            .arg(QFileInfo(csvLoadPath).size()));
        }

        // =====================================================================
        // 09. 二维交互机电液回路原理图构建导出与商用界面零调试文案审计
        // =====================================================================
        {
            // 在独立文档副本上构建完整电液伺服阀控回路拓扑并导出高清回路原理图 PNG，保持多体展示树清爽
            MotionOcc::NativeMotionDocument schemDoc = wb->motionDocument();
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicNodes"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("主油箱")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("nodeType"), QStringLiteral("Tank")},
                    {QStringLiteral("pressureMPa"), 0.1}
                });
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicNodes"), QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("恒压供油源")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("nodeType"), QStringLiteral("PressureSource")},
                    {QStringLiteral("pressureMPa"), 16.0}
                });
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicNodes"), QJsonObject{
                    {QStringLiteral("id"), 2},
                    {QStringLiteral("name"), QStringLiteral("无杆腔容腔 A")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("nodeType"), QStringLiteral("Chamber")},
                    {QStringLiteral("pressureMPa"), 9.5}
                });
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicNodes"), QJsonObject{
                    {QStringLiteral("id"), 3},
                    {QStringLiteral("name"), QStringLiteral("有杆腔容腔 B")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("nodeType"), QStringLiteral("Chamber")},
                    {QStringLiteral("pressureMPa"), 6.5}
                });
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicComponents"), QJsonObject{
                    {QStringLiteral("id"), 0},
                    {QStringLiteral("name"), QStringLiteral("主路安全溢流阀")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("componentType"), QStringLiteral("ReliefValve")},
                    {QStringLiteral("inletNodeId"), 1},
                    {QStringLiteral("outletNodeId"), 0},
                    {QStringLiteral("crackingPressureMPa"), 18.0}
                });
            MxMotionCore::MxNextMotionBridge::upsertEntity(
                schemDoc, QStringLiteral("hydraulicComponents"), QJsonObject{
                    {QStringLiteral("id"), 1},
                    {QStringLiteral("name"), QStringLiteral("高频电液伺服阀")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("componentType"), QStringLiteral("ServoValve")},
                    {QStringLiteral("portPNodeId"), 1},
                    {QStringLiteral("portTNodeId"), 0},
                    {QStringLiteral("portANodeId"), 2},
                    {QStringLiteral("portBNodeId"), 3}
                });

            MotionOcc::MultiphysicsSchematicDialog::Callbacks cbs;
            MotionOcc::MultiphysicsSchematicDialog schemDlg(
                schemDoc, wb->lastSolvedResult(), 0, std::move(cbs), &window);
            const QString schemPng = outDir.filePath(QStringLiteral("m4_multiphysics_schematic.png"));
            const bool schemOk = schemDlg.exportPng(schemPng) && QFileInfo(schemPng).size() > 1024;

            recordCheck(QStringLiteral("09_M4_MultiphysicsSchematicExport"),
                        schemOk,
                        QStringLiteral("schematicPngBytes=%1").arg(QFileInfo(schemPng).size()));
        }

        // =====================================================================
        // 10. 前后处理大一统 D3D11 20 物理量动应力变形云图 + 三维弹簧/运动副/轨迹 + 同步曲线 2560x1600 高清截图
        // =====================================================================
        {
            wb->setContourQuantity(MxMotionCore::FlexDynamicQuantity::VonMisesStress);
            wb->setContourColormap(MxRender::ContourColormapKind::CaeRainbow, true);
            const double visualScale = std::round(std::clamp(14.0 / std::max(0.01, observedPeakDispMm), 2.0, 200.0));
            wb->setDeformationScale(visualScale);
            wb->jumpToPeakFlexHotspotFrame();
            wb->openAnimationAndContourPanel(false);
            wb->showCurvePlotDock(false); // 底部停靠同步红线游标时程曲线窗
            window.switchToPage(QStringLiteral("运动结果"));

            // 10A. 浅色商用主题整窗 2560x1600 合成截图
            window.switchUiTheme(0);
            window.setSectionEnabled(false);
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            wb->syncViewportSymbolsAndPostFrame();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage vpGpuImg = window.primaryViewport()->grabFramebufferImage();
            const int vpColorBuckets = countDistinctRgbBuckets(vpGpuImg);

            const QImage lightShot = window.captureCompositeScreenshot();
            const QString lightPath = outDir.filePath(QStringLiteral("m4_unified_flex_stress_contour_light.png"));
            const bool savedLight = !lightShot.isNull() && lightShot.save(lightPath);

            // 10B. 深色商用主题 + FFT 频谱窗 + 放大弹性变形云图 2560x1600 合成截图
            window.switchUiTheme(1);
            wb->showCurvePlotDock(true);
            wb->setContourColormap(MxRender::ContourColormapKind::Turbo, false);
            wb->syncViewportSymbolsAndPostFrame();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage darkShot = window.captureCompositeScreenshot();
            const QString darkPath = outDir.filePath(QStringLiteral("m4_unified_flex_spectrum_dark.png"));
            const bool savedDark = !darkShot.isNull() && darkShot.save(darkPath);

            const bool exact2560 = (lightShot.size() == QSize(2560, 1600)) &&
                                   (darkShot.size()  == QSize(2560, 1600));

            recordCheck(QStringLiteral("10_M4_UnifiedD3D11ContourAnimationAnd2560x1600Screenshots"),
                        savedLight && savedDark && exact2560 && vpColorBuckets >= 65,
                        QStringLiteral("vpColorBuckets=%1, saved Light(%2x%3) & Dark(%4x%5)")
                            .arg(vpColorBuckets)
                            .arg(lightShot.width()).arg(lightShot.height())
                            .arg(darkShot.width()).arg(darkShot.height()));
        }

        reportLines.push_back(QStringLiteral("SUMMARY: pass=%1 fail=%2").arg(passCount).arg(failCount));
        QFile repFile(outDir.filePath(QStringLiteral("m4_motion_smoke_report.txt")));
        if (repFile.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            QTextStream ts(&repFile);
            ts.setCodec("UTF-8");
            for (const QString& l : reportLines)
                ts << l << "\n";
        }

        return (failCount == 0) ? 0 : 1;
    }
}
