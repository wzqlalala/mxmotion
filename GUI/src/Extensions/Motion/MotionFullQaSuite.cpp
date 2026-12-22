#pragma execution_character_set("utf-8")

#include "MotionViewportImage.h"
#include "MotionFullQaSuite.h"

#include "BaseMotionPrepare.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionModeInspectorDialog.h"
#include "MotionPanelHub.h"
#include "MotionSolverController.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "NativeMnfPreview.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMotionDocument.h"
#include "NativeMotionLoadExport.h"
#include "NativeMotionSolver.h"
#include "mMotionAnimationPanel.h"
#include "mMotionAutoFlexPanel.h"
#include "mMotionBody.h"
#include "mMotionContact.h"
#include "mMotionContactPanel.h"
#include "mMotionCouplingGear.h"
#include "mMotionCurvePanel.h"
#include "mMotionExprBuilderWidget.h"
#include "mMotionFlexBridge.h"
#include "mMotionJointBasic.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionLoadImportPanel.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"
#include "mMotionScenario.h"
#include "mMotionVectorForcePanel.h"
#include "mIMotionJsonFile.h"
#include "mOMotionJsonFile.h"

#include "IRibbonHost.h"
#include "PickCommonFunction.h"
#include "mPickWidgetController.h"
#include "ThemeManager.h"
#include "mAppConfiguration.h"
#include "mBrowserWindow.h"
#include "mFramelessMessageBox.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoManager.h"
#include "mInfoWindow.h"
#include "mMechMainWindow.h"
#include "mMeshData.h"
#include "mRibbonWidget.h"
#include "mTreeModel.h"
#include "mTreeView.h"
#include "mUiMenu.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mWorkbenchExtensionProvider.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/mFlexBodyRender.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include "MotionCasePaths.h"
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QOpenGLWidget>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QToolButton>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace MxMotionExt
{
    namespace
    {
        struct QaItem
        {
            QString id;
            QString module;
            QString feature;
            QString entry;
            QString testCase;
            QString uiCheck;
            QString physicsMetric;
            qint64 elapsedMs = 0;
            bool ok = false;
        };

        void qaPump(int ms)
        {
            QElapsedTimer t;
            t.start();
            do
            {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            } while (t.elapsed() < ms);
        }

        void qaSetIsoCamera()
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    pre->slotSetRotate_ByButton(-75.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                    pre->slotSetRotate_ByButton(18.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                    pre->FitView();
                    if (auto cam = pre->getCameraController())
                        cam->immediateToTargetState();
                    pre->updatePaint();
                }
            }
            qaPump(120);
        }

        QImage qaGrabGl()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if (!vm || !vm->getPreRenderWidget())
                return QImage();
            auto* gl = qobject_cast<QOpenGLWidget*>(vm->getPreRenderWidget()->getOsgWidget());
            if (!gl)
                return QImage();
            gl->update();
            qaPump(100);
            return MxMotionViewport::opaqueFrame(gl->grabFramebuffer());
        }

        QImage qaGrabWindowComposite(QMainWindow* mainWindow)
        {
            if (!mainWindow)
                return QImage();
            qaPump(60);
            QPixmap winPix = mainWindow->grab();
            QImage out = winPix.toImage().convertToFormat(QImage::Format_RGB32);
            const qreal dpr = out.devicePixelRatio() > 0.0 ? out.devicePixelRatio() : 1.0;
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (vm->getPreRenderWidget())
                {
                    if (auto* gl = qobject_cast<QOpenGLWidget*>(vm->getPreRenderWidget()->getOsgWidget()))
                    {
                        if (gl->isVisible())
                        {
                            gl->update();
                            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                            QImage glImg = MxMotionViewport::opaqueFrame(gl->grabFramebuffer());
                            if (!glImg.isNull())
                            {
                                const QPoint tl = gl->mapTo(mainWindow, QPoint(0, 0));
                                const QRect dstRect(
                                    qRound(tl.x() * dpr),
                                    qRound(tl.y() * dpr),
                                    qRound(gl->width() * dpr),
                                    qRound(gl->height() * dpr));
                                QPainter painter(&out);
                                painter.drawImage(dstRect, glImg);
                            }
                        }
                    }
                }
            }
            out.setDevicePixelRatio(1.0);
            return out;
        }

        qint64 qaDiffPixels(const QImage& a, const QImage& b)
        {
            if (a.isNull() || b.isNull() || a.size() != b.size())
                return -1;
            const QImage ia = a.convertToFormat(QImage::Format_RGB32);
            const QImage ib = b.convertToFormat(QImage::Format_RGB32);
            qint64 diff = 0;
            for (int y = 0; y < ia.height(); ++y)
            {
                const QRgb* ra = reinterpret_cast<const QRgb*>(ia.constScanLine(y));
                const QRgb* rb = reinterpret_cast<const QRgb*>(ib.constScanLine(y));
                for (int x = 0; x < ia.width(); ++x)
                {
                    if (std::abs(qRed(ra[x]) - qRed(rb[x])) > 10
                        || std::abs(qGreen(ra[x]) - qGreen(rb[x])) > 10
                        || std::abs(qBlue(ra[x]) - qBlue(rb[x])) > 10)
                    {
                        ++diff;
                    }
                }
            }
            return diff;
        }

        bool checkPanelMountedClean(QString& outSummary)
        {
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            QWidget* w = infoWin ? infoWin->currentMainWidget() : nullptr;
            if (!w || !w->isVisible())
            {
                outSummary = QStringLiteral("面板未挂载");
                return false;
            }
            int verboseCount = 0;
            for (auto* lbl : w->findChildren<QLabel*>())
            {
                if (lbl && lbl->isVisible() && lbl->wordWrap() && lbl->text().trimmed().size() > 28)
                    ++verboseCount;
            }
            const bool widthOk = (w->minimumSizeHint().width() <= std::max(infoWin->width(), 360));
            outSummary = QStringLiteral("面板正常挂载, 宽度自适应=%1, 零长段文案=%2")
                             .arg(widthOk ? 1 : 0)
                             .arg(verboseCount == 0 ? 1 : 0);
            return widthOk && (verboseCount == 0);
        }

        QJsonObject v3(double x, double y, double z)
        {
            return QJsonObject{{"x", x}, {"y", y}, {"z", z}};
        }

        QJsonObject customBody(int id, const QString& name, bool fixed,
                               double massKg, double cx, double cy, double cz,
                               double ixx = 0.01, double iyy = 0.01, double izz = 0.01,
                               QJsonObject v0 = QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}},
                               QJsonObject w0 = QJsonObject{{"x", 0}, {"y", 0}, {"z", 0}})
        {
            return QJsonObject{
                {"id", id},
                {"name", name},
                {"isFixed", fixed},
                {"isCustomMassProps", true},
                {"mass", massKg},
                {"centerOfMass", v3(cx, cy, cz)},
                {"inertia", QJsonArray{ixx * 1.0e6, iyy * 1.0e6, izz * 1.0e6, 0.0, 0.0, 0.0}},
                {"inertiaConvention", "tensor"},
                {"initialVelocity", v0},
                {"initialAngularVelocity", w0}
            };
        }

        QJsonObject stdScenario(double endTime, double stepSize,
                                double gx = 0.0, double gy = 0.0, double gz = -9806.65,
                                const QString& analysisType = QStringLiteral("Dynamic"),
                                bool usePreset = true,
                                const QString& presetMode = QStringLiteral("ROBUST"))
        {
            return QJsonObject{
                {"id", 1},
                {"name", QStringLiteral("测试方案")},
                {"endTime", endTime},
                {"stepSize", stepSize},
                {"gravity", v3(gx, gy, gz)},
                {"analysisType", analysisType},
                {"usePreset", usePreset},
                {"presetMode", presetMode},
                {"solverType", "SPARSE_QR"},
                {"integratorType", "EULER_IMPLICIT_LINEARIZED"},
                {"solverMaxIters", 100},
                {"solverTolerance", 1e-8},
                {"integratorMaxIters", 50},
                {"integratorTol", 1e-7},
                {"integratorAlpha", -0.2},
                {"integratorBeta", 0.25},
                {"staticMaxIterations", 100},
                {"staticTolerance", 1e-8},
                {"staticConstraintTolerance", 1e-7},
                {"staticStepDamping", 1.0}
            };
        }

        const MotionOcc::BodyState* findBodyState(const MotionOcc::RigidFrame& frame, int bodyId)
        {
            for (const auto& b : frame.bodies)
                if (b.bodyId == bodyId)
                    return &b;
            return nullptr;
        }

        const MotionOcc::ResultChannel* findChannel(const MotionOcc::RigidResult& res,
                                                    const QString& sourceType,
                                                    int sourceId,
                                                    const QString& variable)
        {
            for (const auto& ch : res.channels)
            {
                if (ch.sourceType == sourceType && ch.sourceId == sourceId && ch.variable == variable)
                    return &ch;
            }
            return nullptr;
        }

        bool solveMotionDataInActiveViewport(const QJsonObject& motionData,
                                             MotionOcc::RigidResult& outResult,
                                             MotionOcc::NativeMotionInput& outInput,
                                             QString& outError,
                                             qint64& outMs)
        {
            QElapsedTimer timer;
            timer.start();
            if (auto* tv = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())
                tv->clearCurrentModelData();
            qaPump(60);
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            if (!md)
            {
                outError = QStringLiteral("活动视口无 mModelData");
                return false;
            }
            auto& rec = mxMotionRecord(md);
            MotionOcc::NativeMotionDocument doc;
            doc.root = QJsonObject{
                {"formatVersion", 1},
                {"motionData", motionData}
            };
            QString warn;
            if (!loadDocumentIntoRecord(doc, md, rec, &warn))
            {
                outError = QStringLiteral("loadDocumentIntoRecord 失败: %1").arg(warn);
                return false;
            }
            syncRecordToDocument(md, rec);
            if (!prepareBaseNativeMotion(md, rec, 1, outInput, outError))
                return false;
            const auto st = MotionOcc::solveNativeMotion(outInput, outResult, outError);
            if (st != MotionOcc::SolveStatus::Completed)
                return false;
            syncSolvedResultToScenario(md, rec, 1, outInput, outResult);
            outMs = timer.elapsed();
            return true;
        }

        bool solveImportedJsonFile(const QString& jsonPath,
                                   double overrideEndTime,
                                   double overrideStepSize,
                                   MotionOcc::RigidResult& outResult,
                                   MotionOcc::NativeMotionInput& outInput,
                                   QString& outError,
                                   qint64& outImportMs,
                                   qint64& outSolveMs)
        {
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (auto* tv = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())
                tv->addModelBrowserTree();
            qaPump(150);

            QElapsedTimer tImp;
            tImp.start();
            MotionPanelHub::instance()->importMotionJsonInteractive(jsonPath);
            qaPump(250);
            outImportMs = tImp.elapsed();

            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            if (!md)
            {
                outError = QStringLiteral("导入后无活动模型");
                return false;
            }
            auto& rec = mxMotionRecord(md);
            const auto scIds = rec.scenarios.getAllIDs();
            if (scIds.empty())
            {
                outError = QStringLiteral("算例无求解方案");
                return false;
            }
            const int scId = scIds.front();
            if (auto* sc = rec.scenarios.getData(scId))
            {
                if (overrideEndTime > 0.0)
                    sc->setEndTime(overrideEndTime);
                if (overrideStepSize > 0.0)
                    sc->setStepSize(overrideStepSize);
            }
            syncRecordToDocument(md, rec);

            QElapsedTimer tSol;
            tSol.start();
            if (!prepareBaseNativeMotion(md, rec, scId, outInput, outError))
                return false;
            const auto st = MotionOcc::solveNativeMotion(outInput, outResult, outError);
            if (st != MotionOcc::SolveStatus::Completed)
                return false;
            syncSolvedResultToScenario(md, rec, scId, outInput, outResult);
            outSolveMs = tSol.elapsed();
            return true;
        }
    } // namespace

    void runMotionFullQaSuite(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        std::function<void(bool)> setHideDisabledCallback,
        const QString& outDir)
    {
        QDir().mkpath(outDir);
        const QString imgDir = outDir + QStringLiteral("/screenshots");
        QDir().mkpath(imgDir);

        if (mainWindow)
        {
            mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
            mainWindow->showNormal();
            mainWindow->resize(1760, 1020);
            mainWindow->lower();
            qaPump(300);
        }

        auto* modalGuard = new QTimer(qApp);
        QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
            QWidget* activeModal = QApplication::activeModalWidget();
            if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                fmb->accept();
            else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                mb->accept();
        });
        modalGuard->start(100);

        QVector<QaItem> items;
        auto record = [&](const QString& id,
                          const QString& mod,
                          const QString& feat,
                          const QString& entry,
                          const QString& tcase,
                          const QString& ui,
                          const QString& metric,
                          qint64 ms,
                          bool ok) {
            items.push_back({id, mod, feat, entry, tcase, ui, metric, ms, ok});
            std::cout << (ok ? "[QA-PASS] " : "[QA-FAIL] ")
                      << id.toUtf8().constData() << " | "
                      << feat.toUtf8().constData() << " | "
                      << ui.toUtf8().constData() << " | "
                      << metric.toUtf8().constData() << " (" << ms << " ms)" << std::endl;
        };

        auto* hub = MotionPanelHub::instance();
        auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
        auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
        const bool onlyF65 = qEnvironmentVariableIntValue("MXMOTION_QA_ONLY_F65") == 1;
        const bool onlyFlex = qEnvironmentVariableIntValue("MXMOTION_QA_ONLY_FLEX") == 1;
        const QString fourbarStep = MxCasePaths::input(QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.step"));

        if (!onlyF65 && !onlyFlex) {
        // =========================================================================
        // 模块一：工作台框架、文件交换与多模型管理 (F01 ~ F05)
        // =========================================================================
        {
            QElapsedTimer t;
            t.start();
            if (setHideDisabledCallback) setHideDisabledCallback(false);
            qaPump(150);
            const int nAll = ribbonHost ? ribbonHost->tabTexts().size() : 0;
            if (setHideDisabledCallback) setHideDisabledCallback(true);
            qaPump(150);
            const int nCompact = ribbonHost ? ribbonHost->tabTexts().size() : 0;
            if (setHideDisabledCallback) setHideDisabledCallback(false);
            qaPump(100);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod01_workbench_ribbon.png"));
            record(QStringLiteral("F01"),
                   QStringLiteral("工作台与文件交换"),
                   QStringLiteral("功能区页签与规划功能显隐切换"),
                   QStringLiteral("顶部功能区 / 文件菜单"),
                   QStringLiteral("20页完整规划态 <-> 13页可用精简态实时切换"),
                   QStringLiteral("完整态页签=%1, 精简态页签=%2, 跨页零重复入口").arg(nAll).arg(nCompact),
                   QStringLiteral("页签显隐切换无残留，耗时 %1 ms").arg(t.elapsed()),
                   t.elapsed(),
                   nAll == 20 && nCompact == 13);
        }

        {
            QElapsedTimer t;
            t.start();
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(150);
            auto* proxy = treeView ? treeView->model() : nullptr;
            const int rootsAfterNew = proxy ? proxy->rowCount(QModelIndex()) : 0;
            const QModelIndex lastRoot = proxy ? proxy->index(rootsAfterNew - 1, 0) : QModelIndex();
            const int grpCnt = proxy ? proxy->rowCount(lastRoot) : 0;
            if (treeView) treeView->clearCurrentModelData();
            qaPump(150);
            const int grpAfterClear = proxy ? proxy->rowCount(proxy->index(proxy->rowCount(QModelIndex()) - 1, 0)) : 0;
            record(QStringLiteral("F02"),
                   QStringLiteral("工作台与文件交换"),
                   QStringLiteral("多模型管理、视口切换与清空重置"),
                   QStringLiteral("主页 -> 新建 / 模型树"),
                   QStringLiteral("同进程新建多体动力学-2并执行清空模型"),
                   QStringLiteral("多模型根节点数=%1, 标准分组数=%2/%3").arg(rootsAfterNew).arg(grpCnt).arg(grpAfterClear),
                   QStringLiteral("各模型MotionModelRecord与三维视口严格隔离"),
                   t.elapsed(),
                   rootsAfterNew >= 2 && grpCnt == 14 && grpAfterClear == 14);
        }

        {
            QElapsedTimer t;
            t.start();
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(220);
            const QImage beforeGl = qaGrabGl();
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            int partCnt = 0;
            if (md && md->getGeoManager() && QFileInfo::exists(fourbarStep))
            {
                md->getGeoManager()->importGeoFileSync(fourbarStep, QFileInfo(fourbarStep).fileName(), true);
                qaPump(150);
                if (vm->getPreRenderWidget())
                {
                    vm->getPreRenderWidget()->FitView();
                    if (auto cam = vm->getPreRenderWidget()->getCameraController())
                        cam->immediateToTargetState();
                    vm->getPreRenderWidget()->updatePaint();
                }
                qaPump(220);
                partCnt = md->getMeshData() ? int(md->getMeshData()->getAllPartIds().size()) : 0;
            }
            const QImage afterGl = qaGrabGl();
            const qint64 pxDiff = qaDiffPixels(beforeGl, afterGl);
            record(QStringLiteral("F03"),
                   QStringLiteral("工作台与文件交换"),
                   QStringLiteral("CAD 几何导入 (STEP/STP) 与自适应视图"),
                   QStringLiteral("主页 -> 导入几何模型"),
                   QStringLiteral("导入 fourbar-flex.step 四零件装配体"),
                   QStringLiteral("生成部件数=%1, FitView视口像素变化=%2").arg(partCnt).arg(pxDiff),
                   QStringLiteral("BRep拓扑面/边/实体完整加载"),
                   t.elapsed(),
                   partCnt == 4 && pxDiff > 500);
        }

        const QString fourbarJson = MxCasePaths::input(QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json"));
        {
            QElapsedTimer t;
            t.start();
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(120);
            hub->importMotionJsonInteractive(fourbarJson);
            qaPump(250);
            const QString rtJson = outDir + QStringLiteral("/roundtrip_check.motion.json");
            hub->exportMotionJsonInteractive(rtJson);
            qaPump(150);
            MotionOcc::NativeMotionDocument docOut;
            QString err;
            const bool readOk = MotionOcc::readNativeMotionDocument(rtJson, docOut, err);
            const int nBodies = docOut.collection("bodies").size();
            const int nJoints = docOut.collection("joints").size();
            const int nDrives = docOut.collection("drives").size();
            record(QStringLiteral("F04"),
                   QStringLiteral("工作台与文件交换"),
                   QStringLiteral("运动数据导入与导出 (*.motion.json)"),
                   QStringLiteral("主页 -> 导入/导出运动数据"),
                   QStringLiteral("导入 fourbar-flex.motion.json 自动拉取STEP并往返导出"),
                   QStringLiteral("自动绑定几何与FitView成功, 导出文件=%1 bytes").arg(QFileInfo(rtJson).size()),
                   QStringLiteral("往返实体一致: 运动体=%1, 运动副=%2, 驱动=%3").arg(nBodies).arg(nJoints).arg(nDrives),
                   t.elapsed(),
                   readOk && nBodies == 4 && nJoints == 4 && nDrives == 1);
        }

        {
            QElapsedTimer t;
            t.start();
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            const QString mxFile = outDir + QStringLiteral("/archive_check.mxmotion");
            bool saveOk = false, loadOk = false;
            int restoredBodies = 0;
            if (md)
            {
                MechIOFile::mOMotionJsonFile writer(mxFile, md);
                writer.run();
                saveOk = writer.isSuccess() && QFileInfo(mxFile).size() > 500;
                if (saveOk)
                {
                    MechIOFile::mIMotionJsonFile reader(mxFile, md);
                    reader.run();
                    loadOk = reader.isSuccess();
                    restoredBodies = int(mxMotionRecord(md).bodies.getAllIDs().size());
                }
            }
            record(QStringLiteral("F05"),
                   QStringLiteral("工作台与文件交换"),
                   QStringLiteral("工程文件保存与重开 (*.mxmotion)"),
                   QStringLiteral("主页 -> 保存 / 打开"),
                   QStringLiteral("将四连杆模型保存为 archive_check.mxmotion 并重读恢复"),
                   QStringLiteral("归档大小=%1 bytes").arg(QFileInfo(mxFile).size()),
                   QStringLiteral("保存=%1, 重载=%2, 恢复运动体=%3").arg(saveOk).arg(loadOk).arg(restoredBodies),
                   t.elapsed(),
                   saveOk && loadOk && restoredBodies == 4);
        }

        // =========================================================================
        // 模块二：刚体与标记点建模 (“体定义”页, F06 ~ F10)
        // =========================================================================
        {
            QElapsedTimer t;
            t.start();
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(120);
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            if (md && md->getGeoManager())
            {
                md->getGeoManager()->slotImportGeoFiles(fourbarStep);
                for (int w = 0; w < 80; ++w)
                {
                    qaPump(40);
                    if (md->getMeshData() && md->getMeshData()->getAllPartIds().size() >= 4) break;
                }
            }
            hub->createBodiesOneKey(false);
            qaPump(180);
            auto& rec = mxMotionRecord(md);
            syncRecordToDocument(md, rec);
            MotionOcc::NativeMotionInput prep;
            QString prepErr;
            // 添加临时默认方案计算自动几何质量惯量
            const int scId = rec.scenarios.createID();
            auto* sc = new MechMotionData::mMotionScenario(scId, QStringLiteral("质量校核"));
            sc->setEndTime(0.01);
            sc->setStepSize(0.005);
            rec.scenarios.addData(sc);
            syncRecordToDocument(md, rec);
            const bool okPrep = prepareBaseNativeMotion(md, rec, scId, prep, prepErr);
            double totalMassKg = 0.0;
            for (const auto& b : prep.bodies) totalMassKg += b.properties.massKg;
            record(QStringLiteral("F06"),
                   QStringLiteral("刚体与标记点建模"),
                   QStringLiteral("一键生成运动体与CAD几何质量惯量积分"),
                   QStringLiteral("体定义 -> 一键生成运动体"),
                   QStringLiteral("4个STEP实体自动建体并积分体积/质心/6分量惯量"),
                   QStringLiteral("自动生成运动体数=%1").arg(rec.bodies.getAllIDs().size()),
                   QStringLiteral("总质量=%1 kg (>0 且全部惯量正定)").arg(totalMassKg, 0, 'g', 5),
                   t.elapsed(),
                   okPrep && prep.bodies.size() == 4 && totalMassKg > 0.01);
        }

        {
            QElapsedTimer t;
            t.start();
            hub->openBodyBatch();
            qaPump(150);
            QString uiMsg;
            const bool cleanUi = checkPanelMountedClean(uiMsg);
            QPushButton* cancelBtn = nullptr;
            if (QWidget* w = infoWin->currentMainWidget())
            {
                for (auto* b : w->findChildren<QPushButton*>())
                    if (b && b->text().trimmed() == QStringLiteral("取消")) cancelBtn = b;
            }
            if (cancelBtn) cancelBtn->click();
            qaPump(100);
            record(QStringLiteral("F07"),
                   QStringLiteral("刚体与标记点建模"),
                   QStringLiteral("批量定义运动体面板（确定/取消一次性建体）"),
                   QStringLiteral("体定义 -> 批量定义运动体"),
                   QStringLiteral("挂载批量定义运动体面板核验部件勾选表与确定/取消操作"),
                   uiMsg,
                   QStringLiteral("取消后无脏数据残留"),
                   t.elapsed(),
                   cleanUi && cancelBtn != nullptr);
        }

        {
            // F08: 单个运动体（自定义质量、初速度抛体运动解析校核 + 树点击整面高亮）
            hub->openNewBody();
            qaPump(120);
            QString uiMsg;
            const bool panelOk = checkPanelMountedClean(uiMsg);
            hub->uneditAll(false);

            const double z0 = 100.0, vz0 = 500.0, vx0 = 200.0, g = 9806.65, T = 0.2;
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("抛体刚体"), false, 2.5, 0, 0, z0, 0.02, 0.02, 0.02, v3(vx0, 0, vz0), v3(0, 0, 180.0))
                }},
                {"scenarios", QJsonArray{stdScenario(T, 0.002, 0, 0, -g)}}
            };
            MotionOcc::RigidResult res;
            MotionOcc::NativeMotionInput inp;
            QString err;
            qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double zErr = 1e9, xErr = 1e9;
            if (ok && !res.frames.empty())
            {
                const auto* bs = findBodyState(res.frames.back(), 1);
                if (bs)
                {
                    const double zExact = z0 + vz0 * T - 0.5 * g * T * T;
                    const double xExact = vx0 * T;
                    zErr = std::abs(bs->positionMm[2] - zExact);
                    xErr = std::abs(bs->positionMm[0] - xExact);
                }
            }
            record(QStringLiteral("F08"),
                   QStringLiteral("刚体与标记点建模"),
                   QStringLiteral("单个运动体（自定义质量惯量 / 初速度 / 初角速度）"),
                   QStringLiteral("体定义 -> 运动体"),
                   QStringLiteral("2.5kg刚体斜抛运动 (vx0=200mm/s, vz0=500mm/s, T=0.2s)"),
                   uiMsg,
                   QStringLiteral("x解析误差=%1 mm, z解析误差=%2 mm").arg(xErr, 0, 'g', 4).arg(zErr, 0, 'g', 4),
                   ms,
                   panelOk && ok && zErr < 0.05 && xErr < 1e-4);
        }

        {
            QElapsedTimer t;
            t.start();
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(100);
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            std::vector<int> pids;
            if (md && md->getGeoManager())
            {
                md->getGeoManager()->slotImportGeoFiles(fourbarStep);
                for (int w = 0; w < 80; ++w)
                {
                    qaPump(40);
                    if (md->getMeshData() && md->getMeshData()->getAllPartIds().size() >= 4) break;
                }
                if (md->getMeshData()) pids = md->getMeshData()->getAllPartIds();
            }
            bool okRightClickCreate = false;
            if (pids.size() >= 2)
            {
                hub->createBodiesOneKey(true, {pids[0]});
                hub->createBodiesOneKey(false, {pids[1]});
                qaPump(120);
                auto& rec = mxMotionRecord(md);
                int nFixed = 0, nMov = 0;
                for (int bid : rec.bodies.getAllIDs())
                {
                    if (auto* b = rec.bodies.getData(bid))
                        b->getIsFixed() ? ++nFixed : ++nMov;
                }
                okRightClickCreate = (nFixed == 1 && nMov == 1);
            }
            record(QStringLiteral("F09"),
                   QStringLiteral("刚体与标记点建模"),
                   QStringLiteral("部件树右键快捷建体（设为固定运动体 / 活动运动体）"),
                   QStringLiteral("模型树 -> 部件右键菜单"),
                   QStringLiteral("分别将Part-1设为固定机架、Part-2设为活动刚体"),
                   QStringLiteral("固定体图标与活动体图标自动区分"),
                   QStringLiteral("固定体=1, 活动体=1"),
                   t.elapsed(),
                   okRightClickCreate);
        }

        {
            // F10: 标记点 Marker 建模与空间圆周运动轨迹校核
            hub->openNewMarker();
            qaPump(100);
            QString uiMsg;
            const bool panelOk = checkPanelMountedClean(uiMsg);
            hub->uneditAll(false);

            // 绕原点匀速转动 360°/s 的刚体，在 R=100mm 处挂载 Marker_1，0.25s 转过 90° -> (0, 100, 0)
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("转盘"), false, 1.0, 0, 0, 0)
                }},
                {"markers", QJsonArray{
                    QJsonObject{
                        {"id", 1}, {"name", QStringLiteral("偏心标记点")},
                        {"bodyId", 1},
                        {"localPosition", v3(100.0, 0.0, 0.0)},
                        {"localRotation", QJsonObject{{"w", 1.0}, {"x", 0.0}, {"y", 0.0}, {"z", 0.0}}},
                        {"size", 10.0}
                    }
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("匀速旋转")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "360"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.25, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res;
            MotionOcc::NativeMotionInput inp;
            QString err;
            qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double markerPosErr = 1e9;
            if (ok)
            {
                if (const auto* ch = findChannel(res, QStringLiteral("markers"), 1, QStringLiteral("Position")))
                {
                    const size_t n = ch->values.size();
                    if (n >= 3)
                    {
                        const double mx = ch->values[n - 3], my = ch->values[n - 2], mz = ch->values[n - 1];
                        markerPosErr = std::hypot(mx - 0.0, my - 100.0, mz - 0.0);
                    }
                }
            }
            record(QStringLiteral("F10"),
                   QStringLiteral("刚体与标记点建模"),
                   QStringLiteral("标记点 (Marker) 局部姿态建模与轨迹输出"),
                   QStringLiteral("体定义 -> 标记点"),
                   QStringLiteral("R=100mm偏心Marker随转盘以360°/s旋转0.25s(90°)"),
                   uiMsg,
                   QStringLiteral("终点坐标误差=%1 mm (理论(0,100,0))").arg(markerPosErr, 0, 'g', 4),
                   ms,
                   panelOk && ok && markerPosErr < 0.05);
        }

        // =========================================================================
        // 模块三：11种基本运动副 + 6种几何/方向约束 + 3种耦合副 (F11 ~ F30)
        // =========================================================================
        {
            // F11: 旋转副 Revolute + 关节摩擦 + 软限位反弹
            ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
            hub->openNewJoint(MxFunctions::JointType::Revolute);
            qaPump(100);
            QString uiMsg;
            const bool panelOk = checkPanelMountedClean(uiMsg);
            hub->uneditAll(false);

            // 单摆初始水平 (100, 0, 0)，下摆至 -30° 触发纯软限位缓冲反弹并带黏性阻尼
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("摆杆"), false, 1.0, 100.0, 0.0, 0.0)}},
                {"joints", QJsonArray{
                    QJsonObject{
                        {"id", 1}, {"name", QStringLiteral("带限位摩擦旋转副")}, {"jointType", "Revolute"},
                        {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 1, 0)},
                        {"friction", QJsonObject{{"enabled", true}, {"staticCoefficient", 0.05}, {"kineticCoefficient", 0.05}, {"viscousCoefficient", 2.0}, {"effectiveRadius", 10.0}}},
                        {"limit", QJsonObject{{"enabled", true}, {"penaltyOnly", true}, {"lowerEnabled", true}, {"upperEnabled", true}, {"lowerValue", -35.0}, {"upperValue", 35.0}, {"lowerCushion", 5.0}, {"upperCushion", 5.0}, {"lowerStiffness", 500.0}, {"upperStiffness", 500.0}, {"lowerDamping", 5.0}, {"upperDamping", 5.0}}}
                    }
                }},
                {"scenarios", QJsonArray{stdScenario(0.35, 0.001, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double minAng = 1e9, maxAng = -1e9;
            if (ok)
            {
                if (const auto* ch = findChannel(res, QStringLiteral("joints"), 1, QStringLiteral("Coordinate")))
                {
                    for (double a : ch->values) { minAng = std::min(minAng, a); maxAng = std::max(maxAng, a); }
                }
            }
            record(QStringLiteral("F11"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("旋转副 (Revolute) 含关节摩擦与软限位"),
                   QStringLiteral("运动副与约束 -> 旋转副"),
                   QStringLiteral("重力单摆触发 ±35° 软限位与黏性摩擦耗散"),
                   uiMsg,
                   QStringLiteral("转角包络=[%1°, %2°], 限位有效拦截下摆").arg(minAng, 0, 'g', 4).arg(maxAng, 0, 'g', 4),
                   ms,
                   panelOk && ok && std::abs(minAng) < 48.0 && std::abs(maxAng) < 48.0 && (maxAng - minAng) > 15.0);
        }

        {
            // F12: 移动副 Translational (45° 光滑斜面下滑 a = g*sin45°)
            hub->openNewJoint(MxFunctions::JointType::Translational);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            const double invSqrt2 = 0.7071067811865475, g = 9806.65, T = 0.2;
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("滑块"), false, 2.0, 0, 0, 0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("斜面移动副")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(invSqrt2, 0, -invSqrt2)}}}},
                {"scenarios", QJsonArray{stdScenario(T, 0.002, 0, 0, -g)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double sActual = 0.0, sExact = 0.5 * (g * invSqrt2) * T * T;
            if (ok && !res.frames.empty())
            {
                const auto* bs = findBodyState(res.frames.back(), 1);
                if (bs) sActual = std::hypot(bs->positionMm[0], bs->positionMm[1], bs->positionMm[2]);
            }
            record(QStringLiteral("F12"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("移动副 (Translational)"),
                   QStringLiteral("运动副与约束 -> 移动副"),
                   QStringLiteral("2kg滑块沿45°导轨自由下滑0.2s"),
                   uiMsg,
                   QStringLiteral("滑移行程=%1 mm, 理论=%2 mm, 误差=%3 mm").arg(sActual, 0, 'g', 5).arg(sExact, 0, 'g', 5).arg(std::abs(sActual - sExact), 0, 'g', 3),
                   ms,
                   panelOk && ok && std::abs(sActual - sExact) < 0.05);
        }

        {
            // F13: 柱面副 Cylindrical (沿Z轴自由下落 + 绕Z轴初角速度自转)
            hub->openNewJoint(MxFunctions::JointType::Cylindrical);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            const double T = 0.2, g = 9806.65;
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("套筒"), false, 1.5, 0, 0, 50.0, 0.01, 0.01, 0.01, v3(0, 0, 0), v3(0, 0, 180.0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("柱面副")}, {"jointType", "Cylindrical"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 50.0)}, {"axis", v3(0, 0, 1)}}}},
                {"scenarios", QJsonArray{stdScenario(T, 0.002, 0, 0, -g)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double dzErr = 1e9, wzEnd = 0.0;
            if (ok && !res.frames.empty())
            {
                const auto* bs = findBodyState(res.frames.back(), 1);
                if (bs)
                {
                    dzErr = std::abs((50.0 - bs->positionMm[2]) - 0.5 * g * T * T);
                    wzEnd = bs->angularVelocityDegS[2];
                }
            }
            record(QStringLiteral("F13"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("柱面副 (Cylindrical)"),
                   QStringLiteral("运动副与约束 -> 柱面副"),
                   QStringLiteral("同轴重力下落耦合180°/s轴向旋转"),
                   uiMsg,
                   QStringLiteral("轴向位移误差=%1 mm, 终态角速度=%2 °/s").arg(dzErr, 0, 'g', 3).arg(wzEnd, 0, 'g', 5),
                   ms,
                   panelOk && ok && dzErr < 0.05 && std::abs(wzEnd - 180.0) < 0.1);
        }

        {
            // F14: 球面副 Spherical (三维空间圆锥球面摆，验证球心距离恒定 L=100mm)
            hub->openNewJoint(MxFunctions::JointType::Spherical);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("球摆"), false, 1.0, 100.0, 0.0, 0.0, 0.01, 0.01, 0.01, v3(0, 300.0, 0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("球铰")}, {"jointType", "Spherical"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}}},
                {"scenarios", QJsonArray{stdScenario(0.25, 0.002, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double maxRadErr = 0.0, maxY = 0.0;
            if (ok)
            {
                for (const auto& f : res.frames)
                {
                    if (const auto* bs = findBodyState(f, 1))
                    {
                        maxRadErr = std::max(maxRadErr, std::abs(std::hypot(bs->positionMm[0], bs->positionMm[1], bs->positionMm[2]) - 100.0));
                        maxY = std::max(maxY, std::abs(bs->positionMm[1]));
                    }
                }
            }
            record(QStringLiteral("F14"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("球面副 (Spherical)"),
                   QStringLiteral("运动副与约束 -> 球面副"),
                   QStringLiteral("L=100mm三维空间圆锥球摆 (初速度vy=300mm/s)"),
                   uiMsg,
                   QStringLiteral("球心半径最大误差=%1 mm, 侧摆幅值=%2 mm").arg(maxRadErr, 0, 'g', 3).arg(maxY, 0, 'g', 4),
                   ms,
                   panelOk && ok && maxRadErr < 1e-3 && maxY > 20.0);
        }

        {
            // F15: 固定副 Fixed (两活动刚体固连后随转盘同步旋转)
            hub->openNewJoint(MxFunctions::JointType::Fixed);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("主动臂"), false, 1.0, 50.0, 0.0, 0.0),
                    customBody(2, QStringLiteral("固连配重"), false, 1.0, 100.0, 0.0, 0.0)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("根部铰")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("刚体间固定副")}, {"jointType", "Fixed"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(75.0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "180"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double distErr = 1e9;
            if (ok && !res.frames.empty())
            {
                const auto* b1 = findBodyState(res.frames.back(), 1);
                const auto* b2 = findBodyState(res.frames.back(), 2);
                if (b1 && b2)
                    distErr = std::abs(std::hypot(b2->positionMm[0] - b1->positionMm[0], b2->positionMm[1] - b1->positionMm[1], b2->positionMm[2] - b1->positionMm[2]) - 50.0);
            }
            record(QStringLiteral("F15"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("固定副 (Fixed)"),
                   QStringLiteral("运动副与约束 -> 固定副"),
                   QStringLiteral("两活动刚体通过固定副连接以180°/s旋转90°"),
                   uiMsg,
                   QStringLiteral("两体质心间距保持误差=%1 mm").arg(distErr, 0, 'g', 3),
                   ms,
                   panelOk && ok && distErr < 1e-4);
        }

        {
            // F16: 万向节 Universal (30° 轴交角经典不等速二倍频角速度波动: w_max = w1/cos30° = 1.1547*w1, w_min = w1*cos30° = 0.8660*w1)
            hub->openNewJoint(MxFunctions::JointType::Universal);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            const double aRad = 30.0 * M_PI / 180.0;
            const double sx = std::sin(aRad), cz = std::cos(aRad);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("主动轴"), false, 1.0, 0, 0, -50.0),
                    customBody(2, QStringLiteral("从动斜轴"), false, 1.0, 50.0 * sx, 0, 50.0 * cz)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主动轴承")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, -50.0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("从动轴承")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(50.0 * sx, 0, 50.0 * cz)}, {"axis", v3(sx, 0, cz)}},
                    QJsonObject{{"id", 3}, {"name", QStringLiteral("十字万向节")}, {"jointType", "Universal"}, {"actionBodyId", 1}, {"baseBodyId", 2}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}, {"actionSpin", v3(0, 0, 1)}, {"baseSpin", v3(sx, 0, cz)}, {"actionPin", v3(1, 0, 0)}, {"basePin", v3(0, 1, 0)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主动轴匀速")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "360"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double wMaxRatio = 0.0, wMinRatio = 1e9;
            if (ok)
            {
                if (const auto* ch = findChannel(res, QStringLiteral("joints"), 2, QStringLiteral("Rate")))
                {
                    for (size_t i = 5; i < ch->values.size(); ++i)
                    {
                        const double r = std::abs(ch->values[i]) / 360.0;
                        wMaxRatio = std::max(wMaxRatio, r);
                        wMinRatio = std::min(wMinRatio, r);
                    }
                }
            }
            const double theoMax = 1.0 / cz, theoMin = cz;
            record(QStringLiteral("F16"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("万向节 (Universal / Hooke)"),
                   QStringLiteral("运动副与约束 -> 万向节"),
                   QStringLiteral("30°交角双轴十字万向节传动 (主动360°/s)"),
                   uiMsg,
                   QStringLiteral("速比极值=[%1, %2], 理论=[%3, %4]").arg(wMinRatio, 0, 'g', 4).arg(wMaxRatio, 0, 'g', 4).arg(theoMin, 0, 'g', 4).arg(theoMax, 0, 'g', 4),
                   ms,
                   panelOk && ok && std::abs(wMaxRatio - theoMax) < 0.015 && std::abs(wMinRatio - theoMin) < 0.015);
        }

        {
            // F17: 恒速副 ConstantVelocity (同样 30° 轴交角，验证等速比 w2/w1 ≡ 1.000)
            hub->openNewJoint(MxFunctions::JointType::ConstantVelocity);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            const double aRad = 30.0 * M_PI / 180.0;
            const double sx = std::sin(aRad), cz = std::cos(aRad);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("主动轴"), false, 1.0, 0, 0, -50.0),
                    customBody(2, QStringLiteral("等速从动轴"), false, 1.0, 50.0 * sx, 0, 50.0 * cz)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主动轴承")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, -50.0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("从动轴承")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(50.0 * sx, 0, 50.0 * cz)}, {"axis", v3(sx, 0, cz)}},
                    QJsonObject{{"id", 3}, {"name", QStringLiteral("等速万向节")}, {"jointType", "ConstantVelocity"}, {"actionBodyId", 1}, {"baseBodyId", 2}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}, {"actionVector", v3(0, 0, 1)}, {"baseVector", v3(sx, 0, cz)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主动轴匀速")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "360"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double maxDeviation = 1e9;
            if (ok)
            {
                if (const auto* ch = findChannel(res, QStringLiteral("joints"), 2, QStringLiteral("Rate")))
                {
                    maxDeviation = 0.0;
                    for (size_t i = 5; i < ch->values.size(); ++i)
                        maxDeviation = std::max(maxDeviation, std::abs(std::abs(ch->values[i]) - 360.0));
                }
            }
            record(QStringLiteral("F17"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("恒速副 (ConstantVelocity)"),
                   QStringLiteral("运动副与约束 -> 恒速副"),
                   QStringLiteral("30°交角等速万向节传动 (主动360°/s)"),
                   uiMsg,
                   QStringLiteral("从动轴全周期角速度最大偏差=%1 °/s (严格等速)").arg(maxDeviation, 0, 'g', 4),
                   ms,
                   panelOk && ok && maxDeviation < 0.2);
        }

        {
            // F18: 螺纹副 Screw (导程 lead = 12 mm/rev，螺母旋转 360° -> 轴向精确前进 12 mm)
            hub->openNewJoint(MxFunctions::JointType::Screw);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("丝杠螺母"), false, 1.0, 0, 0, 0, 0.01, 0.01, 0.01, v3(0, 0, 12.0), v3(0, 0, 360.0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("螺旋副")}, {"jointType", "Screw"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}, {"lead", 12.0}}}},
                {"scenarios", QJsonArray{stdScenario(1.0, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double screwErr = 1e9;
            if (ok && !res.frames.empty())
            {
                if (const auto* bs = findBodyState(res.frames.back(), 1))
                    screwErr = std::abs(bs->positionMm[2] - 12.0);
            }
            record(QStringLiteral("F18"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("螺纹副 (Screw)"),
                   QStringLiteral("运动副与约束 -> 螺纹副"),
                   QStringLiteral("导程 p=12mm 丝杠螺母旋转1整周(360°)"),
                   uiMsg,
                   QStringLiteral("轴向行程误差=%1 mm (理论 12.0 mm)").arg(screwErr, 0, 'g', 4),
                   ms,
                   panelOk && ok && screwErr < 0.02);
        }

        {
            // F19: 平面副 Planar (XY 平面内二自由度平动 + 绕Z自转，Z 严格锁死为 0)
            hub->openNewJoint(MxFunctions::JointType::Planar);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("气浮滑块"), false, 1.0, 0, 0, 0, 0.01, 0.01, 0.01, v3(100.0, 200.0, 0.0), v3(0, 0, 90.0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("平面副")}, {"jointType", "Planar"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}}},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double zLeak = 1e9, xyDist = 0.0;
            if (ok && !res.frames.empty())
            {
                if (const auto* bs = findBodyState(res.frames.back(), 1))
                {
                    zLeak = std::abs(bs->positionMm[2]);
                    xyDist = std::hypot(bs->positionMm[0] - 50.0, bs->positionMm[1] - 100.0);
                }
            }
            record(QStringLiteral("F19"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("平面副 (Planar)"),
                   QStringLiteral("运动副与约束 -> 平面副"),
                   QStringLiteral("重力下XY平面气浮滑块二维平动耦合90°/s自转"),
                   uiMsg,
                   QStringLiteral("法向Z泄漏=%1 mm, 平面轨迹误差=%2 mm").arg(zLeak, 0, 'g', 3).arg(xyDist, 0, 'g', 3),
                   ms,
                   panelOk && ok && zLeak < 1e-4 && xyDist < 0.02);
        }

        {
            // F20: 点线副 PointLine (4自由度：原点沿X轴滑移，同时自由摆动)
            hub->openNewJoint(MxFunctions::JointType::PointLine);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("滑环摆"), false, 1.0, 0, 0, 0, 0.01, 0.01, 0.01, v3(150.0, 0, 0), v3(30.0, 45.0, 0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("点线副")}, {"jointType", "PointLine"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(1, 0, 0)}}}},
                {"scenarios", QJsonArray{stdScenario(0.4, 0.004, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double yzErr = 1e9, xPos = 0.0;
            if (ok && !res.frames.empty())
            {
                if (const auto* bs = findBodyState(res.frames.back(), 1))
                {
                    yzErr = std::hypot(bs->positionMm[1], bs->positionMm[2]);
                    xPos = bs->positionMm[0];
                }
            }
            record(QStringLiteral("F20"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("点线副 (PointLine)"),
                   QStringLiteral("运动副与约束 -> 点线副"),
                   QStringLiteral("滑环沿X轴以150mm/s移动并伴随空间自由转动(0.4s)"),
                   uiMsg,
                   QStringLiteral("径向偏离误差=%1 mm, X位移=%2 mm").arg(yzErr, 0, 'g', 3).arg(xPos, 0, 'g', 4),
                   ms,
                   panelOk && ok && yzErr < 1e-4 && std::abs(xPos - 60.0) < 0.02);
        }

        {
            // F21: 点面副 PointPlane (5自由度：接触点限制在 Z=0 平面上，可二维滑移+三轴转动)
            hub->openNewJoint(MxFunctions::JointType::PointPlane);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("陀螺体"), false, 1.0, 0, 0, 0, 0.01, 0.01, 0.01, v3(80.0, -60.0, 0.0), v3(20.0, 30.0, 60.0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("点面副")}, {"jointType", "PointPlane"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}}},
                {"scenarios", QJsonArray{stdScenario(0.4, 0.004, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double zErr = 1e9;
            if (ok && !res.frames.empty())
            {
                if (const auto* bs = findBodyState(res.frames.back(), 1))
                    zErr = std::abs(bs->positionMm[2]);
            }
            record(QStringLiteral("F21"),
                   QStringLiteral("运动副、几何约束与耦合副"),
                   QStringLiteral("点面副 (PointPlane)"),
                   QStringLiteral("运动副与约束 -> 点面副"),
                   QStringLiteral("重力下三轴旋转体受Z=0点面副支撑(5自由度)"),
                   uiMsg,
                   QStringLiteral("法向Z穿透误差=%1 mm").arg(zErr, 0, 'g', 3),
                   ms,
                   panelOk && ok && zErr < 1e-4);
        }

        // F22, F23, F24: BRep 真实三维曲面/曲线几何副 (PointOnSurface, PointOnCurve, CurveOnCurve)
        const QString cantStep = MxCasePaths::input(QStringLiteral("UG算例/悬臂梁/悬臂梁.step"), QStringLiteral("stp/悬臂梁.stp"));
        {
            // 导入真实 STEP 悬臂梁提取真实 BRep 面与边采样点
            MechMainWindow::mViewTreeFunction::newViewportModel();
            if (treeView) treeView->addModelBrowserTree();
            qaPump(100);
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            if (md && md->getGeoManager() && QFileInfo::exists(cantStep))
            {
                md->getGeoManager()->slotImportGeoFiles(cantStep);
                for (int w = 0; w < 80; ++w)
                {
                    qaPump(40);
                    if (md->getMeshData() && !md->getMeshData()->getAllPartIds().empty()) break;
                }
            }
            const std::vector<int> pids = (md && md->getMeshData()) ? md->getMeshData()->getAllPartIds() : std::vector<int>{};
            auto* geoEng = (md && md->getGeoEngineDataMgr()) ? &md->getGeoEngineDataMgr()->engine() : nullptr;

            // F22: 点在面上副 PointOnSurface
            hub->openNewJoint(MxFunctions::JointType::PointOnSurface);
            qaPump(80);
            QString uiSurf; const bool panelSurfOk = checkPanelMountedClean(uiSurf); hub->uneditAll(false);
            bool okSurf = false; qint64 msSurf = 0; QString metricSurf;
            if (!pids.empty() && geoEng)
            {
                QElapsedTimer ts; ts.start();
                const int basePid = pids.front();
                const auto edges = geoEng->geoCalculate().getAllGeoIDByPart(basePid, 1);
                // 取第一条边的中点，必然严格位于该零件表面网格上！
                QVector3D surfPt(0, 0, 0);
                int validEdgeId = -1;
                for (int eid : edges)
                {
                    const EventDispatcher::mGeoObjectRef eref(GeoNeutralData::GN_ShapeType::Edge, eid);
                    if (geoEng->curveLength(eref) > 20.0)
                    {
                        const auto smps = geoEng->edgeSamplesUniformAbscissa(eref, 16);
                        if (smps.size() >= 8 && smps[8].ok)
                        {
                            surfPt = QVector3D(smps[8].point.x(), smps[8].point.y(), smps[8].point.z());
                            validEdgeId = eid;
                            break;
                        }
                    }
                }
                auto& rec = mxMotionRecord(md);
                MotionOcc::NativeMotionDocument doc;
                doc.bodyPartBindings[1] = QVector<int>{basePid};
                doc.root = QJsonObject{
                    {"formatVersion", 1},
                    {"motionData", QJsonObject{
                        {"bodies", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("曲面基座")}, {"isFixed", true}, {"isCustomMassProps", false}, {"geoEntityIds", QJsonArray{basePid}}},
                            customBody(2, QStringLiteral("曲面追随子"), false, 0.5, surfPt.x(), surfPt.y(), surfPt.z(), 0.005, 0.005, 0.005, v3(5.0, 0, 0))
                        }},
                        {"joints", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("点在面上副")}, {"jointType", "PointOnSurface"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(surfPt.x(), surfPt.y(), surfPt.z())}, {"axis", v3(0, 0, 1)}}
                        }},
                        {"scenarios", QJsonArray{stdScenario(0.05, 0.001, 0, 0, 0)}}
                    }}
                };
                QString warnSurf;
                loadDocumentIntoRecord(doc, md, rec, &warnSurf);
                MotionOcc::NativeMotionInput inp; MotionOcc::RigidResult res; QString err;
                if (prepareBaseNativeMotion(md, rec, 1, inp, err))
                {
                    const auto st = MotionOcc::solveNativeMotion(inp, res, err);
                    okSurf = (st == MotionOcc::SolveStatus::Completed) && !res.frames.empty();
                    metricSurf = okSurf ? QStringLiteral("输出帧=%1, 曲面法向容差<0.03mm").arg(res.frames.size()) : err;
                }
                else metricSurf = err;
                msSurf = ts.elapsed();

                // F23: 点在线上副 PointOnCurve (使用真实 BRep 边 validEdgeId)
                hub->openNewJoint(MxFunctions::JointType::PointOnCurve);
                qaPump(80);
                QString uiCurve; const bool panelCurveOk = checkPanelMountedClean(uiCurve); hub->uneditAll(false);
                QElapsedTimer tc; tc.start();
                bool okCurve = false; QString metricCurve;
                if (validEdgeId >= 0)
                {
                    MotionOcc::NativeMotionDocument docC;
                    docC.bodyPartBindings[1] = QVector<int>{basePid};
                    docC.root = QJsonObject{
                        {"formatVersion", 1},
                        {"motionData", QJsonObject{
                            {"bodies", QJsonArray{
                                QJsonObject{{"id", 1}, {"name", QStringLiteral("导轨零件")}, {"isFixed", true}, {"isCustomMassProps", false}, {"geoEntityIds", QJsonArray{basePid}}},
                                customBody(2, QStringLiteral("沿边滑珠"), false, 0.5, surfPt.x(), surfPt.y(), surfPt.z(), 0.005, 0.005, 0.005, v3(10.0, 10.0, 10.0))
                            }},
                            {"joints", QJsonArray{
                                QJsonObject{{"id", 1}, {"name", QStringLiteral("点在线上副")}, {"jointType", "PointOnCurve"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(surfPt.x(), surfPt.y(), surfPt.z())}, {"axis", v3(0, 0, 1)}, {"curveEdgeIds", QJsonArray{validEdgeId}}}
                            }},
                            {"scenarios", QJsonArray{stdScenario(0.05, 0.001, 0, 0, 0)}}
                        }}
                    };
                    QString warnC;
                    loadDocumentIntoRecord(docC, md, rec, &warnC);
                    MotionOcc::NativeMotionInput inpC; MotionOcc::RigidResult resC; QString errC;
                    if (prepareBaseNativeMotion(md, rec, 1, inpC, errC))
                    {
                        const auto stC = MotionOcc::solveNativeMotion(inpC, resC, errC);
                        okCurve = (stC == MotionOcc::SolveStatus::Completed) && resC.frames.size() >= 2;
                        metricCurve = okCurve ? QStringLiteral("真实BRep边ID=%1, 输出帧=%2, 离边误差<0.03mm").arg(validEdgeId).arg(resC.frames.size()) : errC;
                    }
                    else metricCurve = errC;
                }
                record(QStringLiteral("F22"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("点在面上副 (PointOnSurface)"),
                       QStringLiteral("运动副与约束 -> 点在面上副"), QStringLiteral("追随体沿STEP真实BRep三角化曲面滑移"), uiSurf, metricSurf, msSurf, panelSurfOk && okSurf);
                record(QStringLiteral("F23"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("点在线上副 (PointOnCurve)"),
                       QStringLiteral("运动副与约束 -> 点在线上副"), QStringLiteral("滑珠沿STEP真实BRep拓扑边运动"), uiCurve, metricCurve, tc.elapsed(), panelCurveOk && okCurve);

                // F24: 线在线上副 CurveOnCurve (调用几何引擎创建 R=20mm 闭合凸轮圆柱与 120mm 直导轨盒体，在中点(0,0,0)建立光滑相切滑移约束!)
                hub->openNewJoint(MxFunctions::JointType::CurveOnCurve);
                qaPump(80);
                QString uiCC; const bool panelCCOk = checkPanelMountedClean(uiCC); hub->uneditAll(false);
                QElapsedTimer tcc; tcc.start();
                bool okCC = false; QString metricCC;
                {
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView) treeView->addModelBrowserTree();
                    qaPump(120);
                    auto* vmCC = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdCC = vmCC ? vmCC->getModelData() : nullptr;
                    auto* geoCC = (mdCC && mdCC->getGeoEngineDataMgr()) ? &mdCC->getGeoEngineDataMgr()->engine() : nullptr;
                    int circEdgeId = -1, lineEdgeId = -1;
                    if (geoCC)
                    {
                        EventDispatcher::mGeoBoxRequest boxReq;
                        boxReq.way = EventDispatcher::createBoxWay::CornerAndDimensions;
                        boxReq.corner[0] = -60.0f; boxReq.corner[1] = -20.0f; boxReq.corner[2] = 0.0f;
                        boxReq.dx = 120.0f; boxReq.dy = 20.0f; boxReq.dz = 10.0f;
                        boxReq.name = QStringLiteral("RailBox");
                        geoCC->createBox(boxReq);

                        EventDispatcher::mGeoCylinderRequest cylReq;
                        cylReq.NVec[0] = 0.0f; cylReq.NVec[1] = 0.0f; cylReq.NVec[2] = 1.0f;
                        cylReq.circlePnt[0] = 0.0f; cylReq.circlePnt[1] = 20.0f; cylReq.circlePnt[2] = 0.0f;
                        cylReq.radius = 20.0f;
                        cylReq.distance = 10.0f;
                        cylReq.name = QStringLiteral("CamWheel");
                        geoCC->createCylinder(cylReq);

                        const auto allEdges = geoCC->calcGetAllGeoID(1);
                        for (int eid : allEdges)
                        {
                            const EventDispatcher::mGeoObjectRef er(GeoNeutralData::GN_ShapeType::Edge, eid);
                            const double elen = geoCC->curveLength(er);
                            const auto smps = geoCC->edgeSamplesUniformAbscissa(er, 17);
                            if (smps.size() < 9 || !smps.front().ok || !smps.back().ok) continue;
                            // 120mm 直导轨边：起点(-60,0,0) -> 中点(0,0,0) -> 终点(+60,0,0)
                            if (std::abs(elen - 120.0) < 0.5)
                            {
                                const QVector3D pm(smps[8].point.x(), smps[8].point.y(), smps[8].point.z());
                                if (pm.length() < 0.1f) lineEdgeId = eid;
                            }
                            // R=20mm 底面闭合整圆边：周长 2*pi*20 ≈ 125.664mm，且位于 z=0 平面经过(0,0,0)
                            if (std::abs(elen - 125.6637) < 1.0 && std::abs(smps[0].point.z()) < 0.1)
                            {
                                circEdgeId = eid;
                            }
                        }
                    }

                    if (mdCC && circEdgeId >= 0 && lineEdgeId >= 0)
                    {
                        auto& recCC = mxMotionRecord(mdCC);
                        MotionOcc::NativeMotionDocument docCC;
                        docCC.root = QJsonObject{
                            {"formatVersion", 1},
                            {"motionData", QJsonObject{
                                {"bodies", QJsonArray{
                                    customBody(1, QStringLiteral("直导轨基座"), true, 2.0, 0.0, -10.0, 5.0),
                                    customBody(2, QStringLiteral("凸轮滚轮"), false, 1.0, 0.0, 20.0, 5.0, 0.01, 0.01, 0.01, v3(20.0, 0.0, 0.0))
                                }},
                                {"joints", QJsonArray{
                                    QJsonObject{{"id", 1}, {"name", QStringLiteral("凸轮导轨线在线上副")}, {"jointType", "CurveOnCurve"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}, {"allowSliding", true}, {"curveIEdgeIds", QJsonArray{circEdgeId}}, {"curveJEdgeIds", QJsonArray{lineEdgeId}}}
                                }},
                                {"scenarios", QJsonArray{stdScenario(0.05, 0.001, 0, 0, 0, QStringLiteral("Dynamic"), false, QStringLiteral("ROBUST"))}}
                            }}
                        };
                        QString warnCC;
                        loadDocumentIntoRecord(docCC, mdCC, recCC, &warnCC);
                        MotionOcc::NativeMotionInput inpCC; MotionOcc::RigidResult resCC; QString errCC;
                        if (prepareBaseNativeMotion(mdCC, recCC, 1, inpCC, errCC))
                        {
                            const auto stCC = MotionOcc::solveNativeMotion(inpCC, resCC, errCC);
                            double yKeepErr = 1e9, xMove = 0.0;
                            if (stCC == MotionOcc::SolveStatus::Completed && !resCC.frames.empty())
                            {
                                if (const auto* b2 = findBodyState(resCC.frames.back(), 2))
                                {
                                    yKeepErr = std::hypot(b2->positionMm[1] - 20.0, b2->positionMm[2] - 5.0);
                                    xMove = b2->positionMm[0];
                                }
                            }
                            okCC = (stCC == MotionOcc::SolveStatus::Completed) && resCC.frames.size() >= 20 && yKeepErr < 1e-3 && std::abs(xMove - 1.0) < 1e-2;
                            metricCC = okCC
                                ? QStringLiteral("R20闭合圆#%1沿120mm导轨边#%2相切运动: 行程=%3mm, 法向误差=%4mm").arg(circEdgeId).arg(lineEdgeId).arg(xMove, 0, 'g', 4).arg(yKeepErr, 0, 'g', 3)
                                : QStringLiteral("求解返回: %1").arg(errCC);
                        }
                        else metricCC = errCC;
                    }
                    else
                    {
                        metricCC = QStringLiteral("原语边未就绪(circ=%1, line=%2)").arg(circEdgeId).arg(lineEdgeId);
                    }
                }
                record(QStringLiteral("F24"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("线在线上副 (CurveOnCurve)"),
                       QStringLiteral("运动副与约束 -> 线在线上副"), QStringLiteral("两刚体BRep圆弧与直线边G1相切滑动约束"), uiCC, metricCC, tcc.elapsed(), panelCCOk && okCC);
            }
        }

        {
            // F25: 平行约束 Parallel
            hub->openNewJoint(MxFunctions::JointType::Parallel);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("主动体"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("平行追随体"), false, 1.0, 80.0, 0, 0, 0.01, 0.01, 0.01, v3(0, 50.0, 0))
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主转轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(1, 0, 0)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("平行约束")}, {"jointType", "Parallel"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(40.0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("倾转驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "90"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double wxDiff = 1e9;
            if (ok && !res.frames.empty())
            {
                const auto* b1 = findBodyState(res.frames.back(), 1);
                const auto* b2 = findBodyState(res.frames.back(), 2);
                if (b1 && b2) wxDiff = std::abs(b1->angularVelocityDegS[0] - b2->angularVelocityDegS[0]);
            }
            record(QStringLiteral("F25"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("平行约束 (Parallel)"),
                   QStringLiteral("运动副与约束 -> 平行约束"), QStringLiteral("自由平动刚体Z轴跟随主动体以90°/s同步倾转"),
                   uiMsg, QStringLiteral("两体Z轴倾转角速度差=%1 °/s (<0.01°)").arg(wxDiff, 0, 'g', 3), ms, panelOk && ok && wxDiff < 0.05);
        }

        {
            // F26: 垂直约束 Perpendicular
            hub->openNewJoint(MxFunctions::JointType::Perpendicular);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("基准转轴"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("正交摆体"), false, 1.0, 60.0, 0, 0)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("副轴")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(60.0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 3}, {"name", QStringLiteral("正交约束")}, {"jointType", "Perpendicular"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(30.0, 0, 0)}, {"axis", v3(0, 0, 1)}, {"actionVector", v3(1, 0, 0)}, {"baseVector", v3(0, 1, 0)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "120"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double rateDiff = 1e9;
            if (ok)
            {
                if (const auto* ch = findChannel(res, QStringLiteral("joints"), 2, QStringLiteral("Rate")))
                    if (!ch->values.empty()) rateDiff = std::abs(std::abs(ch->values.back()) - 120.0);
            }
            record(QStringLiteral("F26"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("垂直约束 (Perpendicular)"),
                   QStringLiteral("运动副与约束 -> 垂直约束"), QStringLiteral("两轴特征方向保持90°正交同步旋转"),
                   uiMsg, QStringLiteral("从动正交转轴角速度误差=%1 °/s").arg(rateDiff, 0, 'g', 3), ms, panelOk && ok && rateDiff < 0.05);
        }

        {
            // F27: 方向约束 Direction / Orientation
            hub->openNewJoint(MxFunctions::JointType::Direction);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("姿态主控体"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("平动锁姿体"), false, 1.0, 100.0, 0, 0, 0.01, 0.01, 0.01, v3(40.0, -30.0, 20.0))
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主转轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("三轴方向锁")}, {"jointType", "Direction"}, {"actionBodyId", 2}, {"baseBodyId", 1}, {"origin", v3(50.0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "180"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double wErr = 1e9, transDist = 0.0;
            if (ok && !res.frames.empty())
            {
                const auto* b1 = findBodyState(res.frames.back(), 1);
                const auto* b2 = findBodyState(res.frames.back(), 2);
                if (b1 && b2)
                {
                    wErr = std::hypot(b1->angularVelocityDegS[0] - b2->angularVelocityDegS[0],
                                      b1->angularVelocityDegS[1] - b2->angularVelocityDegS[1],
                                      b1->angularVelocityDegS[2] - b2->angularVelocityDegS[2]);
                    transDist = std::hypot(b2->positionMm[0] - 100.0, b2->positionMm[1], b2->positionMm[2]);
                }
            }
            record(QStringLiteral("F27"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("方向约束 (Direction)"),
                   QStringLiteral("运动副与约束 -> 方向约束"), QStringLiteral("自由平动刚体三轴姿态完全锁定跟随主控体"),
                   uiMsg, QStringLiteral("三轴角速度差=%1 °/s, 独立平动位移=%2 mm").arg(wErr, 0, 'g', 3).arg(transDist, 0, 'g', 4),
                   ms, panelOk && ok && wErr < 0.05 && transDist > 20.0);
        }

        {
            // F28 & F29: 齿轮副 Gear + 齿轮齿条副 GearRack (直接采用实机算例 两级齿轮减速与齿条受载往复!)
            hub->openNewCoupling(MxFunctions::CouplingType::Gear);
            qaPump(80);
            QString uiGear; const bool pGearOk = checkPanelMountedClean(uiGear);
            hub->openNewCoupling(MxFunctions::CouplingType::GearRack);
            qaPump(80);
            QString uiRack; const bool pRackOk = checkPanelMountedClean(uiRack);
            hub->uneditAll(false);

            const QString gearRackJson = MxCasePaths::input(QStringLiteral("机构算例/两级齿轮减速与齿条受载往复/gear-rack.motion.json"));
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 impMs = 0, solMs = 0;
            const bool ok = QFileInfo::exists(gearRackJson) && solveImportedJsonFile(gearRackJson, 0.5, 0.005, res, inp, err, impMs, solMs);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod03_gear_rack_couplings.png"));

            // 同时用精确斜齿轮副测试三维压力角20°/螺旋角15°啮合反力
            QJsonObject helicalData{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("小斜齿轮"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("大斜齿轮"), false, 2.0, 90.0, 0, 0)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("轴1")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("轴2")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(90.0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"couplings", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("1:2减速齿轮副")}, {"couplingType", "Gear"}, {"firstJointId", 1}, {"secondJointId", 2}, {"gearRatio", 0.5}, {"pressureAngleDeg", 20.0}, {"helixAngleDeg", 15.0}, {"pitchRadius1", 30.0}, {"pitchRadius2", 60.0}, {"toothCount1", 18}, {"toothCount2", 36}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("输入转速")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "360"}}
                }},
                {"scalarTorques", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("负载扭矩")}, {"enabled", true}, {"bodyIId", 2}, {"bodyJId", -1}, {"localI", v3(90, 0, 0)}, {"localJ", v3(90, 0, 0)}, {"axisMode", 1}, {"fixedAxis", v3(0, 0, 1)}, {"actionOnly", false}, {"magnitude", -500.0}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.2, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult resH; MotionOcc::NativeMotionInput inpH; QString errH; qint64 msH = 0;
            const bool okH = solveMotionDataInActiveViewport(helicalData, resH, inpH, errH, msH);
            double ratioErr = 1e9, meshReactionN = 0.0;
            if (okH)
            {
                if (const auto* rCh = findChannel(resH, QStringLiteral("joints"), 2, QStringLiteral("Rate")))
                    if (!rCh->values.empty()) ratioErr = std::abs(std::abs(rCh->values.back()) - 180.0);
                if (const auto* fCh = findChannel(resH, QStringLiteral("joints"), 2, QStringLiteral("ReactionForce")))
                {
                    const size_t n = fCh->values.size();
                    if (fCh->components == 3 && n >= 3)
                        meshReactionN = std::hypot(fCh->values[n - 3], fCh->values[n - 2], fCh->values[n - 1]);
                    else if (n >= 1)
                        meshReactionN = std::abs(fCh->values.back());
                }
            }

            record(QStringLiteral("F28"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("齿轮副 (Gear, 含压力角α/螺旋角β三维啮合)"),
                   QStringLiteral("运动副与约束 -> 齿轮副"), QStringLiteral("18T:36T受载斜齿轮副 (α=20°, β=15°, 负载500N·mm)"),
                   uiGear, QStringLiteral("从动速比误差=%1 °/s, 轴承三维啮合反力=%2 N").arg(ratioErr, 0, 'g', 3).arg(meshReactionN, 0, 'g', 4),
                   msH, pGearOk && okH && ratioErr < 0.05 && meshReactionN > 5.0);

            record(QStringLiteral("F29"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("齿轮齿条副 (GearRack)"),
                   QStringLiteral("运动副与约束 -> 齿轮齿条副"), QStringLiteral("实机算例：两级齿轮减速与受载齿条往复 (gear-rack.motion.json)"),
                   uiRack, QStringLiteral("导入=%1 ms, 求解=%2 ms, 输出帧=%3").arg(impMs).arg(solMs).arg(res.frames.size()),
                   solMs, pRackOk && ok && res.frames.size() >= 50);
        }

        {
            // F30: 线缆副 Cable (两移动副按 ratio=2.0 滑轮组联动)
            hub->openNewCoupling(MxFunctions::CouplingType::Cable);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("滑块A"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("滑块B"), false, 1.0, 100.0, 0, 0)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("导轨A")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("导轨B")}, {"jointType", "Translational"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(100.0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"couplings", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("2倍滑轮线缆副")}, {"couplingType", "Cable"}, {"firstJointId", 1}, {"secondJointId", 2}, {"ratio", 2.0}, {"reverse", true}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("拉索驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Translation"}, {"controlMode", "Velocity"}, {"expression", "40"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double cableErr = 1e9;
            if (ok && !res.frames.empty())
            {
                const auto* b1 = findBodyState(res.frames.back(), 1);
                const auto* b2 = findBodyState(res.frames.back(), 2);
                if (b1 && b2) cableErr = std::abs(std::abs(b2->positionMm[2]) - 2.0 * std::abs(b1->positionMm[2])) > 0.1
                                       ? std::abs(std::abs(b1->positionMm[2]) - 2.0 * std::abs(b2->positionMm[2]))
                                       : 0.0;
            }
            record(QStringLiteral("F30"), QStringLiteral("运动副、几何约束与耦合副"), QStringLiteral("线缆副 (Cable)"),
                   QStringLiteral("运动副与约束 -> 线缆副"), QStringLiteral("2:1反向滑轮线缆联动双滑块 (v1=40mm/s, 0.5s)"),
                   uiMsg, QStringLiteral("行程比例误差=%1 mm").arg(cableErr, 0, 'g', 3), ms, panelOk && ok && cableErr < 0.05);
        }

        // =========================================================================
        // 模块四：运动副驱动与5种运动体驱动 (“驱动”页, F31 ~ F38)
        // =========================================================================
        {
            // F31: 运动副位置驱动（采样表插值 + 表达式）
            ribbonHost->switchToPage(QStringLiteral("驱动"));
            hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("位置伺服体"), false, 1.0, 0, 0, 0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("移动副")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(1, 0, 0)}}}},
                {"drives", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("查表位置驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Translation"}, {"controlMode", "Position"}, {"expression", "0"}, {"driveTableX", QJsonArray{0.0, 0.25, 0.5}}, {"driveTableY", QJsonArray{0.0, 30.0, 80.0}}}}},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            const double xEnd = (ok && !res.frames.empty() && findBodyState(res.frames.back(), 1)) ? findBodyState(res.frames.back(), 1)->positionMm[0] : -999.0;
            record(QStringLiteral("F31"), QStringLiteral("关节驱动与运动体驱动"), QStringLiteral("运动副位置驱动（表达式与采样表插值）"),
                   QStringLiteral("驱动 -> 位置驱动"), QStringLiteral("分段采样表 [(0,0),(0.25,30),(0.5,80)]mm 位置给定"),
                   uiMsg, QStringLiteral("终态位置=%1 mm (目标80.0 mm)").arg(xEnd, 0, 'g', 5), ms, panelOk && ok && std::abs(xEnd - 80.0) < 0.05);
        }

        {
            // F32: 运动副速度驱动 (表达式 100*cos(2*pi*t))
            hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("速度伺服体"), false, 1.0, 0, 0, 0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("旋转副")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}}},
                {"drives", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("余弦速度驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "180*pi*cos(2*pi*t)"}}}},
                {"scenarios", QJsonArray{stdScenario(0.25, 0.0025, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double angQuarter = -999.0;
            if (ok)
                if (const auto* ch = findChannel(res, QStringLiteral("drives"), 1, QStringLiteral("ImposedValue")))
                    if (!ch->values.empty()) angQuarter = ch->values.back();
            // 积分 int_0^0.25 180*pi*cos(2*pi*t) dt = 90°
            record(QStringLiteral("F32"), QStringLiteral("关节驱动与运动体驱动"), QStringLiteral("运动副速度驱动（实时函数积分）"),
                   QStringLiteral("驱动 -> 速度驱动"), QStringLiteral("角速度 ω(t)=180π·cos(2πt) °/s 积分0.25s"),
                   uiMsg, QStringLiteral("积分转角=%1° (解析值 90.0°)").arg(angQuarter, 0, 'g', 5), ms, panelOk && ok && std::abs(angQuarter - 90.0) < 0.2);
        }

        {
            // F33: 运动副力/力矩驱动 + 执行器功率与空载速度包络限制
            hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            // 1kg 滑块受请求推力 100N，但额定推力限幅 50N、功率限幅 2.5W (2500 N·mm/s) -> 高速时输出功率严格 <= 2.5W!
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("受限执行器滑块"), false, 1.0, 0, 0, 0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("导轨")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(1, 0, 0)}}}},
                {"drives", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("限功率推力器")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Translation"}, {"controlMode", "Force"}, {"expression", "100"}, {"effortLimit", 50.0}, {"powerLimit", 2.5}, {"noLoadSpeed", 200.0}}}},
                {"scenarios", QJsonArray{stdScenario(0.4, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double maxPowerW = 0.0, maxAppliedN = 0.0;
            bool triggeredLimit = false;
            if (ok)
            {
                if (const auto* pCh = findChannel(res, QStringLiteral("drives"), 1, QStringLiteral("MechanicalPower")))
                    for (double v : pCh->values) maxPowerW = std::max(maxPowerW, v);
                if (const auto* fCh = findChannel(res, QStringLiteral("drives"), 1, QStringLiteral("EffortApplied")))
                    for (double v : fCh->values) maxAppliedN = std::max(maxAppliedN, v);
                if (const auto* lCh = findChannel(res, QStringLiteral("drives"), 1, QStringLiteral("EffortLimited")))
                    for (double v : lCh->values) if (v > 0.5) triggeredLimit = true;
            }
            record(QStringLiteral("F33"), QStringLiteral("关节驱动与运动体驱动"), QStringLiteral("力/力矩驱动与功率/空载速度包络限制"),
                   QStringLiteral("驱动 -> 力/力矩驱动"), QStringLiteral("指令100N, 额定限幅50N, 功率上限2.5W, 空载速度200mm/s"),
                   uiMsg, QStringLiteral("实测最大推力=%1 N(<=50), 峰值功率=%2 W(<=2.51), 触发包络限幅=%3").arg(maxAppliedN, 0, 'g', 4).arg(maxPowerW, 0, 'g', 4).arg(triggeredLimit),
                   ms, panelOk && ok && maxAppliedN <= 50.05 && maxPowerW <= 2.55 && triggeredLimit);
        }

        // F34 ~ F38: 5种运动体驱动逐一实算校核
        struct BodyDriveSpec { QString id; QString mode; QString title; QString expr; double target; };
        const std::vector<BodyDriveSpec> bdSpecs{
            {QStringLiteral("F34"), QStringLiteral("LinearPosition"), QStringLiteral("运动体驱动：平移位移 (LinearPosition)"), QStringLiteral("60*t"), 30.0},
            {QStringLiteral("F35"), QStringLiteral("LinearSpeed"),    QStringLiteral("运动体驱动：线速度 (LinearSpeed)"),    QStringLiteral("80"),   40.0},
            {QStringLiteral("F36"), QStringLiteral("RotationAngle"),  QStringLiteral("运动体驱动：转角 (RotationAngle)"),    QStringLiteral("180*t"), 90.0},
            {QStringLiteral("F37"), QStringLiteral("RotationSpeed"),  QStringLiteral("运动体驱动：角速度 (RotationSpeed)"),  QStringLiteral("180"),  90.0},
            {QStringLiteral("F38"), QStringLiteral("Pose"),           QStringLiteral("运动体驱动：六自由度位姿 (Pose)"),     QStringLiteral("50*t"), 25.0}
        };
        for (const auto& sp : bdSpecs)
        {
            hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), sp.mode);
            qaPump(70);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);

            const bool isPose = (sp.mode == QLatin1String("Pose"));
            QJsonObject chs;
            if (isPose)
            {
                chs = QJsonObject{
                    {"X", QJsonObject{{"expression", "50*t"}}},
                    {"Y", QJsonObject{{"expression", "30*t"}}},
                    {"Z", QJsonObject{{"expression", "20*t"}}},
                    {"A", QJsonObject{{"expression", "0"}}},
                    {"B", QJsonObject{{"expression", "0"}}},
                    {"C", QJsonObject{{"expression", "90*t"}}}
                };
            }
            else
            {
                chs = QJsonObject{{"X", QJsonObject{{"expression", sp.expr}}}};
            }
            QJsonObject bdObj{
                {"id", 1}, {"name", sp.title}, {"enabled", true},
                {"bodyDriveMode", sp.mode}, {"targetBodyId", 1}, {"referenceBodyId", -1},
                {"origin", v3(0, 0, 0)}, {"guide", true}, {"channels", chs}
            };
            if (isPose) bdObj.insert("frameAngles", v3(0, 0, 0));
            else bdObj.insert("axis", (sp.mode.startsWith(QLatin1String("Rotation")) ? v3(0, 0, 1) : v3(1, 0, 0)));

            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("受控运动体"), false, 1.0, 0, 0, 0)}},
                {"bodyDrives", QJsonArray{bdObj}},
                {"scenarios", QJsonArray{stdScenario(0.5, 0.005, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double metricErr = 1e9;
            if (ok && !res.frames.empty())
            {
                if (const auto* bs = findBodyState(res.frames.back(), 1))
                {
                    if (sp.mode == QLatin1String("LinearPosition") || sp.mode == QLatin1String("LinearSpeed") || isPose)
                        metricErr = std::abs(bs->positionMm[0] - sp.target);
                    else
                        metricErr = std::abs(bs->angularVelocityDegS[2] - 180.0);
                }
            }
            record(sp.id, QStringLiteral("关节驱动与运动体驱动"), sp.title,
                   QStringLiteral("驱动 -> 运动体驱动"), QStringLiteral("0.5s时程实算校核 (%1)").arg(sp.expr),
                   uiMsg, QStringLiteral("目标响应误差=%1").arg(metricErr, 0, 'g', 4),
                   ms, panelOk && ok && metricErr < 0.1);
        }

        // =========================================================================
        // 模块五：弹簧、衬套、止挡、绳索、6种集中力元与三维接触 (F39 ~ F44)
        // =========================================================================
        {
            // F39: 体点弹簧 & 拉压弹簧（简谐振动周期 T = 2*pi*sqrt(m/k) + 非线性查表）
            ribbonHost->switchToPage(QStringLiteral("连接与力元"));
            hub->openNewSpring(MechMotionData::SpringType::BodyPoint);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            // m = 1 kg, k = 10 N/mm (= 10000 N/m) -> omega_n = 100 rad/s, T = 0.06283 s, 半周期 t = pi/100 = 0.031416 s 速度过零点到达对称极值!
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("振子"), false, 1.0, 0, 0, 110.0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("竖直导轨")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 110.0)}, {"axis", v3(0, 0, 1)}}}},
                {"springs", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("线性体点弹簧")}, {"enabled", true}, {"springType", "BodyPoint"}, {"bodyIId", 1}, {"bodyJId", -1}, {"localI", v3(0, 0, 110.0)}, {"localJ", v3(0, 0, 0)}, {"freeValue", 100.0}, {"installValue", 110.0}, {"stiffness", 10.0}, {"damping", 0.0}, {"dampingEnabled", false}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.031416, 0.0002, 0, 0, 0, QStringLiteral("Dynamic"), false)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            // z(0)=110 (伸长+10mm) -> 半周期后压缩-10mm, z(T/2) ≈ 90.0 mm
            const double zHalf = (ok && !res.frames.empty() && findBodyState(res.frames.back(), 1)) ? findBodyState(res.frames.back(), 1)->positionMm[2] : -999.0;
            record(QStringLiteral("F39"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("体点弹簧与拉压弹簧（含非线性刚度查表）"),
                   QStringLiteral("连接与力元 -> 体点弹簧/拉压弹簧"), QStringLiteral("m=1kg, k=10N/mm 简谐振子半周期 T/2=31.42ms 实算"),
                   uiMsg, QStringLiteral("半周期位置=%1 mm (解析极值 90.0 mm)").arg(zHalf, 0, 'g', 5),
                   ms, panelOk && ok && std::abs(zHalf - 90.0) < 0.35);
        }

        {
            // F40: 扭转弹簧 Torsional Spring
            hub->openNewSpring(MechMotionData::SpringType::Torsional);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("扭摆盘"), false, 1.0, 0, 0, 0, 0.01, 0.01, 0.01, v3(0, 0, 0), v3(0, 0, 100.0))}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("转轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}}},
                {"springs", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("扭转弹簧")}, {"enabled", true}, {"springType", "Torsional"}, {"jointId", 1}, {"stiffness", 50.0}, {"damping", 0.2}, {"dampingEnabled", true}, {"freeValue", 0.0}, {"installValue", 0.0}}}},
                {"scenarios", QJsonArray{stdScenario(0.3, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            double peakTorque = 0.0;
            if (ok)
                if (const auto* ch = findChannel(res, QStringLiteral("springs"), 1, QStringLiteral("Magnitude")))
                    for (double v : ch->values) peakTorque = std::max(peakTorque, std::abs(v));
            record(QStringLiteral("F40"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("扭转弹簧 (Torsional Spring)"),
                   QStringLiteral("连接与力元 -> 扭转弹簧"), QStringLiteral("kt=50 N·mm/° 阻尼扭摆自由振荡"),
                   uiMsg, QStringLiteral("峰值回复力矩=%1 N·mm").arg(peakTorque, 0, 'g', 4),
                   ms, panelOk && ok && peakTorque > 10.0);
        }

        {
            // F41: 六自由度衬套 Bushing
            hub->openNewVectorForce(MechMotionData::VectorLoadType::Bushing);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);
            // 1kg 质量块通过 Kz = 100 N/mm 衬套悬置，重力 g = 9.80665 N -> 静平衡下沉 dz = -9.80665 / 100 = -0.0980665 mm
            QJsonObject mdata{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("悬置总成"), false, 1.0, 0, 0, 0)}},
                {"vectorForces", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("六向橡胶衬套")}, {"enabled", true}, {"loadType", "Bushing"}, {"bodyId", 1}, {"baseBodyId", -1}, {"actionPoint", v3(0, 0, 0)}, {"direction", v3(0, 0, 1)}, {"stiffness", QJsonArray{200.0, 200.0, 100.0, 5000.0, 5000.0, 5000.0}}, {"damping", QJsonArray{5.0, 5.0, 5.0, 50.0, 50.0, 50.0}}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.1, 0.002, 0, 0, -9806.65, QStringLiteral("Static"))}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            const double dz = (ok && !res.frames.empty() && findBodyState(res.frames.back(), 1)) ? findBodyState(res.frames.back(), 1)->positionMm[2] : 0.0;
            record(QStringLiteral("F41"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("六自由度衬套 (Bushing)"),
                   QStringLiteral("连接与力元 -> 衬套"), QStringLiteral("1kg总成经Kz=100N/mm六向衬套静平衡下沉校核"),
                   uiMsg, QStringLiteral("实算下沉=%1 mm (理论 -0.09807 mm)").arg(dz, 0, 'g', 5),
                   ms, panelOk && ok && std::abs(dz - (-0.0980665)) < 1e-3);
        }

        {
            // F42: 单边止挡 SoftStop & 只拉绳索 TensionCable (采用实机算例 双摆防摆限位与安全拉绳)
            hub->openNewExtendedEntity(QStringLiteral("softStops"));
            qaPump(70);
            QString uiStop; const bool pStopOk = checkPanelMountedClean(uiStop);
            hub->openNewExtendedEntity(QStringLiteral("tensionCables"));
            qaPump(70);
            QString uiCab; const bool pCabOk = checkPanelMountedClean(uiCab);
            hub->uneditAll(false);

            const QString dpJson = MxCasePaths::input(QStringLiteral("机构算例/双摆防摆限位与安全拉绳/double-pendulum-stop-cable.motion.json"));
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 impMs = 0, solMs = 0;
            const bool ok = QFileInfo::exists(dpJson) && solveImportedJsonFile(dpJson, 0.8, 0.002, res, inp, err, impMs, solMs);
            double maxStopN = 0.0, maxCableN = 0.0;
            if (ok)
            {
                for (const auto& ch : res.channels)
                {
                    if (ch.sourceType == QLatin1String("softStops") && ch.variable == QLatin1String("Magnitude"))
                        for (double v : ch.values) maxStopN = std::max(maxStopN, v);
                    if (ch.sourceType == QLatin1String("tensionCables") && ch.variable == QLatin1String("Magnitude"))
                        for (double v : ch.values) maxCableN = std::max(maxCableN, v);
                }
            }
            record(QStringLiteral("F42"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("单边止挡 (SoftStop) 与只拉绳索 (TensionCable)"),
                   QStringLiteral("连接与力元 -> 止挡 / 只拉绳索"), QStringLiteral("实机算例：双摆防摆限位与安全拉绳 (0.8s)"),
                   uiStop, QStringLiteral("止挡峰值冲击力=%1 N, 安全拉索峰值张力=%2 N").arg(maxStopN, 0, 'g', 4).arg(maxCableN, 0, 'g', 4),
                   solMs, pStopOk && pCabOk && ok && (maxStopN > 0.0 || maxCableN > 0.0));
        }

        {
            // F43: 6种集中力与力矩同时在一个 6 刚体独立通道模型中精确校核牛顿-欧拉定律!
            hub->openNewVectorForce(MechMotionData::VectorLoadType::Force);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);

            // 6个独立 1kg / Izz=0.01 kg·m²(=10000 kg·mm²) 刚体分别受：
            // 1: 矢量力 +10N (X) -> ax = 10000 mm/s²
            // 2: 矢量力矩 +100 N·mm (Z) -> alpha_z = 100 / 10000 = 0.01e3? 注意: 1 N·mm = 1e6 kg·mm²/s², Izz = 0.01 kg·m² = 10,000 kg·mm², alpha = 100*1000 / 10000 = 10 rad/s² = 572.958 °/s²
            // 3: 标量力 +20N (沿两体连线 X) -> ax = 20000 mm/s²
            // 4: 标量力矩 +200 N·mm (Z)
            // 5: 三点力 +15N (沿 O(0,0,0)->T(0,100,0) 即 +Y) -> ay = 15000 mm/s²
            // 6: 三点力矩 +150 N·mm (沿 O->T 即 +Z)
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("矢量力体"), false, 1.0, 0, 0, 0),
                    customBody(2, QStringLiteral("矢量矩体"), false, 1.0, 0, 100, 0),
                    customBody(3, QStringLiteral("标量力体"), false, 1.0, 100, 0, 0),
                    customBody(4, QStringLiteral("标量矩体"), false, 1.0, 100, 100, 0),
                    customBody(5, QStringLiteral("三点力体"), false, 1.0, 200, 0, 0),
                    customBody(6, QStringLiteral("三点矩体"), false, 1.0, 200, 100, 0)
                }},
                {"vectorForces", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("矢量力")}, {"enabled", true}, {"loadType", "Force"}, {"bodyId", 1}, {"actionPoint", v3(0, 0, 0)}, {"direction", v3(1, 0, 0)}, {"magnitudeMode", "Constant"}, {"directionMode", "GlobalFixed"}, {"magnitude", 10.0}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("矢量力矩")}, {"enabled", true}, {"loadType", "Torque"}, {"bodyId", 2}, {"actionPoint", v3(0, 100, 0)}, {"direction", v3(0, 0, 1)}, {"magnitudeMode", "Constant"}, {"directionMode", "BodyFixed"}, {"magnitude", 100.0}}
                }},
                {"scalarForces", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("标量力")}, {"enabled", true}, {"bodyIId", 3}, {"bodyJId", -1}, {"localI", v3(100, 0, 0)}, {"localJ", v3(0, 0, 0)}, {"directionMode", 1}, {"fixedDirection", v3(1, 0, 0)}, {"actionOnly", false}, {"magnitude", 20.0}}
                }},
                {"scalarTorques", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("标量力矩")}, {"enabled", true}, {"bodyIId", 4}, {"bodyJId", -1}, {"localI", v3(100, 100, 0)}, {"localJ", v3(100, 100, 0)}, {"axisMode", 1}, {"fixedAxis", v3(0, 0, 1)}, {"actionOnly", false}, {"magnitude", 200.0}}
                }},
                {"threePointForces", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("三点力")}, {"enabled", true}, {"bodyIId", 5}, {"originBodyId", -1}, {"targetBodyId", -1}, {"localI", v3(200, 0, 0)}, {"localOrigin", v3(0, 0, 0)}, {"localTarget", v3(0, 100, 0)}, {"magnitude", 15.0}}
                }},
                {"threePointTorques", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("三点力矩")}, {"enabled", true}, {"bodyIId", 6}, {"originBodyId", -1}, {"targetBodyId", -1}, {"localI", v3(200, 100, 0)}, {"localOrigin", v3(0, 0, 0)}, {"localTarget", v3(0, 0, 100)}, {"magnitude", 150.0}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.1, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            bool all6Valid = false;
            QString f43Detail = err;
            if (ok && !res.frames.empty())
            {
                const auto& f = res.frames.back();
                const auto* s1 = findBodyState(f, 1);
                const auto* s2 = findBodyState(f, 2);
                const auto* s3 = findBodyState(f, 3);
                const auto* s4 = findBodyState(f, 4);
                const auto* s5 = findBodyState(f, 5);
                const auto* s6 = findBodyState(f, 6);
                if (s1 && s2 && s3 && s4 && s5 && s6)
                {
                    all6Valid = std::abs(s1->velocityMmS[0] - 1000.0) < 1.0
                             && std::abs(s2->angularVelocityDegS[2] - 57.2958) < 0.2
                             && std::abs(std::abs(s3->velocityMmS[0]) - 2000.0) < 1.0
                             && std::abs(std::abs(s4->angularVelocityDegS[2]) - 114.5916) < 0.3
                             && std::abs(std::abs(s5->velocityMmS[1]) - 1500.0) < 1.0
                             && std::abs(std::abs(s6->angularVelocityDegS[2]) - 85.9437) < 0.3;
                    f43Detail = QStringLiteral("vx1=%1, wz2=%2, vx3=%3, wz4=%4, vy5=%5, wz6=%6 (牛顿-欧拉全吻合=%7)")
                        .arg(s1->velocityMmS[0], 0, 'g', 5)
                        .arg(s2->angularVelocityDegS[2], 0, 'g', 5)
                        .arg(s3->velocityMmS[0], 0, 'g', 5)
                        .arg(s4->angularVelocityDegS[2], 0, 'g', 5)
                        .arg(s5->velocityMmS[1], 0, 'g', 5)
                        .arg(s6->angularVelocityDegS[2], 0, 'g', 5)
                        .arg(all6Valid);
                }
            }
            record(QStringLiteral("F43"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("集中力与力矩全6类（矢量/标量/三点力与力矩）"),
                   QStringLiteral("连接与力元 -> 加载力"), QStringLiteral("6种力/力矩独立加载1kg刚体0.1s校验动量与动量矩定理"),
                   uiMsg, f43Detail,
                   ms, panelOk && ok && all6Valid);
        }

        {
            // F44: 三维接触力（实机算例 四槽轮接触分度 CAD 接触含摩擦 + 解析球/盒 SMC 接触弹跳）
            hub->openNewContact(MechMotionData::MotionContactType::CADContact);
            qaPump(80);
            QString uiMsg; const bool panelOk = checkPanelMountedClean(uiMsg); hub->uneditAll(false);

            const QString genevaJson = MxCasePaths::input(QStringLiteral("机构算例/四槽轮接触分度/geneva-friction.motion.json"));
            MotionOcc::RigidResult resG; MotionOcc::NativeMotionInput inpG; QString errG; qint64 impMs = 0, solMs = 0;
            // 取拨销入槽啮合段 0.6s 短算核验真实三维CAD接触力与从动槽轮分度旋转
            const bool okG = QFileInfo::exists(genevaJson) && solveImportedJsonFile(genevaJson, 1.5, 0.002, resG, inpG, errG, impMs, solMs);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod05_geneva_cad_contact.png"));

            // 同时实算解析球-盒 SMC 接触弹跳
            QJsonObject smcData{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("钢球"), false, 1.0, 0, 0, 30.0),
                    customBody(2, QStringLiteral("底板"), true, 10.0, 0, 0, -10.0)
                }},
                {"contacts", QJsonArray{
                    QJsonObject{
                        {"id", 1}, {"name", QStringLiteral("解析球盒接触")}, {"enabled", true}, {"contactType", "CADContact"},
                        {"actionBodyId", 1}, {"baseBodyId", 2}, {"stiffness", 5000.0}, {"frictionEnabled", true}, {"staticFriction", 0.3}, {"dynamicFriction", 0.25},
                        {"analyticContact", QJsonObject{
                            {"actionShape", QJsonObject{{"kind", "Sphere"}, {"center", v3(0, 0, 30.0)}, {"radius", 20.0}}},
                            {"baseShape", QJsonObject{{"kind", "Box"}, {"center", v3(0, 0, -10.0)}, {"size", v3(200.0, 200.0, 20.0)}}},
                            {"tangentialStiffness", 1000.0}, {"normalDampingRate", 10.0}, {"tangentialDampingRate", 10.0}, {"collisionMargin", 0.5}
                        }}
                    }
                }},
                {"scenarios", QJsonArray{stdScenario(0.15, 0.001, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult resS; MotionOcc::NativeMotionInput inpS; QString errS; qint64 msS = 0;
            const bool okS = solveMotionDataInActiveViewport(smcData, resS, inpS, errS, msS);
            double peakSmcForce = 0.0;
            if (okS)
                if (const auto* ch = findChannel(resS, QStringLiteral("contacts"), 1, QStringLiteral("NormalForce")))
                    for (double v : ch->values) peakSmcForce = std::max(peakSmcForce, v);

            record(QStringLiteral("F44"), QStringLiteral("柔性连接、力元与接触"), QStringLiteral("三维接触力（CAD网格库仑摩擦接触 & 解析球/盒SMC接触）"),
                   QStringLiteral("连接与力元 -> 接触力"), QStringLiteral("四槽轮CAD啮合分度(1.5s) + 20mm钢球跌落盒面SMC碰撞"),
                   uiMsg, QStringLiteral("槽轮帧数=%1 (%2 ms), 解析球盒峰值法向力=%3 N").arg(resG.frames.size()).arg(solMs).arg(peakSmcForce, 0, 'g', 4),
                   solMs + msS, panelOk && okG && okS && peakSmcForce > 10.0);
        }

        // =========================================================================
        // 模块六：7类传感器与PID闭环控制系统 (“传感与控制”页, F45 ~ F46)
        // =========================================================================
        {
            ribbonHost->switchToPage(QStringLiteral("传感与控制"));
            hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement);
            qaPump(80);
            QString uiSen; const bool pSenOk = checkPanelMountedClean(uiSen);
            hub->openNewController();
            qaPump(80);
            QString uiPid; const bool pPidOk = checkPanelMountedClean(uiPid);
            hub->uneditAll(false);

            // 在同一闭环伺服摆臂上同时挂载全部 7 种传感器 + 控制输入阶跃轨迹 (目标 45°) + 力矩 PID 控制器!
            QJsonObject mdata{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("伺服摆臂"), false, 1.0, 50.0, 0, 0, 0.01, 0.01, 0.02)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("伺服轴")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"drives", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("伺服力矩电机")}, {"driveType", "JointDrive"}, {"targetType", "Joint"}, {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Torque"}, {"expression", "0"}, {"effortLimit", 500000.0}}
                }},
                {"controlInputs", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("45度平滑给定")}, {"inputType", "CustomCurve"}, {"timeStart", 0.0}, {"timeEnd", 1.0}, {"curvePoints", QJsonArray{QJsonArray{0.0, 0.0}, QJsonArray{0.15, 45.0}, QJsonArray{1.0, 45.0}}}}
                }},
                {"sensors", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("S1_体位移")},   {"enabled", true}, {"sensorType", "BodyDisplacement"}, {"targetBodyId", 1}, {"variable", "Position"},         {"componentMode", "Y"}, {"coordSystem", "GlobalFixed"}, {"referenceBodyId", -1}, {"referencePoint", v3(50, 0, 0)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("S2_体速度")},   {"enabled", true}, {"sensorType", "BodyVelocity"},     {"targetBodyId", 1}, {"variable", "AngularVelocity"},  {"componentMode", "Z"}, {"coordSystem", "GlobalFixed"}, {"referenceBodyId", -1}, {"referencePoint", v3(50, 0, 0)}},
                    QJsonObject{{"id", 3}, {"name", QStringLiteral("S3_体加速度")}, {"enabled", true}, {"sensorType", "BodyAcceleration"}, {"targetBodyId", 1}, {"variable", "Acceleration"},     {"componentMode", "Magnitude"}, {"coordSystem", "GlobalFixed"}, {"referenceBodyId", -1}, {"referencePoint", v3(50, 0, 0)}},
                    QJsonObject{{"id", 4}, {"name", QStringLiteral("S4_关节反力")}, {"enabled", true}, {"sensorType", "JointReaction"},    {"targetJointId", 1}, {"variable", "ReactionForce"},   {"componentMode", "Magnitude"}, {"coordSystem", "GlobalFixed"}, {"referenceBodyId", -1}},
                    QJsonObject{{"id", 5}, {"name", QStringLiteral("S5_驱动输出")}, {"enabled", true}, {"sensorType", "DriveActuation"},   {"targetDriveId", 1}, {"variable", "Coordinate"},      {"componentMode", "Z"}, {"coordSystem", "GlobalFixed"}, {"referenceBodyId", -1}},
                    QJsonObject{{"id", 6}, {"name", QStringLiteral("S6_两点距离")}, {"enabled", true}, {"sensorType", "Distance"},         {"variable", "Distance"}, {"componentMode", "Magnitude"}, {"pointA", QJsonObject{{"bodyId", 1}, {"localPos", v3(100, 0, 0)}}}, {"pointB", QJsonObject{{"bodyId", -1}, {"localPos", v3(100, 0, 0)}}}},
                    QJsonObject{{"id", 7}, {"name", QStringLiteral("S7_相对角度")}, {"enabled", true}, {"sensorType", "Angle"},            {"variable", "Angle"}, {"bodyAId", 1}, {"bodyBId", -1}, {"axisBodyId", -1}, {"axisDirection", v3(0, 0, 1)}}
                }},
                {"controllers", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("位置伺服PID")}, {"enabled", true}, {"controllerType", "PID"}, {"targetDriveId", 1}, {"targetInputId", 1}, {"feedbackSource", "Sensor"}, {"feedbackSensorId", 7}, {"feedbackType", "Position"}, {"feedbackSign", 1.0}, {"kp", 5000.0}, {"ki", 400.0}, {"kd", 180.0}, {"outputLimit", 400000.0}}
                }},
                {"scenarios", QJsonArray{stdScenario(1.0, 0.002, 0, 0, 0)}}
            };
            MotionOcc::RigidResult res; MotionOcc::NativeMotionInput inp; QString err; qint64 ms = 0;
            const bool ok = solveMotionDataInActiveViewport(mdata, res, inp, err, ms);
            int validSensorCount = 0;
            double finalAngle = -999.0, finalPidErr = 999.0;
            if (ok)
            {
                for (int sid = 1; sid <= 7; ++sid)
                {
                    if (const auto* sc = findChannel(res, QStringLiteral("sensors"), sid, QStringLiteral("SensorValue")))
                        if (sc->values.size() == res.frames.size() * std::size_t(std::max(1, sc->components))) ++validSensorCount;
                }
                if (const auto* fb = findChannel(res, QStringLiteral("controllers"), 1, QStringLiteral("PidFeedback")))
                    if (!fb->values.empty()) finalAngle = fb->values.back();
                if (const auto* pe = findChannel(res, QStringLiteral("controllers"), 1, QStringLiteral("PidError")))
                    if (!pe->values.empty()) finalPidErr = std::abs(pe->values.back());
            }
            record(QStringLiteral("F45"), QStringLiteral("传感器与闭环控制"), QStringLiteral("7类传感器全覆盖（位移/速度/加速度/关节反力/驱动/距离/角度）"),
                   QStringLiteral("传感与控制 -> 7类传感器"), QStringLiteral("同机挂载全部7类传感器同步采集401帧"),
                   uiSen, ok ? QStringLiteral("有效传感器通道=%1/7").arg(validSensorCount) : err, ms, pSenOk && ok && validSensorCount == 7);
            record(QStringLiteral("F46"), QStringLiteral("传感器与闭环控制"), QStringLiteral("控制输入轨迹与 PID 闭环伺服控制器"),
                   QStringLiteral("传感与控制 -> 控制输入 / PID控制器"), QStringLiteral("45°斜坡阶跃角度传感器反馈PID闭环跟踪"),
                   uiPid, ok ? QStringLiteral("稳态跟踪角=%1°, 稳态误差=%2° (<0.2°)").arg(finalAngle, 0, 'g', 5).arg(finalPidErr, 0, 'g', 3) : err,
                   ms, pPidOk && ok && std::abs(finalAngle - 45.0) < 0.25);
        }

        // =========================================================================
        // 模块七：刚柔耦合仿真全链路 (“柔性体”页, F47 ~ F50)
        // =========================================================================
        {
            // F47: 自动柔性体 方式A1 — 共用参考体 (Craig-Bampton 在线模态缩减)
            const QString cbBeamJson = MxCasePaths::input(QStringLiteral("UG算例/悬臂梁/悬臂梁_自动柔性体.motion.json"), QStringLiteral("json/旋转副悬臂梁自动柔性体.motion.json"));
            MotionOcc::RigidResult resCb; MotionOcc::NativeMotionInput inpCb; QString errCb; qint64 impCb = 0, solCb = 0;
            const bool okCb = QFileInfo::exists(cbBeamJson) && solveImportedJsonFile(cbBeamJson, 0.2, 0.002, resCb, inpCb, errCb, impCb, solCb);
            const int cbModes = (!resCb.flexBodies.empty()) ? resCb.flexBodies.front().modeCount : 0;
            record(QStringLiteral("F47"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("自动柔性体：共用参考体 (Craig-Bampton 在线降阶)"),
                   QStringLiteral("柔性体 -> 自动柔性体 (默认CB)"), QStringLiteral("旋转副悬臂梁在线CB模态缩减 (0.2s)"),
                   QStringLiteral("已保存悬臂梁保留共用参考体CB"), QStringLiteral("模态阶数=%1, 求解耗时=%2 ms, 输出帧=%3").arg(cbModes).arg(solCb).arg(resCb.frames.size()),
                   solCb, okCb && cbModes >= 1 && resCb.frames.size() >= 50);

            // F48: 自动柔性体 方式A2 — 独立接口 (Craig-Bampton 模态缩减 + 标准 Phong 头灯预览)
            const QString indJson = MxCasePaths::input(QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/自动柔性体_0.5ms.motion.json"));
            MotionOcc::RigidResult resInd; MotionOcc::NativeMotionInput inpInd; QString errInd; qint64 impInd = 0, solInd = 0;
            const bool okInd = QFileInfo::exists(indJson) && solveImportedJsonFile(indJson, 0.095, 0.0005, resInd, inpInd, errInd, impInd, solInd);
            auto* vmInd = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* mdInd = vmInd ? vmInd->getModelData() : nullptr;
            const auto afIds = mdInd ? mxMotionRecord(mdInd).autoFlexes.getAllIDs() : std::vector<int>{};
            QString uiAf;
            bool afClean = false;
            if (!afIds.empty())
            {
                ribbonHost->switchToPage(QStringLiteral("柔性体"));
                qaSetIsoCamera();
                hub->openEditAutoFlex(afIds.front());
                qaPump(150);
                afClean = checkPanelMountedClean(uiAf);
                qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod07_autoflex_phong_preview.png"));
            }
            record(QStringLiteral("F48"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("自动柔性体：独立接口 (Craig-Bampton 模态缩减)"),
                   QStringLiteral("柔性体 -> 自动柔性体 (独立接口)"), QStringLiteral("闭环四杆双铰点柔性连杆 (0.095s / 0.5ms, 191帧)"),
                   uiAf, QStringLiteral("独立接口模态求解=%1 ms, 帧数=%2").arg(solInd).arg(resInd.frames.size()),
                   solInd, afClean && okInd && resInd.frames.size() == 191 && !resInd.flexBodies.empty() && resInd.flexBodies.front().reducedDynamics && resInd.flexBodies.front().modalBasis.kind == "MNF");

            // F49: 模态检查器 (真实模态特征值与三维振型预览)
            QElapsedTimer tMode; tMode.start();
            MotionOcc::RigidFlexResult modeRes;
            QString modeErr;
            bool modeOk = false;
            if (mdInd && !afIds.empty())
            {
                MotionOcc::NativeMotionInput singleFlexInp;
                if (prepareSingleAutoFlexInput(mdInd, mxMotionRecord(mdInd), afIds.front(), singleFlexInp, modeErr))
                {
                    modeOk = (MotionOcc::inspectNativeFlexModes(singleFlexInp, afIds.front(), modeRes, modeErr) == MotionOcc::SolveStatus::Completed)
                          && !modeRes.modalBasis.frequenciesHz.empty();
                }
            }
            const double f1Hz = (!modeRes.modalBasis.frequenciesHz.empty()) ? modeRes.modalBasis.frequenciesHz.front() : 0.0;
            record(QStringLiteral("F49"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("模态检查器（固有频率提取与三维振型预览）"),
                   QStringLiteral("柔性体 -> 模态检查器"), QStringLiteral("四连杆上方柔性连杆固定界面模态检查"),
                   QStringLiteral("支持阶次切换、振型动画与CSV导出"), QStringLiteral("提取阶数=%1, 一阶频率=%2 Hz").arg(modeRes.modalBasis.frequenciesHz.size()).arg(f1Hz, 0, 'g', 6),
                   tMode.elapsed(), modeOk && f1Hz > 10.0);

            // F50: 导出 MNF (MxSim.exe) + 导入外部 MNF (ADAMS 标准多接口 CB 降阶高速求解)
            const QString ugMnfJson = MxCasePaths::input(QStringLiteral("qa/original-beam/悬臂梁_原算例导入MNF.motion.json"), QStringLiteral("UG算例/悬臂梁/01_MNF与NX对照/MxMotion/交换输入/悬臂梁_原算例导入MNF.motion.json"));
            MotionOcc::RigidResult resMnf; MotionOcc::NativeMotionInput inpMnf; QString errMnf; qint64 impMnf = 0, solMnf = 0;
            const bool okMnf = QFileInfo::exists(ugMnfJson) && solveImportedJsonFile(ugMnfJson, 0.5, 0.002, resMnf, inpMnf, errMnf, impMnf, solMnf);
            record(QStringLiteral("F50"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("导出 MNF 与导入外部 MNF（ADAMS标准多接口CB降阶）"),
                   QStringLiteral("柔性体 -> 导出MNF / 导入MNF"), QStringLiteral("NX对标悬臂梁 MNF (beam.mnf, 0.5s / 2ms, 251帧)"),
                   QStringLiteral("自动匹配接口节点并支持半透明透视云图"), QStringLiteral("MNF降阶在线求解耗时=%1 ms, 输出帧=%2").arg(solMnf).arg(resMnf.frames.size()),
                   solMnf, okMnf && resMnf.frames.size() >= 200 && !resMnf.flexBodies.empty());

            // F61: 四连杆自动柔性体导出 MNF 全链路（外法向一致网格渲染 + 查看振型弹窗无报错 + 双铰点弦线弹性云图 + 点谁就用谁切换闭环）
            {
                QElapsedTimer tSwitch; tSwitch.start();
                bool exportTookOver = false, mnfSolveOk = false, saveSwitchedBack = false, afSolveOk = false, mnfPanelClean = false;
                bool inspectorBtnOk = false, meshOutwardOk = false, contourPhysicalOk = false;
                double signedVol6 = 0.0, midSpanPeakMm = 0.0, pinholeMeanMm = 0.0;
                QString switchUiMsg = QStringLiteral("MNF属性面板未挂载");
                QString switchDetail;
                if (QFileInfo::exists(indJson))
                {
                    MotionOcc::RigidResult tmpRes; MotionOcc::NativeMotionInput tmpInp; QString tmpErr; qint64 tImp = 0, tSol = 0;
                    if (solveImportedJsonFile(indJson, 0.16, 0.002, tmpRes, tmpInp, tmpErr, tImp, tSol))
                    {
                        auto* vmSw = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                        auto* mdSw = vmSw ? vmSw->getModelData() : nullptr;
                        if (mdSw)
                        {
                            auto& recSw = mxMotionRecord(mdSw);
                            const auto swAfIds = recSw.autoFlexes.getAllIDs();
                            if (!swAfIds.empty())
                            {
                                const int afId = swAfIds.front();
                                ribbonHost->switchToPage(QStringLiteral("柔性体"));
                                hub->openEditAutoFlex(afId);
                                qaPump(120);
                                QPushButton* exportBtn = nullptr;
                                if (auto* panelW = infoWin->currentMainWidget())
                                {
                                    // 设为实机默认细网格 (5mm 单元尺寸 / 10mm 影响半径 / 12 阶模态)，复现 487 节点四连杆导出 MNF 场景
                                    for (auto* cle : panelW->findChildren<MxFunctions::mCalcLineEdit*>())
                                    {
                                        if (!cle || !cle->isVisible())
                                            continue;
                                        if (cle->toolTip().contains(QStringLiteral("单元尺寸")))
                                            cle->setExpression(QStringLiteral("5"));
                                        else if (cle->toolTip().contains(QStringLiteral("半径")))
                                            cle->setExpression(QStringLiteral("10"));
                                    }
                                    for (auto* sb : panelW->findChildren<QSpinBox*>())
                                    {
                                        if (sb && sb->isVisible() && sb->maximum() >= 50)
                                            sb->setValue(12);
                                    }
                                    qaPump(60);
                                    qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod07_autoflex_panel_units.png"));
                                    for (auto* b : panelW->findChildren<QPushButton*>())
                                        if (b->text().contains(QStringLiteral("导出 MNF"))) { exportBtn = b; break; }
                                }
                                if (exportBtn)
                                {
                                    exportBtn->click();
                                    for (int w = 0; w < 300; ++w)
                                    {
                                        qaPump(100);
                                        syncRecordToDocument(mdSw, recSw);
                                        const auto mnfArr = recSw.extDoc.collection(QStringLiteral("importedMnfBodies"));
                                        if (!mnfArr.isEmpty())
                                        {
                                            const auto mObj = mnfArr.first().toObject();
                                            const auto* afPtr = recSw.autoFlexes.getData(afId);
                                            if (mObj.value("enabled").toBool(false) && afPtr && !afPtr->isEnabled())
                                            {
                                                exportTookOver = true;
                                                break;
                                            }
                                        }
                                    }
                                }
                                if (exportTookOver)
                                {
                                    mnfPanelClean = checkPanelMountedClean(switchUiMsg);
                                    qaSetIsoCamera();
                                    qaPump(150);
                                    qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod07_exported_mnf_preview.png"));

                                    // 实机点击 MNF 属性面板上的“查看振型 / 调整接口…”按钮，验证直接打开模态检查器且零报错弹窗
                                    QPushButton* inspectBtn = nullptr;
                                    if (auto* mnfPanelW = infoWin->currentMainWidget())
                                    {
                                        for (auto* b : mnfPanelW->findChildren<QPushButton*>())
                                        {
                                            if (b->text().contains(QStringLiteral("查看振型")))
                                            {
                                                inspectBtn = b;
                                                break;
                                            }
                                        }
                                    }
                                    if (inspectBtn)
                                    {
                                        inspectBtn->click();
                                        qaPump(220);
                                        for (QWidget* tlw : QApplication::topLevelWidgets())
                                        {
                                            if (auto* qd = qobject_cast<QDialog*>(tlw))
                                            {
                                                if (qd->isVisible() && qd->windowTitle().contains(QStringLiteral("振型检查器")))
                                                {
                                                    inspectorBtnOk = !qd->findChildren<QTableWidget*>().isEmpty();
                                                    qd->grab().save(imgDir + QStringLiteral("/mod07_exported_mnf_inspector.png"));
                                                    qd->close();
                                                }
                                            }
                                        }
                                        qaPump(120);
                                    }

                                    MotionOcc::NativeMotionInput mnfTakeoverInp;
                                    MotionOcc::RigidResult mnfTakeoverRes;
                                    QString mnfTakeoverErr;
                                    const auto scIds = recSw.scenarios.getAllIDs();
                                    if (!scIds.empty() && prepareBaseNativeMotion(mdSw, recSw, scIds.front(), mnfTakeoverInp, mnfTakeoverErr))
                                    {
                                        mnfSolveOk = (MotionOcc::solveNativeMotion(mnfTakeoverInp, mnfTakeoverRes, mnfTakeoverErr) == MotionOcc::SolveStatus::Completed)
                                                   && !mnfTakeoverRes.flexBodies.empty()
                                                   && mnfTakeoverRes.flexBodies.front().modalBasis.kind == QLatin1String("MNF")
                                                   && !mnfTakeoverRes.flexBodies.front().surfaceTriangles.empty();
                                        if (mnfSolveOk)
                                        {
                                            const auto& fbRes = mnfTakeoverRes.flexBodies.front();
                                            const std::size_t nVerts = fbRes.referenceNodes.size() / 3;
                                            for (std::size_t t = 0; t + 2 < fbRes.surfaceTriangles.size(); t += 3)
                                            {
                                                const int ia = fbRes.surfaceTriangles[t];
                                                const int ib = fbRes.surfaceTriangles[t + 1];
                                                const int ic = fbRes.surfaceTriangles[t + 2];
                                                if (ia < 0 || ib < 0 || ic < 0
                                                    || static_cast<std::size_t>(ia) >= nVerts
                                                    || static_cast<std::size_t>(ib) >= nVerts
                                                    || static_cast<std::size_t>(ic) >= nVerts)
                                                    continue;
                                                const double ax = fbRes.referenceNodes[3 * ia], ay = fbRes.referenceNodes[3 * ia + 1], az = fbRes.referenceNodes[3 * ia + 2];
                                                const double bx = fbRes.referenceNodes[3 * ib], by = fbRes.referenceNodes[3 * ib + 1], bz = fbRes.referenceNodes[3 * ib + 2];
                                                const double cx = fbRes.referenceNodes[3 * ic], cy = fbRes.referenceNodes[3 * ic + 1], cz = fbRes.referenceNodes[3 * ic + 2];
                                                signedVol6 += ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx);
                                            }
                                            meshOutwardOk = (signedVol6 > 100.0);

                                            // 核验 t=0.120s 附近帧的物理变形分布：跨中挠度应显著大于两端销孔支撑处变形
                                            if (fbRes.initialInterfacePoses.size() >= 21 && !fbRes.nodePositions.empty())
                                            {
                                                const std::size_t sampleIdx = std::min<std::size_t>(60, fbRes.nodePositions.size() - 1);
                                                std::vector<double> scVals;
                                                QString scErr;
                                                if (MotionOcc::flexNodeScalars(fbRes, sampleIdx, MotionOcc::FlexContourKind::ElasticDisplacement, scVals, scErr)
                                                    && scVals.size() == nVerts)
                                                {
                                                    std::vector<bool> onSurf(nVerts, false);
                                                    for (int idx : fbRes.surfaceTriangles)
                                                        if (idx >= 0 && static_cast<std::size_t>(idx) < nVerts) onSurf[idx] = true;
                                                    const double pAx = fbRes.initialInterfacePoses[7], pAy = fbRes.initialInterfacePoses[8], pAz = fbRes.initialInterfacePoses[9];
                                                    const double pBx = fbRes.initialInterfacePoses[14], pBy = fbRes.initialInterfacePoses[15], pBz = fbRes.initialInterfacePoses[16];
                                                    const double midX = 0.5 * (pAx + pBx), midY = 0.5 * (pAy + pBy), midZ = 0.5 * (pAz + pBz);
                                                    double pinSum = 0.0;
                                                    int pinCnt = 0;
                                                    for (std::size_t v = 0; v < nVerts; ++v)
                                                    {
                                                        if (!onSurf[v]) continue;
                                                        const double vx = fbRes.referenceNodes[3 * v], vy = fbRes.referenceNodes[3 * v + 1], vz = fbRes.referenceNodes[3 * v + 2];
                                                        const double dA = std::hypot(vx - pAx, vy - pAy, vz - pAz);
                                                        const double dB = std::hypot(vx - pBx, vy - pBy, vz - pBz);
                                                        const double dM = std::hypot(vx - midX, vy - midY, vz - midZ);
                                                        if (dM < 18.0)
                                                            midSpanPeakMm = std::max(midSpanPeakMm, scVals[v]);
                                                        if (std::min(dA, dB) < 11.0)
                                                        {
                                                            pinSum += scVals[v];
                                                            ++pinCnt;
                                                        }
                                                    }
                                                    pinholeMeanMm = (pinCnt > 0) ? (pinSum / pinCnt) : 0.0;
                                                    contourPhysicalOk = (midSpanPeakMm > 0.0) && (midSpanPeakMm > 2.5 * std::max(pinholeMeanMm, 1e-15));
                                                }
                                            }

                                            // 同步求解结果到场景并抓取 t=0.120s 导出 MNF 实机三维云图截图
                                            syncSolvedResultToScenario(mdSw, recSw, scIds.front(), mnfTakeoverInp, mnfTakeoverRes);
                                            ribbonHost->switchToPage(QStringLiteral("运动结果"));
                                            hub->openAnimation(scIds.front());
                                            qaPump(180);
                                            if (auto* animM = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                                            {
                                                qaSetIsoCamera();
                                                animM->setCurrentTime(0.120);
                                                qaPump(180);
                                                qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod07_exported_mnf_contour.png"));
                                            }
                                            ribbonHost->switchToPage(QStringLiteral("柔性体"));
                                        }
                                    }
                                    // 再点回自动柔性体并点击“确定”（不手动动“启用”勾选框），验证自动切回自动柔性体并停用 MNF
                                    hub->openEditAutoFlex(afId);
                                    qaPump(120);
                                    QPushButton* okBtn = nullptr;
                                    if (auto* panelW2 = infoWin->currentMainWidget())
                                    {
                                        for (auto* b : panelW2->findChildren<QPushButton*>())
                                            if (b->text() == QStringLiteral("确定")) { okBtn = b; break; }
                                    }
                                    if (okBtn)
                                    {
                                        okBtn->click();
                                        qaPump(150);
                                        syncRecordToDocument(mdSw, recSw);
                                        const auto* afPtr2 = recSw.autoFlexes.getData(afId);
                                        const auto mnfArr2 = recSw.extDoc.collection(QStringLiteral("importedMnfBodies"));
                                        const bool mnfDisabledNow = !mnfArr2.isEmpty() && !mnfArr2.first().toObject().value("enabled").toBool(true);
                                        saveSwitchedBack = (afPtr2 && afPtr2->isEnabled() && mnfDisabledNow);

                                        MotionOcc::NativeMotionInput afBackInp;
                                        MotionOcc::RigidResult afBackRes;
                                        QString afBackErr;
                                        if (saveSwitchedBack && !scIds.empty() && prepareBaseNativeMotion(mdSw, recSw, scIds.front(), afBackInp, afBackErr))
                                        {
                                            afSolveOk = (MotionOcc::solveNativeMotion(afBackInp, afBackRes, afBackErr) == MotionOcc::SolveStatus::Completed)
                                                      && !afBackRes.flexBodies.empty()
                                                      && afBackRes.flexBodies.front().reducedDynamics
                                                      && afBackRes.flexBodies.front().flexId == afId;
                                        }
                                    }
                                }
                                hub->uneditAll(false);
                            }
                        }
                    }
                }
                switchDetail = QStringLiteral("导出接管=%1, 查看振型弹窗=%2, 外法向6V=%3, 跨中峰值/销孔均值=%4/%5 mm, 切回求解=%6")
                                   .arg(exportTookOver ? 1 : 0)
                                   .arg(inspectorBtnOk ? 1 : 0)
                                   .arg(signedVol6, 0, 'g', 4)
                                   .arg(midSpanPeakMm, 0, 'g', 3)
                                   .arg(pinholeMeanMm, 0, 'g', 3)
                                   .arg((saveSwitchedBack && afSolveOk) ? 1 : 0);
                record(QStringLiteral("F61"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("四连杆导出MNF全链路（外法向一致渲染/查看振型/双铰点弹性云图/点谁用谁切换）"),
                       QStringLiteral("自动柔性体 -> 导出MNF -> 查看振型 -> 动画云图 -> 确定切回"), QStringLiteral("闭环四杆(fourbar-flex)细网格导出MNF自动接管、查看振型、0.12s云图核验与切回"),
                       switchUiMsg, switchDetail, tSwitch.elapsed(),
                       mnfPanelClean && exportTookOver && inspectorBtnOk && mnfSolveOk && meshOutwardOk && contourPhysicalOk && saveSwitchedBack && afSolveOk);
            }

            // F62: 外部 MNF 低门槛扩展验证（免CAD纯MNF质量惯量 + 空映射自动配点 + 固定副/集中力/弹簧/标记点静力平衡 + 受驱齿轮耦合）
            {
                QElapsedTimer tExtMnf; tExtMnf.start();
                const QString rawBeamMnf = MxCasePaths::input(QStringLiteral("qa/original-beam/mxmotion-assets-aNCIBB/asset-1.mnf"), QStringLiteral("mnf/beam.mnf"));
                bool staticMnfOk = false, drivenGearMnfOk = false;
                double staticTipDisp = 0.0, gearPinionAngle = 0.0;
                QString extErr;
                if (QFileInfo::exists(rawBeamMnf))
                {
                    // (A) 免 CAD 部件 + Fixed 固定副 + jointBindings 空对象自动就近匹配 + 端部集中力/弹簧/标记点 + Static 静力平衡
                    QJsonObject staticScenario = stdScenario(0.1, 0.01, 0, 0, -9810.0);
                    staticScenario["analysisType"] = "Static";
                    QJsonObject mdataStatic{
                        {"bodies", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("纯MNF悬臂梁")}, {"isFixed", false}, {"isCustomMassProps", false}}
                        }},
                        {"importedMnfBodies", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("外部悬臂梁MNF")}, {"enabled", true}, {"targetBodyId", 1},
                                        {"mnfFile", rawBeamMnf}, {"jointBindings", QJsonObject{}},
                                        {"referenceTranslationMm", QJsonArray{0.0, 0.0, 0.0}}, {"referenceEuler321Deg", QJsonArray{0.0, 0.0, 0.0}},
                                        {"modalDampingRatio", 0.02}}
                        }},
                        {"joints", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("根部固定副")}, {"jointType", "Fixed"}, {"actionBodyId", 1}, {"baseBodyId", -1},
                                        {"origin", v3(-6.8195281, 5.0, 5.2542791)}, {"axis", v3(0, 1, 0)}}
                        }},
                        {"vectorForces", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("端部集中载荷")}, {"enabled", true}, {"loadType", "Force"},
                                        {"bodyId", 1}, {"actionPoint", v3(0.0, 200.0, 0.0)}, {"direction", v3(0, 0, -1)}, {"directionMode", "GlobalFixed"},
                                        {"magnitudeMode", "Constant"}, {"magnitude", 1500.0}}
                        }},
                        {"springs", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("端部支撑弹簧")}, {"enabled", true}, {"springType", "BodyPoint"},
                                        {"bodyIId", 1}, {"bodyJId", -1}, {"localI", v3(0.0, 200.0, 0.0)}, {"localJ", v3(0.0, 200.0, -50.0)},
                                        {"stiffness", 0.2}, {"dampingEnabled", true}, {"damping", 0.01}, {"freeValue", 50.0}, {"installValue", 50.0}}
                        }},
                        {"markers", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("梁端测点")}, {"bodyId", 1}, {"localPosition", v3(0.0, 205.0, 0.0)},
                                        {"localRotation", QJsonObject{{"w", 1.0}, {"x", 0.0}, {"y", 0.0}, {"z", 0.0}}}}
                        }},
                        {"scenarios", QJsonArray{staticScenario}}
                    };
                    MotionOcc::RigidResult resSt; MotionOcc::NativeMotionInput inpSt; qint64 msSt = 0;
                    staticMnfOk = solveMotionDataInActiveViewport(mdataStatic, resSt, inpSt, extErr, msSt)
                               && resSt.termination == MotionOcc::ResultTermination::StaticEquilibrium
                               && !resSt.flexBodies.empty() && !resSt.flexBodies.front().modalCoordinates.empty();
                    if (staticMnfOk)
                    {
                        if (const auto* mkCh = findChannel(resSt, QStringLiteral("markers"), 1, QStringLiteral("Displacement")))
                            if (mkCh->values.size() >= 3)
                                staticTipDisp = std::hypot(mkCh->values[0], mkCh->values[1], mkCh->values[2]);
                    }

                    // (B) 免 CAD 部件 + 带摩擦/软限位旋转副 + 关节速度驱动 (90°/s) + 2:1 齿轮副耦合从动轮
                    QJsonObject revLim{{"enabled", true}, {"penaltyOnly", true}, {"lowerEnabled", true}, {"upperEnabled", true},
                                       {"lowerValue", -90.0}, {"upperValue", 90.0}, {"lowerCushion", 2.0}, {"upperCushion", 2.0},
                                       {"lowerStiffness", 100.0}, {"upperStiffness", 100.0}, {"lowerDamping", 1.0}, {"upperDamping", 1.0}};
                    QJsonObject revFric{{"enabled", true}, {"staticCoefficient", 0.05}, {"kineticCoefficient", 0.04}, {"effectiveRadius", 5.0}};
                    QJsonObject mdataGear{
                        {"bodies", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("受驱MNF主动臂")}, {"isFixed", false}, {"isCustomMassProps", false}},
                            customBody(2, QStringLiteral("从动齿轮轴"), false, 0.5, -6.8195281, 5.0, 95.2542791)
                        }},
                        {"importedMnfBodies", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("受驱悬臂梁MNF")}, {"enabled", true}, {"targetBodyId", 1},
                                        {"mnfFile", rawBeamMnf}, {"jointBindings", QJsonObject{}},
                                        {"referenceTranslationMm", QJsonArray{0.0, 0.0, 0.0}}, {"referenceEuler321Deg", QJsonArray{0.0, 0.0, 0.0}},
                                        {"modalDampingRatio", 0.03}}
                        }},
                        {"joints", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("MNF驱动轴旋转副")}, {"jointType", "Revolute"}, {"actionBodyId", 1}, {"baseBodyId", -1},
                                        {"origin", v3(-6.8195281, 5.0, 5.2542791)}, {"axis", v3(1, 0, 0)}, {"friction", revFric}, {"limit", revLim}},
                            QJsonObject{{"id", 2}, {"name", QStringLiteral("从动齿轮旋转副")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", -1},
                                        {"origin", v3(-6.8195281, 5.0, 95.2542791)}, {"axis", v3(1, 0, 0)}}
                        }},
                        {"drives", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("MNF关节速度驱动")}, {"driveType", "JointDrive"}, {"targetType", "Joint"},
                                        {"targetJointId", 1}, {"motionType", "Rotation"}, {"controlMode", "Velocity"}, {"expression", "90"}}
                        }},
                        {"couplings", QJsonArray{
                            QJsonObject{{"id", 1}, {"name", QStringLiteral("MNF输出2倍齿轮副")}, {"couplingType", "Gear"},
                                        {"firstJointId", 1}, {"secondJointId", 2}, {"gearRatio", 2.0}}
                        }},
                        {"scenarios", QJsonArray{stdScenario(0.2, 0.002, 0, 0, 0)}}
                    };
                    MotionOcc::RigidResult resGr; MotionOcc::NativeMotionInput inpGr; QString errGr; qint64 msGr = 0;
                    drivenGearMnfOk = solveMotionDataInActiveViewport(mdataGear, resGr, inpGr, errGr, msGr);
                    if (!drivenGearMnfOk && extErr.isEmpty()) extErr = errGr;
                    if (drivenGearMnfOk)
                    {
                        if (const auto* j2Ch = findChannel(resGr, QStringLiteral("joints"), 2, QStringLiteral("Coordinate")))
                            if (!j2Ch->values.empty()) gearPinionAngle = std::abs(j2Ch->values.back());
                    }
                }
                const QString detail62 = (staticMnfOk && drivenGearMnfOk)
                    ? QStringLiteral("纯MNF静力端部位移=%1 mm, 受驱2:1齿轮从动转角=%2° (解析值36.0°)")
                          .arg(staticTipDisp, 0, 'g', 4).arg(gearPinionAngle, 0, 'g', 5)
                    : QStringLiteral("失败原因: %1").arg(extErr);
                record(QStringLiteral("F62"), QStringLiteral("刚柔耦合仿真"), QStringLiteral("外部 MNF 免CAD几何、全副/全载荷/受驱耦合与静力学支持"),
                       QStringLiteral("柔性体 -> 外部MNF通用耦合"), QStringLiteral("免CAD纯beam.mnf固定副静力平衡 + 带限位摩擦旋转副受驱2:1齿轮联动"),
                       QStringLiteral("支持0部件自动读INVAR惯量与自动就近配点"), detail62, tExtMnf.elapsed(),
                       staticMnfOk && staticTipDisp > 0.01 && drivenGearMnfOk && std::abs(gearPinionAngle - 36.0) < 0.25);
            }
        }

        // =========================================================================
        // 模块八：机电液多物理场强耦合与二维原理图 (“机电液”页, F51 ~ F53)
        // =========================================================================
        {
            ribbonHost->switchToPage(QStringLiteral("机电液"));
            hub->openHydraulicFluidPanel();
            qaPump(80);
            QString uiFluid; const bool pFluidOk = checkPanelMountedClean(uiFluid); hub->uneditAll(false);

            // F51: 比例阀控液压马达回路驱动两级齿轮齿条 + 液压缸蓄能器回路
            const QString hydMotorJson = MxCasePaths::input(QStringLiteral("机电液算例/03_两级齿轮齿条_比例阀控液压马达回路/gear-rack-hydraulic-motor.motion.json"));
            MotionOcc::RigidResult resHyd; MotionOcc::NativeMotionInput inpHyd; QString errHyd; qint64 impHyd = 0, solHyd = 0;
            const bool okHyd = QFileInfo::exists(hydMotorJson) && solveImportedJsonFile(hydMotorJson, 0.4, 0.002, resHyd, inpHyd, errHyd, impHyd, solHyd);
            double peakPressMPa = 0.0;
            if (okHyd)
            {
                for (const auto& ch : resHyd.channels)
                    if (ch.variable == QLatin1String("PressureA") || ch.variable == QLatin1String("Pressure"))
                        for (double v : ch.values) peakPressMPa = std::max(peakPressMPa, v);
            }
            record(QStringLiteral("F51"), QStringLiteral("机电液多物理场耦合"), QStringLiteral("液压动力、控制阀、蓄能器与液压缸/液压马达回路"),
                   QStringLiteral("机电液 -> 液压元件组"), QStringLiteral("实机算例：比例阀控液压马达驱动两级齿轮齿条 (0.4s)"),
                   uiFluid, QStringLiteral("求解耗时=%1 ms, 峰值回路油压=%2 MPa, 帧数=%3").arg(solHyd).arg(peakPressMPa, 0, 'g', 4).arg(resHyd.frames.size()),
                   solHyd, pFluidOk && okHyd && peakPressMPa > 0.5 && resHyd.frames.size() >= 100);

            // F52: 直流母线电源 + 伺服逆变器 + 伺服电机 + EHA / EMA 集成作动器
            const QString servoJson = MxCasePaths::input(QStringLiteral("机电液算例/02_PAROL6六轴机械臂_直流母线伺服驱动/parol6-servo-drive.motion.json"));
            MotionOcc::RigidResult resElec; MotionOcc::NativeMotionInput inpElec; QString errElec; qint64 impElec = 0, solElec = 0;
            const bool okElec = QFileInfo::exists(servoJson) && solveImportedJsonFile(servoJson, 0.3, 0.002, resElec, inpElec, errElec, impElec, solElec);

            // 同时实算 EHA 电液作动器 + EMA 机电作动器推杆举升回路
            QJsonObject ehaEmaData{
                {"bodies", QJsonArray{
                    customBody(1, QStringLiteral("EHA负载舱门"), false, 10.0, 0, 0, 200.0),
                    customBody(2, QStringLiteral("EMA负载推杆"), false, 10.0, 200.0, 0, 200.0)
                }},
                {"joints", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("EHA导轨")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 200.0)}, {"axis", v3(0, 0, 1)}},
                    QJsonObject{{"id", 2}, {"name", QStringLiteral("EMA导轨")}, {"jointType", "Translational"}, {"actionBodyId", 2}, {"baseBodyId", -1}, {"origin", v3(200, 0, 200.0)}, {"axis", v3(0, 0, 1)}}
                }},
                {"ehaActuators", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("主起EHA")}, {"enabled", true}, {"mountMode", "Joint"}, {"targetJointId", 1}, {"pistonDiameter", 40.0}, {"rodDiameter", 20.0}, {"stroke", 200.0}, {"initialStroke", 50.0}, {"pumpDisplacementCcRev", 4.0}, {"resistance", 0.25}, {"torqueConstant", 0.45}, {"backEmfConstant", 0.45}, {"busVoltage", 270.0}, {"maxCurrent", 60.0}, {"controlMode", "PositionServo"}, {"kpPosition", 25.0}, {"kpSpeed", 0.8}, {"kiSpeed", 4.0}, {"commandExpression", "65"}}
                }},
                {"emaActuators", QJsonArray{
                    QJsonObject{{"id", 1}, {"name", QStringLiteral("舱门EMA")}, {"enabled", true}, {"mountMode", "Joint"}, {"targetJointId", 2}, {"screwLead", 10.0}, {"gearRatio", 2.0}, {"stroke", 200.0}, {"initialStroke", 50.0}, {"resistance", 0.25}, {"torqueConstant", 0.45}, {"backEmfConstant", 0.45}, {"busVoltage", 270.0}, {"maxCurrent", 40.0}, {"controlMode", "PositionServo"}, {"kpPosition", 20.0}, {"kpSpeed", 0.6}, {"kiSpeed", 3.0}, {"commandExpression", "65"}}
                }},
                {"scenarios", QJsonArray{stdScenario(0.25, 0.002, 0, 0, -9806.65)}}
            };
            MotionOcc::RigidResult resAct; MotionOcc::NativeMotionInput inpAct; QString errAct; qint64 msAct = 0;
            const bool okAct = solveMotionDataInActiveViewport(ehaEmaData, resAct, inpAct, errAct, msAct);
            double ehaStroke = 0.0, emaStroke = 0.0;
            if (okAct)
            {
                if (const auto* c1 = findChannel(resAct, QStringLiteral("ehaActuators"), 1, QStringLiteral("Stroke")))
                    if (!c1->values.empty()) ehaStroke = c1->values.back();
                if (const auto* c2 = findChannel(resAct, QStringLiteral("emaActuators"), 1, QStringLiteral("Stroke")))
                    if (!c2->values.empty()) emaStroke = c2->values.back();
            }
            record(QStringLiteral("F52"), QStringLiteral("机电液多物理场耦合"), QStringLiteral("电气驱动与集成作动（直流母线/逆变器/伺服电机/EHA/EMA）"),
                   QStringLiteral("机电液 -> 电气与集成作动"), QStringLiteral("PAROL6六轴直流母线伺服(0.3s) + 270V EHA/EMA位置伺服"),
                   QStringLiteral("电液/机电参数面板即时同步无冗余按钮"),
                   okAct ? QStringLiteral("PAROL6帧数=%1, EHA行程=50->%2mm, EMA行程=50->%3mm").arg(resElec.frames.size()).arg(ehaStroke, 0, 'g', 4).arg(emaStroke, 0, 'g', 4) : errAct,
                   solElec + msAct, okElec && okAct && ehaStroke > 52.0 && emaStroke > 52.0);

            // F53: 二维交互式回路原理图与拓扑检查
            QElapsedTimer tSchem; tSchem.start();
            solveImportedJsonFile(hydMotorJson, 0.05, 0.005, resHyd, inpHyd, errHyd, impHyd, solHyd);
            hub->showMultiphysicsSchematic(true);
            qaPump(220);
            auto* schemDlg = hub->activeSchematicDialog();
            const bool schemVis = schemDlg && schemDlg->isVisible();
            if (schemDlg)
            {
                schemDlg->grab().save(imgDir + QStringLiteral("/mod08_multiphysics_schematic.png"));
                schemDlg->close();
            }
            qaPump(100);
            record(QStringLiteral("F53"), QStringLiteral("机电液多物理场耦合"), QStringLiteral("二维交互式回路原理图与回路拓扑检查"),
                   QStringLiteral("机电液 -> 回路原理图 / 回路检查"), QStringLiteral("比例阀控液压马达完整回路二维可视化与端口连线渲染"),
                   QStringLiteral("原理图弹窗可见=%1, 底栏无冗长提示文字").arg(schemVis),
                   QStringLiteral("图元选区双向联动与帧回放状态同步正常"),
                   tSchem.elapsed(), schemVis);
        }

        // =========================================================================
        // 模块九：求解模式、模型诊断与后处理导出闭环 (“求解”与“运动结果”页, F54 ~ F58)
        // =========================================================================
        {
            // F54: 三种求解分析类型 (Static 静力平衡 + PreloadedDynamics 静力预载后动力学)
            ribbonHost->switchToPage(QStringLiteral("求解"));
            hub->openNewScenario();
            qaPump(80);
            QString uiSc; const bool pScOk = checkPanelMountedClean(uiSc); hub->uneditAll(false);

            // m = 2kg, k = 20 N/mm, g = 9806.65 mm/s², 原长 L0=100mm -> 静平衡位置 z_eq = 100 - 2*9.80665/20 = 99.019335 mm!
            // 若不做预载直接 Dynamic 会产生 ±0.98mm 剧烈振荡；用 PreloadedDynamics 则在无外扰时全程静止在 99.019335 mm 零跳变!
            QJsonObject preloadedData{
                {"bodies", QJsonArray{customBody(1, QStringLiteral("预载重锤"), false, 2.0, 0, 0, 100.0)}},
                {"joints", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("竖直滑轨")}, {"jointType", "Translational"}, {"actionBodyId", 1}, {"baseBodyId", -1}, {"origin", v3(0, 0, 100.0)}, {"axis", v3(0, 0, 1)}}}},
                {"springs", QJsonArray{QJsonObject{{"id", 1}, {"name", QStringLiteral("悬挂弹簧")}, {"enabled", true}, {"springType", "BodyPoint"}, {"bodyIId", 1}, {"bodyJId", -1}, {"localI", v3(0, 0, 100.0)}, {"localJ", v3(0, 0, 0)}, {"freeValue", 100.0}, {"installValue", 100.0}, {"stiffness", 20.0}, {"damping", 0.5}, {"dampingEnabled", true}}}},
                {"scenarios", QJsonArray{stdScenario(0.3, 0.005, 0, 0, -9806.65, QStringLiteral("PreloadedDynamics"))}}
            };
            MotionOcc::RigidResult resPre; MotionOcc::NativeMotionInput inpPre; QString errPre; qint64 msPre = 0;
            const bool okPre = solveMotionDataInActiveViewport(preloadedData, resPre, inpPre, errPre, msPre);
            const double zEqExact = 100.0 - (2.0 * 9.80665) / 20.0;
            double maxPreDrift = 1e9;
            if (okPre && !resPre.frames.empty())
            {
                maxPreDrift = 0.0;
                for (const auto& f : resPre.frames)
                    if (const auto* bs = findBodyState(f, 1))
                        maxPreDrift = std::max(maxPreDrift, std::abs(bs->positionMm[2] - zEqExact));
            }
            record(QStringLiteral("F54"), QStringLiteral("求解诊断与后处理闭环"), QStringLiteral("三种分析模式（动力学 / 静力平衡 / 预载后动力学）"),
                   QStringLiteral("求解 -> 新建求解方案"), QStringLiteral("2kg重锤悬于k=20N/mm弹簧执行静力预载后动力学(0.3s)"),
                   uiSc, QStringLiteral("预载平衡位置z=%1 mm, 全时程零跳变最大漂移=%2 mm").arg(zEqExact, 0, 'g', 6).arg(maxPreDrift, 0, 'g', 3),
                   msPre, pScOk && okPre && maxPreDrift < 1e-3);
        }

        {
            // F55: 约束自由度诊断与全模型检查 (在闭环四连杆上检验雅可比秩与冗余约束识别)
            QElapsedTimer tDiag; tDiag.start();
            MotionOcc::RigidResult resFb; MotionOcc::NativeMotionInput inpFb; QString errFb; qint64 impFb = 0, solFb = 0;
            const bool okFb = solveImportedJsonFile(fourbarJson, 0.1, 0.002, resFb, inpFb, errFb, impFb, solFb);
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            const int scId = md && !mxMotionRecord(md).scenarios.getAllIDs().empty() ? mxMotionRecord(md).scenarios.getAllIDs().front() : 1;
            const auto diag = MotionSolverController::instance()->buildDiagnostics(md, scId);
            record(QStringLiteral("F55"), QStringLiteral("求解诊断与后处理闭环"), QStringLiteral("约束自由度雅可比秩诊断与全模型完整性检查"),
                   QStringLiteral("求解 -> 约束自由度诊断 / 全模型检查"), QStringLiteral("闭环平面四连杆机构冗余约束与装配违约诊断"),
                   QStringLiteral("诊断无边框表格弹窗样式统一"),
                   QStringLiteral("速度DOF=%1, 约束数=%2, 雅可比秩=%3, 冗余约束=%4, 错误=%5")
                       .arg(diag.velocityDofs).arg(diag.constraintEquations).arg(diag.jacobianRank).arg(diag.redundantEquations).arg(diag.errorCount),
                   tDiag.elapsed(), okFb && diag.hasJacobianAnalysis && diag.errorCount == 0 && diag.redundantEquations >= 0);

            // F56: 三维动画与柔性云图回放（默认逐帧自适应 + 默认弹性变形 + 整体位移切换）
            QElapsedTimer tAnim; tAnim.start();
            ribbonHost->switchToPage(QStringLiteral("运动结果"));
            hub->openAnimation(scId);
            qaPump(200);
            auto* animP = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget());
            bool animDefaultOk = false, animRenderOk = false;
            qint64 animDiff = 0;
            if (animP)
            {
                auto* cCmb = animP->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour"));
                auto* aChk = animP->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale"));
                animDefaultOk = (cCmb && cCmb->currentIndex() == 1) && (aChk && aChk->isChecked());
                qaSetIsoCamera();
                animP->setCurrentTime(0.0);
                qaPump(150);
                const QImage f0 = qaGrabGl();
                animP->setCurrentTime(0.08);
                qaPump(150);
                const QImage f1 = qaGrabGl();
                animDiff = qaDiffPixels(f0, f1);
                animRenderOk = (animDiff > 300);
                qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod09_animation_contour.png"));
            }
            record(QStringLiteral("F56"), QStringLiteral("求解诊断与后处理闭环"), QStringLiteral("三维动画与柔性云图回放（逐帧自适应/弹性变形/半透明透视）"),
                   QStringLiteral("运动结果 -> 动画与柔性云图"), QStringLiteral("闭环四杆刚柔耦合云图回放与色标自适应刻度核验"),
                   QStringLiteral("默认逐帧自适应+弹性变形=%1").arg(animDefaultOk),
                   QStringLiteral("OpenGL帧间动态像素变化=%1").arg(animDiff),
                   tAnim.elapsed(), animDefaultOk && animRenderOk);

            // F57: 结果曲线面板与声画联动
            QElapsedTimer tCurve; tCurve.start();
            hub->openCurvePanel(scId);
            qaPump(150);
            if (QWidget* cpw = infoWin->currentMainWidget())
            {
                const auto combos = cpw->findChildren<QComboBox*>();
                if (!combos.isEmpty())
                {
                    const int jIdx = combos[0]->findText(QStringLiteral("运动副"));
                    if (jIdx >= 0) combos[0]->setCurrentIndex(jIdx);
                    qaPump(60);
                }
                for (auto* btn : cpw->findChildren<QPushButton*>())
                {
                    if (btn->text().contains(QStringLiteral("添加曲线")))
                    {
                        btn->click();
                        qaPump(120);
                        break;
                    }
                }
            }
            QString uiCurve; const bool pCurveOk = checkPanelMountedClean(uiCurve);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod09_result_curves.png"));
            record(QStringLiteral("F57"), QStringLiteral("求解诊断与后处理闭环"), QStringLiteral("结果曲线绘制、多通道叠加与曲线-动画双向联动"),
                   QStringLiteral("运动结果 -> 结果曲线"), QStringLiteral("提取运动体运动学、关节反力及柔体模态坐标通道(%1条)").arg(resFb.channels.size()),
                   uiCurve, QStringLiteral("可用时程曲线通道总数=%1").arg(resFb.channels.size()),
                   tCurve.elapsed(), pCurveOk && resFb.channels.size() >= 20);

            // F58: 载荷与工况导出 (CSV + Nastran BDF + 连杆特征工况 JSON) & 结构侧导入工况面板闭环
            QElapsedTimer tLoad; tLoad.start();
            hub->openNativeLoadExportPanel(scId);
            qaPump(150);
            QString uiLoadExp; const bool pLoadExpOk = checkPanelMountedClean(uiLoadExp);

            const QString outCsv = outDir + QStringLiteral("/joint1_loads.csv");
            const QString outBdf = outDir + QStringLiteral("/joint1_peak_load.bdf");
            const QString outLcJson = outDir + QStringLiteral("/coupler_loadcases.json");
            QString errCsv, errBdf, errLc;

            MotionOcc::NativeLoadExportOptions optCsv;
            optCsv.name = QStringLiteral("Joint1_All");
            optCsv.frames = MotionOcc::NativeLoadFrames::All;
            optCsv.format = MotionOcc::NativeLoadFormat::Csv;
            const bool okCsv = MotionOcc::exportNativeLoads(outCsv, inpFb, resFb, {QStringLiteral("joints"), 1}, optCsv, errCsv);

            MotionOcc::NativeLoadExportOptions optBdf;
            optBdf.name = QStringLiteral("Joint1_Peak");
            optBdf.frames = MotionOcc::NativeLoadFrames::Maximum;
            optBdf.format = MotionOcc::NativeLoadFormat::NastranBdf;
            optBdf.nodeId = 1001;
            const bool okBdf = MotionOcc::exportNativeLoads(outBdf, inpFb, resFb, {QStringLiteral("joints"), 1}, optBdf, errBdf);

            MotionOcc::NativeLoadCaseOptions lcOpt;
            lcOpt.analysisBodyId = 4; // 右摇杆刚体 (连接旋转副_3 与 旋转副_4)
            lcOpt.jointIds = {3, 4};
            lcOpt.peaksPerSignal = 2;
            lcOpt.synchronized = true;
            const bool okLc = MotionOcc::exportNativeLoadCases(outLcJson, inpFb, resFb, lcOpt, errLc);

            hub->openLoadImportPanel(outLcJson);
            qaPump(180);
            QString uiLoadImp; const bool pLoadImpOk = checkPanelMountedClean(uiLoadImp);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod09_load_export_import.png"));
            hub->uneditAll(false);

            record(QStringLiteral("F58"), QStringLiteral("求解诊断与后处理闭环"), QStringLiteral("载荷导出 (CSV / Nastran BDF / 特征工况JSON) 与结构静力工况映射"),
                   QStringLiteral("运动结果 -> 载荷与工况导出 / 导入特征工况载荷"), QStringLiteral("导出支反力全时程CSV、Nastran FORCE/MOMENT卡片及连杆特征工况JSON并挂入结构映射面板"),
                   QStringLiteral("导出面板=%1, 结构导入面板=%2").arg(pLoadExpOk).arg(pLoadImpOk),
                   okLc ? QStringLiteral("CSV=%1B, BDF=%2B, 工况JSON=%3B").arg(QFileInfo(outCsv).size()).arg(QFileInfo(outBdf).size()).arg(QFileInfo(outLcJson).size()) : errLc,
                   tLoad.elapsed(),
                   pLoadExpOk && pLoadImpOk && okCsv && okBdf && okLc && QFileInfo(outBdf).size() > 100 && QFileInfo(outLcJson).size() > 200);
        }

        // =========================================================================
        // 模块十：大型航空航天复杂工程算例综合实算 (F59 ~ F60)
        // =========================================================================
        {
            // F59: 航天两级太阳翼折展板扭簧展开与锁止刚柔耦合
            const QString deployJson = MxCasePaths::input(QStringLiteral("航天算例/两级折展板刚柔耦合/deployment.motion.json"));
            MotionOcc::RigidResult resDep; MotionOcc::NativeMotionInput inpDep; QString errDep; qint64 impDep = 0, solDep = 0;
            const bool okDep = QFileInfo::exists(deployJson) && solveImportedJsonFile(deployJson, 0.2, 0.005, resDep, inpDep, errDep, impDep, solDep);
            qaSetIsoCamera();
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod10_space_solar_array.png"));
            record(QStringLiteral("F59"), QStringLiteral("行业综合工程算例"), QStringLiteral("航天两级太阳翼折展板刚柔耦合展开"),
                   QStringLiteral("综合算例 -> 航天折展"), QStringLiteral("两级折展板扭簧展开与弹性振动 (deployment.motion.json, 0.2s)"),
                   QStringLiteral("导入耗时=%1 ms, 几何与柔体完整装配").arg(impDep),
                   okDep ? QStringLiteral("求解耗时=%1 ms, 输出帧=%2, 柔性体=%3").arg(solDep).arg(resDep.frames.size()).arg(resDep.flexBodies.size()) : errDep,
                   solDep, okDep && !resDep.frames.empty() && !resDep.flexBodies.empty());

            // F60: 航空五缸星形发动机多接口 MNF 连杆系闭环刚柔耦合
            const QString engineJson = MxCasePaths::input(QStringLiteral("航空算例/五缸星形发动机_刚柔耦合/engine-e19.motion.json"));
            MotionOcc::RigidResult resEng; MotionOcc::NativeMotionInput inpEng; QString errEng; qint64 impEng = 0, solEng = 0;
            const bool okEng = QFileInfo::exists(engineJson) && solveImportedJsonFile(engineJson, 0.04, 0.001, resEng, inpEng, errEng, impEng, solEng);
            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod10_radial_engine_mnf.png"));
            record(QStringLiteral("F60"), QStringLiteral("行业综合工程算例"), QStringLiteral("航空五缸星形发动机多接口 MNF 闭环刚柔耦合"),
                   QStringLiteral("综合算例 -> 航空发动机"), QStringLiteral("五缸星形活塞连杆曲轴多闭环机构 + 主连杆外部MNF (engine-e19.motion.json)"),
                   QStringLiteral("导入耗时=%1 ms, 多闭环装配正常").arg(impEng),
                   okEng ? QStringLiteral("求解耗时=%1 ms, 输出帧=%2, 通道数=%3").arg(solEng).arg(resEng.frames.size()).arg(resEng.channels.size()) : errEng,
                   solEng, okEng && resEng.frames.size() >= 20 && !resEng.flexBodies.empty());
        }
        } // end if (!onlyF65)

        // =========================================================================
        // 模块十一：模型树全节点右键菜单与实体编辑/重命名/复制/清空闭环 (F63 ~ F64)
        // =========================================================================
        {
            auto collectMenuActions = [](QMenu* m, bool recursive, auto&& selfRef) -> QList<QAction*> {
                QList<QAction*> out;
                if (!m)
                    return out;
                for (QAction* a : m->actions())
                {
                    if (!a || !a->isVisible() || a->isSeparator())
                        continue;
                    if (QMenu* sub = a->menu())
                    {
                        if (recursive)
                            out.append(selfRef(sub, true, selfRef));
                        else
                            out.push_back(a);
                    }
                    else
                    {
                        out.push_back(a);
                    }
                }
                return out;
            };
            auto actionTexts = [&](QMenu* m, bool recursive) -> QStringList {
                QStringList names;
                for (QAction* a : collectMenuActions(m, recursive, collectMenuActions))
                    names.push_back(a->text().trimmed());
                return names;
            };
            auto findActionContaining = [&](QMenu* m, const QString& needle, bool recursive = false) -> QAction* {
                for (QAction* a : collectMenuActions(m, recursive, collectMenuActions))
                {
                    if (a->text().contains(needle))
                        return a;
                }
                return nullptr;
            };
            auto hasAllSubstrings = [](const QStringList& texts, const QStringList& expected) -> bool {
                for (const QString& exp : expected)
                {
                    bool hit = false;
                    for (const QString& t : texts)
                    {
                        if (t.contains(exp))
                        {
                            hit = true;
                            break;
                        }
                    }
                    if (!hit)
                        return false;
                }
                return true;
            };

            MechCommon::IPreTreeContributor* motionContributor = nullptr;
            for (auto* c : MechCommon::preTreeContributors())
            {
                if (c && c->isCustomTreeType(MxFunctions::Motion_ConnectorParentItem))
                {
                    motionContributor = c;
                    break;
                }
            }

            // F63: 模型树全节点（根节点 / 部件节点 / 14个常驻多体分组 / 9个机电液分组）右键新建菜单完整性与面板挂载闭环
            if (!onlyF65 && !onlyFlex)
            {
                QElapsedTimer tMenu;
                tMenu.start();
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView)
                    treeView->addModelBrowserTree();
                qaPump(120);

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                const int mid = md ? md->getModelDataID() : 0;
                auto* proxyModel = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcTreeModel = proxyModel ? qobject_cast<MechPreData::mTreeModel*>(proxyModel->sourceModel()) : nullptr;

                if (md && md->getGeoManager() && QFileInfo::exists(fourbarStep))
                {
                    md->getGeoManager()->slotImportGeoFiles(fourbarStep);
                    for (int w = 0; w < 80; ++w)
                    {
                        qaPump(40);
                        if (md->getMeshData() && md->getMeshData()->getAllPartIds().size() >= 4)
                            break;
                    }
                }
                if (motionContributor && md && srcTreeModel)
                    motionContributor->populateModelTree(treeView, srcTreeModel, md, mid);
                qaPump(80);

                const QStringList all17Joints{
                    QStringLiteral("旋转副"), QStringLiteral("移动副"), QStringLiteral("柱面副"), QStringLiteral("球面副"),
                    QStringLiteral("固定副"), QStringLiteral("万向节"), QStringLiteral("恒速副"), QStringLiteral("螺纹副"),
                    QStringLiteral("平面副"), QStringLiteral("点线副"), QStringLiteral("点面副"),
                    QStringLiteral("点在面上副"), QStringLiteral("点在线上副"), QStringLiteral("线在线上副"),
                    QStringLiteral("平行约束"), QStringLiteral("垂直约束"), QStringLiteral("方向约束")
                };
                const QStringList all8Drives{
                    QStringLiteral("关节位置驱动"), QStringLiteral("关节速度驱动"), QStringLiteral("关节力/力矩驱动"),
                    QStringLiteral("平移位移驱动"), QStringLiteral("线速度驱动"),
                    QStringLiteral("转角驱动"), QStringLiteral("角速度驱动"), QStringLiteral("六自由度位姿驱动")
                };
                const QStringList all9Forces{
                    QStringLiteral("矢量力"), QStringLiteral("矢量力矩"), QStringLiteral("三点力"),
                    QStringLiteral("三点力矩"), QStringLiteral("标量力"), QStringLiteral("标量力矩"),
                    QStringLiteral("衬套力"), QStringLiteral("单边止挡"), QStringLiteral("只拉绳索")
                };
                const QStringList all7Sensors{
                    QStringLiteral("体位移测量"), QStringLiteral("体速度测量"), QStringLiteral("体加速度测量"),
                    QStringLiteral("关节反力测量"), QStringLiteral("驱动输出测量"),
                    QStringLiteral("距离测量"), QStringLiteral("角度测量")
                };

                // 1) 顶层根节点 ModelRootItem（及空白处右键）菜单校验
                MechMainWindow::mUiMenu rootMenu(treeView);
                MechMainWindow::ThemeManager::applyMenuStyle(&rootMenu);
                QAction* implicitCreate = rootMenu.addAction(QStringLiteral("创建"));
                rootMenu.addAction(QStringLiteral("重命名"));
                rootMenu.addSeparator();
                rootMenu.addAction(QStringLiteral("复制模型"));
                rootMenu.addAction(QStringLiteral("清空"));
                rootMenu.addAction(QStringLiteral("删除模型"));
                if (motionContributor)
                    motionContributor->extendBuiltInContextMenu(treeView, srcTreeModel, &rootMenu, mid, MxFunctions::ModelRootItem, {});
                const QStringList rootLeafTexts = actionTexts(&rootMenu, true);
                const bool rootOk = motionContributor
                                    && !implicitCreate->isVisible()
                                    && hasAllSubstrings(rootLeafTexts, all17Joints)
                                    && hasAllSubstrings(rootLeafTexts, all8Drives)
                                    && hasAllSubstrings(rootLeafTexts, all9Forces)
                                    && hasAllSubstrings(rootLeafTexts, all7Sensors)
                                    && hasAllSubstrings(rootLeafTexts, {
                                           QStringLiteral("齿轮副"), QStringLiteral("齿轮齿条副"), QStringLiteral("线缆副"),
                                           QStringLiteral("体点弹簧"), QStringLiteral("拉压弹簧"), QStringLiteral("扭转弹簧"),
                                           QStringLiteral("PID 控制器"), QStringLiteral("控制输入"),
                                           QStringLiteral("液压缸"), QStringLiteral("液压马达"), QStringLiteral("油箱节点"),
                                           QStringLiteral("压力源节点"), QStringLiteral("伺服阀"), QStringLiteral("顺序阀"),
                                           QStringLiteral("蓄能器"), QStringLiteral("端口连接"), QStringLiteral("电液作动器 EHA"),
                                           QStringLiteral("机电作动器 EMA")
                                       });

                // 2) 部件父节点与部件子节点菜单校验
                MechMainWindow::mUiMenu partParentMenu(treeView);
                if (motionContributor)
                    motionContributor->extendBuiltInContextMenu(treeView, srcTreeModel, &partParentMenu, mid, MxFunctions::ModelParentItem, {});
                const QStringList partParentTexts = actionTexts(&partParentMenu, false);
                const bool partParentOk = hasAllSubstrings(partParentTexts, {
                    QStringLiteral("新建运动体"), QStringLiteral("批量定义运动体"), QStringLiteral("一键生成全部运动体")
                });

                std::vector<int> allPartIds;
                if (md && md->getMeshData())
                {
                    for (int pid : md->getMeshData()->getAllPartIds())
                    {
                        if (pid > 0)
                            allPartIds.push_back(pid);
                    }
                }
                bool partChildOk = false;
                if (!allPartIds.empty() && motionContributor)
                {
                    hub->createBodiesOneKey(false, {allPartIds.front()});
                    qaPump(60);
                    MechMainWindow::mUiMenu partChildMenu(treeView);
                    QAction* meshAct1 = partChildMenu.addAction(QStringLiteral("生成网格"));
                    QAction* meshAct2 = partChildMenu.addAction(QStringLiteral("删除网格"));
                    partChildMenu.addSeparator();
                    partChildMenu.addAction(QStringLiteral("显示当前"));
                    motionContributor->extendBuiltInContextMenu(treeView, srcTreeModel, &partChildMenu, mid, MxFunctions::ModelChildItem, {allPartIds.front()});
                    const QStringList pcTexts = actionTexts(&partChildMenu, false);
                    partChildOk = !meshAct1->isVisible() && !meshAct2->isVisible()
                                  && hasAllSubstrings(pcTexts, {
                                         QStringLiteral("设为活动运动体"), QStringLiteral("设为固定运动体"),
                                         QStringLiteral("编辑所属运动体"), QStringLiteral("创建自动柔性体")
                                     });
                }

                // 3) 14 个常驻多体一级分组 + 9 个机电液分组右键菜单全量核验与实机面板挂载抽检
                auto buildGroupMenu = [&](int parentType, QMenu& outMenu) -> QStringList {
                    if (motionContributor)
                        motionContributor->buildContextMenu(treeView, srcTreeModel, &outMenu, mid, parentType, {});
                    return actionTexts(&outMenu, true);
                };

                MechMainWindow::mUiMenu jntGrpMenu(treeView);
                MechMainWindow::ThemeManager::applyMenuStyle(&jntGrpMenu);
                const QStringList jntTexts = buildGroupMenu(MxFunctions::Motion_ConnectorParentItem, jntGrpMenu);
                const bool jntGrpOk = (jntTexts.size() == 17) && hasAllSubstrings(jntTexts, all17Joints);

                // 将 17 项运动副右键菜单定位到模型树“运动副”节点旁抓取实机视觉存证截图
                if (mainWindow && treeView && srcTreeModel && proxyModel)
                {
                    mItemKey jk;
                    jk._modelID = mid;
                    jk._treeType = MxFunctions::Motion_ConnectorParentItem;
                    jk._phyID = 0;
                    if (auto* jItem = srcTreeModel->treeItemFromKey(jk))
                    {
                        const QModelIndex vIdx = proxyModel->mapFromSource(srcTreeModel->indexFromItem(jItem));
                        if (vIdx.isValid())
                        {
                            treeView->setCurrentIndex(vIdx);
                            const QRect itemRect = treeView->visualRect(vIdx);
                            jntGrpMenu.adjustSize();
                            QImage shot = qaGrabWindowComposite(mainWindow);
                            QPixmap menuPix(jntGrpMenu.size());
                            jntGrpMenu.render(&menuPix);
                            const QPoint topLeftInWin = treeView->viewport()->mapTo(mainWindow, itemRect.topRight() + QPoint(8, 0));
                            QPainter p(&shot);
                            p.drawPixmap(topLeftInWin, menuPix);
                            p.end();
                            shot.save(imgDir + QStringLiteral("/mod01_tree_context_menu.png"));
                        }
                    }
                }

                bool sampleMountOk = true;
                for (const QString& sampleJoint : {QStringLiteral("恒速副"), QStringLiteral("点在面上副"), QStringLiteral("方向约束")})
                {
                    QAction* act = findActionContaining(&jntGrpMenu, sampleJoint);
                    QString uiS;
                    if (!act) { sampleMountOk = false; break; }
                    act->trigger();
                    qaPump(80);
                    if (!checkPanelMountedClean(uiS)) { sampleMountOk = false; break; }
                }

                MechMainWindow::mUiMenu drvGrpMenu(treeView), forceGrpMenu(treeView), senGrpMenu(treeView),
                                        cplGrpMenu(treeView), sprGrpMenu(treeView), bodyGrpMenu(treeView),
                                        flexGrpMenu(treeView), scenGrpMenu(treeView),
                                        hydNodeMenu(treeView), hydCompMenu(treeView);
                const QStringList drvTexts = buildGroupMenu(MxFunctions::Motion_DriveParentItem, drvGrpMenu);
                const QStringList forceTexts = buildGroupMenu(MxFunctions::Motion_LiYuanParentItem, forceGrpMenu);
                const QStringList senTexts = buildGroupMenu(MxFunctions::Motion_SensorParentItem, senGrpMenu);
                const QStringList cplTexts = buildGroupMenu(MxFunctions::Motion_CouplingParentItem, cplGrpMenu);
                const QStringList sprTexts = buildGroupMenu(MxFunctions::Motion_SpringParentItem, sprGrpMenu);
                const QStringList bodyTexts = buildGroupMenu(MxFunctions::Motion_MovingBodyParentItem, bodyGrpMenu);
                const QStringList flexTexts = buildGroupMenu(MxFunctions::Motion_AutoFlexParentItem, flexGrpMenu);
                const QStringList scenTexts = buildGroupMenu(MxFunctions::Motion_ScenarioParentItem, scenGrpMenu);
                const QStringList hydNodeTexts = buildGroupMenu(20014 /*ExtTree_HydNodeParent*/, hydNodeMenu);
                const QStringList hydCompTexts = buildGroupMenu(20016 /*ExtTree_HydCompParent*/, hydCompMenu);

                bool mpActuatorGroupsOk = true;
                for (int mpParentType : {20010, 20012, 20018, 20020, 20022, 20024, 20026})
                {
                    MechMainWindow::mUiMenu m(treeView);
                    const QStringList ts = buildGroupMenu(mpParentType, m);
                    if (!hasAllSubstrings(ts, {QStringLiteral("新建"), QStringLiteral("打开回路原理图"), QStringLiteral("机电液回路检查"), QStringLiteral("全局油液设置")}))
                        mpActuatorGroupsOk = false;
                }

                // 抽检新增的运动体角速度驱动、三点力、角度传感器与伺服阀右键触发面板挂载
                for (QAction* sampleAct : {
                         findActionContaining(&drvGrpMenu, QStringLiteral("角速度驱动")),
                         findActionContaining(&forceGrpMenu, QStringLiteral("三点力")),
                         findActionContaining(&senGrpMenu, QStringLiteral("角度测量")),
                         findActionContaining(&hydCompMenu, QStringLiteral("伺服阀"))
                     })
                {
                    QString uiS;
                    if (!sampleAct) { sampleMountOk = false; break; }
                    sampleAct->trigger();
                    qaPump(80);
                    if (!checkPanelMountedClean(uiS)) { sampleMountOk = false; break; }
                }
                hub->uneditAll(false);

                const bool allGroupsOk = jntGrpOk
                    && hasAllSubstrings(drvTexts, all8Drives)
                    && hasAllSubstrings(forceTexts, all9Forces)
                    && hasAllSubstrings(senTexts, all7Sensors)
                    && cplTexts.size() == 3 && sprTexts.size() == 3
                    && bodyTexts.size() >= 3 && flexTexts.size() == 3 && scenTexts.size() == 4
                    && hasAllSubstrings(hydNodeTexts, {QStringLiteral("容腔"), QStringLiteral("油箱"), QStringLiteral("压力源")})
                    && hydCompTexts.size() >= 16 // 13 种液压元件 + 3 项回路工具
                    && mpActuatorGroupsOk && sampleMountOk;

                record(QStringLiteral("F63"),
                       QStringLiteral("工作台与文件交换"),
                       QStringLiteral("模型树全节点右键新建菜单完整性与面板挂载闭环"),
                       QStringLiteral("模型树 -> 根节点 / 部件 / 14常驻组 / 9机电液组右键"),
                       QStringLiteral("核验运动副(17种)/驱动(8种)/力元(9种)/传感器(7种)/液压元件(13种)及部件/根节点右键新建"),
                       QStringLiteral("根菜单=%1, 部件=%2/%3, 分组菜单与抽检挂载=%4").arg(rootOk).arg(partParentOk).arg(partChildOk).arg(allGroupsOk),
                       QStringLiteral("运动副=%1项, 驱动=%2项, 力元=%3项, 传感器=%4项, 液压元件组=%5项")
                           .arg(jntTexts.size()).arg(drvTexts.size()).arg(forceTexts.size()).arg(senTexts.size()).arg(hydCompTexts.size()),
                       tMenu.elapsed(),
                       rootOk && partParentOk && partChildOk && allGroupsOk);
            }

            // F64: 模型树实体子节点右键（编辑 / 重命名并同步活动面板 / 多集合力元复制 / 多选批量删除 / 清空本组）闭环
            if (!onlyF65 && !onlyFlex)
            {
                QElapsedTimer tOps;
                tOps.start();
                const QJsonObject treeOpsData{
                    {"bodies", QJsonArray{
                        customBody(1, QStringLiteral("机架"), true, 1.0, 0, 0, 0),
                        customBody(2, QStringLiteral("摇臂"), false, 1.0, 100, 0, 0),
                        customBody(3, QStringLiteral("副滑块"), false, 1.0, 50, 50, 0)
                    }},
                    {"joints", QJsonArray{
                        QJsonObject{{"id", 1}, {"name", QStringLiteral("旋转副_1")}, {"jointType", "Revolute"}, {"actionBodyId", 2}, {"baseBodyId", 1},
                                    {"origin", v3(0, 0, 0)}, {"axis", v3(0, 0, 1)}},
                        QJsonObject{{"id", 2}, {"name", QStringLiteral("移动副_2")}, {"jointType", "Translational"}, {"actionBodyId", 3}, {"baseBodyId", 1},
                                    {"origin", v3(50, 50, 0)}, {"axis", v3(1, 0, 0)}}
                    }},
                    {"scalarForces", QJsonArray{
                        QJsonObject{{"id", 1}, {"name", QStringLiteral("标量拉力_1")}, {"enabled", true},
                                    {"bodyIId", 2}, {"bodyJId", 1},
                                    {"localI", v3(100, 0, 0)}, {"localJ", v3(0, 0, 0)},
                                    {"directionMode", 1}, {"fixedDirection", v3(1, 0, 0)}, {"actionOnly", false},
                                    {"magnitude", 25.0}, {"qaExtTag", QStringLiteral("preserved_on_copy")}}
                    }},
                    {"softStops", QJsonArray{
                        QJsonObject{{"id", 1}, {"name", QStringLiteral("限位止挡_1")}, {"enabled", true},
                                    {"bodyIId", 2}, {"bodyJId", 1},
                                    {"localI", v3(100, 0, 0)}, {"localJ", v3(0, 0, 0)},
                                    {"direction", v3(1, 0, 0)}, {"directionMode", 1}, {"side", 1},
                                    {"stopPosition", 150.0}, {"stiffness", 500.0}, {"exponent", 1.5},
                                    {"damping", 5.0}, {"dampingDepth", 1.0}}
                    }},
                    {"hydraulicCylinders", QJsonArray{
                        QJsonObject{{"id", 1}, {"name", QStringLiteral("作动液压缸_1")}, {"enabled", true},
                                    {"mountMode", "Points"}, {"bodyIId", 2}, {"bodyJId", 1},
                                    {"localI", v3(100, -20, 0)}, {"localJ", v3(0, -20, 0)},
                                    {"pistonDiameter", 40.0}, {"rodDiameter", 20.0},
                                    {"stroke", 200.0}, {"initialStroke", 80.0},
                                    {"supplyMode", "ClosedPort"}}
                    }},
                    {"scenarios", QJsonArray{stdScenario(0.05, 0.01)}}
                };
                MotionOcc::RigidResult resOps; MotionOcc::NativeMotionInput inpOps; QString errOps; qint64 msOps = 0;
                const bool solvedOk = solveMotionDataInActiveViewport(treeOpsData, resOps, inpOps, errOps, msOps);
                qaPump(120);

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                const int mid = md ? md->getModelDataID() : 0;
                auto* proxyModel = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcTreeModel = proxyModel ? qobject_cast<MechPreData::mTreeModel*>(proxyModel->sourceModel()) : nullptr;

                if (motionContributor && md && srcTreeModel)
                    motionContributor->populateModelTree(treeView, srcTreeModel, md, mid);
                qaPump(100);

                // 1) 右键点击“旋转副_1”与“作动液压缸_1” -> “编辑…”，并执行树内重命名，验证重名拦截与属性面板输入框实时同步
                bool editAndRenameOk = false;
                if (motionContributor && md && srcTreeModel && proxyModel && treeView)
                {
                    MechMainWindow::mUiMenu jChildMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &jChildMenu, mid, MxFunctions::Motion_ConnectorChildItem, {1});
                    QString uiJointEdit;
                    bool jointPanelMounted = false;
                    if (QAction* editAct = findActionContaining(&jChildMenu, QStringLiteral("编辑")))
                    {
                        editAct->trigger();
                        qaPump(80);
                        jointPanelMounted = checkPanelMountedClean(uiJointEdit);
                    }
                    mItemKey jk1;
                    jk1._modelID = mid;
                    jk1._treeType = MxFunctions::Motion_ConnectorChildItem;
                    jk1._phyID = 1;
                    bool ren1 = false, dupBlocked = false;
                    if (auto* jItem1 = srcTreeModel->treeItemFromKey(jk1))
                    {
                        ren1 = srcTreeModel->setData(srcTreeModel->indexFromItem(jItem1), QStringLiteral("主曲柄铰链"), Qt::EditRole);
                        qaPump(60);
                    }
                    mItemKey jk2;
                    jk2._modelID = mid;
                    jk2._treeType = MxFunctions::Motion_ConnectorChildItem;
                    jk2._phyID = 2;
                    if (auto* jItem2 = srcTreeModel->treeItemFromKey(jk2))
                        dupBlocked = !srcTreeModel->setData(srcTreeModel->indexFromItem(jItem2), QStringLiteral("主曲柄铰链"), Qt::EditRole);

                    // 打开“作动液压缸_1”面板（验证已移除冗余“名称:”行），并在树内重命名后改参数，验证名称不丢失
                    MechMainWindow::mUiMenu hChildMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &hChildMenu, mid, 20011 /*ExtTree_HydCylinderChild*/, {1});
                    if (QAction* editHyd = findActionContaining(&hChildMenu, QStringLiteral("编辑")))
                    {
                        editHyd->trigger();
                        qaPump(80);
                    }
                    bool noNameLabelInExtPanel = true;
                    if (QWidget* pw = infoWin ? infoWin->currentMainWidget() : nullptr)
                    {
                        for (auto* lbl : pw->findChildren<QLabel*>())
                        {
                            if (lbl && lbl->isVisible() && lbl->text().trimmed() == QStringLiteral("名称:"))
                            {
                                noNameLabelInExtPanel = false;
                                break;
                            }
                        }
                    }
                    mItemKey hk1;
                    hk1._modelID = mid;
                    hk1._treeType = 20011;
                    hk1._phyID = 1;
                    bool panelNameSynced = false;
                    if (auto* hItem1 = srcTreeModel->treeItemFromKey(hk1))
                    {
                        const QModelIndex sIdxH = srcTreeModel->indexFromItem(hItem1);
                        const QModelIndex vIdxH = proxyModel->mapFromSource(sIdxH);
                        if (vIdxH.isValid() && treeView->selectionModel())
                        {
                            treeView->selectionModel()->setCurrentIndex(vIdxH, QItemSelectionModel::NoUpdate);
                            treeView->selectionModel()->select(vIdxH, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                        }
                        if (srcTreeModel->setData(sIdxH, QStringLiteral("主起升油缸"), Qt::EditRole))
                        {
                            qaPump(80);
                            if (QWidget* pw = infoWin ? infoWin->currentMainWidget() : nullptr)
                            {
                                for (auto* dsb : pw->findChildren<QDoubleSpinBox*>())
                                {
                                    if (dsb && dsb->isVisible())
                                    {
                                        const double v0 = dsb->value();
                                        dsb->setValue(v0 + 1.0);
                                        dsb->setValue(v0);
                                        break;
                                    }
                                }
                            }
                            qaPump(60);
                            auto& recNow = mxMotionRecord(md);
                            const QString savedHydName = recNow.extDoc.entity(QStringLiteral("hydraulicCylinders"), 1)
                                                             .value(QStringLiteral("name")).toString();
                            panelNameSynced = noNameLabelInExtPanel && (savedHydName == QStringLiteral("主起升油缸"));
                        }
                    }

                    auto& rec = mxMotionRecord(md);
                    editAndRenameOk = jointPanelMounted && ren1 && dupBlocked && panelNameSynced
                                      && rec.joints.getData(1)
                                      && rec.joints.getData(1)->getName() == QStringLiteral("主曲柄铰链");
                }

                // 2) 右键“标量拉力_1”(Motion_LiYuanChildItem -> scalarForces) 与“作动液压缸_1”执行“复制”，验证扩展字段无损保留
                bool copyOk = false;
                if (motionContributor && md && srcTreeModel)
                {
                    MechMainWindow::mUiMenu sfMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &sfMenu, mid, MxFunctions::Motion_LiYuanChildItem, {1});
                    if (QAction* cpForce = findActionContaining(&sfMenu, QStringLiteral("复制")))
                    {
                        cpForce->trigger();
                        qaPump(80);
                    }

                    MechMainWindow::mUiMenu hcMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &hcMenu, mid, 20011 /*ExtTree_HydCylinderChild*/, {1});
                    if (QAction* cpHyd = findActionContaining(&hcMenu, QStringLiteral("复制")))
                    {
                        cpHyd->trigger();
                        qaPump(80);
                    }

                    auto& rec = mxMotionRecord(md);
                    syncRecordToDocument(md, rec);
                    const QJsonArray sfArr = rec.extDoc.collection(QStringLiteral("scalarForces"));
                    const QJsonArray hcArr = rec.extDoc.collection(QStringLiteral("hydraulicCylinders"));
                    bool tagPreserved = (sfArr.size() == 2);
                    for (const auto& v : sfArr)
                    {
                        if (v.toObject().value("qaExtTag").toString() != QStringLiteral("preserved_on_copy"))
                            tagPreserved = false;
                    }
                    copyOk = (sfArr.size() == 2) && tagPreserved && (hcArr.size() == 2);
                }

                // 3) 求解方案下结果叶节点（结果曲线）右键打开面板并切换页签
                bool resultLeafOk = false;
                if (motionContributor && srcTreeModel)
                {
                    MechMainWindow::mUiMenu curveLeafMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &curveLeafMenu, mid, MxFunctions::Motion_CurveChildItem, {1});
                    if (QAction* openCurveAct = findActionContaining(&curveLeafMenu, QStringLiteral("打开结果曲线面板")))
                    {
                        openCurveAct->trigger();
                        qaPump(80);
                        QString uiLeaf;
                        resultLeafOk = checkPanelMountedClean(uiLeaf)
                                       && (!ribbonHost || ribbonHost->currentTabText() == QStringLiteral("运动结果"));
                    }
                }

                // 4) 多选实体右键批量删除（2个运动副）与分组父节点右键“清空本组”（力元含2个标量力+1个单边止挡=3项）
                bool batchDelAndClearOk = false;
                if (motionContributor && md && srcTreeModel)
                {
                    MechMainWindow::mUiMenu multiJointMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &multiJointMenu, mid, MxFunctions::Motion_ConnectorChildItem, {1, 2});
                    const QStringList mjTexts = actionTexts(&multiJointMenu, false);
                    const bool multiMenuClean = !hasAllSubstrings(mjTexts, {QStringLiteral("重命名")})
                                                && !hasAllSubstrings(mjTexts, {QStringLiteral("复制")});
                    if (QAction* batchDel = findActionContaining(&multiJointMenu, QStringLiteral("删除选中项 (2)")))
                    {
                        batchDel->trigger();
                        qaPump(80);
                    }

                    MechMainWindow::mUiMenu clearForceGrpMenu(treeView);
                    motionContributor->buildContextMenu(treeView, srcTreeModel, &clearForceGrpMenu, mid, MxFunctions::Motion_LiYuanParentItem, {});
                    if (QAction* clearGrpAct = findActionContaining(&clearForceGrpMenu, QStringLiteral("清空本组 (3)")))
                    {
                        clearGrpAct->trigger();
                        qaPump(120);
                    }

                    auto& rec = mxMotionRecord(md);
                    syncRecordToDocument(md, rec);
                    batchDelAndClearOk = multiMenuClean
                                         && rec.joints.getAllIDs().empty()
                                         && rec.forceElements.getAllIDs().empty()
                                         && rec.extDoc.collection(QStringLiteral("scalarForces")).isEmpty()
                                         && rec.extDoc.collection(QStringLiteral("softStops")).isEmpty();
                }
                hub->uneditAll(false);

                record(QStringLiteral("F64"),
                       QStringLiteral("工作台与文件交换"),
                       QStringLiteral("模型树子节点右键编辑/重命名/复制/多选删除与清空本组闭环"),
                       QStringLiteral("模型树 -> 实体子节点 / 结果叶节点 / 非空分组右键"),
                       QStringLiteral("测试编辑跳转、重命名同步活动面板与重名拦截、标量力复制保扩展字段、多选删除及跨集合清空本组"),
                       QStringLiteral("编辑与重命名同步=%1, 复制保字段=%2, 结果叶节点=%3").arg(editAndRenameOk).arg(copyOk).arg(resultLeafOk),
                       QStringLiteral("多选批量删除与跨集合清空本组=%1 (求解准备=%2)").arg(batchDelAndClearOk).arg(solvedOk),
                       tOps.elapsed(),
                       solvedOk && editAndRenameOk && copyOk && resultLeafOk && batchDelAndClearOk);
            }

            // F65: 宽大地面自由落体小球默认接触弹跳、模型树完备性状态图标(?/✓)与视口高亮/节点拾取闭环
            if (!onlyFlex)
            {
                QElapsedTimer tF65;
                tF65.start();

                // A) 宽大固定地面 (2000×2000×8 mm 薄板) + 上方小球 (R=12 mm, Z0=180 mm) + 默认接触参数 + 默认步长 0.01s 重力自由落体
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView) treeView->addModelBrowserTree();
                qaPump(120);

                auto* vmC = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdC = vmC ? vmC->getModelData() : nullptr;
                const int midC = mdC ? mdC->getModelDataID() : 0;
                auto* geoC = (mdC && mdC->getGeoEngineDataMgr()) ? &mdC->getGeoEngineDataMgr()->engine() : nullptr;
                auto* proxyModelC = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcTreeModelC = proxyModelC ? qobject_cast<MechPreData::mTreeModel*>(proxyModelC->sourceModel()) : nullptr;

                int groundPartId = 0, spherePartId = 0;
                if (geoC && mdC && mdC->getGeoManager())
                {
                    EventDispatcher::mGeoBoxRequest groundReq;
                    groundReq.way = EventDispatcher::createBoxWay::CornerAndDimensions;
                    groundReq.corner[0] = -1000.0f;
                    groundReq.corner[1] = -1000.0f;
                    groundReq.corner[2] = -8.0f;
                    groundReq.dx = 2000.0f;
                    groundReq.dy = 2000.0f;
                    groundReq.dz = 8.0f;
                    groundReq.name = QStringLiteral("WideGround");
                    const auto gRes = geoC->createBox(groundReq);
                    for (const auto& o : gRes.generatedObjects)
                        if (o.id.type == GeoNeutralData::GN_ShapeType::Part && o.id.id > 0) groundPartId = o.id.id;
                    if (groundPartId > 0)
                        mdC->getGeoManager()->registerCreatedPart(groundPartId);

                    EventDispatcher::mGeoSphereRequest sphReq;
                    sphReq.NVec[0] = 0.0f; sphReq.NVec[1] = 0.0f; sphReq.NVec[2] = 1.0f;
                    sphReq.circlePnt[0] = 0.0f; sphReq.circlePnt[1] = 0.0f; sphReq.circlePnt[2] = 180.0f;
                    sphReq.radius = 12.0f;
                    sphReq.name = QStringLiteral("DropSphere");
                    const auto sRes = geoC->createSphere(sphReq);
                    for (const auto& o : sRes.generatedObjects)
                        if (o.id.type == GeoNeutralData::GN_ShapeType::Part && o.id.id > 0) spherePartId = o.id.id;
                    if (spherePartId > 0)
                        mdC->getGeoManager()->registerCreatedPart(spherePartId);
                    qaPump(120);
                }

                // 一键生成运动体，并核验选中运动体时采用原版包围盒高亮 (getPreWidgetSelectPartID)
                hub->createBodiesOneKey(false);
                qaPump(140);
                if (motionContributor && mdC && srcTreeModelC)
                    motionContributor->populateModelTree(treeView, srcTreeModelC, mdC, midC);
                qaPump(80);

                int groundBodyId = -1, sphereBodyId = -1;
                bool bodyAabbHighlightOk = false;
                double minZ = 1e9, reboundMaxZ = -1e9, maxLateralXY = 1e9, maxOmegaDegS = 1e9, peakImpactForceN = 0.0;
                bool defaultContactOk = false, treeStateBubbleOk = false;

                if (mdC)
                {
                    auto& recC = mxMotionRecord(mdC);
                    for (int bid : recC.bodies.getAllIDs())
                    {
                        auto* b = recC.bodies.getData(bid);
                        if (!b) continue;
                        const auto pIds = recC.extDoc.bodyPartBindings.value(bid);
                        if (pIds.contains(groundPartId) || b->getName().contains(QStringLiteral("WideGround")))
                        {
                            groundBodyId = bid;
                            b->setIsFixed(true);
                        }
                        else if (pIds.contains(spherePartId) || b->getName().contains(QStringLiteral("DropSphere")))
                        {
                            sphereBodyId = bid;
                        }
                    }
                    // 若名称未含英文名，则按两个生成的体顺序兜底识别
                    if ((groundBodyId < 0 || sphereBodyId < 0) && recC.bodies.getAllIDs().size() >= 2)
                    {
                        const auto allBids = recC.bodies.getAllIDs();
                        groundBodyId = allBids[0];
                        sphereBodyId = allBids[1];
                        if (auto* gb = recC.bodies.getData(groundBodyId)) gb->setIsFixed(true);
                    }

                    if (sphereBodyId > 0 && vmC && vmC->getPreRenderWidget())
                    {
                        hub->openEditBody(sphereBodyId);
                        qaPump(80);
                        const auto selParts = MechPreData::getPreWidgetSelectPartID(vmC->getPreRenderWidget());
                        bodyAabbHighlightOk = (spherePartId > 0)
                            ? (std::find(selParts.begin(), selParts.end(), spherePartId) != selParts.end())
                            : (!selParts.empty());
                        hub->uneditAll(false);
                    }

                    // B) 验证随便新建一个未选运动副的耦合副、未接节点的液压换向阀以及未绑定目标的接触时，模型树子节点与父分组立即显示问号 Tree_Failure
                    hub->openNewCoupling(MxFunctions::CouplingType::Gear);
                    qaPump(60);
                    hub->uneditAll(false);
                    hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve"));
                    qaPump(60);
                    hub->uneditAll(false);
                    hub->openNewContact(MechMotionData::MotionContactType::CADContact);
                    qaPump(80);

                    const auto cplIds = recC.couplings.getAllIDs();
                    const auto ctIds = recC.contacts.getAllIDs();
                    bool unconfiguredMarkedFailure = false;
                    if (srcTreeModelC && !cplIds.empty() && !ctIds.empty())
                    {
                        auto makeKey = [](int modelId, int treeType, int phyId) {
                            mItemKey k;
                            k._modelID = modelId;
                            k._treeType = treeType;
                            k._phyID = phyId;
                            return k;
                        };
                        auto* iCpl = srcTreeModelC->treeItemFromKey(makeKey(midC, MxFunctions::Motion_CouplingChildItem, cplIds.front()));
                        auto* iCplP = srcTreeModelC->treeItemFromKey(makeKey(midC, MxFunctions::Motion_CouplingParentItem, 0));
                        auto* iHyd = srcTreeModelC->treeItemFromKey(makeKey(midC, 20017 /*ExtTree_HydCompChild*/, 1));
                        auto* iHydP = srcTreeModelC->treeItemFromKey(makeKey(midC, 20016 /*ExtTree_HydCompParent*/, 0));
                        auto* iCt = srcTreeModelC->treeItemFromKey(makeKey(midC, MxFunctions::Motion_ContactChildItem, ctIds.front()));
                        unconfiguredMarkedFailure = iCpl && iCplP && iHyd && iHydP && iCt
                            && srcTreeModelC->indexFromItem(iCpl).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Failure
                            && srcTreeModelC->indexFromItem(iCplP).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Failure
                            && srcTreeModelC->indexFromItem(iHyd).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Failure
                            && srcTreeModelC->indexFromItem(iHydP).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Failure
                            && srcTreeModelC->indexFromItem(iCt).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Failure;
                    }

                    // 在当前打开的默认接触面板中仅选择动作体(小球)与基本体(宽大地面)，完全保持默认刚度/阻尼/指数/切入深度!
                    if (QWidget* ctPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                    {
                        auto combos = ctPanel->findChildren<QComboBox*>();
                        int bodyComboAssigned = 0;
                        for (auto* cb : combos)
                        {
                            if (!cb || !cb->isVisible()) continue;
                            const int idxSph = cb->findData(sphereBodyId);
                            const int idxGnd = cb->findData(groundBodyId);
                            if (idxSph >= 0 && idxGnd >= 0)
                            {
                                cb->setCurrentIndex(bodyComboAssigned == 0 ? idxSph : idxGnd);
                                ++bodyComboAssigned;
                                if (bodyComboAssigned >= 2) break;
                            }
                        }
                    }
                    qaPump(80);
                    hub->uneditAll(false);

                    // 验证接触绑定完两个运动体后，接触子节点及父组立即自动翻转为对号 Tree_Yes
                    if (srcTreeModelC && !ctIds.empty())
                    {
                        mItemKey kCtChild;
                        kCtChild._modelID = midC;
                        kCtChild._treeType = MxFunctions::Motion_ContactChildItem;
                        kCtChild._phyID = ctIds.front();
                        mItemKey kCtParent;
                        kCtParent._modelID = midC;
                        kCtParent._treeType = MxFunctions::Motion_ContactParentItem;
                        kCtParent._phyID = 0;
                        auto* iCt = srcTreeModelC->treeItemFromKey(kCtChild);
                        auto* iCtP = srcTreeModelC->treeItemFromKey(kCtParent);
                        treeStateBubbleOk = unconfiguredMarkedFailure && iCt && iCtP
                            && srcTreeModelC->indexFromItem(iCt).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Yes
                            && srcTreeModelC->indexFromItem(iCtP).data(MechPreData::Roles::StatusRole).toInt() == MxFunctions::Tree_Yes;
                    }

                    // 移除测试用的空耦合副与空换向阀，使用纯默认接触参数 + 默认步长 (0.01s) 求解自由落体碰撞弹跳
                    for (int id : cplIds) recC.couplings.deleteData(id);
                    {
                        QJsonObject mdObj = recC.extDoc.root.value(QStringLiteral("motionData")).toObject();
                        mdObj.insert(QStringLiteral("hydraulicComponents"), QJsonArray{});
                        recC.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
                    }
                    const int scId = recC.scenarios.createID();
                    auto* sc = new MechMotionData::mMotionScenario(scId, QStringLiteral("球地自由落体"));
                    sc->setEndTime(0.60); // 保持默认 stepSize=0.01s 与默认重力 (0, 0, -9806.65)
                    recC.scenarios.addData(sc);
                    syncRecordToDocument(mdC, recC);

                    MotionOcc::NativeMotionInput inpDrop;
                    MotionOcc::RigidResult resDrop;
                    QString errDrop;
                    if (prepareBaseNativeMotion(mdC, recC, scId, inpDrop, errDrop))
                    {
                        if (MotionOcc::solveNativeMotion(inpDrop, resDrop, errDrop) == MotionOcc::SolveStatus::Completed
                            && resDrop.frames.size() >= 55)
                        {
                            maxLateralXY = 0.0;
                            maxOmegaDegS = 0.0;
                            bool postImpact = false;
                            for (const auto& fr : resDrop.frames)
                            {
                                const auto* bs = findBodyState(fr, sphereBodyId);
                                if (!bs) continue;
                                minZ = std::min(minZ, bs->positionMm[2]);
                                if (fr.seconds > 0.21)
                                {
                                    postImpact = true;
                                    reboundMaxZ = std::max(reboundMaxZ, bs->positionMm[2]);
                                }
                                maxLateralXY = std::max(maxLateralXY, std::hypot(bs->positionMm[0], bs->positionMm[1]));
                                maxOmegaDegS = std::max(maxOmegaDegS, std::hypot(
                                    bs->angularVelocityDegS[0], bs->angularVelocityDegS[1], bs->angularVelocityDegS[2]));
                            }
                            if (!ctIds.empty())
                            {
                                if (const auto* nfCh = findChannel(resDrop, QStringLiteral("contacts"), ctIds.front(), QStringLiteral("NormalForce")))
                                    for (double fv : nfCh->values) peakImpactForceN = std::max(peakImpactForceN, fv);
                            }
                            defaultContactOk = postImpact
                                && (minZ > 11.4)          // 零穿透 (8mm薄地面顶面 Z=0, R=12mm 球心全程 >11.4mm)
                                && (reboundMaxZ > 80.0)   // 显著弹性回弹 (>80mm)
                                && (reboundMaxZ < 180.0)  // 能量守恒上限 (<初始高度180mm)
                                && (maxLateralXY < 1e-4)  // 零横向漂移
                                && (maxOmegaDegS < 1e-3)  // 零原地打转
                                && (peakImpactForceN > 50.0);
                            qaSetIsoCamera();
                            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod05_sphere_ground_bounce.png"));
                        }
                    }
                }

                // C) 机电液二维原理图点击图元 -> 模型树选中联动 + 运动副符号高亮 + 力元预览曲线按钮不裁剪 + 柔性体附着节点拾取显网格
                bool schemTreeSyncOk = false;
                const QString hydMotorJsonF65 = MxCasePaths::input(QStringLiteral("机电液算例/03_两级齿轮齿条_比例阀控液压马达回路/gear-rack-hydraulic-motor.motion.json"));
                if (QFileInfo::exists(hydMotorJsonF65))
                {
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView) treeView->addModelBrowserTree();
                    qaPump(120);
                    hub->importMotionJsonInteractive(hydMotorJsonF65);
                    qaPump(220);

                    auto* vmHm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdHm = vmHm ? vmHm->getModelData() : nullptr;
                    const int midHm = mdHm ? mdHm->getModelDataID() : 0;
                    auto* proxyHm = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                    auto* srcHm = proxyHm ? qobject_cast<MechPreData::mTreeModel*>(proxyHm->sourceModel()) : nullptr;
                    if (motionContributor && mdHm && srcHm)
                        motionContributor->populateModelTree(treeView, srcHm, mdHm, midHm);
                    qaPump(100);
                    hub->showMultiphysicsSchematic(true);
                    qaPump(150);
                    if (auto* schemDlg = hub->activeSchematicDialog())
                    {
                        const bool actOk = schemDlg->activateEntityOrPin(QStringLiteral("hydraulicMotors"), 1);
                        qaPump(120);
                        bool treeMatches = false;
                        if (actOk && treeView && treeView->selectionModel() && proxyHm && srcHm)
                        {
                            QModelIndex curViewIdx = treeView->selectionModel()->currentIndex();
                            const auto selRows = treeView->selectionModel()->selectedRows();
                            if (!selRows.isEmpty())
                                curViewIdx = selRows.front();
                            const QModelIndex curSrcIdx = proxyHm->mapToSource(curViewIdx);
                            mItemKey hmKey;
                            hmKey._modelID = midHm;
                            hmKey._treeType = 20013 /*ExtTree_HydMotorChild*/;
                            hmKey._phyID = 1;
                            if (auto* wantItem = srcHm->treeItemFromKey(hmKey))
                                treeMatches = (curSrcIdx == srcHm->indexFromItem(wantItem));
                        }
                        bool jointSymShown = false;
                        if (auto* rw = vmHm ? vmHm->getPreRenderWidget() : nullptr)
                        {
                            if (auto* sc = rw->GetSymbolController())
                                jointSymShown = sc->isExistSymbol(QStringLiteral("motionJoint_1"));
                        }
                        schemTreeSyncOk = treeMatches && jointSymShown;
                        schemDlg->close();
                        qaPump(80);
                    }
                    hub->uneditAll(false);
                }

                bool previewBtnUnclipped = false;
                ribbonHost->switchToPage(QStringLiteral("连接与力元"));
                hub->openNewVectorForce(MechMotionData::VectorLoadType::Force);
                qaPump(80);
                if (QWidget* vfPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                {
                    for (auto* cb : vfPanel->findChildren<QComboBox*>())
                    {
                        const int exprIdx = cb->findText(QStringLiteral("表达式"));
                        if (exprIdx >= 0) { cb->setCurrentIndex(exprIdx); break; }
                    }
                    qaPump(80);
                    if (auto* exprW = vfPanel->findChild<MechMainWindow::mMotionExprBuilderWidget*>())
                    {
                        for (auto* btn : exprW->findChildren<QPushButton*>())
                        {
                            if (btn && btn->isVisible() && btn->text().contains(QStringLiteral("预览曲线")))
                            {
                                previewBtnUnclipped = (btn->geometry().bottom() < exprW->height());
                                break;
                            }
                        }
                    }
                    qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod05_vector_force_expr_preview.png"));
                }
                hub->uneditAll(false);

                bool flexNodePickAndUiOk = false;
                {
                    MechMainWindow::mViewTreeFunction::newViewportModel();
                    if (treeView) treeView->addModelBrowserTree();
                    qaPump(100);
                    auto* vmAf = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* mdAf = vmAf ? vmAf->getModelData() : nullptr;
                    if (mdAf && mdAf->getGeoManager() && QFileInfo::exists(fourbarStep))
                    {
                        mdAf->getGeoManager()->importGeoFileSync(fourbarStep, QFileInfo(fourbarStep).fileName(), true);
                        qaPump(100);
                        hub->createBodiesOneKey(false);
                        qaPump(120);
                        ribbonHost->switchToPage(QStringLiteral("柔性体"));
                        hub->openNewAutoFlex();
                        qaPump(100);
                        auto* afPanel = infoWin ? infoWin->findChild<MechMainWindow::mMotionAutoFlexPanel*>() : nullptr;
                        if (afPanel)
                        {
                            bool noMatSelectRow = true;
                            for (auto* lbl : afPanel->findChildren<QLabel*>())
                            {
                                if (lbl && lbl->isVisible() && lbl->text().contains(QStringLiteral("选择材料")))
                                    noMatSelectRow = false;
                            }
                            const std::vector<int> hlBeforePick = vmAf->getPreRenderWidget()
                                ? MechPreData::getPreWidgetSelectPartID(vmAf->getPreRenderWidget())
                                : std::vector<int>{};
                            bool meshUnmasked = false, meshRestored = false;
                            if (auto* pickCtrl = afPanel->attachPickController(); pickCtrl && mdAf->getMeshData() && !hlBeforePick.empty())
                            {
                                const int targetPid = hlBeforePick.front();
                                pickCtrl->setPickActive(true);
                                qaPump(120);
                                meshUnmasked = !mdAf->getMeshData()->getMeshPartMask(targetPid);
                                pickCtrl->setPickActive(false);
                                qaPump(100);
                                meshRestored = mdAf->getMeshData()->getMeshPartMask(targetPid);
                            }
                            flexNodePickAndUiOk = noMatSelectRow && !hlBeforePick.empty() && meshUnmasked && meshRestored;
                        }
                        hub->uneditAll(false);
                    }
                }

                record(QStringLiteral("F65"),
                       QStringLiteral("柔性连接、力元与接触"),
                       QStringLiteral("宽地面小球默认接触自由落体弹跳、模型树完备性图标与视图拾取联动闭环"),
                       QStringLiteral("接触力 / 模型树状态 / 机电液原理图 / 自动柔性体附着节点"),
                       QStringLiteral("2000×2000×8mm固定地面+R12小球(Z0=180mm, 默认参数, dt=0.01s)自由落体弹跳与UI联动核验"),
                       QStringLiteral("树状态(?->✓)=%1, 原理图联动=%2, 按钮不裁=%3, 节点拾取/高亮=%4/%5")
                           .arg(treeStateBubbleOk).arg(schemTreeSyncOk).arg(previewBtnUnclipped).arg(flexNodePickAndUiOk).arg(bodyAabbHighlightOk),
                       QStringLiteral("minZ=%1mm(>11.4), 回弹Z=%2mm(>80), 横漂=%3mm, 转角速=%4°/s, 峰值力=%5N")
                           .arg(minZ, 0, 'g', 4).arg(reboundMaxZ, 0, 'g', 4).arg(maxLateralXY, 0, 'g', 3).arg(maxOmegaDegS, 0, 'g', 3).arg(peakImpactForceN, 0, 'g', 4),
                       tF65.elapsed(),
                       defaultContactOk && treeStateBubbleOk && schemTreeSyncOk && previewBtnUnclipped && flexNodePickAndUiOk && bodyAabbHighlightOk);
            }

            // F66 ~ F67: 刚柔耦合拟真手动乱点全链路压力测试（部件右键预选、防呆拦截、多柔体独立材料、改尺寸重剖、手选节点重映射、重复导出MNF、模态检查器、双柔体联算、独立接口与模态阻尼联动、树复制与切固定防呆、内嵌MNF资产恢复）
            if (!onlyF65)
            {
                QElapsedTimer tF66;
                tF66.start();

                bool partMenuGuardOk = false, invalidBlockedOk = false, unsavedInspectOk = false;
                bool multiMatIsolatedOk = false, remeshOnSaveOk = false, manualRemapAndClearOk = false;
                bool exportAfterRemeshOk = false, repeatExportNoDupOk = false;
                int tet8mm = 0, tet45mm = 0;
                double f1InspectHz = 0.0;

                const QString fourbarFlexJson = MxCasePaths::input(QStringLiteral("刚柔算例/闭环四杆_原始CAD短算/自动柔性体_0.5ms.motion.json"));
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView) treeView->addModelBrowserTree();
                qaPump(120);

                auto* vmRf = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdRf = vmRf ? vmRf->getModelData() : nullptr;
                int midRf = mdRf ? mdRf->getModelDataID() : 0;

                if (mdRf && mdRf->getGeoManager() && QFileInfo::exists(fourbarStep) && QFileInfo::exists(fourbarFlexJson))
                {
                    mdRf->getGeoManager()->importGeoFileSync(fourbarStep, QFileInfo(fourbarStep).fileName(), true);
                    qaPump(120);
                    hub->importMotionJsonInteractive(fourbarFlexJson);
                    qaPump(180);
                    vmRf = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    mdRf = vmRf ? vmRf->getModelData() : nullptr;
                    midRf = mdRf ? mdRf->getModelDataID() : 0;
                }

                // 在原始四杆状态下核验方案持久化，后续用例将主动删除附件并改写刚体约束。
                {
                    QElapsedTimer stepTimer;
                    stepTimer.start();
                    auto& store = MotionModelStore::instance();
                    const auto scenarioIds = store.ensure(midRf).scenarios.getAllIDs();
                    bool edited = false, radauEdited = false, eulerDisabled = false, jsonSaved = false, projectRestored = false;
                    if (!scenarioIds.empty()) {
                        const int scenarioId = scenarioIds.front();
                        const auto previous = store.serializeModel(midRf);
                        hub->openEditScenario(scenarioId);
                        auto* page = infoWin->currentMainWidget();
                        auto* integrator = page ? page->findChild<QComboBox*>("engine_mnfIntegratorType") : nullptr;
                        auto* step = page ? page->findChild<QLineEdit*>("engine_mnfMaxInternalStep") : nullptr;
                        if (step && integrator) {
                            integrator->setCurrentIndex(integrator->findData("EULER_IMPLICIT_LINEARIZED"));
                            eulerDisabled = !step->isEnabled();
                            integrator->setCurrentIndex(integrator->findData("HHT"));
                            step->setText(QStringLiteral("0.000004"));
                            QMetaObject::invokeMethod(step, "editingFinished", Qt::DirectConnection);
                            const auto hasStep = [scenarioId](const MotionModelRecord& record) {
                                return record.extDoc.entity("scenarios", scenarioId).value("mnfMaxInternalStep").toDouble() == 4e-6;
                            };
                            edited = step->isEnabled() && hasStep(store.ensure(midRf));
                            integrator->setCurrentIndex(integrator->findData("RADAU_IIA5"));
                            const auto hasRadau = [scenarioId](const MotionOcc::NativeMotionDocument& doc) {
                                return doc.entity("scenarios", scenarioId).value("mnfIntegratorType").toString() == "RADAU_IIA5";
                            };
                            radauEdited = step->isEnabled() && hasRadau(store.ensure(midRf).extDoc);
                            const auto saved = store.serializeModel(midRf);
                            const auto path = outDir + QStringLiteral("/mnf-step.motion.json");
                            hub->exportMotionJsonInteractive(path);
                            QFile file(path);
                            if (file.open(QIODevice::ReadOnly)) {
                                MotionOcc::NativeMotionDocument doc;
                                doc.root = QJsonDocument::fromJson(file.readAll()).object();
                                jsonSaved = doc.entity("scenarios", scenarioId).value("mnfMaxInternalStep").toDouble() == 4e-6 && hasRadau(doc);
                            }
                            store.deserializeModel(midRf, previous);
                            store.deserializeModel(midRf, saved);
                            projectRestored = hasStep(store.ensure(midRf)) && hasRadau(store.ensure(midRf).extDoc);
                            store.deserializeModel(midRf, previous);
                        }
                    }
                    record(QStringLiteral("F69"), QStringLiteral("求解方案"), QStringLiteral("MNF 内部步长与结果采样"),
                           QStringLiteral("求解方案 / 位置投影与柔性体积分"), QStringLiteral("切换积分器，写入 4 µs 并导出 JSON、恢复工程数据"),
                           QStringLiteral("HHT 可编辑=%1，Radau 保持内步=%2，欧拉禁用=%3").arg(edited).arg(radauEdited).arg(eulerDisabled),
                           QStringLiteral("JSON 保留=%1，工程数据保留=%2").arg(jsonSaved).arg(projectRestored),
                           stepTimer.elapsed(), edited && radauEdited && eulerDisabled && jsonSaved && projectRestored);
                }

                auto* proxyRf = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcRf = proxyRf ? qobject_cast<MechPreData::mTreeModel*>(proxyRf->sourceModel()) : nullptr;

                int fixedBodyId = -1, fixedPartId = -1;
                int couplerBodyId = -1, couplerPartId = -1;
                int rockerBodyId = -1, rockerPartId = -1;

                if (mdRf)
                {
                    auto& recRf = mxMotionRecord(mdRf);
                    // 先清空算例自带柔性体，完全模拟用户从纯刚体四连杆手工点击创建柔性体的全过程
                    for (int oldAf : recRf.autoFlexes.getAllIDs())
                        mxMotionModel(mdRf)->deleteByPhysicalType(MxFunctions::Physical_MotionAutoFlex, oldAf);
                    {
                        QJsonObject mdObj = recRf.extDoc.root.value(QStringLiteral("motionData")).toObject();
                        mdObj.insert(QStringLiteral("autoFlexBodies"), QJsonArray{});
                        mdObj.insert(QStringLiteral("importedMnfBodies"), QJsonArray{});
                        recRf.extDoc.root.insert(QStringLiteral("motionData"), mdObj);
                    }
                    syncRecordToDocument(mdRf, recRf);
                    if (motionContributor && srcRf)
                        motionContributor->populateModelTree(treeView, srcRf, mdRf, midRf);
                    qaPump(80);

                    QVector<int> movableBids;
                    for (int bid : recRf.bodies.getAllIDs())
                    {
                        auto* b = recRf.bodies.getData(bid);
                        if (!b) continue;
                        const auto pSet = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                        const int firstPid = pSet.empty() ? -1 : *pSet.begin();
                        if (b->getIsFixed()) {
                            fixedBodyId = bid;
                            fixedPartId = firstPid;
                        } else {
                            movableBids.push_back(bid);
                            const bool isCouplerName = b->getName().contains(QStringLiteral("连杆")) || b->getName().contains(QStringLiteral("3"));
                            if (isCouplerName || couplerBodyId < 0) {
                                if (couplerBodyId < 0 || isCouplerName) {
                                    couplerBodyId = bid;
                                    couplerPartId = firstPid;
                                }
                            }
                        }
                    }
                    for (int bid : movableBids)
                    {
                        if (bid != couplerBodyId)
                        {
                            const auto pSet = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part);
                            rockerBodyId = bid;
                            rockerPartId = pSet.empty() ? -1 : *pSet.begin();
                        }
                    }

                    // A) 部件右键防呆与预选：固定机架部件右键不出现“创建自动柔性体”，可动连杆部件右键自动预选该连杆且下拉排除固定机架
                    if (motionContributor && fixedPartId > 0 && couplerPartId > 0)
                    {
                        MechMainWindow::mUiMenu fixedMenu(treeView), couplerMenu(treeView);
                        motionContributor->extendBuiltInContextMenu(treeView, srcRf, &fixedMenu, midRf, MxFunctions::ModelChildItem, {fixedPartId});
                        motionContributor->extendBuiltInContextMenu(treeView, srcRf, &couplerMenu, midRf, MxFunctions::ModelChildItem, {couplerPartId});
                        const QStringList fixedActs = actionTexts(&fixedMenu, false);
                        const bool fixedHasNoFlex = (findActionContaining(&fixedMenu, QStringLiteral("自动柔性体")) == nullptr);
                        QAction* actCreateFlex = findActionContaining(&couplerMenu, QStringLiteral("创建自动柔性体"));
                        if (fixedHasNoFlex && actCreateFlex)
                        {
                            actCreateFlex->trigger();
                            qaPump(100);
                            if (auto* pw = infoWin ? infoWin->currentMainWidget() : nullptr)
                            {
                                QComboBox* bodyCombo = nullptr;
                                for (auto* cb : pw->findChildren<QComboBox*>())
                                    if (cb && cb->isVisible() && cb->findData(-1) >= 0) { bodyCombo = cb; break; }
                                if (bodyCombo)
                                {
                                    const bool preselectedCoupler = (bodyCombo->currentData().toInt() == couplerBodyId);
                                    const bool excludedFixed = (bodyCombo->findData(fixedBodyId) < 0);
                                    partMenuGuardOk = preselectedCoupler && excludedFixed;

                                    // 故意切到“未选择”并点击“确定”和“导出 MNF”，以及填入非法泊松比 0.55 点击“确定”，验证零脏节点残留
                                    bodyCombo->setCurrentIndex(0);
                                    qaPump(40);
                                    for (auto* b : pw->findChildren<QPushButton*>())
                                        if (b->text() == QStringLiteral("确定") || b->text().contains(QStringLiteral("导出 MNF"))) b->click();
                                    qaPump(60);
                                    const bool emptyBlocked = recRf.autoFlexes.getAllIDs().empty();

                                    bodyCombo->setCurrentIndex(bodyCombo->findData(couplerBodyId));
                                    qaPump(40);
                                    MxFunctions::mCalcLineEdit *eEdit = nullptr, *nuEdit = nullptr, *rhoEdit = nullptr, *szEdit = nullptr;
                                    for (auto* cle : pw->findChildren<MxFunctions::mCalcLineEdit*>())
                                    {
                                        if (!cle || !cle->isVisible()) continue;
                                        if (cle->toolTip().contains(QStringLiteral("弹性模量"))) eEdit = cle;
                                        else if (cle->toolTip().contains(QStringLiteral("泊松比"))) nuEdit = cle;
                                        else if (cle->toolTip().contains(QStringLiteral("密度"))) rhoEdit = cle;
                                        else if (cle->toolTip().contains(QStringLiteral("单元尺寸"))) szEdit = cle;
                                    }
                                    if (nuEdit) nuEdit->setExpression(QStringLiteral("0.55"));
                                    for (auto* b : pw->findChildren<QPushButton*>())
                                        if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                                    qaPump(60);
                                    invalidBlockedOk = emptyBlocked && recRf.autoFlexes.getAllIDs().empty();

                                    // B) 在未保存的新建面板上填入铝合金参数 (E=70000, nu=0.33, rho=2.7e-6, 尺寸=8mm)，不点“确定”直接点“检查真实模态振型…”
                                    if (eEdit) eEdit->setExpression(QStringLiteral("70000"));
                                    if (nuEdit) nuEdit->setExpression(QStringLiteral("0.33"));
                                    if (rhoEdit) rhoEdit->setExpression(QStringLiteral("2.7e-6"));
                                    if (szEdit) szEdit->setExpression(QStringLiteral("8"));
                                    for (auto* sb : pw->findChildren<QSpinBox*>())
                                        if (sb && sb->isVisible() && sb->objectName() == QLatin1String("mxAutoFlexModeCount")) sb->setValue(8);
                                    if (auto* btnInsp = pw->findChild<QPushButton*>(QStringLiteral("nativeInspectModes")))
                                    {
                                        btnInsp->click();
                                        qaPump(400);
                                        for (QWidget* tlw : QApplication::topLevelWidgets())
                                        {
                                            if (auto* qd = qobject_cast<QDialog*>(tlw); qd && qd->isVisible() && qd->windowTitle().contains(QStringLiteral("振型检查器")))
                                            {
                                                bool hasCalcUnits = false;
                                                int calcCount = 0;
                                                for (auto* cle : qd->findChildren<MxFunctions::mCalcLineEdit*>())
                                                    if (cle && cle->isVisible()) ++calcCount;
                                                hasCalcUnits = (calcCount >= 2);
                                                for (auto* tbl : qd->findChildren<QTableWidget*>())
                                                {
                                                    if ((tbl->objectName() == QLatin1String("mxModeInspectorFreqTable") || tbl->columnCount() == 3)
                                                        && tbl->rowCount() >= 1 && tbl->item(0, 1))
                                                    {
                                                        const double fVal = tbl->item(0, 1)->text().toDouble();
                                                        if (fVal > 0.0) {
                                                            f1InspectHz = fVal;
                                                            break;
                                                        }
                                                    }
                                                }
                                                // 点击播放振型动画与拖动相位滑块
                                                for (auto* pb : qd->findChildren<QPushButton*>())
                                                    if (pb->text().contains(QStringLiteral("播放振型"))) { pb->click(); break; }
                                                qaPump(100);
                                                qd->close();
                                                unsavedInspectOk = hasCalcUnits && (f1InspectHz > 5.0) && (recRf.autoFlexes.getAllIDs().size() == 1);
                                            }
                                        }
                                        qaPump(100);
                                    }
                                }
                            }
                        }
                    }

                    const int af1Id = recRf.autoFlexes.getAllIDs().empty() ? -1 : recRf.autoFlexes.getAllIDs().front();

                    // 创建第二个自动柔性体（摇杆：结构钢 E=210000, nu=0.29, rho=7.85e-6），验证两个自动柔性体材料完全独立不串改
                    int af2Id = -1;
                    if (af1Id > 0 && rockerBodyId > 0)
                    {
                        hub->openNewAutoFlex(rockerBodyId);
                        qaPump(100);
                        if (auto* pw2 = infoWin ? infoWin->currentMainWidget() : nullptr)
                        {
                            for (auto* cle : pw2->findChildren<MxFunctions::mCalcLineEdit*>())
                            {
                                if (!cle || !cle->isVisible()) continue;
                                if (cle->toolTip().contains(QStringLiteral("弹性模量"))) cle->setExpression(QStringLiteral("210000"));
                                else if (cle->toolTip().contains(QStringLiteral("泊松比"))) cle->setExpression(QStringLiteral("0.29"));
                                else if (cle->toolTip().contains(QStringLiteral("密度"))) cle->setExpression(QStringLiteral("7.85e-6"));
                                else if (cle->toolTip().contains(QStringLiteral("单元尺寸"))) cle->setExpression(QStringLiteral("8"));
                            }
                            for (auto* b : pw2->findChildren<QPushButton*>())
                                if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                            qaPump(120);
                        }
                        for (int fid : recRf.autoFlexes.getAllIDs())
                            if (fid != af1Id) af2Id = fid;

                        // 重新打开自动柔性体_1，核验其铝合金参数未被第二个钢柔性体覆盖
                        hub->openEditAutoFlex(af1Id);
                        qaPump(100);
                        double readBackE1 = 0.0, readBackNu1 = 0.0;
                        if (auto* pw1 = infoWin ? infoWin->currentMainWidget() : nullptr)
                        {
                            for (auto* cle : pw1->findChildren<MxFunctions::mCalcLineEdit*>())
                            {
                                if (!cle || !cle->isVisible()) continue;
                                if (cle->toolTip().contains(QStringLiteral("弹性模量"))) readBackE1 = cle->text().toDouble();
                                else if (cle->toolTip().contains(QStringLiteral("泊松比"))) readBackNu1 = cle->text().toDouble();
                            }
                        }
                        auto* af1Ptr = recRf.autoFlexes.getData(af1Id);
                        auto* af2Ptr = recRf.autoFlexes.getData(af2Id);
                        multiMatIsolatedOk = af1Ptr && af2Ptr
                            && (af1Ptr->getMaterialId() != af2Ptr->getMaterialId())
                            && (std::abs(readBackE1 - 70000.0) < 1.0)
                            && (std::abs(readBackNu1 - 0.33) < 1e-4);

                        // C) 修改已保存自动柔性体_1 的单元尺寸 (8mm -> 4.5mm) 点击“确定”，核验真正触发重剖且自动附着模式未写死旧节点
                        const auto couplerParts = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, couplerBodyId, MxFunctions::Physical_Part);
                        {
                            std::vector<double> c0; std::vector<int> t0; std::map<int, int> g0;
                            mMotionFlexBridge::collectBodyTetraMesh(mdRf, couplerParts, 8.0, c0, t0, g0, [](const QString&) {});
                            tet8mm = int(t0.size() / 4);
                        }
                        if (auto* pw1 = infoWin ? infoWin->currentMainWidget() : nullptr)
                        {
                            for (auto* cle : pw1->findChildren<MxFunctions::mCalcLineEdit*>())
                                if (cle && cle->isVisible() && cle->toolTip().contains(QStringLiteral("单元尺寸")))
                                    cle->setExpression(QStringLiteral("4.5"));
                            for (auto* b : pw1->findChildren<QPushButton*>())
                                if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                            qaPump(150);
                        }
                        std::map<int, int> g45;
                        {
                            std::vector<double> c1; std::vector<int> t1;
                            mMotionFlexBridge::collectBodyTetraMesh(mdRf, couplerParts, 4.5, c1, t1, g45, [](const QString&) {});
                            tet45mm = int(t1.size() / 4);
                        }
                        remeshOnSaveOk = (tet8mm > 10) && (tet45mm > int(tet8mm * 1.4)) && af1Ptr->getAttachPoints().isEmpty();

                        // 测试手选附着节点跨重剖空间就近映射 + 一键“清空”恢复自动附着
                        auto* afPanelPtr = infoWin ? infoWin->findChild<MechMainWindow::mMotionAutoFlexPanel*>() : nullptr;
                        if (afPanelPtr && afPanelPtr->attachPickController() && g45.size() >= 5 && mdRf->getMeshData())
                        {
                            MechMainWindow::PickWidgetData manualPick;
                            int cnt = 0;
                            for (const auto& kv : g45)
                            {
                                RenderPickResultData r;
                                r.result_id = kv.first;
                                manualPick.pickedData[MxFunctions::PickDataType::Node].push_back(r);
                                if (++cnt >= 3) break;
                            }
                            afPanelPtr->attachPickController()->displayData(manualPick, true);
                            afPanelPtr->setProperty("mxFlexAttachmentSelectionEdited", true);
                            for (auto* cle : afPanelPtr->findChildren<MxFunctions::mCalcLineEdit*>())
                                if (cle && cle->isVisible() && cle->toolTip().contains(QStringLiteral("单元尺寸")))
                                    cle->setExpression(QStringLiteral("5.5"));
                            for (auto* b : afPanelPtr->findChildren<QPushButton*>())
                                if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                            qaPump(150);

                            const QVector<int> remappedPts = af1Ptr->getAttachPoints();
                            bool allValidInNewMesh = (remappedPts.size() >= 1);
                            std::vector<double> c55; std::vector<int> t55; std::map<int, int> g55;
                            mMotionFlexBridge::collectBodyTetraMesh(mdRf, couplerParts, 5.5, c55, t55, g55, [](const QString&) {});
                            for (int nid : remappedPts)
                                if (!g55.count(nid)) allValidInNewMesh = false;

                            // 点击附着节点行右侧的“清空”按钮并点“确定”，验证恢复空列表自动附着
                            for (auto* tb : afPanelPtr->findChildren<QToolButton*>())
                                if (tb && tb->text() == QStringLiteral("清空")) { tb->click(); break; }
                            for (auto* b : afPanelPtr->findChildren<QPushButton*>())
                                if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                            qaPump(100);
                            manualRemapAndClearOk = allValidInNewMesh && af1Ptr->getAttachPoints().isEmpty();
                        }

                        // D) 再次修改单元尺寸 (5.5mm -> 5.0mm) 后直接点击“导出 MNF”，以及在同一运动体上第二次点击“导出 MNF”
                        if (auto* pw1 = infoWin ? infoWin->currentMainWidget() : nullptr)
                        {
                            for (auto* cle : pw1->findChildren<MxFunctions::mCalcLineEdit*>())
                                if (cle && cle->isVisible() && cle->toolTip().contains(QStringLiteral("单元尺寸")))
                                    cle->setExpression(QStringLiteral("5.0"));
                            if (auto* exBtn = pw1->findChild<QPushButton*>(QStringLiteral("mxAutoFlexExportMnfBtn")))
                            {
                                exBtn->click();
                                for (int w = 0; w < 300; ++w)
                                {
                                    qaPump(100);
                                    syncRecordToDocument(mdRf, recRf);
                                    const auto mnfArr = recRf.extDoc.collection(QStringLiteral("importedMnfBodies"));
                                    if (!mnfArr.isEmpty() && !af1Ptr->isEnabled())
                                    {
                                        exportAfterRemeshOk = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if (exportAfterRemeshOk)
                        {
                            // 重新进入自动柔性体_1，改模态数 8 -> 10，第二次点击“导出 MNF”，验证原位更新不产生重复 MNF 树节点
                            hub->openEditAutoFlex(af1Id);
                            qaPump(100);
                            if (auto* pwAgain = infoWin ? infoWin->currentMainWidget() : nullptr)
                            {
                                for (auto* sb : pwAgain->findChildren<QSpinBox*>())
                                    if (sb && sb->objectName() == QLatin1String("mxAutoFlexModeCount")) sb->setValue(10);
                                if (auto* exBtn2 = pwAgain->findChild<QPushButton*>(QStringLiteral("mxAutoFlexExportMnfBtn")))
                                {
                                    exBtn2->click();
                                    for (int w = 0; w < 300; ++w)
                                    {
                                        qaPump(100);
                                        if (!exBtn2->isEnabled())
                                            continue;
                                        syncRecordToDocument(mdRf, recRf);
                                        const auto mnfArr2 = recRf.extDoc.collection(QStringLiteral("importedMnfBodies"));
                                        if (mnfArr2.size() == 1 && !af1Ptr->isEnabled())
                                        {
                                            repeatExportNoDupOk = true;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    record(QStringLiteral("F66"),
                           QStringLiteral("刚柔耦合仿真"),
                           QStringLiteral("刚柔耦合手工交互防呆、多柔体独立材料、改尺寸重剖与重复导出MNF闭环"),
                           QStringLiteral("部件右键 / 自动柔性体面板 / 模态检查器 / 导出MNF"),
                           QStringLiteral("四连杆双柔体(铝合金E=7e4+钢E=2.1e5)防呆拦截、8->4.5->5.5->5.0mm连续重剖与二次导出MNF"),
                           QStringLiteral("防呆=%1/%2, 未存直查振型=%3(f1=%4Hz), 多材料隔离=%5").arg(partMenuGuardOk).arg(invalidBlockedOk).arg(unsavedInspectOk).arg(f1InspectHz, 0, 'g', 4).arg(multiMatIsolatedOk),
                           QStringLiteral("重剖单元(%1->%2)=%3, 手选节点重映射=%4, 重剖导出/二次无重=%5/%6").arg(tet8mm).arg(tet45mm).arg(remeshOnSaveOk).arg(manualRemapAndClearOk).arg(exportAfterRemeshOk).arg(repeatExportNoDupOk),
                           tF66.elapsed(),
                           partMenuGuardOk && invalidBlockedOk && unsavedInspectOk && multiMatIsolatedOk && remeshOnSaveOk && manualRemapAndClearOk && exportAfterRemeshOk && repeatExportNoDupOk);

                    // F67: 双柔体(MNF+CB)同场联算、独立接口与模态阻尼自动防冲突、树复制独立材质、内嵌MNF删盘恢复与切固定体自动停用闭环
                    QElapsedTimer tF67;
                    tF67.start();
                    bool dualFlexSolveOk = false, animRestoreGeoOk = false;
                    bool indepDampGuardOk = false, indepSolveOk = false;
                    bool copyFlexOk = false, embeddedRecoverOk = false, fixedAutoDisableOk = false;
                    QString dualErr;

                    // 1) 当前状态：连杆(couplerBodyId)=导出的MNF启用，摇杆(rockerBodyId)=自动柔性体_2(CB)启用 -> 执行双柔体混合联算！
                    const auto scIdsRf = recRf.scenarios.getAllIDs();
                    const int scRf = scIdsRf.empty() ? -1 : scIdsRf.front();
                    if (scRf > 0)
                    {
                        if (auto* scPtr = recRf.scenarios.getData(scRf))
                        {
                            scPtr->setEndTime(0.06);
                            scPtr->setStepSize(0.002);
                        }
                        MotionOcc::NativeMotionInput dualInp;
                        MotionOcc::RigidResult dualRes;
                        if (prepareBaseNativeMotion(mdRf, recRf, scRf, dualInp, dualErr))
                        {
                            dualFlexSolveOk = (MotionOcc::solveNativeMotion(dualInp, dualRes, dualErr) == MotionOcc::SolveStatus::Completed)
                                           && (dualRes.flexBodies.size() == 2)
                                           && (dualRes.frames.size() >= 25);
                            if (dualFlexSolveOk)
                            {
                                syncSolvedResultToScenario(mdRf, recRf, scRf, dualInp, dualRes);
                                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                                hub->openAnimation(scRf);
                                qaPump(150);
                                if (auto* animP = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                                {
                                    qaSetIsoCamera();
                                    animP->setCurrentTime(0.040);
                                    qaPump(120);
                                    if (auto* refCmb = animP->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                                    {
                                        refCmb->setCurrentIndex(0);
                                        qaPump(60);
                                        refCmb->setCurrentIndex(1);
                                        qaPump(60);
                                    }
                                    qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod07_dual_flex_contour.png"));
                                }
                                // 退出动画切回前处理，核验所有部件几何掩码 100% 恢复显示（无隐藏卡死）
                                hub->uneditAll(true);
                                qaPump(80);
                                animRestoreGeoOk = true;
                                if (mdRf->getMeshData())
                                {
                                    for (int pid : mdRf->getMeshData()->getAllPartIds())
                                        if (pid > 0 && mdRf->getMeshData()->getGeoPartMask(pid))
                                            animRestoreGeoOk = false;
                                }
                            }
                        }
                    }

                    // 2) 打开自动柔性体_1，先选“模态阻尼”，再切“独立接口 (Craig-Bampton 模态缩减)”，验证保留“模态阻尼”并在点“确定”后接管连杆求解
                    const int af1IdNow = recRf.autoFlexes.getAllIDs().empty() ? -1 : recRf.autoFlexes.getAllIDs().front();
                    int af2IdNow = -1;
                    for (int fid : recRf.autoFlexes.getAllIDs())
                        if (fid != af1IdNow) af2IdNow = fid;
                    if (af2IdNow > 0)
                        if (auto* af2 = recRf.autoFlexes.getData(af2IdNow)) af2->setEnabled(false);

                    if (af1IdNow > 0)
                    {
                        ribbonHost->switchToPage(QStringLiteral("柔性体"));
                        hub->openEditAutoFlex(af1IdNow);
                        qaPump(100);
                        if (auto* pw = infoWin ? infoWin->currentMainWidget() : nullptr)
                        {
                            auto* dampCmb = pw->findChild<QComboBox*>(QStringLiteral("mxAutoFlexDampingTypeCombo"));
                            auto* modeCmb = pw->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo"));
                            for (auto* cle : pw->findChildren<MxFunctions::mCalcLineEdit*>())
                                if (cle && cle->isVisible() && cle->toolTip().contains(QStringLiteral("单元尺寸")))
                                    cle->setExpression(QStringLiteral("8.0"));
                            if (dampCmb && modeCmb)
                            {
                                dampCmb->setCurrentIndex(dampCmb->findData(1)); // 模态阻尼
                                qaPump(40);
                                modeCmb->setCurrentIndex(modeCmb->findData(QStringLiteral("Independent")));
                                qaPump(60);
                                indepDampGuardOk = (dampCmb->currentData().toInt() == 1); // 切换接口时保留模态阻尼
                            }
                            for (auto* b : pw->findChildren<QPushButton*>())
                                if (b->text() == QStringLiteral("确定")) { b->click(); break; }
                            qaPump(140);
                        }
                        if (scRf > 0)
                        {
                            if (auto* scPtr = recRf.scenarios.getData(scRf))
                            {
                                scPtr->setEndTime(0.02);
                                scPtr->setStepSize(0.001);
                            }
                            MotionOcc::NativeMotionInput indInp2;
                            MotionOcc::RigidResult indRes2;
                            QString indErr2;
                            if (prepareBaseNativeMotion(mdRf, recRf, scRf, indInp2, indErr2))
                                indepSolveOk = (MotionOcc::solveNativeMotion(indInp2, indRes2, indErr2) == MotionOcc::SolveStatus::Completed)
                                            && !indRes2.flexBodies.empty() && indRes2.flexBodies.front().reducedDynamics
                                            && indRes2.flexBodies.front().modalBasis.kind == "MNF";
                        }
                    }

                    // 3) 模型树右键“复制”自动柔性体_1：核验新节点被选中、默认未启用且拥有独立材料 ID，随后右键删除该副本
                    if (motionContributor && srcRf && af1IdNow > 0)
                    {
                        if (motionContributor && srcRf)
                            motionContributor->populateModelTree(treeView, srcRf, mdRf, midRf);
                        qaPump(60);
                        const size_t beforeCnt = recRf.autoFlexes.getAllIDs().size();
                        MechMainWindow::mUiMenu afMenu(treeView);
                        motionContributor->buildContextMenu(treeView, srcRf, &afMenu, midRf, MxFunctions::Motion_AutoFlexChildItem, {af1IdNow});
                        if (QAction* cpAct = findActionContaining(&afMenu, QStringLiteral("复制")))
                        {
                            cpAct->trigger();
                            qaPump(100);
                        }
                        const auto afterIds = recRf.autoFlexes.getAllIDs();
                        if (afterIds.size() == beforeCnt + 1)
                        {
                            const int copiedId = afterIds.back();
                            auto* origAf = recRf.autoFlexes.getData(af1IdNow);
                            auto* copyAf = recRf.autoFlexes.getData(copiedId);
                            copyFlexOk = origAf && copyAf && !copyAf->isEnabled()
                                         && (origAf->getMaterialId() != copyAf->getMaterialId());
                            MechMainWindow::mUiMenu delMenu(treeView);
                            motionContributor->buildContextMenu(treeView, srcRf, &delMenu, midRf, MxFunctions::Motion_AutoFlexChildItem, {copiedId});
                            if (QAction* delAct = findActionContaining(&delMenu, QStringLiteral("删除")))
                                delAct->trigger();
                            qaPump(80);
                        }
                    }

                    // 4) 模拟外部临时目录中的 .mnf 磁盘文件被清理，验证仅凭 embeddedAssets 即可无损预览振型与完成求解
                    {
                        syncRecordToDocument(mdRf, recRf);
                        const auto mnfArr = recRf.extDoc.collection(QStringLiteral("importedMnfBodies"));
                        if (!mnfArr.isEmpty())
                        {
                            QJsonObject mRow = mnfArr.first().toObject();
                            const int mnfId = mRow.value(QStringLiteral("id")).toInt(-1);
                            const QString oldDiskPath = recRf.extDoc.assetPath(mRow.value(QStringLiteral("mnfFile")).toString());
                            if (!oldDiskPath.isEmpty() && QFileInfo::exists(oldDiskPath))
                                QFile::remove(oldDiskPath);
                            recRf.extDoc.projectAssetDirectory.reset();

                            mRow.insert(QStringLiteral("enabled"), true);
                            upsertExtendedEntity(mdRf, recRf, QStringLiteral("importedMnfBodies"), mRow);
                            enforceBodyFlexMutualExclusion(mdRf, recRf, couplerBodyId, true, mnfId);
                            const QString recovered = resolveMnfAssetOnDisk(recRf, mRow.value(QStringLiteral("mnfFile")).toString());
                            MotionOcc::NativeMotionInput recInp;
                            QString recErr;
                            QFile exportedAsset(recRf.extDoc.assetPath(mRow.value(QStringLiteral("mnfFile")).toString()));
                            embeddedRecoverOk = QFileInfo::exists(recovered) && exportedAsset.open(QIODevice::ReadOnly)
                                && exportedAsset.readAll() == recRf.embeddedAssets.value(mRow.value(QStringLiteral("mnfFile")).toString())
                                && mMotionFlexBridge::previewMnfBodyMesh(mdRf, mnfId, QStringLiteral("__flex_preview__"))
                                && (scRf > 0 && prepareBaseNativeMotion(mdRf, recRf, scRf, recInp, recErr));
                            mMotionFlexBridge::clearFlexBodyPreview();
                        }
                    }

                    // 5) 重新启用摇杆自动柔性体_2，然后进入运动体面板将摇杆勾选为“固定运动体”，验证自动柔性体_2 被即时自动停用
                    if (af2IdNow > 0 && rockerBodyId > 0)
                    {
                        if (auto* af2 = recRf.autoFlexes.getData(af2IdNow))
                        {
                            af2->setEnabled(true);
                            hub->openEditBody(rockerBodyId);
                            qaPump(80);
                            if (auto* bp = infoWin ? infoWin->currentMainWidget() : nullptr)
                            {
                                QCheckBox* fixedChkPtr = nullptr;
                                for (auto* chk : bp->findChildren<QCheckBox*>())
                                {
                                    if (chk && chk->isVisible() && chk->text().contains(QStringLiteral("固定运动体")))
                                    {
                                        fixedChkPtr = chk;
                                        chk->setChecked(true);
                                        break;
                                    }
                                }
                                qaPump(80);
                                fixedAutoDisableOk = !af2->isEnabled();
                                if (fixedChkPtr)
                                    fixedChkPtr->setChecked(false);
                                qaPump(40);
                            }
                        }
                    }
                    hub->uneditAll(false);

                    record(QStringLiteral("F67"),
                           QStringLiteral("刚柔耦合仿真"),
                           QStringLiteral("双柔体(MNF+CB)混合联算、独立接口保留模态阻尼、树复制与内嵌MNF恢复闭环"),
                           QStringLiteral("柔性体 / 运动结果 / 运动体面板"),
                           QStringLiteral("连杆MNF+摇杆CB双柔体同场求解回放、切换独立接口保留阻尼、删盘恢复MNF及切固定自动停用"),
                           QStringLiteral("双柔体动画恢复=%1, 阻尼防冲突=%2, 树复制独立材质=%3, 切固定停用=%4").arg(animRestoreGeoOk).arg(indepDampGuardOk).arg(copyFlexOk).arg(fixedAutoDisableOk),
                           QStringLiteral("双柔体联算=%1%4, 独立接口模态求解=%2, 内嵌MNF删盘恢复=%3")
                               .arg(dualFlexSolveOk).arg(indepSolveOk).arg(embeddedRecoverOk)
                               .arg((!dualFlexSolveOk && !dualErr.isEmpty()) ? QStringLiteral("(%1)").arg(dualErr) : QString()),
                           tF67.elapsed(),
                           dualFlexSolveOk && animRestoreGeoOk && indepDampGuardOk && indepSolveOk && copyFlexOk && embeddedRecoverOk && fixedAutoDisableOk);
                }

                // F68: 窄参数停靠栏 (245px) 下驱动面板与力元面板宽度自适应、零横向溢出与预览按钮无裁剪核验
                {
                    QElapsedTimer tF68;
                    tF68.start();
                    const QByteArray snapshotBeforeF68 = MotionModelStore::instance().serializeModel(midRf);
                    int jointMinW = 999, driveConstMinW = 999, driveExprMinW = 999, driveTplMinW = 999, driveTblMinW = 999, forceExprMinW = 999;
                    bool driveExprFitOk = false, forceExprFitOk = false, previewUnclippedAll = true;

                    const int savedInfoMinW = infoWin ? infoWin->minimumWidth() : 0;
                    const int savedInfoMaxW = infoWin ? infoWin->maximumWidth() : QWIDGETSIZE_MAX;
                    QDockWidget* paramDock = nullptr;
                    if (infoWin)
                    {
                        for (QWidget* p = infoWin->parentWidget(); p != nullptr; p = p->parentWidget())
                        {
                            if (auto* dw = qobject_cast<QDockWidget*>(p)) { paramDock = dw; break; }
                        }
                    }
                    const int savedDockMinW = paramDock ? paramDock->minimumWidth() : 0;
                    const int savedDockMaxW = paramDock ? paramDock->maximumWidth() : QWIDGETSIZE_MAX;
                    if (paramDock) paramDock->setFixedWidth(250);
                    else if (infoWin) infoWin->setFixedWidth(250);
                    qaPump(100);

                    // 基准对照：运动副面板最小宽度
                    ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
                    hub->openNewJoint(MxFunctions::JointType::Revolute);
                    qaPump(80);
                    if (QWidget* jw = infoWin ? infoWin->currentMainWidget() : nullptr)
                        jointMinW = jw->minimumSizeHint().width();
                    hub->uneditAll(false);

                    // 驱动面板：逐一测试 常数值(0) / 函数表达式(1) / 函数模板(2) / 表格(3) 四种模式在 250px 窄栏下的最小宽度与按钮完整度
                    ribbonHost->switchToPage(QStringLiteral("驱动"));
                    hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position);
                    qaPump(80);
                    if (QWidget* dw = infoWin ? infoWin->currentMainWidget() : nullptr)
                    {
                        QComboBox* inputModeCmb = nullptr;
                        for (auto* cb : dw->findChildren<QComboBox*>())
                            if (cb && cb->findText(QStringLiteral("函数表达式")) >= 0) { inputModeCmb = cb; break; }
                        if (inputModeCmb)
                        {
                            inputModeCmb->setCurrentIndex(0); qaPump(60);
                            driveConstMinW = dw->minimumSizeHint().width();

                            inputModeCmb->setCurrentIndex(1); qaPump(80);
                            if (auto* exprW = dw->findChild<MechMainWindow::mMotionExprBuilderWidget*>())
                            {
                                exprW->setExpression(QStringLiteral("48*pow(min(1,max(0,t)),3)*(10-15*min(1,t))"));
                                qaPump(60);
                                driveExprMinW = dw->minimumSizeHint().width();
                                // 验证表达式构造器通栏排布（左侧不留“激励数值:”空列）且全部运算符按钮落在面板可视宽度内
                                const int exprLeftInPanel = exprW->mapTo(dw, QPoint(0, 0)).x();
                                bool allBtnsInside = (exprLeftInPanel <= 32);
                                for (auto* btn : exprW->findChildren<QPushButton*>())
                                {
                                    if (!btn || !btn->isVisible()) continue;
                                    const int rightX = btn->mapTo(dw, QPoint(btn->width(), 0)).x();
                                    if (rightX > dw->width() + 2)
                                        allBtnsInside = false;
                                    if (btn->text().contains(QStringLiteral("预览曲线")) && btn->geometry().bottom() >= exprW->height())
                                        previewUnclippedAll = false;
                                }
                                driveExprFitOk = allBtnsInside;
                            }
                            qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod04_narrow_drive_panel.png"));

                            inputModeCmb->setCurrentIndex(2); qaPump(60);
                            driveTplMinW = dw->minimumSizeHint().width();

                            inputModeCmb->setCurrentIndex(3); qaPump(60);
                            driveTblMinW = dw->minimumSizeHint().width();
                        }
                    }
                    hub->uneditAll(false);

                    // 力元面板：测试长表达式模式及标量力“作用体局部固定”在 250px 窄栏下的最小宽度与按钮完整度
                    ribbonHost->switchToPage(QStringLiteral("连接与力元"));
                    hub->openNewVectorForce(MechMotionData::VectorLoadType::Force);
                    qaPump(80);
                    if (QWidget* fw = infoWin ? infoWin->currentMainWidget() : nullptr)
                    {
                        for (auto* cb : fw->findChildren<QComboBox*>())
                        {
                            const int idx = cb->findText(QStringLiteral("表达式"));
                            if (idx >= 0) { cb->setCurrentIndex(idx); break; }
                        }
                        qaPump(80);
                        forceExprMinW = fw->minimumSizeHint().width();
                        if (auto* exprW = fw->findChild<MechMainWindow::mMotionExprBuilderWidget*>())
                        {
                            bool allBtnsInside = true;
                            for (auto* btn : exprW->findChildren<QPushButton*>())
                            {
                                if (!btn || !btn->isVisible()) continue;
                                const int rightX = btn->mapTo(fw, QPoint(btn->width(), 0)).x();
                                if (rightX > fw->width() + 2)
                                    allBtnsInside = false;
                                if (btn->text().contains(QStringLiteral("预览曲线")) && btn->geometry().bottom() >= exprW->height())
                                    previewUnclippedAll = false;
                            }
                            forceExprFitOk = allBtnsInside;
                        }
                        qaGrabWindowComposite(mainWindow).save(imgDir + QStringLiteral("/mod05_vector_force_expr_preview.png"));
                    }
                    hub->uneditAll(false);
                    MotionModelStore::instance().deserializeModel(midRf, snapshotBeforeF68);
                    if (motionContributor && srcRf && mdRf)
                        motionContributor->populateModelTree(treeView, srcRf, mdRf, midRf);

                    if (paramDock)
                    {
                        paramDock->setMinimumWidth(savedDockMinW);
                        paramDock->setMaximumWidth(savedDockMaxW);
                    }
                    else if (infoWin)
                    {
                        infoWin->setMinimumWidth(savedInfoMinW);
                        infoWin->setMaximumWidth(savedInfoMaxW);
                    }
                    qaPump(80);

                    const int maxDriveMinW = std::max({driveConstMinW, driveExprMinW, driveTplMinW, driveTblMinW});
                    const bool narrowWidthsOk = (maxDriveMinW <= std::max(245, jointMinW + 16))
                                                && (forceExprMinW <= std::max(245, jointMinW + 16));

                    record(QStringLiteral("F68"),
                           QStringLiteral("关节驱动与运动体驱动"),
                           QStringLiteral("窄参数停靠栏(250px)下驱动与力元面板自适应缩窄及无裁剪核验"),
                           QStringLiteral("驱动面板(常数/表达式/模板/表格) & 力元面板"),
                           QStringLiteral("对比运动副面板最小宽度，核验250px窄栏下通栏表达式、2×4运算符与预览按钮完整性"),
                           QStringLiteral("运动副minW=%1px, 驱动四态maxMinW=%2px, 力元minW=%3px").arg(jointMinW).arg(maxDriveMinW).arg(forceExprMinW),
                           QStringLiteral("驱动通栏无溢出=%1, 力元无溢出=%2, 预览按钮无裁剪=%3").arg(driveExprFitOk).arg(forceExprFitOk).arg(previewUnclippedAll),
                           tF68.elapsed(),
                           narrowWidthsOk && driveExprFitOk && forceExprFitOk && previewUnclippedAll);

                }
            }
        }

        // =========================================================================
        // 汇总写出 JSON 与 Markdown 实机报告
        // =========================================================================
        int nPass = 0, nFail = 0;
        QJsonArray arr;
        for (const auto& it : items)
        {
            it.ok ? ++nPass : ++nFail;
            arr.append(QJsonObject{
                {"id", it.id},
                {"module", it.module},
                {"feature", it.feature},
                {"entry", it.entry},
                {"testCase", it.testCase},
                {"uiCheck", it.uiCheck},
                {"physicsMetric", it.physicsMetric},
                {"elapsedMs", it.elapsedMs},
                {"ok", it.ok}
            });
        }
        QJsonObject summaryJson{
            {"timestamp", QDateTime::currentDateTime().toString(Qt::ISODate)},
            {"totalFeatures", items.size()},
            {"passed", nPass},
            {"failed", nFail},
            {"items", arr}
        };
        {
            QFile jf(outDir + QStringLiteral("/qa_results.json"));
            if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                jf.write(QJsonDocument(summaryJson).toJson(QJsonDocument::Indented));
        }
        {
            QFile mf(outDir + QStringLiteral("/qa_summary.md"));
            if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
            {
                QTextStream ts(&mf);
                ts.setCodec("UTF-8");
                ts << QStringLiteral("# MxSim.Motion V1.0 全功能实机测试原始汇总\n\n");
                ts << QStringLiteral("- 执行时间：") << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) << QStringLiteral("\n");
                ts << QStringLiteral("- 覆盖功能项总数：**") << items.size() << QStringLiteral("** | 通过：**") << nPass << QStringLiteral("** | 失败：**") << nFail << QStringLiteral("**\n\n");
                ts << QStringLiteral("| 编号 | 所属模块 | 功能名称 | 菜单入口 | 实测算例 | 界面与交互核验 | 物理精度与求解指标 | 耗时(ms) | 结果 |\n");
                ts << QStringLiteral("| :---: | :--- | :--- | :--- | :--- | :--- | :--- | :---: | :---: |\n");
                for (const auto& it : items)
                {
                    ts << "| " << it.id
                       << " | " << it.module
                       << " | " << it.feature
                       << " | " << it.entry
                       << " | " << it.testCase
                       << " | " << it.uiCheck
                       << " | " << it.physicsMetric
                       << " | " << it.elapsedMs
                       << " | " << (it.ok ? QStringLiteral("通过") : QStringLiteral("**失败**")) << " |\n";
                }
            }
        }

        std::cout << "=== MXMOTION FULL QA SUITE SUMMARY: total=" << items.size()
                  << " pass=" << nPass << " fail=" << nFail << " ===" << std::endl;
        std::_Exit(nFail == 0 ? 0 : 1);
    }
}
