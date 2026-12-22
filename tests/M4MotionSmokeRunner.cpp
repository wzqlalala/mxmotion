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

#include <DockManager.h>
#include <DockWidget.h>
#include "RenderBgfx/MxBgfxContext.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"

#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QToolButton>
#include <QLabel>
#include <QDir>
#include <QListWidget>
#include <QMouseEvent>
#include <QTreeWidget>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QMatrix4x4>
#include <QSet>
#include <QTextStream>
#include <QTimer>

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

        // 锁定 2560x1600 整窗物理像素画布，并记录启动默认相机投影与底部消息/曲线双停靠窗常驻状态
        window.setSnapshotCanvasSize(2560, 1600);
        const bool startupDefaultOrtho = window.isCameraOrthographic() &&
                                         window.primaryViewport() &&
                                         window.primaryViewport()->camera().isOrthographic();
        const bool startupBottomDocksOpen = window.logDock() && !window.logDock()->isClosed() &&
                                            window.motionWorkbench() && window.motionWorkbench()->plotDock() &&
                                            !window.motionWorkbench()->plotDock()->isClosed();

        QStringList reportLines;
        int passCount = 0;
        int failCount = 0;

        QTimer modalGuard;
        QObject::connect(&modalGuard, &QTimer::timeout, &window, [&reportLines] {
            if (QWidget* mw = QApplication::activeModalWidget())
            {
                if (mw->property("mxAsyncProgressDialog").toBool())
                    return;
                reportLines.push_back(QStringLiteral("[MODAL_AUTO_DISMISSED] %1 (%2)")
                    .arg(mw->windowTitle(), mw->metaObject()->className()));
                mw->close();
            }
        });
        modalGuard.start(50);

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
            window.workspaceSession().clearAllMeshesDirect();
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

        // =====================================================================
        // 11. 默认正交投影、正交/透视无损切换与模型大幅缩小防几何边线穿透像素级回归校验
        // =====================================================================
        {
            window.switchUiTheme(0);
            window.setCameraOrthographic(false);
            const bool switchedToPersp = !window.isCameraOrthographic() &&
                                         !window.primaryViewport()->camera().isOrthographic();
            window.setCameraOrthographic(true);
            const bool switchedBackOrtho = window.isCameraOrthographic() &&
                                           window.primaryViewport()->camera().isOrthographic();

            // 构建薄壁遮挡测试体：前方 1.8mm 浅亮薄挡板 (Y = -2.0 .. -0.2)，紧贴其后方密集深色筋条阵列 (Y = +0.4 .. +14.4)
            // 将相机从前视图大幅拉远缩小 12 倍，检验背面与内腔密集几何边线是否零穿透（正交 + 透视双模式像素与拾取双重断言）
            if (wb)
                wb->clearModel(1);
            window.postRenderState().clearPostResults();
            window.assemblyDocument().clear();
            window.workspaceSession().clearAllMeshesDirect();

            QMatrix4x4 trShield;
            trShield.translate(0.0f, -1.1f, -60.0f);
            const uint32_t shieldNode = window.createParametricPrimitive(
                MxGeo::PrimitiveKind::Box, 120.0, 1.8, 120.0, trShield, QStringLiteral("前端薄壁遮挡板"));
            if (auto* sn = window.assemblyDocument().mutableNode(shieldNode))
                sn->colorOverride = QColor(232, 238, 246); // 高亮浅银白正面

            for (int r = -4; r <= 4; ++r)
            {
                QMatrix4x4 trRib;
                trRib.translate(static_cast<float>(r * 10), 7.5f, -55.0f);
                const uint32_t ribNode = window.createParametricPrimitive(
                    MxGeo::PrimitiveKind::Box, 4.0, 14.0, 110.0, trRib, QStringLiteral("后方密集内筋_%1").arg(r));
                if (auto* rn = window.assemblyDocument().mutableNode(ribNode))
                    rn->colorOverride = QColor(180, 195, 215);
            }
            window.sceneSelection().selectedHits.clear();
            window.sceneSelection().hoveredHit = MxGeo::SmartPickHit{};

            auto* vp = window.primaryViewport();
            vp->renderSettings().displayMode = MxRender::DisplayMode::ShadedWithEdges;
            vp->renderSettings().showGroundGrid = false;

            auto countCenterDarkBleedPixels = [&](bool orthoMode, bool& outPickFrontOnly) -> int {
                window.setCameraOrthographic(orthoMode);
                vp->setStandardView(MxRender::StandardView::Front);
                vp->fitAll();
                // 大幅拉远 10 倍使整个 120mm 薄板在 1980x1000 视口中缩小为约 85x85 像素的小方块
                vp->camera().setDistance(vp->camera().distance() * 10.0f);
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();

                const QImage img = vp->grabFramebufferImage();
                if (img.isNull())
                {
                    outPickFrontOnly = false;
                    return 999;
                }
                const int cx = img.width() / 2;
                const int cy = img.height() / 2;
                int darkBleedCount = 0;
                for (int dy = -12; dy <= 12; ++dy)
                {
                    for (int dx = -12; dx <= 12; ++dx)
                    {
                        const QColor c = img.pixelColor(std::clamp(cx + dx, 0, img.width() - 1),
                                                        std::clamp(cy + dy, 0, img.height() - 1));
                        const int luma = (c.red() * 299 + c.green() * 587 + c.blue() * 114) / 1000;
                        // 正常正面受光亮度 > 165；若背面边线穿透则会出现 < 125 的深灰/黑线条像素
                        if (luma < 125)
                            ++darkBleedCount;
                    }
                }

                const auto pickHit = MxRender::MxBgfxContext::instance().pickAtPixel(
                    window.assemblyDocument(), vp->camera(), vp->renderSettings(),
                    MxRender::PickFilterMode::SmartAll,
                    vp->width() / 2, vp->height() / 2, vp->width(), vp->height());
                outPickFrontOnly = pickHit.isValid() &&
                                   (pickHit.instanceNodeId == shieldNode) &&
                                   (pickHit.topoKind == MxGeo::TopoKind::Face);
                return darkBleedCount;
            };

            bool pickOrthoOk = false;
            bool pickPerspOk = false;
            const int bleedOrtho = countCenterDarkBleedPixels(true,  pickOrthoOk);
            const int bleedPersp = countCenterDarkBleedPixels(false, pickPerspOk);

            // 恢复默认正交投影并导出标杆行星齿轮箱总成大幅缩小视图 2560x1600 截图供视觉复核
            window.setCameraOrthographic(true);
            window.loadPlanetaryShowcase();
            vp->setStandardView(MxRender::StandardView::Isometric);
            vp->fitAll();
            vp->camera().setDistance(vp->camera().distance() * 6.5f);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage zoomOutShot = window.captureCompositeScreenshot();
            const QString zoomOutPath = outDir.filePath(QStringLiteral("m4_planetary_zoomed_out_ortho.png"));
            const bool savedZoomOut = !zoomOutShot.isNull() && zoomOutShot.save(zoomOutPath);

            recordCheck(QStringLiteral("11_M4_DefaultOrthoToggleAndZoomOutZeroEdgeBleedThrough"),
                        startupDefaultOrtho && switchedToPersp && switchedBackOrtho &&
                        (bleedOrtho == 0) && (bleedPersp == 0) && pickOrthoOk && pickPerspOk && savedZoomOut,
                        QStringLiteral("defaultOrtho=%1, toggleOk=%2, bleedPixels(ortho=%3, persp=%4), frontPick(ortho=%5, persp=%6)")
                            .arg(startupDefaultOrtho ? 1 : 0)
                            .arg((switchedToPersp && switchedBackOrtho) ? 1 : 0)
                            .arg(bleedOrtho).arg(bleedPersp)
                            .arg(pickOrthoOk ? 1 : 0).arg(pickPerspOk ? 1 : 0));
        }

        // =====================================================================
        // 12. 顶栏左右角明暗主题底色一致性、底部消息与曲线窗常驻、全分类模型树与视口真实鼠标点击画圆校验
        // =====================================================================
        {
            // 12A. 校验深色与浅色主题下顶栏左角 (x=8, y=42)、中段页签栏与右角 (x=2540, y=42) 底色严格一致且随主题切换
            window.switchUiTheme(1); // 深色主题
            QApplication::processEvents();
            const QImage darkWinImg = window.captureCompositeScreenshot();
            const QColor darkTopLeft  = darkWinImg.pixelColor(6, 40);
            const QColor darkTopRight = darkWinImg.pixelColor(2548, 40);
            const int darkLeftLuma  = (darkTopLeft.red() * 299 + darkTopLeft.green() * 587 + darkTopLeft.blue() * 114) / 1000;
            const int darkRightLuma = (darkTopRight.red() * 299 + darkTopRight.green() * 587 + darkTopRight.blue() * 114) / 1000;
            int maxDarkActiveTabBgLuma = 0;
            if (window.dockManager())
            {
                for (QWidget* w : window.dockManager()->findChildren<QWidget*>())
                {
                    if (w->inherits("ads::CDockWidgetTab") && w->isVisible() && w->property("activeTab").toBool() && w->width() > 24)
                    {
                        const QPoint pt = w->mapTo(&window, QPoint(w->width() / 2, 3));
                        if (pt.x() >= 0 && pt.x() < darkWinImg.width() && pt.y() >= 0 && pt.y() < darkWinImg.height())
                        {
                            const QColor tc = darkWinImg.pixelColor(pt);
                            const int tl = (tc.red() * 299 + tc.green() * 587 + tc.blue() * 114) / 1000;
                            maxDarkActiveTabBgLuma = std::max(maxDarkActiveTabBgLuma, tl);
                        }
                    }
                }
            }
            const bool darkTopBarConsistent = (darkLeftLuma < 70) && (darkRightLuma < 70) &&
                                              (std::abs(darkLeftLuma - darkRightLuma) <= 8) &&
                                              (maxDarkActiveTabBgLuma > 0 && maxDarkActiveTabBgLuma < 75);

            window.switchUiTheme(0); // 切回浅色主题
            QApplication::processEvents();
            const QImage lightWinImg = window.captureCompositeScreenshot();
            const QColor lightTopLeft  = lightWinImg.pixelColor(6, 40);
            const QColor lightTopRight = lightWinImg.pixelColor(2548, 40);
            const int lightLeftLuma  = (lightTopLeft.red() * 299 + lightTopLeft.green() * 587 + lightTopLeft.blue() * 114) / 1000;
            const int lightRightLuma = (lightTopRight.red() * 299 + lightTopRight.green() * 587 + lightTopRight.blue() * 114) / 1000;
            const bool lightTopBarConsistent = (lightLeftLuma > 235) && (lightRightLuma > 235) &&
                                               (std::abs(lightLeftLuma - lightRightLuma) <= 8);

            // 12B. 恢复标准工作台布局，校验底部“信息输出”与“响应曲线”双停靠窗处于展开可见态，且模型树包含完整 11 大分类
            window.applyWorkspaceLayoutPreset(0);
            QApplication::processEvents();
            const bool docksVisible = startupBottomDocksOpen &&
                                      window.logDock() && !window.logDock()->isClosed() &&
                                      wb && wb->plotDock() && !wb->plotDock()->isClosed();

            int topTreeFolders = 0;
            if (auto* treeW = window.assemblyTreeWidget())
            {
                if (treeW->topLevelItemCount() > 0 && treeW->topLevelItem(0))
                    topTreeFolders = treeW->topLevelItem(0)->childCount();
            }

            // 12C. 进入二维草图 -> 激活“圆”工具 -> 向三维视口投递真实鼠标点击圆心、移动预览、二次点击确认半径事件！
            window.assemblyDocument().clear();
            window.switchToPage(QStringLiteral("草图"));
            auto* sk = window.createNew2DSketch(0, true);
            auto* vp = window.primaryViewport();
            if (sk && vp)
            {
                const auto& pl = sk->sketchPlane();
                MxGeo::BBox3D skBox;
                skBox.expand(pl.toWorld(QVector2D(-120.0f, -120.0f)) - pl.normal * 10.0f);
                skBox.expand(pl.toWorld(QVector2D( 120.0f,  120.0f)) + pl.normal * 10.0f);
                vp->camera().fitBounds(skBox);
            }
            window.activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawCircle, false);
            window.openInteractiveSketchPanel();
            QApplication::processEvents();

            int drawnCircleCount = 0;
            double drawnRadiusMm = 0.0;
            if (vp && window.activeSketch())
            {
                const QPoint centerPt(vp->width() / 2, vp->height() / 2);
                const QPoint rimPt(centerPt.x() + 140, centerPt.y() - 40);

                // 第 1 次点击：确定圆心
                QMouseEvent press1(QEvent::MouseButtonPress, centerPt, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &press1);
                QMouseEvent rel1(QEvent::MouseButtonRelease, centerPt, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &rel1);

                // 移动鼠标：触发动态橡皮筋圆环实时预览
                QMouseEvent moveRim(QEvent::MouseMove, rimPt, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &moveRim);

                // 第 2 次点击：提交生成真实二维草图圆图元
                QMouseEvent press2(QEvent::MouseButtonPress, rimPt, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &press2);
                QMouseEvent rel2(QEvent::MouseButtonRelease, rimPt, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &rel2);
                QApplication::processEvents();

                for (const auto& ent : window.activeSketch()->solver().entities())
                {
                    if (ent.kind == MxGcs::SketchEntityKind::Circle2D)
                    {
                        ++drawnCircleCount;
                        drawnRadiusMm = window.activeSketch()->solver().getCircleRadius(ent.id);
                    }
                }
            }

            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage vpSketchImg = vp ? vp->grabFramebufferImage() : QImage();
            int cobaltCirclePixels = 0;
            if (!vpSketchImg.isNull())
            {
                const int cx = vpSketchImg.width() / 2;
                const int cy = vpSketchImg.height() / 2;
                const int rxMin = std::max(0, cx - 260), rxMax = std::min(vpSketchImg.width() - 1, cx + 260);
                const int ryMin = std::max(0, cy - 260), ryMax = std::min(vpSketchImg.height() - 1, cy + 260);
                for (int py = ryMin; py <= ryMax; ++py)
                {
                    for (int px = rxMin; px <= rxMax; ++px)
                    {
                        const QColor c = vpSketchImg.pixelColor(px, py);
                        // 欠约束圆弧为高对比工程钴蓝 rgb(0, 92, 208)，与冰蓝天空底色色差显著 (blue - red > 90)
                        if ((c.blue() - c.red()) > 90 && c.red() < 110)
                            ++cobaltCirclePixels;
                    }
                }
            }
            const QImage sketchShot = window.captureCompositeScreenshot();
            const QString sketchShotPath = outDir.filePath(QStringLiteral("m4_interactive_sketch_circle_light.png"));
            const bool savedSketchShot = !sketchShot.isNull() && sketchShot.save(sketchShotPath);

            recordCheck(QStringLiteral("12_M4_InteractiveSketchMouseCircleDocksAndTopBarTheme"),
                        darkTopBarConsistent && lightTopBarConsistent && docksVisible &&
                        (topTreeFolders >= 11) && (drawnCircleCount == 1) && (drawnRadiusMm > 8.0) &&
                        (cobaltCirclePixels >= 400) && savedSketchShot,
                        QStringLiteral("topBarTheme(dark=%1/%2 tabMax=%3, light=%4/%5), docksOpen=%6, treeFolders=%7, mouseCircles=%8(R=%9mm, vpCirclePx=%10)")
                            .arg(darkLeftLuma).arg(darkRightLuma).arg(maxDarkActiveTabBgLuma)
                            .arg(lightLeftLuma).arg(lightRightLuma)
                            .arg(docksVisible ? 1 : 0)
                            .arg(topTreeFolders)
                            .arg(drawnCircleCount)
                            .arg(drawnRadiusMm, 0, 'f', 2)
                            .arg(cobaltCirclePixels));
        }

        // =====================================================================
        // 13. 模块化独立工作台解耦架构校验 & 1:1 原版 mMotionBodyPanel / mMotionJointPanel 高分屏截图回归
        // =====================================================================
        {
            window.exitActiveSketch();
            window.unEditInfoWindow();
            window.switchUiTheme(0);
            window.loadPlanetaryShowcase();

            const auto& plug = window.pluginSummary();
            const bool allFourModularWorkbenches =
                plug.moduleIds.contains(QStringLiteral("MxSim.Geometry.Workbench")) &&
                plug.moduleIds.contains(QStringLiteral("MxSim.Sketch.Workbench")) &&
                plug.moduleIds.contains(QStringLiteral("MxSim.Mesh.Workbench")) &&
                plug.moduleIds.contains(QStringLiteral("MxSim.Motion.Unified"));

            const int nBodies = wb ? wb->createBodiesOneKey(true) : 0;
            const int nJoints = wb ? wb->createCoaxialJointsOneKey(QStringLiteral("Revolute")) : 0;

            // 13A. 打开 1:1 还原的“创建/编辑运动体”参数面板，校验 mPanelBase 继承、部件分配多选列表、双色三维面高亮、自动计算惯量与初速度分组
            int targetBodyId = 0;
            if (wb)
            {
                for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
                {
                    const auto bo = bv.toObject();
                    if (!bo.value(QStringLiteral("isFixed")).toBool(false))
                    {
                        targetBodyId = bo.value(QStringLiteral("id")).toInt(0);
                        break;
                    }
                }
            }
            window.switchToPage(QStringLiteral("体定义"));
            if (wb)
                wb->openBodyEditorPanel(targetBodyId);
            QApplication::processEvents();

            QWidget* bodyPanel = window.mainWidget();
            const bool isMPanelBase = bodyPanel && bodyPanel->inherits("MechMainWindow::mPanelBase") &&
                                      (bodyPanel->objectName() == QLatin1String("mMotionBodyPanel"));
            auto* partWidget = bodyPanel ? bodyPanel->findChild<MxUi::MxPartAssignmentWidget*>(QStringLiteral("mxPartAssignmentWidget")) : nullptr;
            auto* massCombo  = bodyPanel ? bodyPanel->findChild<QComboBox*>(QStringLiteral("mxBodyMassOptionCombo")) : nullptr;
            auto* comPicker  = bodyPanel ? bodyPanel->findChild<MxUi::MxPointPickerWidget*>(QStringLiteral("mxBodyComPicker")) : nullptr;
            auto* toggleFlex = bodyPanel ? bodyPanel->findChild<QWidget*>(QStringLiteral("mxBodyToggleRigidFlexBtn")) : nullptr;

            // 选中列表第 1 个部件触发“已分配珊瑚红 + 当前选中亮青色”双色三维表面高亮
            int assignedPartCount = 0;
            if (partWidget && partWidget->listWidget() && partWidget->listWidget()->count() > 0)
            {
                assignedPartCount = partWidget->listWidget()->count();
                partWidget->listWidget()->setCurrentRow(0);
                QApplication::processEvents();
            }
            const int highlightedPartSurfaces = static_cast<int>(window.sceneSelection().partSurfaceHighlights.size());
            window.primaryViewport()->setStandardView(MxRender::StandardView::Isometric);
            window.primaryViewport()->fitAll();
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            const QImage bodyPanelShot = window.captureCompositeScreenshot();
            const QString bodyPanelPath = outDir.filePath(QStringLiteral("m4_authentic_motion_body_panel_2560x1600.png"));
            const bool savedBodyShot = !bodyPanelShot.isNull() && bodyPanelShot.save(bodyPanelPath);

            // 13B. 打开 1:1 还原的“创建/编辑运动副”参数面板，校验 17 类运动副与几何约束及圆心点/方向复合拾取器
            window.switchToPage(QStringLiteral("运动副与约束"));
            if (wb && nJoints > 0)
                wb->openJointEditorPanel(0);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();

            QWidget* jointPanel = window.mainWidget();
            auto* jtCombo = jointPanel ? jointPanel->findChild<QComboBox*>(QStringLiteral("mxJointTypeCombo")) : nullptr;
            const bool jointPanelAuthentic = jointPanel &&
                                             jointPanel->inherits("MechMainWindow::mPanelBase") &&
                                             (jointPanel->objectName() == QLatin1String("mMotionJointPanel")) &&
                                             jtCombo && (jtCombo->count() == 17);

            const QImage jointPanelShot = window.captureCompositeScreenshot();
            const QString jointPanelPath = outDir.filePath(QStringLiteral("m4_authentic_motion_joint_panel_2560x1600.png"));
            const bool savedJointShot = !jointPanelShot.isNull() && jointPanelShot.save(jointPanelPath);

            recordCheck(QStringLiteral("13_M4_ModularWorkbenchesAndAuthenticMotionPanels_2560x1600"),
                        allFourModularWorkbenches && (nBodies >= 2) && isMPanelBase &&
                        partWidget && massCombo && (massCombo->currentIndex() == 0) &&
                        comPicker && toggleFlex && (assignedPartCount >= 1) &&
                        (highlightedPartSurfaces >= 1) && jointPanelAuthentic &&
                        savedBodyShot && savedJointShot &&
                        (bodyPanelShot.size() == QSize(2560, 1600)) &&
                        (jointPanelShot.size() == QSize(2560, 1600)),
                        QStringLiteral("workbenches=%1, mMotionBodyPanel(mPanelBase=%2, parts=%3, surfaceHighlights=%4, defaultAutoMass=%5), mMotionJointPanel(17Types=%6)")
                            .arg(plug.moduleIds.size())
                            .arg(isMPanelBase ? 1 : 0)
                            .arg(assignedPartCount)
                            .arg(highlightedPartSurfaces)
                            .arg((massCombo && massCombo->currentIndex() == 0) ? 1 : 0)
                            .arg(jtCombo ? jtCombo->count() : 0));

            window.unEditInfoWindow();
        }

        // =====================================================================
        // 14. 刚转柔即时体网格剖分与树点击网格显示、机电液 9 大面板全参数即时生效、多体无通用确认栏及模型树单双击回归
        // =====================================================================
        {
            window.workspaceSession().clearAllMeshesDirect();
            auto* vp = window.primaryViewport();
            auto* treeW = window.assemblyTreeWidget();

            auto hasHiddenCommitBar = [](QWidget* hostPanel) -> bool {
                if (!hostPanel) return false;
                auto* bar = hostPanel->findChild<QWidget*>(QStringLiteral("mxActionPanelCommitBar"));
                return bar && bar->isHidden();
            };

            // 14A. 打开活动运动体面板（校验无通用确定/应用/取消栏）-> 点击“切换为柔性体…” -> 校验立即生成四面体网格并显示
            int flexTargetBodyId = 0;
            int fixedHousingBodyId = -1;
            for (const auto& bv : wb->motionDocument().collection(QStringLiteral("bodies")))
            {
                const auto bo = bv.toObject();
                if (bo.value(QStringLiteral("isFixed")).toBool(false))
                    fixedHousingBodyId = bo.value(QStringLiteral("id")).toInt(-1);
                else if (flexTargetBodyId == 0)
                    flexTargetBodyId = bo.value(QStringLiteral("id")).toInt(0);
            }
            if (flexTargetBodyId > 0 && fixedHousingBodyId >= 0)
            {
                auto& md = wb->motionDocument();
                MxMotionCore::MxNextMotionBridge::upsertEntity(md, QStringLiteral("joints"), QJsonObject{
                    {QStringLiteral("id"), MxMotionCore::MxNextMotionBridge::allocateEntityId(md, QStringLiteral("joints"))},
                    {QStringLiteral("name"), QStringLiteral("太阳轮主轴承旋转副")},
                    {QStringLiteral("enabled"), true},
                    {QStringLiteral("jointType"), QStringLiteral("Revolute")},
                    {QStringLiteral("actionBodyId"), flexTargetBodyId},
                    {QStringLiteral("baseBodyId"), fixedHousingBodyId},
                    {QStringLiteral("origin"), makeVec3(0.0, 0.0, -14.0)},
                    {QStringLiteral("axis"), makeVec3(0.0, 0.0, 1.0)}
                });
            }
            wb->openBodyEditorPanel(flexTargetBodyId);
            QApplication::processEvents();
            QWidget* bodyPanelNow = window.mainWidget();
            const bool bodyNoCommitBar = hasHiddenCommitBar(bodyPanelNow);
            if (auto* btnToFlex = bodyPanelNow ? bodyPanelNow->findChild<QPushButton*>(QStringLiteral("mxBodyToggleRigidFlexBtn")) : nullptr)
                btnToFlex->click();
            QApplication::processEvents();

            std::size_t convertedTetCount = 0;
            for (const auto& kv : window.instanceMeshes())
                convertedTetCount += kv.second.tets.size();
            for (const auto& kv : window.prototypeMeshes())
                convertedTetCount += kv.second.tets.size();
            const bool meshGeneratedOnConvert = (convertedTetCount >= 20) && vp && vp->renderSettings().showFiniteElementMesh;

            // 收起面板并临时关闭网格显示，模拟用户在模型树“单击”柔性体节点 -> 校验自动恢复显示有限元网格并打开专属按钮面板
            window.unEditInfoWindow();
            if (vp) vp->renderSettings().showFiniteElementMesh = false;

            std::function<QTreeWidgetItem*(QTreeWidgetItem*, const QString&)> findMotionTreeItem =
                [&](QTreeWidgetItem* cur, const QString& targetCol) -> QTreeWidgetItem* {
                if (!cur) return nullptr;
                if (cur->data(0, MxMotionUi::kMotionTreeCollectionRole).toString() == targetCol)
                    return cur;
                for (int i = 0; i < cur->childCount(); ++i)
                    if (auto* f = findMotionTreeItem(cur->child(i), targetCol)) return f;
                return nullptr;
            };

            QTreeWidgetItem* flexTreeItem = (treeW && treeW->topLevelItemCount() > 0)
                ? findMotionTreeItem(treeW->topLevelItem(0), QStringLiteral("autoFlexBodies"))
                : nullptr;
            if (treeW && flexTreeItem)
            {
                treeW->setCurrentItem(flexTreeItem);
                QApplication::processEvents();
                // 再次关闭面板并隐藏网格后重复单击同一已选中的柔性体节点，验证重复单击已选节点同样能重新唤起网格与面板
                window.unEditInfoWindow();
                if (vp) vp->renderSettings().showFiniteElementMesh = false;
                flexTreeItem = findMotionTreeItem(treeW->topLevelItem(0), QStringLiteral("autoFlexBodies"));
                if (flexTreeItem)
                {
                    QMetaObject::invokeMethod(treeW, "itemClicked", Qt::DirectConnection,
                                              Q_ARG(QTreeWidgetItem*, flexTreeItem), Q_ARG(int, 0));
                    QApplication::processEvents();
                }
            }

            QWidget* flexPanelNow = window.mainWidget();
            const bool flexTreeClickShowsMesh = (flexTreeItem != nullptr) &&
                                                vp && vp->renderSettings().showFiniteElementMesh &&
                                                flexPanelNow &&
                                                (flexPanelNow->objectName() == QLatin1String("mMotionAutoFlexPanel")) &&
                                                hasHiddenCommitBar(flexPanelNow) &&
                                                (flexPanelNow->findChild<QWidget*>(QStringLiteral("mxAutoFlexActionRow")) != nullptr);

            // 缩放定位至该柔性体部件以便在 2560x1600 截图中清晰审视四面体体网格线与自动柔性体面板
            if (vp)
            {
                MxGeo::BBox3D flexBox;
                for (int pid : wb->motionDocument().bodyPartBindings.value(flexTargetBodyId))
                {
                    if (pid <= 0) continue;
                    const auto* nd = window.assemblyDocument().node(static_cast<uint32_t>(pid));
                    const auto* pr = nd ? window.assemblyDocument().prototype(nd->protoId) : nullptr;
                    if (nd && pr && pr->localBounds.isValid())
                        flexBox.expandBox(pr->localBounds, window.assemblyDocument().effectiveWorldMatrix(nd->nodeId, 0.0f));
                }
                vp->setStandardView(MxRender::StandardView::Isometric);
                if (flexBox.isValid())
                    vp->camera().fitBounds(flexBox);
                else
                    vp->fitAll();
            }
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage flexMeshShot = window.captureCompositeScreenshot();
            const QString flexMeshShotPath = outDir.filePath(QStringLiteral("m4_rigid_to_flex_tree_mesh_2560x1600.png"));
            const bool savedFlexMeshShot = !flexMeshShot.isNull() && flexMeshShot.save(flexMeshShotPath);

            // 双击柔性体树节点 -> 校验触发固有模态振型检查器
            bool flexDoubleClickModalOk = false;
            flexTreeItem = (treeW && treeW->topLevelItemCount() > 0)
                ? findMotionTreeItem(treeW->topLevelItem(0), QStringLiteral("autoFlexBodies"))
                : nullptr;
            if (treeW && flexTreeItem)
            {
                QMetaObject::invokeMethod(treeW, "itemDoubleClicked", Qt::DirectConnection,
                                          Q_ARG(QTreeWidgetItem*, flexTreeItem), Q_ARG(int, 0));
                QApplication::processEvents();
                flexDoubleClickModalOk = window.postRenderState().legendHud.visible &&
                                         window.postRenderState().legendHud.quantityTitle.contains(QStringLiteral("固有模态振型"));
            }

            // 14B. 机电液 9 大元件 + 油液物性面板全参数完整性与无确认栏即时写回校验
            struct MpExpect { const char* col; const char* sub; int minInputs; };
            static const MpExpect kMpSpecs[] = {
                {"hydraulicCylinders",  "",               13},
                {"hydraulicMotors",     "",               11},
                {"hydraulicNodes",      "PressureSource",  3},
                {"hydraulicComponents", "ServoValve",      9},
                {"electricMotors",      "",               13},
                {"powerSupplies",       "",                7},
                {"inverters",           "",                9},
                {"ehaActuators",        "",               18},
                {"emaActuators",        "",               14}
            };

            bool allMpPanelsRichAndNoCommitBar = true;
            int minObservedMpControls = 999;
            QStringList mpDetails;
            bool pressureFormula=false;
            int hydCylId = -1;
            int ehaId = -1;
            for (const auto& sp : kMpSpecs)
            {
                const QString col = QString::fromLatin1(sp.col);
                const int eid = wb->createDefaultEntity(col, QString::fromLatin1(sp.sub), true);
                if (col == QLatin1String("hydraulicCylinders")) hydCylId = eid;
                if (col == QLatin1String("ehaActuators"))       ehaId = eid;
                QApplication::processEvents();

                QWidget* mpPanel = window.mainWidget();
                const int nCalc  = mpPanel ? mpPanel->findChildren<MxFunctions::mCalcLineEdit*>().size() : 0;
                const int nCombo = mpPanel ? mpPanel->findChildren<QComboBox*>().size() : 0;
                // 支持模型变量的指令保留完整原式。仅把有对应函数编辑入口的专用输入框计入。
                int nFunctions=0;
                if(mpPanel) for(auto* field:mpPanel->findChildren<QLineEdit*>()) {
                    if(!field->objectName().startsWith("mxMpExpr_") ||
                       qobject_cast<MxFunctions::mCalcLineEdit*>(field)) continue;
                    const auto name=field->objectName().mid(QString("mxMpExpr_").size());
                    auto* button=mpPanel->findChild<QToolButton*>("mxMpFunction_"+name);
                    if(!button || !button->isEnabled() || !field->isEnabled()) continue;
                    ++nFunctions;
                    if(name=="pressureExpression" && col=="hydraulicNodes") {
                        auto* label=field->parentWidget()->findChild<QLabel*>("mxCommandUnit");
                        const QString original=field->text();
                        const QString formula="21[MPa]+0.2[MPa/s]*t";
                        field->setText(formula);
                        QMetaObject::invokeMethod(field,"editingFinished",Qt::DirectConnection);
                        const auto actual=wb->motionDocument().entity(col,eid);
                        pressureFormula=label && label->text()=="MPa" && actual[name]==formula &&
                            actual["pressureTableX"].toArray().isEmpty();
                        field->setText(original);
                        QMetaObject::invokeMethod(field,"editingFinished",Qt::DirectConnection);
                    }
                }
                const int totalInputs = nCalc + nCombo + nFunctions;
                mpDetails << QString("%1=%2(%3)").arg(col).arg(totalInputs).arg(nFunctions);
                minObservedMpControls = std::min(minObservedMpControls, totalInputs);
                if (!mpPanel || !hasHiddenCommitBar(mpPanel) || totalInputs < sp.minInputs)
                    allMpPanelsRichAndNoCommitBar = false;
            }

            recordCheck(QStringLiteral("14B_M4_PressureCommandUnitsFormulaAndCompleteControlPairs"),
                        pressureFormula,mpDetails.join(", "));
            // 校验机电液即时写回：在液压缸面板修改缸径为 96 mm 并触发 editingFinished，无需点击任何确定按钮即写入文档
            window.switchToPage(QStringLiteral("机电液"));
            wb->openMultiphysicsEntityPanel(QStringLiteral("hydraulicCylinders"), hydCylId);
            QApplication::processEvents();
            bool mpLiveWriteOk = false;
            if (QWidget* cylPanel = window.mainWidget())
            {
                if (auto* boreEd = cylPanel->findChild<MxFunctions::mCalcLineEdit*>(QStringLiteral("mxMpField_pistonDiameter")))
                {
                    boreEd->setValue(96.0);
                    QMetaObject::invokeMethod(boreEd, "editingFinished", Qt::DirectConnection);
                    QApplication::processEvents();
                    const double savedBore = wb->motionDocument().entity(QStringLiteral("hydraulicCylinders"), hydCylId)
                                                 .value(QStringLiteral("pistonDiameter")).toDouble(0.0);
                    mpLiveWriteOk = (std::abs(savedBore - 96.0) < 1.0e-6);
                }
            }
            if (vp) vp->fitAll();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage cylShot = window.captureCompositeScreenshot();
            const bool savedCylShot = !cylShot.isNull() &&
                                      cylShot.save(outDir.filePath(QStringLiteral("m4_multiphysics_hydraulic_cylinder_2560x1600.png")));

            wb->openMultiphysicsEntityPanel(QStringLiteral("ehaActuators"), ehaId);
            QApplication::processEvents();
            MxRender::MxBgfxContext::instance().renderAllViewportsNow();
            const QImage ehaShot = window.captureCompositeScreenshot();
            const bool savedEhaShot = !ehaShot.isNull() &&
                                      ehaShot.save(outDir.filePath(QStringLiteral("m4_multiphysics_eha_panel_2560x1600.png")));

            // 14C. 多体其它核心面板（运动副 / 驱动 / 弹簧 / 力元 / 传感器 / 控制器 / 求解方案）全部无通用确定/应用/取消栏校验
            const int dId = wb->createDefaultEntity(QStringLiteral("drives"), QStringLiteral("Velocity"), true);
            const bool driveNoBar = hasHiddenCommitBar(window.mainWidget());
            const int sId = wb->createDefaultEntity(QStringLiteral("springs"), QStringLiteral("BodyPoint"), true);
            const bool springNoBar = hasHiddenCommitBar(window.mainWidget());
            const int fId = wb->createDefaultEntity(QStringLiteral("vectorForces"), QStringLiteral("Force"), true);
            const bool forceNoBar = hasHiddenCommitBar(window.mainWidget());
            const int senId = wb->createDefaultEntity(QStringLiteral("sensors"), QStringLiteral("BodyVelocity"), true);
            const bool sensorNoBar = hasHiddenCommitBar(window.mainWidget());
            const int scId = wb->createDefaultEntity(QStringLiteral("scenarios"), QStringLiteral("Dynamic"), true);
            const bool scenNoBar = hasHiddenCommitBar(window.mainWidget());
            (void)dId; (void)sId; (void)fId; (void)senId; (void)scId;
            const bool allMotionCoreNoCommitBar = bodyNoCommitBar && driveNoBar && springNoBar && forceNoBar && sensorNoBar && scenNoBar;

            // 14D. 模型树单击分组文件夹切换功能区 + 单击部件节点仅高亮检视（不误弹编辑命令）校验
            bool treeFolderAndPartSingleClickOk = false;
            if (treeW && treeW->topLevelItemCount() > 0)
            {
                if (QTreeWidgetItem* jointFolder = findMotionTreeItem(treeW->topLevelItem(0), QStringLiteral("__folder_joints__")))
                {
                    treeW->setCurrentItem(jointFolder);
                    QApplication::processEvents();
                }
                // 单击第一个叶子部件节点：应回到默认几何属性检视面板并高亮该部件
                QTreeWidgetItem* rootIt = treeW->topLevelItem(0);
                QTreeWidgetItem* partsFolder = (rootIt && rootIt->childCount() > 0) ? rootIt->child(0) : nullptr;
                std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findLeafPart = [&](QTreeWidgetItem* it) -> QTreeWidgetItem* {
                    if (!it) return nullptr;
                    const uint32_t nid = it->data(0, Qt::UserRole + 1).toUInt();
                    const auto* nd = window.assemblyDocument().node(nid);
                    if (nd && !nd->isSubAssembly && nd->protoId != 0)
                        return it;
                    for (int i = 0; i < it->childCount(); ++i)
                        if (auto* f = findLeafPart(it->child(i))) return f;
                    return nullptr;
                };
                if (QTreeWidgetItem* leafPart = findLeafPart(partsFolder))
                {
                    treeW->setCurrentItem(leafPart);
                    QApplication::processEvents();
                    QWidget* curPanel = window.mainWidget();
                    treeFolderAndPartSingleClickOk = !window.sceneSelection().selectedHits.empty() &&
                                                     curPanel && !curPanel->inherits("MxUi::MxActionPanelFrame");
                }
            }

            recordCheck(QStringLiteral("14_M4_RigidToFlexMeshingMultiphysicsPanelsLiveSyncAndTreeClicks_2560x1600"),
                        meshGeneratedOnConvert && flexTreeClickShowsMesh && flexDoubleClickModalOk &&
                        allMpPanelsRichAndNoCommitBar && mpLiveWriteOk && allMotionCoreNoCommitBar &&
                        treeFolderAndPartSingleClickOk && savedFlexMeshShot && savedCylShot && savedEhaShot,
                        QStringLiteral("flexTets=%1, treeFlexMesh=%2, dblClickModal=%3, all9MpRich=%4(minCtrls=%5), mpLiveWrite=%6, noCommitBar=%7, treeSingleClick=%8")
                            .arg(convertedTetCount)
                            .arg(flexTreeClickShowsMesh ? 1 : 0)
                            .arg(flexDoubleClickModalOk ? 1 : 0)
                            .arg(allMpPanelsRichAndNoCommitBar ? 1 : 0)
                            .arg(minObservedMpControls)
                            .arg(mpLiveWriteOk ? 1 : 0)
                            .arg(allMotionCoreNoCommitBar ? 1 : 0)
                            .arg(treeFolderAndPartSingleClickOk ? 1 : 0));

            window.unEditInfoWindow();
        }

        // =========================================================================
        // 15. 小迈全栈工程智能体：几何特征 + 约束草图拉伸 + 四面体网格 + 多体刚柔机电液 + 悬浮/停靠双模式 2560x1600 校验
        // =========================================================================
        {
            window.switchUiTheme(0);
            auto* vp = window.primaryViewport();
            auto* xm = window.xiaoMaiWorkbench();
            auto* te = xm ? xm->toolEngine() : nullptr;

            auto collectVisibleLeafNodeIds = [&window]() -> std::vector<uint32_t> {
                std::vector<uint32_t> ids;
                for (const auto& n : window.assemblyDocument().nodes())
                {
                    if (!n.isSubAssembly && n.protoId != 0 && window.assemblyDocument().isNodeEffectivelyVisible(n.nodeId))
                        ids.push_back(n.nodeId);
                }
                return ids;
            };

            const bool moduleRegistered = window.pluginSummary().moduleIds.contains(QStringLiteral("MxSim.XiaoMai.Agent"));
            const int toolCount = te ? te->toolCount() : 0;

            bool hasGeoDomain = false, hasSketchDomain = false, hasMeshDomain = false, hasMotionDomain = false;
            if (te)
            {
                for (const auto& entry : te->catalog())
                {
                    if (entry.domain == QStringLiteral("几何造型"))     hasGeoDomain = true;
                    if (entry.domain == QStringLiteral("参数草图"))     hasSketchDomain = true;
                    if (entry.domain == QStringLiteral("有限元网格"))   hasMeshDomain = true;
                    if (entry.domain == QStringLiteral("多体与机电液")) hasMotionDomain = true;
                }
            }
            const bool catalogOk = moduleRegistered && (toolCount >= 28) &&
                                   hasGeoDomain && hasSketchDomain && hasMeshDomain && hasMotionDomain;

            // 15A. 悬浮精灵伴侣模式：从空白工作区驱动二维约束草图拉伸 + 三维几何特征造型 + 四面体网格剖分
            bool floatingGeoSketchMeshOk = false;
            bool undoSnapshotOk = false;
            bool savedFloatingShot = false;
            if (xm && te)
            {
                te->executeTool(QStringLiteral("workspace_reset_or_showcase"),
                                QJsonObject{{QStringLiteral("preset"), QStringLiteral("Empty")}});
                window.switchToPage(QStringLiteral("几何"));
                xm->showFloatingCompanion(true, 1);
                QApplication::processEvents();

                const bool floatingVisible = !xm->isDockedMode() && xm->isChatVisible() &&
                                             xm->mascot() && xm->mascot()->isVisible();

                const QString skReply = xm->triggerQuickAction(QStringLiteral("sketch-extrude"));
                const bool sketchExtruded = (window.sketches().size() == 1) &&
                                            (window.assemblyDocument().totalLeafInstanceCount() == 1) &&
                                            skReply.contains(QStringLiteral("草图"));

                const QString geoReply = xm->triggerQuickAction(QStringLiteral("geo-wizard"));
                const auto leavesAfterGeo = collectVisibleLeafNodeIds();
                const bool geoWizardBuilt = (leavesAfterGeo.size() == 2) && geoReply.contains(QStringLiteral("轴承支座"));

                if (leavesAfterGeo.size() == 2)
                {
                    te->executeTool(QStringLiteral("geo_transform_or_appearance"), QJsonObject{
                        {QStringLiteral("nodeId"), static_cast<int>(leavesAfterGeo.back())},
                        {QStringLiteral("translate"), QJsonArray{148.0, 0.0, 0.0}},
                        {QStringLiteral("colorRgb"), QJsonArray{74, 134, 198}}
                    });
                }

                // 离线中文自然语言意图路由直接测试（创建球体特征并自动编号）
                bool nlMutated = false;
                QStringList nlTraces;
                const QString nlReply = te->tryRunLocalPlaybookOrIntent(
                    QStringLiteral("创建一个半径 22 的球体"), false, true, &nlMutated, &nlTraces);
                const auto leavesAfterNl = collectVisibleLeafNodeIds();
                if (leavesAfterNl.size() == 3)
                {
                    te->executeTool(QStringLiteral("geo_transform_or_appearance"), QJsonObject{
                        {QStringLiteral("nodeId"), static_cast<int>(leavesAfterNl.back())},
                        {QStringLiteral("translate"), QJsonArray{-128.0, 0.0, 22.0}},
                        {QStringLiteral("colorRgb"), QJsonArray{92, 164, 132}}
                    });
                }

                const QString meshReply = xm->triggerQuickAction(QStringLiteral("mesh-all"));
                std::size_t totalXmTets = 0;
                for (const auto& kv : window.prototypeMeshes())
                    totalXmTets += kv.second.tets.size();

                floatingGeoSketchMeshOk = floatingVisible && sketchExtruded && geoWizardBuilt &&
                                          nlMutated && !nlReply.isEmpty() &&
                                          (leavesAfterNl.size() == 3) && (totalXmTets > 120) &&
                                          meshReply.contains(QStringLiteral("四面体"));

                if (vp)
                {
                    vp->setStandardView(MxRender::StandardView::Isometric);
                    vp->fitAll();
                    // 将模型略微左移留出右侧悬浮对话卡片清晰展示空间
                    vp->camera().pan(-180.0f, 0.0f, vp->width(), vp->height());
                }
                if (xm->mascot())
                    xm->mascot()->playAction(MxXiaoMai::XiaoMaiAction::WaveHello, MxXiaoMai::XiaoMaiExpression::Wink, 3200);
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                const QImage floatShot = window.captureCompositeScreenshot();
                savedFloatingShot = !floatShot.isNull() &&
                                    (floatShot.width() == 2560) && (floatShot.height() == 1600) &&
                                    floatShot.save(outDir.filePath(QStringLiteral("m4_xiaomai_floating_companion_2560x1600.png")));

                // 校验全工作区原子快照一键撤销（回退刚执行的 mesh-all 网格剖分，保留 3 个可见几何零件）
                QString undoSummary;
                undoSnapshotOk = te->undoLastWorkspaceSnapshot(&undoSummary) &&
                                 !window.workspaceSession().hasAnyMesh() &&
                                 (collectVisibleLeafNodeIds().size() == 3);
            }

            // 15B. 一键无损切换至右侧 QtADS 停靠副驾驶模式：驱动四连杆刚柔模态求解解读 + 行星齿轮箱 CAD->多体 + 机电液元件 + 刚转柔网格 + 全栈体检
            bool dockedMotionWorkflowOk = false;
            bool linkFocusOk = false;
            bool savedDockedShot = false;
            if (xm && te)
            {
                window.switchToPage(QStringLiteral("主页"));
                xm->showDockedCopilot(0);
                QApplication::processEvents();

                const bool dockedVisible = xm->isDockedMode() && xm->isChatVisible() &&
                                           xm->copilotDock() && !xm->copilotDock()->isClosed() &&
                                           (!xm->mascot() || !xm->mascot()->isVisible());

                // 1) 在四连杆基准机构上通过小迈完成建体、铰接、驱动、摇臂刚转柔 6 阶模态频率提取、耦合求解与通道极值排行榜解读
                te->executeTool(QStringLiteral("workspace_reset_or_showcase"),
                                QJsonObject{{QStringLiteral("preset"), QStringLiteral("FourBarLinkage")}});
                te->executeTool(QStringLiteral("motion_auto_build_from_cad"), QJsonObject{
                    {QStringLiteral("groupBySubAssembly"), false},
                    {QStringLiteral("autoCoaxialJoints"),  false}
                });
                te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("joints")},
                    {QStringLiteral("subType"),    QStringLiteral("Revolute")},
                    {QStringLiteral("data"),       QJsonObject{
                        {QStringLiteral("actionBodyId"), 1},
                        {QStringLiteral("baseBodyId"),   0},
                        {QStringLiteral("origin"),       QJsonArray{0.0, 0.0, 12.0}},
                        {QStringLiteral("axis"),         QJsonArray{0.0, 1.0, 0.0}}
                    }}
                });
                te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("joints")},
                    {QStringLiteral("subType"),    QStringLiteral("Revolute")},
                    {QStringLiteral("data"),       QJsonObject{
                        {QStringLiteral("actionBodyId"), 2},
                        {QStringLiteral("baseBodyId"),   0},
                        {QStringLiteral("origin"),       QJsonArray{135.0, 0.0, 12.0}},
                        {QStringLiteral("axis"),         QJsonArray{0.0, 1.0, 0.0}}
                    }}
                });
                te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("drives")},
                    {QStringLiteral("subType"),    QStringLiteral("JointDrive")},
                    {QStringLiteral("data"),       QJsonObject{
                        {QStringLiteral("targetType"),    QStringLiteral("Joint")},
                        {QStringLiteral("targetJointId"), 0},
                        {QStringLiteral("motionType"),    QStringLiteral("Rotation")},
                        {QStringLiteral("controlMode"),   QStringLiteral("Position")},
                        {QStringLiteral("expression"),    QStringLiteral("30.0*(1.0 - cos(6.28318530718*t))")}
                    }}
                });
                te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("springs")},
                    {QStringLiteral("subType"),    QStringLiteral("BodyPoint")},
                    {QStringLiteral("data"),       QJsonObject{
                        {QStringLiteral("bodyIId"),   1},
                        {QStringLiteral("bodyJId"),   2},
                        {QStringLiteral("localI"),    QJsonArray{45.0, 0.0, 12.0}},
                        {QStringLiteral("localJ"),    QJsonArray{135.0, 0.0, 100.0}},
                        {QStringLiteral("stiffness"), 1.5},
                        {QStringLiteral("damping"),   0.08},
                        {QStringLiteral("freeValue"), 126.0}
                    }}
                });
                te->executeTool(QStringLiteral("motion_set_param"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("scenarios")},
                    {QStringLiteral("id"),         0},
                    {QStringLiteral("field"),      QStringLiteral("endTime")},
                    {QStringLiteral("value"),      0.25}
                });
                const QJsonObject fourBarFlex = te->executeTool(QStringLiteral("motion_convert_rigid_to_flex"), QJsonObject{
                    {QStringLiteral("bodyId"),          2},
                    {QStringLiteral("elementSizeMm"),   8.0},
                    {QStringLiteral("modeCount"),       6},
                    {QStringLiteral("extractModesNow"), true}
                });
                const bool fourBarModesExtracted = fourBarFlex.value(QStringLiteral("ok")).toBool() &&
                                                   !fourBarFlex.value(QStringLiteral("data")).toObject().value(QStringLiteral("frequenciesHz")).toArray().isEmpty();
                const QString solveReply  = xm->triggerQuickAction(QStringLiteral("solve"));
                const QString interpReply = xm->triggerQuickAction(QStringLiteral("interpret"));

                // 2) 切换至精密行星齿轮箱总成，通过小迈执行 CAD->多体自动装配、机电液元件创建、刚转柔高密四面体网格预览与全栈体检
                te->executeTool(QStringLiteral("workspace_reset_or_showcase"),
                                QJsonObject{{QStringLiteral("preset"), QStringLiteral("PlanetaryGearbox")}});
                const QString buildReply = xm->triggerQuickAction(QStringLiteral("cad-to-motion"));

                const QJsonObject mpAdd = te->executeTool(QStringLiteral("motion_add_entity"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("hydraulicCylinders")},
                    {QStringLiteral("data"),       QJsonObject{{QStringLiteral("pistonDiameter"), 88.0}}}
                });
                const int addedCylId = mpAdd.value(QStringLiteral("data")).toObject().value(QStringLiteral("id")).toInt(-1);
                const QJsonObject mpGet = te->executeTool(QStringLiteral("motion_get_param"), QJsonObject{
                    {QStringLiteral("collection"), QStringLiteral("hydraulicCylinders")},
                    {QStringLiteral("id"),         addedCylId},
                    {QStringLiteral("field"),      QStringLiteral("pistonDiameter")}
                });
                const bool mpParamVerified = mpAdd.value(QStringLiteral("ok")).toBool() &&
                                             (std::abs(mpGet.value(QStringLiteral("data")).toDouble() - 88.0) < 1.0e-6);

                const QString flexReply = xm->triggerQuickAction(QStringLiteral("rigid-to-flex"));
                const QString diagReply = xm->triggerQuickAction(QStringLiteral("diagnose"));

                QString focusToast;
                linkFocusOk = te->focusEntityByLink(QStringLiteral("flex"), 0, &focusToast);

                dockedMotionWorkflowOk = dockedVisible &&
                                         fourBarModesExtracted &&
                                         buildReply.contains(QStringLiteral("自动生成运动体")) &&
                                         mpParamVerified &&
                                         flexReply.contains(QStringLiteral("柔性体")) &&
                                         (diagReply.contains(QStringLiteral("求解前检查")) || diagReply.contains(QStringLiteral("机电液耦合元件")) || diagReply.contains(QStringLiteral("体检"))) &&
                                         solveReply.contains(QStringLiteral("仿真求解完成")) &&
                                         interpReply.contains(QStringLiteral("关键响应通道极值统计"));

                if (vp)
                {
                    vp->setStandardView(MxRender::StandardView::Isometric);
                    vp->fitAll();
                }
                QApplication::processEvents();
                MxRender::MxBgfxContext::instance().renderAllViewportsNow();
                const QImage dockShot = window.captureCompositeScreenshot();
                savedDockedShot = !dockShot.isNull() &&
                                  (dockShot.width() == 2560) && (dockShot.height() == 1600) &&
                                  dockShot.save(outDir.filePath(QStringLiteral("m4_xiaomai_docked_copilot_2560x1600.png")));

                // 验证深色/浅色主题同步与停靠->悬浮往返切换无异常
                window.switchUiTheme(1);
                QApplication::processEvents();
                xm->toggleDockAndFloatMode();
                QApplication::processEvents();
                const bool roundTripFloatOk = !xm->isDockedMode() && xm->isChatVisible();
                window.switchUiTheme(0);
                xm->toggleVisibility(); // 收起悬浮小迈，保持后续退出干净
                window.unEditInfoWindow();
                dockedMotionWorkflowOk = dockedMotionWorkflowOk && roundTripFloatOk;
            }

            recordCheck(QStringLiteral("15_M4_XiaoMaiFullStackGeoSketchMeshMotionAndDualModeUi_2560x1600"),
                        catalogOk && floatingGeoSketchMeshOk && undoSnapshotOk &&
                        dockedMotionWorkflowOk && linkFocusOk && savedFloatingShot && savedDockedShot,
                        QStringLiteral("tools=%1, floatGeoSketchMesh=%2, undo=%3, dockMotionFlexMpSolve=%4, linkFocus=%5, shots=%6/%7")
                            .arg(toolCount)
                            .arg(floatingGeoSketchMeshOk ? 1 : 0)
                            .arg(undoSnapshotOk ? 1 : 0)
                            .arg(dockedMotionWorkflowOk ? 1 : 0)
                            .arg(linkFocusOk ? 1 : 0)
                            .arg(savedFloatingShot ? 1 : 0)
                            .arg(savedDockedShot ? 1 : 0));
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
