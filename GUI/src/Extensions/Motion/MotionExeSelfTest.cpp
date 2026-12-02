#pragma execution_character_set("utf-8")

#include "MotionExeSelfTest.h"
#include "MotionFullQaSuite.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionModeInspectorDialog.h"
#include "MotionPanelHub.h"
#include "MotionSolverController.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "BaseMotionPrepare.h"
#include "NativeMnfPreview.h"
#include "NativeMotionDiagnostics.h"
#include "NativeMotionDocument.h"
#include "mMotionAnimationPanel.h"
#include "mMotionBody.h"
#include "mMotionBodyPanel.h"
#include "mMotionJointBasic.h"
#include "mMotionJointPanel.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"
#include "mMotionScenario.h"

#include "IRibbonHost.h"
#include "PickCommonFunction.h"
#include "mAppConfiguration.h"
#include "mBrowserWindow.h"
#include "mCalcLineEdit.h"
#include "mFramelessMessageBox.h"
#include "mGeoManager.h"
#include "mInfoWindow.h"
#include "mMotionControlInput.h"
#include "mMotionDriveBase.h"
#include "mMotionJointDrive.h"
#include "mMechGlobalSignals.h"
#include "mMechMainWindow.h"
#include "mMeshData.h"
#include "mRibbonWidget.h"
#include "mTreeModel.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/label/mSymbolController.h"
#include "mxr/view/CCSMPreRender.h"
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QTextEdit>
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/mFlexBodyRender.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QGraphicsView>
#include <QImage>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QMouseEvent>
#include <QOpenGLWidget>
#include <QPainter>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

namespace MxMotionExt
{
    namespace
    {
        void pumpEventsMs(int ms)
        {
            QElapsedTimer timer;
            timer.start();
            do
            {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            } while (timer.elapsed() < ms);
        }

        QStringList visibleGroupTitles(MechMainWindow::RibbonPage* page)
        {
            QStringList out;
            if (!page)
                return out;
            for (auto* g : page->groups())
            {
                if (g && !g->isHidden())
                    out << (g->m_groupTitleLabel_ ? g->m_groupTitleLabel_->text().trimmed() : QString());
            }
            return out;
        }

        QStringList visibleButtonTexts(QWidget* container)
        {
            QStringList out;
            if (!container)
                return out;
            for (auto* b : container->findChildren<QToolButton*>())
            {
                if (b && !b->isHidden() && !b->text().trimmed().isEmpty())
                    out << b->text().trimmed();
            }
            return out;
        }

        QStringList proxyChildrenTexts(QAbstractItemModel* model, const QModelIndex& parent)
        {
            QStringList out;
            if (!model)
                return out;
            const int n = model->rowCount(parent);
            for (int i = 0; i < n; ++i)
            {
                const QModelIndex idx = model->index(i, 0, parent);
                if (idx.isValid())
                    out << idx.data(Qt::DisplayRole).toString();
            }
            return out;
        }

        QImage captureActiveOpenGLFramebuffer()
        {
            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            if (!vm || !vm->getPreRenderWidget())
                return QImage();
            auto* osgWidget = qobject_cast<QOpenGLWidget*>(vm->getPreRenderWidget()->getOsgWidget());
            if (!osgWidget)
                return QImage();
            osgWidget->update();
            pumpEventsMs(120);
            return osgWidget->grabFramebuffer();
        }

        qint64 countDiffPixels(const QImage& a, const QImage& b)
        {
            if (a.isNull() || b.isNull())
                return -1;
            const QImage ia = a.convertToFormat(QImage::Format_RGB32);
            const QImage ib = (a.size() == b.size())
                ? b.convertToFormat(QImage::Format_RGB32)
                : b.scaled(a.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
            qint64 diff = 0;
            for (int y = 0; y < ia.height(); ++y)
            {
                const QRgb* ra = reinterpret_cast<const QRgb*>(ia.constScanLine(y));
                const QRgb* rb = reinterpret_cast<const QRgb*>(ib.constScanLine(y));
                for (int x = 0; x < ia.width(); ++x)
                {
                    if (std::abs(qRed(ra[x]) - qRed(rb[x])) > 6
                        || std::abs(qGreen(ra[x]) - qGreen(rb[x])) > 6
                        || std::abs(qBlue(ra[x]) - qBlue(rb[x])) > 6)
                    {
                        ++diff;
                    }
                }
            }
            return diff;
        }
        QImage captureCompositeWindow(QMainWindow* mainWindow)
        {
            if (!mainWindow)
                return QImage();
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    pre->updatePaint();
                    if (auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget()))
                        glw->update();
                }
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 15);

            QPixmap winPix = mainWindow->grab();
            const qreal dpr = winPix.devicePixelRatio();
            QImage canvas = winPix.toImage().convertToFormat(QImage::Format_RGB32);

            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (auto* glw = qobject_cast<QOpenGLWidget*>(pre->getOsgWidget()))
                    {
                        if (glw->isVisible() && glw->width() > 10 && glw->height() > 10)
                        {
                            const QImage glImg = glw->grabFramebuffer();
                            if (!glImg.isNull())
                            {
                                const QPoint tl = glw->mapTo(mainWindow, QPoint(0, 0));
                                const QRect targetRect(
                                    qRound(tl.x() * dpr),
                                    qRound(tl.y() * dpr),
                                    qRound(glw->width() * dpr),
                                    qRound(glw->height() * dpr));
                                QPainter painter(&canvas);
                                painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                                painter.drawImage(targetRect, glImg);
                            }
                        }
                    }
                }
            }
            const int evenW = canvas.width() & ~1;
            const int evenH = canvas.height() & ~1;
            if (evenW != canvas.width() || evenH != canvas.height())
                canvas = canvas.copy(0, 0, evenW, evenH);
            return canvas;
        }

        struct Mp4PipeRecorder
        {
            QProcess proc;
            QString finalPath;
            QString tempPath;
            int width = 0;
            int height = 0;
            int fps = 30;
            int framesWritten = 0;

            bool start(QMainWindow* mw, const QString& mp4Path, int targetFps = 30)
            {
                fps = targetFps;
                framesWritten = 0;
                finalPath = mp4Path;
                static int s_recSeq = 0;
                tempPath = QDir::temp().filePath(QStringLiteral("mxmotion_demo_rec_%1_%2.mp4")
                                                     .arg(QCoreApplication::applicationPid())
                                                     .arg(++s_recSeq));

                const QImage first = captureCompositeWindow(mw);
                if (first.isNull())
                    return false;
                width = first.width();
                height = first.height();

                QString ffmpegExe = QStringLiteral("E:/codex/UG/mxmotion/.local/base-ws-20261127/ThirdLib/thirdparty_release/FFmpeg/bin/ffmpeg.exe");
                if (!QFileInfo::exists(ffmpegExe))
                    ffmpegExe = QStringLiteral("ffmpeg");

                QDir().mkpath(QFileInfo(finalPath).absolutePath());
                QFile::remove(finalPath);
                QFile::remove(tempPath);

                proc.setProcessChannelMode(QProcess::MergedChannels);
                proc.start(ffmpegExe, {
                    QStringLiteral("-y"),
                    QStringLiteral("-f"), QStringLiteral("rawvideo"),
                    QStringLiteral("-pixel_format"), QStringLiteral("bgr0"),
                    QStringLiteral("-video_size"), QStringLiteral("%1x%2").arg(width).arg(height),
                    QStringLiteral("-framerate"), QString::number(fps),
                    QStringLiteral("-i"), QStringLiteral("-"),
                    QStringLiteral("-c:v"), QStringLiteral("h264_mf"),
                    QStringLiteral("-b:v"), QStringLiteral("10M"),
                    QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"),
                    QDir::toNativeSeparators(tempPath)
                });
                if (!proc.waitForStarted(10000))
                    return false;
                writeImage(first, 1);
                return proc.state() == QProcess::Running;
            }

            void writeImage(const QImage& raw, int repeatCount = 1)
            {
                if (proc.state() != QProcess::Running || raw.isNull())
                    return;
                QImage frame = (raw.width() == width && raw.height() == height && raw.format() == QImage::Format_RGB32)
                    ? raw
                    : raw.scaled(width, height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
                const qint64 bytesPerRow = static_cast<qint64>(width) * 4;
                QByteArray packed;
                packed.resize(static_cast<int>(bytesPerRow * height));
                for (int y = 0; y < height; ++y)
                    std::memcpy(packed.data() + y * bytesPerRow, frame.constScanLine(y), static_cast<std::size_t>(bytesPerRow));
                for (int k = 0; k < repeatCount; ++k)
                {
                    proc.write(packed);
                    ++framesWritten;
                }
                while (proc.bytesToWrite() > 16 * 1024 * 1024)
                    proc.waitForBytesWritten(2000);
            }

            void hold(QMainWindow* mw, double seconds)
            {
                const int count = std::max(1, qRound(seconds * fps));
                const QImage img = captureCompositeWindow(mw);
                writeImage(img, count);
            }

            void captureFrame(QMainWindow* mw)
            {
                writeImage(captureCompositeWindow(mw), 1);
            }

            bool finish()
            {
                if (proc.state() != QProcess::NotRunning)
                {
                    proc.closeWriteChannel();
                    proc.waitForFinished(120000);
                }
                if (proc.exitCode() != 0 || !QFileInfo::exists(tempPath))
                {
                    std::cout << "[FFMPEG-ERR] " << QString::fromUtf8(proc.readAll()).toUtf8().constData() << std::endl;
                    return false;
                }
                QFile::remove(finalPath);
                const bool moved = QFile::rename(tempPath, finalPath) || QFile::copy(tempPath, finalPath);
                QFile::remove(tempPath);
                return moved && QFileInfo(finalPath).size() > 1024;
            }
        };

        void setIsoFitViewport(bool rotateFromDefaultTop = false)
        {
            if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
            {
                if (auto* pre = vm->getPreRenderWidget())
                {
                    if (rotateFromDefaultTop)
                    {
                        pre->slotSetRotate_ByButton(-75.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                        pre->slotSetRotate_ByButton(18.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                    }
                    pre->FitView();
                    if (auto cam = pre->getCameraController())
                        cam->immediateToTargetState();
                    pre->updatePaint();
                }
            }
            pumpEventsMs(100);
        }

        void runFourBarDemoRecording(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir)
        {
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1760, 1020);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(350);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);

            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                    fmb->accept();
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                    mb->accept();
            });
            modalGuard->start(100);

            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();

            const QString stepPath = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.step");
            const QString userJsonPath = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/自动柔性体_0.5ms.motion.json");
            const QString jsonPath = QFileInfo::exists(userJsonPath)
                ? userJsonPath
                : QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
            const QString vid1Path = outDir + QStringLiteral("/四连杆_从零建模到刚柔耦合动画.mp4");
            const QString vid2Path = outDir + QStringLiteral("/四连杆_导入JSON到刚柔耦合动画.mp4");

            // =========================================================================
            // 视频 1：四连杆从头到尾导入几何 -> 创建运动体/旋转副/驱动/自动柔性体 -> 刚柔耦合求解 -> 播放动画
            // =========================================================================
            treeView->clearCurrentModelData();
            hub->uneditAll(true);
            ribbonHost->switchToPage(QStringLiteral("几何"));
            pumpEventsMs(200);

            Mp4PipeRecorder rec1;
            const bool okStart1 = rec1.start(mainWindow, vid1Path, 30);
            std::cout << "[REC-1] start=" << okStart1 << " -> " << vid1Path.toUtf8().constData() << std::endl;
            rec1.hold(mainWindow, 0.8);

            // 1) 导入几何 fourbar-flex.step + 等轴测自适应视图
            auto* vm1 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md1 = vm1 ? vm1->getModelData() : nullptr;
            if (md1 && md1->getGeoManager())
            {
                md1->getGeoManager()->importGeoFileSync(stepPath, QFileInfo(stepPath).fileName(), true);
                pumpEventsMs(250);
                setIsoFitViewport(true);
                treeView->expandAll();
                pumpEventsMs(150);
            }
            rec1.hold(mainWindow, 1.4);

            // 2) 体定义：一键生成运动体 -> 依次命名为固定底座、左摇杆、上跨柔性连杆、右摇杆，并逐个打开参数面板高亮展示
            ribbonHost->switchToPage(QStringLiteral("体定义"));
            pumpEventsMs(120);
            rec1.hold(mainWindow, 0.6);

            hub->createBodiesOneKey(false);
            pumpEventsMs(200);
            treeView->expandAll();
            rec1.hold(mainWindow, 0.9);

            auto& storeRec1 = MotionModelStore::instance().ensure(md1->getModelDataID());
            int groundId = -1, leftCrankId = -1, flexCouplerId = -1, rightRockerId = -1;
            for (int bid : storeRec1.bodies.getAllIDs())
            {
                auto* b = storeRec1.bodies.getData(bid);
                if (!b) continue;
                const QVector3D com = b->getCenterOfMass();
                if (com.z() < 15.0f) groundId = bid;
                else if (com.x() < 20.0f) leftCrankId = bid;
                else if (com.z() > 60.0f) flexCouplerId = bid;
                else rightRockerId = bid;
            }
            struct BodySetup { int id; QString name; bool fixed; };
            const std::vector<BodySetup> bodySetups{
                {groundId, QStringLiteral("固定底座"), true},
                {leftCrankId, QStringLiteral("左摇杆"), false},
                {flexCouplerId, QStringLiteral("上跨柔性连杆"), false},
                {rightRockerId, QStringLiteral("右摇杆"), false}
            };
            for (const auto& bs : bodySetups)
            {
                if (bs.id < 0) continue;
                if (auto* b = storeRec1.bodies.getData(bs.id))
                {
                    storeRec1.resetMotionName(MxFunctions::Physical_MotionBody, b->getName(), bs.name);
                    b->setIsFixed(bs.fixed);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, bs.id);
                }
                emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
                treeView->expandAll();
                hub->openEditBody(bs.id);
                pumpEventsMs(150);
                rec1.hold(mainWindow, 0.85);
            }

            // 3) 运动副与约束：依次创建 4 个旋转副并显示三维副符号与反向按钮
            ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
            pumpEventsMs(120);
            struct JointSetup { int actionId; int baseId; QVector3D origin; };
            const std::vector<JointSetup> jointSetups{
                {leftCrankId,   groundId,      QVector3D(0.0f, 0.0f, 0.0f)},
                {flexCouplerId, leftCrankId,   QVector3D(0.0f, 0.0f, 50.0f)},
                {flexCouplerId, rightRockerId, QVector3D(100.0f, 0.0f, 100.0f)},
                {rightRockerId, groundId,      QVector3D(100.0f, 0.0f, 0.0f)}
            };
            int joint1Id = -1;
            for (size_t ji = 0; ji < jointSetups.size(); ++ji)
            {
                const auto& js = jointSetups[ji];
                hub->openNewJoint(MxFunctions::JointType::Revolute);
                pumpEventsMs(80);
                const int jid = storeRec1.joints.getAllIDs().back();
                if (ji == 0) joint1Id = jid;
                if (auto* jb = dynamic_cast<MechMotionData::mMotionJointBasic*>(storeRec1.joints.getData(jid)))
                {
                    MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionJoint, jid, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_MotionActionBody, js.actionId);
                    MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionJoint, jid, MxFunctions::Physical_MotionBody, MxFunctions::MapRelation_MotionBaseBody, js.baseId);
                    jb->setOrigin(js.origin);
                    jb->setAxis(QVector3D(0.0f, -1.0f, 0.0f));
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionJointSig(false, jid);
                }
                treeView->expandAll();
                hub->openEditJoint(jid);
                pumpEventsMs(150);
                rec1.hold(mainWindow, 0.85);
            }

            // 4) 驱动：在旋转副_1 上创建 360 °/s 速度驱动（1 秒完整回转 360°）
            ribbonHost->switchToPage(QStringLiteral("驱动"));
            pumpEventsMs(120);
            hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity);
            pumpEventsMs(80);
            const int driveId = storeRec1.drives.getAllIDs().back();
            if (auto* drv = dynamic_cast<MechMotionData::mMotionJointDrive*>(storeRec1.drives.getData(driveId)))
            {
                MechMainWindow::mMotionRefMap::set(MxFunctions::Physical_MotionDrive, driveId, MxFunctions::Physical_MotionJoint, MxFunctions::MapRelation_None, joint1Id);
                drv->setMotionType(MechMotionData::DriveMotionType::Rotation);
                drv->setControlMode(MechMotionData::DriveControlMode::Velocity);
                drv->setExpression(QStringLiteral("360"));
                emit MotionWorkbenchSignals::instance()->createUpdateMotionDriveSig(false, driveId);
            }
            treeView->expandAll();
            hub->openEditDrive(driveId);
            pumpEventsMs(150);
            rec1.hold(mainWindow, 1.0);

            // 5) 柔性体：新建自动柔性体，目标刚体=上跨柔性连杆，单元尺寸=10mm，独立接口模态缩减，点击“确定”生成无穿透体网格
            ribbonHost->switchToPage(QStringLiteral("柔性体"));
            pumpEventsMs(120);
            hub->openNewAutoFlex();
            pumpEventsMs(150);
            if (QWidget* afW = infoWin ? infoWin->currentMainWidget() : nullptr)
            {
                for (auto* cmb : afW->findChildren<QComboBox*>())
                {
                    const int idx = cmb->findData(flexCouplerId);
                    if (idx >= 0 && cmb->itemText(idx) == QStringLiteral("上跨柔性连杆"))
                    {
                        cmb->setCurrentIndex(idx);
                        break;
                    }
                }
                for (auto* dsb : afW->findChildren<QDoubleSpinBox*>())
                {
                    if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value() - 5.0) < 1e-3)
                        dsb->setValue(6.0);
                    else if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value() < 1e-3 ? 0.0 : dsb->value() - 10.0) < 1e-3)
                        dsb->setValue(14.0);
                    else if (dsb->suffix().contains(QStringLiteral("mm")) && std::abs(dsb->value()) < 1e-6)
                        dsb->setValue(14.0);
                }
                if (auto* modeCmb = afW->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo")))
                {
                    const int indIdx = modeCmb->findData(QStringLiteral("Independent"));
                    if (indIdx >= 0) modeCmb->setCurrentIndex(indIdx);
                }
                pumpEventsMs(120);
                rec1.hold(mainWindow, 1.0);

                std::cout << "[REC-1] meshing AutoFlex..." << std::endl;
                for (auto* btn : afW->findChildren<QPushButton*>())
                {
                    if (btn->text().trimmed() == QStringLiteral("确定"))
                    {
                        btn->click();
                        break;
                    }
                }
                pumpEventsMs(300);
                treeView->expandAll();
                rec1.hold(mainWindow, 1.8);
            }

            // 6) 求解：新建求解方案（1.0 s, 步长 0.0025 s, 重力 -Z 9810 mm/s²），点击求解并实时录制进度
            ribbonHost->switchToPage(QStringLiteral("求解"));
            pumpEventsMs(120);
            hub->openNewScenario();
            pumpEventsMs(120);
            const int scen1Id = storeRec1.scenarios.getAllIDs().back();
            if (auto* sc1 = storeRec1.scenarios.getData(scen1Id))
            {
                sc1->setEndTime(1.0);
                sc1->setStepSize(0.0025);
                sc1->setGravity(QVector3D(0.0f, 0.0f, -9810.0f));
                emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen1Id);
            }
            treeView->expandAll();
            hub->openEditScenario(scen1Id);
            pumpEventsMs(150);
            rec1.hold(mainWindow, 1.1);

            std::cout << "[REC-1] starting 1.0s rigid-flex solve..." << std::endl;
            QElapsedTimer solveTimer1;
            solveTimer1.start();
            MotionSolverController::instance()->startSolve(scen1Id, mainWindow);
            while (MotionSolverController::instance()->isBusy() && solveTimer1.elapsed() < 180000)
            {
                pumpEventsMs(150);
                rec1.captureFrame(mainWindow);
            }
            const double solveSec1 = solveTimer1.elapsed() / 1000.0;
            pumpEventsMs(250);
            auto* res1 = storeRec1.scenarios.getData(scen1Id) ? storeRec1.scenarios.getData(scen1Id)->getResult() : nullptr;
            const bool flex1Ok = (res1 && res1->getFrameCount() >= 50 && !res1->m_flexBodies.isEmpty());
            std::cout << "[REC-1] solve finished in " << solveSec1 << " s, frames="
                      << (res1 ? res1->getFrameCount() : 0) << ", flex="
                      << (res1 ? res1->m_flexBodies.size() : 0) << std::endl;
            treeView->expandAll();
            rec1.hold(mainWindow, 0.8);

            // 7) 运动结果：打开动画与柔性云图，先演示全程统一色标 1.0s，再勾选“云图色标逐帧自适应”演示 1.0s
            ribbonHost->switchToPage(QStringLiteral("运动结果"));
            pumpEventsMs(120);
            hub->openAnimation(scen1Id);
            pumpEventsMs(200);
            setIsoFitViewport();
            if (auto* anim1 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
            {
                if (auto* contourCmb = anim1->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                    contourCmb->setCurrentIndex(1); // 变形参照: 弹性变形
                if (auto* adaptChk = anim1->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    adaptChk->setChecked(false);
                anim1->setCurrentTime(0.0);
                pumpEventsMs(100);
                rec1.hold(mainWindow, 0.7);

                // 全程统一色标回放（150 帧 = 5.0 秒）
                const int nFramesUnified = 150;
                for (int f = 0; f <= nFramesUnified; ++f)
                {
                    const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nFramesUnified);
                    anim1->setCurrentTime(t);
                    if (auto* sl = anim1->findChild<QSlider*>())
                    {
                        const QSignalBlocker blk(sl);
                        sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                    }
                    rec1.captureFrame(mainWindow);
                }
                rec1.hold(mainWindow, 0.6);

                // 切换至“云图色标逐帧自适应”回放（180 帧 = 6.0 秒）
                if (auto* adaptChk = anim1->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    adaptChk->setChecked(true);
                anim1->setCurrentTime(0.0);
                pumpEventsMs(100);
                rec1.hold(mainWindow, 0.8);

                const int nFramesAdapt = 180;
                for (int f = 0; f <= nFramesAdapt; ++f)
                {
                    const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nFramesAdapt);
                    anim1->setCurrentTime(t);
                    if (auto* sl = anim1->findChild<QSlider*>())
                    {
                        const QSignalBlocker blk(sl);
                        sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                    }
                    rec1.captureFrame(mainWindow);
                }
                rec1.hold(mainWindow, 1.0);
            }
            const bool okFin1 = rec1.finish();
            std::cout << "[REC-1] finish=" << okFin1 << " frames=" << rec1.framesWritten << std::endl;

            // =========================================================================
            // 视频 2：导入四连杆 .motion.json -> 检查无穿透网格 -> 0.095s 快速求解动画 + 1.0s 刚柔耦合求解动画
            // =========================================================================
            hub->uneditAll(true);
            treeView->clearCurrentModelData();
            ribbonHost->switchToPage(QStringLiteral("主页"));
            pumpEventsMs(250);

            Mp4PipeRecorder rec2;
            const bool okStart2 = rec2.start(mainWindow, vid2Path, 30);
            std::cout << "[REC-2] start=" << okStart2 << " -> " << vid2Path.toUtf8().constData() << std::endl;
            rec2.hold(mainWindow, 0.8);

            // 1) 导入 JSON 运动数据 + 等轴测自适应视图
            hub->importMotionJsonInteractive(jsonPath);
            pumpEventsMs(400);
            setIsoFitViewport(true);
            treeView->expandAll();
            pumpEventsMs(150);
            rec2.hold(mainWindow, 1.4);

            auto* vm2 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md2 = vm2 ? vm2->getModelData() : nullptr;
            auto& storeRec2 = MotionModelStore::instance().ensure(md2->getModelDataID());

            // 2) 打开导入的自动柔性体面板展示无穿透、严格外法向体网格预览
            const int af2Id = storeRec2.autoFlexes.getAllIDs().empty() ? -1 : storeRec2.autoFlexes.getAllIDs().front();
            if (af2Id >= 0)
            {
                hub->openEditAutoFlex(af2Id);
                pumpEventsMs(200);
                rec2.hold(mainWindow, 1.5);
            }

            // 3) 阶段 A：复现用户反馈的 0.095 s / 0.0005 s 默认独立接口模态缩减工况，验证秒级快速求解与动画
            const int scen2Id = storeRec2.scenarios.getAllIDs().empty() ? -1 : storeRec2.scenarios.getAllIDs().front();
            if (scen2Id >= 0)
            {
                ribbonHost->switchToPage(QStringLiteral("求解"));
                if (auto* sc2 = storeRec2.scenarios.getData(scen2Id))
                {
                    sc2->setEndTime(0.095);
                    sc2->setStepSize(0.0005);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen2Id);
                }
                hub->openEditScenario(scen2Id);
                pumpEventsMs(150);
                rec2.hold(mainWindow, 1.0);

                QElapsedTimer solveTimer2A;
                solveTimer2A.start();
                qint64 lastCap2A = -500;
                MotionSolverController::instance()->startSolve(scen2Id, mainWindow);
                while (MotionSolverController::instance()->isBusy() && solveTimer2A.elapsed() < 120000)
                {
                    pumpEventsMs(30);
                    if (solveTimer2A.elapsed() - lastCap2A >= 250)
                    {
                        rec2.captureFrame(mainWindow);
                        lastCap2A = solveTimer2A.elapsed();
                    }
                }
                const double solveSec2A = solveTimer2A.elapsed() / 1000.0;
                std::cout << "[REC-2A] 0.095s/0.5ms solve finished in " << solveSec2A << " s" << std::endl;
                pumpEventsMs(200);
                treeView->expandAll();
                rec2.hold(mainWindow, 0.7);

                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scen2Id);
                pumpEventsMs(180);
                setIsoFitViewport();
                if (auto* anim2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                {
                    if (auto* contourCmb = anim2->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);
                    const int nF2A = 120;
                    for (int f = 0; f <= nF2A; ++f)
                    {
                        const double t = 0.095 * static_cast<double>(f) / static_cast<double>(nF2A);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 0.095)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 0.7);
                }

                // 4) 阶段 B：保持 0.0005 s 细步长直接延长求解时间至 1.0 s（2000 帧），验证秒级高速求解与完整 1.0 s 弹性云图动画
                ribbonHost->switchToPage(QStringLiteral("求解"));
                if (auto* sc2 = storeRec2.scenarios.getData(scen2Id))
                {
                    sc2->setEndTime(1.0);
                    sc2->setStepSize(0.0005);
                    emit MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scen2Id);
                }
                hub->openEditScenario(scen2Id);
                pumpEventsMs(150);
                rec2.hold(mainWindow, 1.0);

                QElapsedTimer solveTimer2B;
                solveTimer2B.start();
                qint64 lastCapMs = -500;
                MotionSolverController::instance()->startSolve(scen2Id, mainWindow);
                while (MotionSolverController::instance()->isBusy() && solveTimer2B.elapsed() < 120000)
                {
                    pumpEventsMs(40);
                    if (solveTimer2B.elapsed() - lastCapMs >= 250)
                    {
                        rec2.captureFrame(mainWindow);
                        lastCapMs = solveTimer2B.elapsed();
                    }
                }
                const double solveSec2B = solveTimer2B.elapsed() / 1000.0;
                std::cout << "[REC-2B] 1.0s/0.5ms (2000 steps) solve finished in " << solveSec2B << " s" << std::endl;
                pumpEventsMs(200);
                treeView->expandAll();
                rec2.hold(mainWindow, 0.7);

                ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scen2Id);
                pumpEventsMs(180);
                setIsoFitViewport();
                if (auto* anim2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                {
                    if (auto* contourCmb = anim2->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    // 先展示全程统一色标 1.0s（120 帧 = 4.0 秒）
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(false);
                    const int nF2U = 120;
                    for (int f = 0; f <= nF2U; ++f)
                    {
                        const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nF2U);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 0.6);

                    // 再勾选“云图色标逐帧自适应”展示全周期动态演化的弹性变形云图分布（180 帧 = 6.0 秒）
                    if (auto* adaptChk = anim2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);
                    const int nF2B = 180;
                    for (int f = 0; f <= nF2B; ++f)
                    {
                        const double t = 1.0 * static_cast<double>(f) / static_cast<double>(nF2B);
                        anim2->setCurrentTime(t);
                        if (auto* sl = anim2->findChild<QSlider*>())
                        {
                            const QSignalBlocker blk(sl);
                            sl->setValue(qRound(sl->maximum() * (t / 1.0)));
                        }
                        rec2.captureFrame(mainWindow);
                    }
                    rec2.hold(mainWindow, 1.0);
                }
            }

            const bool okFin2 = rec2.finish();
            auto* res2 = (scen2Id >= 0 && storeRec2.scenarios.getData(scen2Id)) ? storeRec2.scenarios.getData(scen2Id)->getResult() : nullptr;
            const bool flex2Ok = (res2 && res2->getFrameCount() >= 50 && !res2->m_flexBodies.isEmpty());
            std::cout << "[REC-2] finish=" << okFin2 << " frames=" << rec2.framesWritten
                      << " resFrames=" << (res2 ? res2->getFrameCount() : 0)
                      << " flex=" << (res2 ? res2->m_flexBodies.size() : 0) << std::endl;

            QFile summaryFile(outDir + QStringLiteral("/record_summary.txt"));
            if (summaryFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                QTextStream ts(&summaryFile);
                ts.setCodec("UTF-8");
                ts << "vid1=" << vid1Path << " ok=" << (okStart1 && okFin1 && flex1Ok) << " frames=" << rec1.framesWritten << "\n";
                ts << "vid2=" << vid2Path << " ok=" << (okStart2 && okFin2 && flex2Ok) << " frames=" << rec2.framesWritten << "\n";
                summaryFile.close();
            }

            std::_Exit((okStart1 && okFin1 && flex1Ok && okStart2 && okFin2 && flex2Ok) ? 0 : 1);
        }

        void runSingleExampleAudit(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir,
            const QString& jsonPath,
            int timeoutSec)
        {
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1680, 980);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(300);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);

            auto* modalGuard = new QTimer(qApp);
            QString lastModalText;
            auto dumpInfoLog = [mainWindow](const char* tag) -> QString {
                QString best;
                if (!mainWindow)
                    return best;
                for (auto* te : mainWindow->findChildren<QTextEdit*>())
                {
                    const QString txt = te->toPlainText().trimmed();
                    if (txt.contains(QStringLiteral(">>")) || txt.size() > best.size())
                        best = txt;
                }
                for (auto* pte : mainWindow->findChildren<QPlainTextEdit*>())
                {
                    const QString txt = pte->toPlainText().trimmed();
                    if (txt.contains(QStringLiteral(">>")) || txt.size() > best.size())
                        best = txt;
                }
                if (!best.isEmpty())
                {
                    std::cout << "[INFO-LOG:" << tag << "]\n" << best.toUtf8().constData() << "\n[/INFO-LOG]" << std::endl;
                    std::cout.flush();
                }
                return best;
            };
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&lastModalText]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    for (auto* lbl : fmb->findChildren<QLabel*>())
                        if (!lbl->text().trimmed().isEmpty())
                            lastModalText = lbl->text().trimmed();
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    lastModalText = mb->text().trimmed();
                    mb->accept();
                }
            });
            modalGuard->start(80);

            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();

            std::cout << "[STAGE] BEFORE_IMPORT " << jsonPath.toUtf8().constData() << std::endl;
            std::cout.flush();
            QElapsedTimer tImp;
            tImp.start();
            hub->importMotionJsonInteractive(jsonPath);
            pumpEventsMs(250);
            const qint64 importMs = tImp.elapsed();
            std::cout << "[STAGE] AFTER_IMPORT ms=" << importMs << std::endl;
            std::cout.flush();
            dumpInfoLog("AFTER_IMPORT");

            auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
            auto* md = vm ? vm->getModelData() : nullptr;
            const int modelId = md ? md->getModelDataID() : 0;
            auto& rec = MotionModelStore::instance().ensure(modelId);
            const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
            const auto scenIds = rec.scenarios.getAllIDs();
            const int scenId = scenIds.empty() ? -1 : scenIds.front();

            QJsonObject report;
            report.insert(QStringLiteral("jsonPath"), jsonPath);
            report.insert(QStringLiteral("importMs"), importMs);
            report.insert(QStringLiteral("partCount"), partCount);
            report.insert(QStringLiteral("bodyCount"), static_cast<int>(rec.bodies.getAllIDs().size()));

            if (scenId < 0)
            {
                report.insert(QStringLiteral("status"), QStringLiteral("NO_SCENARIO"));
                report.insert(QStringLiteral("modalWarning"), lastModalText);
                QFile rf(outDir + QStringLiteral("/audit.json"));
                if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                {
                    rf.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
                    rf.flush();
                    rf.close();
                }
                std::cout << "[AUDIT] " << jsonPath.toUtf8().constData()
                          << " | status=NO_SCENARIO | import=" << importMs << "ms"
                          << " | warn=" << lastModalText.toUtf8().constData() << std::endl;
                std::cout.flush();
                std::_Exit(2);
            }

            auto* scen = rec.scenarios.getData(scenId);
            report.insert(QStringLiteral("endTime"), scen ? scen->getEndTime() : 0.0);
            report.insert(QStringLiteral("stepSize"), scen ? scen->getStepSize() : 0.0);

            std::cout << "[STAGE] BEFORE_SOLVE scenId=" << scenId << std::endl;
            std::cout.flush();
            QElapsedTimer tSolve;
            tSolve.start();
            MotionSolverController::instance()->startSolve(scenId, mainWindow);
            const qint64 limitMs = static_cast<qint64>(std::max(5, timeoutSec)) * 1000LL;
            bool timedOut = false;
            while (MotionSolverController::instance()->isBusy())
            {
                pumpEventsMs(50);
                if (tSolve.elapsed() > limitMs)
                {
                    timedOut = true;
                    MotionSolverController::instance()->stopSolve();
                    QElapsedTimer waitStop;
                    waitStop.start();
                    while (MotionSolverController::instance()->isBusy() && waitStop.elapsed() < 8000)
                        pumpEventsMs(50);
                    break;
                }
            }
            const qint64 solveMs = tSolve.elapsed();
            pumpEventsMs(200);
            std::cout << "[STAGE] AFTER_SOLVE ms=" << solveMs << " timedOut=" << timedOut << std::endl;
            std::cout.flush();
            const QString infoLogText = dumpInfoLog("AFTER_SOLVE");

            scen = rec.scenarios.getData(scenId);
            auto* res = (scen && scen->hasResult()) ? scen->getResult() : nullptr;
            const int frameCount = res ? res->getFrameCount() : 0;
            const int flexCount = res ? res->m_flexBodies.size() : 0;

            report.insert(QStringLiteral("solveMs"), solveMs);
            report.insert(QStringLiteral("timedOut"), timedOut);
            report.insert(QStringLiteral("frameCount"), frameCount);
            report.insert(QStringLiteral("flexBodyCount"), flexCount);
            report.insert(QStringLiteral("modalWarning"), lastModalText);
            report.insert(QStringLiteral("infoLog"), infoLogText);
            report.insert(QStringLiteral("status"), timedOut ? QStringLiteral("TIMEOUT") : (frameCount > 0 ? QStringLiteral("OK") : QStringLiteral("SOLVE_FAILED")));

            if (res && frameCount > 0 && flexCount > 0)
            {
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(scenId);
                pumpEventsMs(250);
                setIsoFitViewport(true);

                auto* anim = infoWin ? qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()) : nullptr;
                // Find peak deformation frame across solved RigidResult if available
                double peakTime = (scen ? scen->getEndTime() * 0.5 : 0.0);
                double quietTime = 0.0;
                double maxElasticAll = 0.0;
                double quietElastic = 0.0;
                auto solvedIt = rec.solvedResults.find(scenId);
                if (solvedIt != rec.solvedResults.end() && solvedIt->second && !solvedIt->second->flexBodies.empty())
                {
                    const auto& rf = solvedIt->second->flexBodies.front();
                    const std::size_t nF = solvedIt->second->frames.size();
                    double minFramePeak = 1e300;
                    std::size_t peakFi = 0;
                    for (std::size_t fi = 0; fi < nF; ++fi)
                    {
                        std::vector<double> vals;
                        QString sErr;
                        if (MotionOcc::flexNodeScalars(rf, fi, MotionOcc::FlexContourKind::ElasticDisplacement, vals, sErr) && !vals.empty())
                        {
                            const double fMax = *std::max_element(vals.begin(), vals.end());
                            if (fMax > maxElasticAll)
                            {
                                maxElasticAll = fMax;
                                peakTime = solvedIt->second->frames[fi].seconds;
                                peakFi = fi;
                            }
                            if (fi > 0 && fMax < minFramePeak)
                            {
                                minFramePeak = fMax;
                                quietTime = solvedIt->second->frames[fi].seconds;
                                quietElastic = fMax;
                            }
                        }
                    }
                    std::vector<double> pVals;
                    QString pErr;
                    if (MotionOcc::flexNodeScalars(rf, peakFi, MotionOcc::FlexContourKind::ElasticDisplacement, pVals, pErr) && pVals.size() >= 3)
                    {
                        std::cout << "[CONTOUR-DIAG] nNodes=" << pVals.size()
                                  << " pose0Len=" << rf.initialInterfacePoses.size()
                                  << " psiLen=" << rf.psiInternal.size()
                                  << " nModes=" << rf.modeCount
                                  << " peakFi=" << peakFi << " t=" << peakTime
                                  << " v0=" << pVals[0]
                                  << " vMid=" << pVals[pVals.size() / 2]
                                  << " vLast2=" << pVals[pVals.size() - 2]
                                  << " vLast1=" << pVals[pVals.size() - 1]
                                  << std::endl;
                        std::cout.flush();
                    }
                }
                report.insert(QStringLiteral("maxElasticMm"), maxElasticAll);
                report.insert(QStringLiteral("peakTimeSec"), peakTime);
                report.insert(QStringLiteral("quietTimeSec"), quietTime);
                report.insert(QStringLiteral("quietMaxElasticMm"), quietElastic);

                if (anim)
                {
                    if (auto* contourCmb = anim->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                        contourCmb->setCurrentIndex(1);
                    if (auto* adaptChk = anim->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                        adaptChk->setChecked(true);

                    anim->setCurrentTime(peakTime);
                    pumpEventsMs(250);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/full_peak.png"));

                    anim->setCurrentTime(quietTime);
                    pumpEventsMs(250);
                    captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/full_quiet.png"));

                    // Isolate flexible body + immediate neighbor joint bodies so FitView zooms tightly onto the flex body
                    if (md && md->getMeshData() && vm && vm->getPreRenderWidget())
                    {
                        for (auto* dw : mainWindow->findChildren<QWidget*>())
                        {
                            if (dw->windowTitle().contains(QStringLiteral("信息输出")) || dw->windowTitle().contains(QStringLiteral("表格数据")))
                                if (auto* p = dw->parentWidget()) p->setMaximumHeight(40);
                        }
                        auto* meshData = md->getMeshData();
                        std::set<int> focusBodies;
                        for (const auto& fb : res->m_flexBodies)
                        {
                            focusBodies.insert(fb.m_bodyId);
                            for (const auto& jv : rec.extDoc.collection(QStringLiteral("joints")))
                            {
                                const auto jo = jv.toObject();
                                const int ba = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                                const int bb = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
                                if (ba == fb.m_bodyId && bb > 0) focusBodies.insert(bb);
                                if (bb == fb.m_bodyId && ba > 0) focusBodies.insert(ba);
                            }
                        }
                        std::set<int> keepParts;
                        for (int bid : focusBodies)
                        {
                            for (int pid : MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part))
                                keepParts.insert(pid);
                        }
                        std::set<int> hideParts;
                        for (int pid : meshData->getAllPartIds())
                        {
                            if (!keepParts.count(pid))
                            {
                                meshData->setGeoPartMask(pid, true);
                                hideParts.insert(pid);
                            }
                        }
                        if (!hideParts.empty())
                            vm->updateAllGeoModelOperate(mxr::HideOnePart, hideParts);

                        anim->setCurrentTime(peakTime);
                        pumpEventsMs(150);
                        vm->getPreRenderWidget()->FitView();
                        if (auto cam = vm->getPreRenderWidget()->getCameraController())
                            cam->immediateToTargetState();
                        vm->getPreRenderWidget()->updatePaint();
                        pumpEventsMs(200);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/iso_peak.png"));

                        anim->setCurrentTime(quietTime);
                        pumpEventsMs(200);
                        captureCompositeWindow(mainWindow).save(outDir + QStringLiteral("/iso_quiet.png"));
                    }
                }
            }

            QFile rf(outDir + QStringLiteral("/audit.json"));
            if (rf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                rf.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
                rf.flush();
                rf.close();
            }

            std::cout << "[AUDIT] " << jsonPath.toUtf8().constData()
                      << " | status=" << report.value("status").toString().toUtf8().constData()
                      << " | import=" << importMs << "ms"
                      << " | solve=" << solveMs << "ms"
                      << " | frames=" << frameCount
                      << " | flex=" << flexCount
                      << " | maxE=" << report.value("maxElasticMm").toDouble(0.0)
                      << " | warn=" << lastModalText.toUtf8().constData() << std::endl;
            std::cout.flush();
            std::_Exit(timedOut ? 3 : (frameCount > 0 ? 0 : 1));
        }

        QString resolveCompanionStepForDemoJson(const QString& jsonPath, const QJsonObject& root)
        {
            const QString baseDir = QFileInfo(jsonPath).absolutePath();
            const auto tryResolve = [&](const QString& stepRef) -> QString {
                const QString trimmed = stepRef.trimmed();
                if (trimmed.isEmpty())
                    return {};
                const QString direct = QDir(baseDir).filePath(trimmed);
                if (QFileInfo::exists(direct))
                    return QFileInfo(direct).canonicalFilePath();
                const QString parentCandidate = QDir(baseDir).filePath(QStringLiteral("../") + trimmed);
                if (QFileInfo::exists(parentCandidate))
                    return QFileInfo(parentCandidate).canonicalFilePath();
                return {};
            };

            QString step = tryResolve(root.value(QStringLiteral("geometryExchange")).toObject().value(QStringLiteral("stepFile")).toString());
            if (step.isEmpty())
                step = tryResolve(root.value(QStringLiteral("generatorNotes")).toObject().value(QStringLiteral("geometryBinding")).toObject().value(QStringLiteral("stepFile")).toString());
            if (step.isEmpty())
                step = tryResolve(root.value(QStringLiteral("generatorNotes")).toObject().value(QStringLiteral("requiredCadFile")).toString());
            if (step.isEmpty())
            {
                QString baseName = QFileInfo(jsonPath).fileName();
                if (baseName.endsWith(QStringLiteral(".motion.json"), Qt::CaseInsensitive))
                    baseName.chop(12);
                else if (baseName.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive))
                    baseName.chop(5);
                const QDir dir(baseDir);
                for (const QString& ext : {QStringLiteral(".step"), QStringLiteral(".stp"), QStringLiteral(".STEP"), QStringLiteral(".STP")})
                {
                    const QString p = dir.filePath(baseName + ext);
                    if (QFileInfo::exists(p))
                        return QFileInfo(p).canonicalFilePath();
                }
                const QStringList steps = dir.entryList({QStringLiteral("*.step"), QStringLiteral("*.stp")}, QDir::Files);
                if (steps.size() == 1)
                    return QFileInfo(dir.filePath(steps.front())).canonicalFilePath();
            }
            return step;
        }

        int runExternalDemoSuiteAudit(
            QMainWindow* mainWindow,
            MechMainWindow::IRibbonHost* ribbonHost,
            std::function<void(bool)> setHideDisabledCallback,
            const QString& outDir,
            const QString& demoRootDir,
            int perCaseTimeoutSec = 180)
        {
            QDir().mkpath(outDir);
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->resize(1760, 1020);
                mainWindow->showNormal();
                mainWindow->lower();
                pumpEventsMs(250);
            }
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            Q_UNUSED(ribbonHost);

            QString lastModalText;
            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&lastModalText]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    for (auto* lbl : fmb->findChildren<QLabel*>())
                        if (!lbl->text().trimmed().isEmpty())
                            lastModalText = lbl->text().trimmed();
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    lastModalText = mb->text().trimmed();
                    mb->accept();
                }
            });
            modalGuard->start(60);

            struct DemoEntry
            {
                QString jsonPath;
                QString relPath;
                QString stepKey;
            };

            QStringList allPaths;
            QDirIterator it(demoRootDir, {QStringLiteral("*.motion.json")}, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                allPaths.append(QFileInfo(it.next()).absoluteFilePath());
            allPaths.sort(Qt::CaseInsensitive);

            const QDir rootDir(demoRootDir);
            const bool includeHeavyDemos = QCoreApplication::arguments().contains(QStringLiteral("--include-heavy-demos"))
                                           || (qEnvironmentVariableIntValue("MXMOTION_INCLUDE_HEAVY_DEMOS") > 0);
            QMap<QByteArray, QString> seenHashes;
            QStringList skippedDuplicates;
            QStringList skippedHeavy;
            std::vector<DemoEntry> uniqueEntries;
            QStringList groupOrder;
            QMap<QString, std::vector<DemoEntry>> byStepGroup;

            for (const QString& jp : allPaths)
            {
                const QString rel = rootDir.relativeFilePath(jp);
                if (!includeHeavyDemos
                    && (rel.contains(QStringLiteral("汽车前悬架带试验台"))
                        || rel.contains(QStringLiteral("飞机起落架"))))
                {
                    skippedHeavy.append(rel);
                    continue;
                }
                QFile f(jp);
                if (!f.open(QIODevice::ReadOnly))
                    continue;
                const QByteArray raw = f.readAll();
                f.close();
                const QByteArray sha = QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex();
                if (seenHashes.contains(sha))
                {
                    skippedDuplicates.append(QStringLiteral("%1 -> 复用同内容算例 %2").arg(rel, seenHashes.value(sha)));
                    continue;
                }
                seenHashes.insert(sha, rel);

                const QJsonObject rootObj = QJsonDocument::fromJson(raw).object();
                QString stepKey = resolveCompanionStepForDemoJson(jp, rootObj);
                if (stepKey.isEmpty())
                    stepKey = QStringLiteral("__NO_STEP__:") + jp;
                DemoEntry de{jp, rel, stepKey};
                uniqueEntries.push_back(de);
                if (!byStepGroup.contains(stepKey))
                    groupOrder.append(stepKey);
                byStepGroup[stepKey].push_back(de);
            }

            auto* hub = MotionPanelHub::instance();
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()
                ? MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree()
                : nullptr;

            int passCount = 0;
            int failCount = 0;
            QJsonArray resultArr;

            for (const QString& stepKey : groupOrder)
            {
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                if (treeView)
                    treeView->addModelBrowserTree();
                pumpEventsMs(120);

                const auto& group = byStepGroup[stepKey];
                for (std::size_t gi = 0; gi < group.size(); ++gi)
                {
                    const auto& entry = group[gi];
                    lastModalText.clear();
                    hub->uneditAll(false);

                    QElapsedTimer tImp;
                    tImp.start();
                    hub->importMotionJsonInteractive(entry.jsonPath);
                    pumpEventsMs(120);
                    const qint64 importMs = tImp.elapsed();

                    auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                    auto* md = vm ? vm->getModelData() : nullptr;
                    const int modelId = md ? md->getModelDataID() : 0;
                    auto& rec = MotionModelStore::instance().ensure(modelId);
                    const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
                    const auto scenIds = rec.scenarios.getAllIDs();
                    const int scenId = scenIds.empty() ? -1 : scenIds.front();

                    syncRecordToDocument(md, rec);
                    const auto diag = MotionOcc::diagnoseNativeMotion(
                        rec.extDoc, scenId,
                        [&](int sid, MotionOcc::NativeMotionInput& prepIn, QString& prepErr) {
                            return prepareBaseNativeMotion(md, rec, sid, prepIn, prepErr);
                        });

                    qint64 solveMs = 0;
                    bool timedOut = false;
                    int frameCount = 0;
                    QString errDetail;
                    if (diag.errorCount > 0)
                    {
                        for (const auto& di : diag.items)
                        {
                            if (di.severity == MotionOcc::MotionDiagnosticItem::Severity::Error)
                            {
                                errDetail = di.message;
                                break;
                            }
                        }
                    }
                    else if (scenId >= 0)
                    {
                        QElapsedTimer tSolve;
                        tSolve.start();
                        MotionSolverController::instance()->startSolve(scenId, mainWindow);
                        const qint64 limitMs = static_cast<qint64>(std::max(10, perCaseTimeoutSec)) * 1000LL;
                        while (MotionSolverController::instance()->isBusy())
                        {
                            pumpEventsMs(40);
                            if (tSolve.elapsed() > limitMs)
                            {
                                timedOut = true;
                                MotionSolverController::instance()->stopSolve();
                                QElapsedTimer waitStop;
                                waitStop.start();
                                while (MotionSolverController::instance()->isBusy() && waitStop.elapsed() < 8000)
                                    pumpEventsMs(40);
                                break;
                            }
                        }
                        solveMs = tSolve.elapsed();
                        pumpEventsMs(100);
                        auto* scen = rec.scenarios.getData(scenId);
                        auto* res = (scen && scen->hasResult()) ? scen->getResult() : nullptr;
                        frameCount = res ? res->getFrameCount() : 0;
                        if (timedOut)
                            errDetail = QStringLiteral("TIMEOUT");
                        else if (frameCount <= 0)
                            errDetail = lastModalText.isEmpty() ? QStringLiteral("SOLVE_FAILED") : lastModalText;
                    }
                    else
                    {
                        errDetail = QStringLiteral("NO_SCENARIO");
                    }

                    const bool ok = (diag.errorCount == 0 && !timedOut && frameCount > 0);
                    ok ? ++passCount : ++failCount;

                    std::cout << "[DEMO-QA] " << (ok ? "PASS" : "FAIL")
                              << " | " << entry.relPath.toUtf8().constData()
                              << " | parts=" << partCount
                              << " | import=" << importMs << "ms"
                              << " | solve=" << solveMs << "ms"
                              << " | frames=" << frameCount
                              << (errDetail.isEmpty() ? "" : (" | err=" + errDetail.toUtf8()).constData())
                              << std::endl;
                    std::cout.flush();

                    resultArr.append(QJsonObject{
                        {"relativePath", entry.relPath},
                        {"jsonPath", entry.jsonPath},
                        {"partCount", partCount},
                        {"importMs", importMs},
                        {"solveMs", solveMs},
                        {"frameCount", frameCount},
                        {"diagErrors", diag.errorCount},
                        {"errorDetail", errDetail},
                        {"ok", ok}
                    });
                }
            }

            modalGuard->stop();
            hub->uneditAll(false);
            if (treeView)
                treeView->clearCurrentModelData();

            QJsonArray dupArr;
            for (const QString& s : skippedDuplicates)
                dupArr.append(s);
            QJsonArray heavyArr;
            for (const QString& s : skippedHeavy)
                heavyArr.append(s);
            const QJsonObject summaryObj{
                {"timestamp", QDateTime::currentDateTime().toString(Qt::ISODate)},
                {"demoRootDir", demoRootDir},
                {"discoveredFiles", allPaths.size()},
                {"skippedHeavyCases", skippedHeavy.size()},
                {"uniqueExecuted", static_cast<int>(uniqueEntries.size())},
                {"deduplicatedAliases", skippedDuplicates.size()},
                {"passed", passCount},
                {"failed", failCount},
                {"skippedHeavy", heavyArr},
                {"duplicates", dupArr},
                {"items", resultArr}
            };
            {
                QFile jf(outDir + QStringLiteral("/demo_examples_results.json"));
                if (jf.open(QIODevice::WriteOnly | QIODevice::Truncate))
                    jf.write(QJsonDocument(summaryObj).toJson(QJsonDocument::Indented));
            }
            {
                QFile mf(outDir + QStringLiteral("/demo_examples_summary.md"));
                if (mf.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
                {
                    QTextStream ts(&mf);
                    ts.setCodec("UTF-8");
                    ts << QStringLiteral("## 外部多体演示算例全集回归（") << demoRootDir << QStringLiteral("）\n\n");
                    ts << QStringLiteral("- 扫描算例总数：**") << allPaths.size()
                       << QStringLiteral("** | 跳过重型长时算例：**") << skippedHeavy.size()
                       << QStringLiteral("** | 去重后实跑：**") << uniqueEntries.size()
                       << QStringLiteral("** | 通过：**") << passCount
                       << QStringLiteral("** | 失败：**") << failCount << QStringLiteral("**\n\n");
                    ts << QStringLiteral("| 算例相对路径 | 部件数 | 导入(ms) | 求解(ms) | 输出帧数 | 备注/错误 | 结果 |\n");
                    ts << QStringLiteral("| :--- | :---: | :---: | :---: | :---: | :--- | :---: |\n");
                    for (const auto& v : resultArr)
                    {
                        const auto o = v.toObject();
                        ts << "| " << o.value("relativePath").toString()
                           << " | " << o.value("partCount").toInt()
                           << " | " << o.value("importMs").toInt()
                           << " | " << o.value("solveMs").toInt()
                           << " | " << o.value("frameCount").toInt()
                           << " | " << (o.value("errorDetail").toString().isEmpty() ? QStringLiteral("-") : o.value("errorDetail").toString())
                           << " | " << (o.value("ok").toBool() ? QStringLiteral("通过") : QStringLiteral("**失败**")) << " |\n";
                    }
                }
            }

            std::cout << "=== MXMOTION DEMO SUITE SUMMARY: discovered=" << allPaths.size()
                      << " unique=" << uniqueEntries.size()
                      << " pass=" << passCount
                      << " fail=" << failCount << " ===" << std::endl;
            std::cout.flush();
            return failCount;
        }
    } // namespace

    void scheduleMotionExeSelfTestIfRequested(
        QMainWindow* mainWindow,
        MechMainWindow::IRibbonHost* ribbonHost,
        std::function<void(bool)> setHideDisabledCallback)
    {
        const QStringList args = QCoreApplication::arguments();
        const int asyncIdx = args.indexOf(QStringLiteral("--verify-async-import"));
        if (asyncIdx >= 0 && asyncIdx + 2 < args.size())
        {
            const QString asyncOutDir = QDir(args[asyncIdx + 1]).absolutePath();
            const QString asyncJson = QFileInfo(args[asyncIdx + 2]).absoluteFilePath();
            QDir().mkpath(asyncOutDir);
            // 保持 mxmotion_silent_ui = false 以复刻真实用户点击“导入运动数据”的非阻塞多线程路径
            qApp->setProperty("mxmotion_silent_ui", false);
            QTimer::singleShot(400, mainWindow, [mainWindow, setHideDisabledCallback, asyncOutDir, asyncJson]() {
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->resize(1680, 980);
                    mainWindow->showNormal();
                    mainWindow->lower();
                    pumpEventsMs(300);
                }
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);

                auto* modalGuard = new QTimer(qApp);
                QObject::connect(modalGuard, &QTimer::timeout, qApp, []() {
                    if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(QApplication::activeModalWidget()))
                        fmb->accept();
                });
                modalGuard->start(80);

                auto* hub = MotionPanelHub::instance();
                QElapsedTimer callTimer;
                callTimer.start();
                hub->importMotionJsonInteractive(asyncJson);
                const qint64 callReturnMs = callTimer.elapsed();
                const bool immediatelyBusy = hub->isImportingMotionJson();

                std::vector<int> seenProgress;
                bool capturedMid = false;
                QElapsedTimer totalTimer;
                totalTimer.start();
                while (hub->isImportingMotionJson() && totalTimer.elapsed() < 120000)
                {
                    pumpEventsMs(40);
                    if (mainWindow)
                    {
                        for (auto* bar : mainWindow->findChildren<QProgressBar*>())
                        {
                            if (bar->isVisible() && bar->value() > 0)
                            {
                                if (seenProgress.empty() || seenProgress.back() != bar->value())
                                    seenProgress.push_back(bar->value());
                                if (!capturedMid && bar->value() >= 15 && bar->value() < 95)
                                {
                                    capturedMid = true;
                                    captureCompositeWindow(mainWindow).save(asyncOutDir + QStringLiteral("/mid_import_progress.png"));
                                }
                            }
                        }
                    }
                }
                pumpEventsMs(300);
                const qint64 totalMs = totalTimer.elapsed();
                if (mainWindow)
                    captureCompositeWindow(mainWindow).save(asyncOutDir + QStringLiteral("/after_import_done.png"));

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                const int modelId = md ? md->getModelDataID() : 0;
                auto& rec = MotionModelStore::instance().ensure(modelId);
                const int partCount = (md && md->getMeshData()) ? static_cast<int>(md->getMeshData()->getAllPartIds().size()) : 0;
                const int bodyCount = static_cast<int>(rec.bodies.getAllIDs().size());
                const int scenCount = static_cast<int>(rec.scenarios.getAllIDs().size());

                QString progStr;
                for (std::size_t i = 0; i < seenProgress.size(); ++i)
                    progStr += (i ? QStringLiteral("->") : QString()) + QString::number(seenProgress[i]);

                std::cout << "[ASYNC-IMPORT] callReturnMs=" << callReturnMs
                          << " immediatelyBusy=" << immediatelyBusy
                          << " totalMs=" << totalMs
                          << " parts=" << partCount
                          << " bodies=" << bodyCount
                          << " scenarios=" << scenCount
                          << " capturedMid=" << capturedMid
                          << " progress=" << progStr.toUtf8().constData() << std::endl;
                std::cout.flush();
                const bool ok = (callReturnMs < 500 && immediatelyBusy && partCount > 0 && bodyCount > 0 && scenCount > 0 && !seenProgress.empty());
                std::_Exit(ok ? 0 : 1);
            });
            return;
        }

        const int verifyUiIdx = args.indexOf(QStringLiteral("--verify-ui-fixes"));
        if (verifyUiIdx >= 0 && verifyUiIdx + 1 < args.size())
        {
            const QString targetJson = QFileInfo(args[verifyUiIdx + 1]).absoluteFilePath();
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, targetJson]() {
                if (mainWindow)
                {
                    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                    mainWindow->showNormal();
                    mainWindow->resize(1760, 1020);
                    mainWindow->lower();
                    pumpEventsMs(250);
                }

                MotionPanelHub::instance()->importMotionJsonInteractive(targetJson);
                pumpEventsMs(250);

                auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md = vm ? vm->getModelData() : nullptr;
                auto* pre = vm ? vm->getPreRenderWidget() : nullptr;
                if (!vm || !md || !pre || !md->getMeshData())
                {
                    std::cerr << "[VERIFY-UI] FAIL: missing viewport/model" << std::endl;
                    std::_Exit(1);
                }

                const int modelId = md->getModelDataID();
                auto& rec = MotionModelStore::instance().ensure(modelId);
                const auto bodyIds = rec.bodies.getAllIDs();
                const auto jointIds = rec.joints.getAllIDs();
                const auto scenIds = rec.scenarios.getAllIDs();
                const auto allParts = md->getMeshData()->getAllPartIds();
                if (bodyIds.empty() || jointIds.empty() || scenIds.empty() || allParts.size() < 2)
                {
                    std::cerr << "[VERIFY-UI] FAIL: incomplete model entities" << std::endl;
                    std::_Exit(1);
                }

                // 1. 验证树右键菜单无冗余“编辑”项
                bool hasRedundantEdit = false;
                for (auto* contributor : MechCommon::preTreeContributors())
                {
                    if (!contributor)
                        continue;
                    QMenu testMenu;
                    contributor->buildContextMenu(nullptr, nullptr, &testMenu, modelId,
                                                  MxFunctions::Motion_MovingBodyChildItem, {bodyIds.front()});
                    for (QAction* act : testMenu.actions())
                    {
                        if (act && act->text().contains(QStringLiteral("编辑")))
                            hasRedundantEdit = true;
                    }
                }

                // 2. 验证树点击运动体打开面板后默认走包围盒拾取集合（质心拾取未抢占），且模拟视口点选/取消部件不崩溃
                int testBodyId = bodyIds.front();
                for (int bid : bodyIds)
                {
                    auto* b = rec.bodies.getData(bid);
                    if (b && b->getIsCustomMassProps() && !MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, bid, MxFunctions::Physical_Part).empty())
                    {
                        testBodyId = bid;
                        break;
                    }
                }
                MotionPanelHub::instance()->openEditBody(testBodyId);
                pumpEventsMs(50);
                const auto initialAssigned = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                const auto selAfterTreeOpen = MechPreData::getPreWidgetSelectPartID(pre);
                const bool treeOpenUsesPartBox = (selAfterTreeOpen.size() == initialAssigned.size() && !selAfterTreeOpen.empty());

                int extraPartId = -1;
                for (int pid : allParts)
                {
                    if (initialAssigned.count(pid) == 0)
                    {
                        extraPartId = pid;
                        break;
                    }
                }
                bool pickNoCrashAndSynced = false;
                if (extraPartId > 0)
                {
                    // 精确模拟视口点选：修改选择容器并发射 UpdatePreWidgetHighlight（内部 emit ReadyToReadContainer -> slot_finishedPick）
                    MechPreData::addPreWidgetSelectPartID(pre, {extraPartId});
                    MechPreData::UpdatePreWidgetHighlight(pre);
                    pumpEventsMs(30);
                    const auto afterAdd = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                    const bool addedOk = (afterAdd.count(extraPartId) > 0);

                    // 再模拟右键取消拾取还原原部件集合
                    MechPreData::reducePreWidgetSelectPartID(pre, {extraPartId});
                    MechPreData::UpdatePreWidgetHighlight(pre);
                    pumpEventsMs(30);
                    const auto afterRemove = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_MotionBody, testBodyId, MxFunctions::Physical_Part);
                    pickNoCrashAndSynced = addedOk && (afterRemove.count(extraPartId) == 0);
                }

                // 2.5 验证点拾取控件（mPointPickerWidget）拾取部件（Part）时走安全质心计算器零崩溃
                bool pointPickerPartOk = false;
                if (auto* bodyPanel = mainWindow->findChild<MechMainWindow::mMotionBodyPanel*>())
                {
                    if (auto* cmPicker = bodyPanel->findChild<MechMainWindow::mPointPickerWidget*>())
                    {
                        const QVector3D savedCoord = cmPicker->coordinate();
                        MechMainWindow::PickWidgetData partPickData;
                        RenderPickResultData pickItem{};
                        pickItem.result_id = (extraPartId > 0) ? extraPartId : allParts.front();
                        partPickData.pickedData[MxFunctions::PickDataType::Part].push_back(pickItem);
                        cmPicker->setPickData(partPickData);
                        cmPicker->autoApply();
                        pumpEventsMs(20);
                        const QVector3D partCentroid = cmPicker->coordinate();
                        pointPickerPartOk = std::isfinite(partCentroid.x()) && std::isfinite(partCentroid.y()) && std::isfinite(partCentroid.z());
                        cmPicker->setCoordinate(savedCoord);
                    }
                }

                // 3. 测算柔性体面板 <-> 其他面板切换耗时
                const auto mnfArr = rec.extDoc.collection(QStringLiteral("importedMnfBodies"));
                const int mnfId = mnfArr.isEmpty() ? -1 : mnfArr.first().toObject().value(QStringLiteral("id")).toInt(-1);
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                pumpEventsMs(50);

                qint64 toMnf1Ms = -1, fromMnf1Ms = -1, toMnf2Ms = -1;
                if (mnfId >= 0)
                {
                    QElapsedTimer t;
                    t.start();
                    MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                    toMnf1Ms = t.elapsed();

                    t.restart();
                    MotionPanelHub::instance()->openEditJoint(jointIds.front());
                    fromMnf1Ms = t.elapsed();

                    t.restart();
                    MotionPanelHub::instance()->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfId);
                    toMnf2Ms = t.elapsed();
                }

                // 4. 求解并测算动画回放面板 <-> 其他面板切换耗时
                const int scenId = scenIds.front();
                bool solveDone = false;
                bool solveOk = false;
                QMetaObject::Connection conn = QObject::connect(
                    MotionWorkbenchSignals::instance(), &MotionWorkbenchSignals::solveFinishedSig, mainWindow,
                    [&](int sid, bool ok) {
                        if (sid == scenId)
                        {
                            solveOk = ok;
                            solveDone = true;
                        }
                    });
                MotionSolverController::instance()->startSolve(scenId, mainWindow);
                QElapsedTimer solveWait;
                solveWait.start();
                while (!solveDone && solveWait.elapsed() < 45000)
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                QObject::disconnect(conn);
                pumpEventsMs(50);

                QElapsedTimer sw;
                sw.start();
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                const qint64 fromAnim1Ms = sw.elapsed();

                sw.restart();
                MotionPanelHub::instance()->openAnimation(scenId);
                const qint64 toAnimReenterMs = sw.elapsed();

                sw.restart();
                MotionPanelHub::instance()->openEditJoint(jointIds.front());
                const qint64 fromAnim2Ms = sw.elapsed();

                // 5. 压测：动画回放打开且正在播放过程中触发“重新求解”（验证旧 mMotionResultData 被 delete 后零 UAF 闪退）
                bool reSolveDuringAnimOk = false;
                MotionPanelHub::instance()->openAnimation(scenId);
                pumpEventsMs(30);
                if (auto* animPanel = mainWindow->findChild<MechMainWindow::mMotionAnimationPanel*>())
                {
                    for (auto* btn : animPanel->findChildren<QPushButton*>())
                    {
                        if (btn && btn->text() == QStringLiteral("播放") && btn->isEnabled())
                        {
                            btn->click();
                            break;
                        }
                    }
                    pumpEventsMs(60);

                    bool solve2Done = false;
                    bool solve2Ok = false;
                    QMetaObject::Connection conn2 = QObject::connect(
                        MotionWorkbenchSignals::instance(), &MotionWorkbenchSignals::solveFinishedSig, mainWindow,
                        [&](int sid, bool ok) {
                            if (sid == scenId)
                            {
                                solve2Ok = ok;
                                solve2Done = true;
                            }
                        });
                    MotionSolverController::instance()->startSolve(scenId, mainWindow);
                    QElapsedTimer solve2Wait;
                    solve2Wait.start();
                    while (!solve2Done && solve2Wait.elapsed() < 45000)
                        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                    QObject::disconnect(conn2);
                    pumpEventsMs(40);

                    animPanel->setCurrentTime(0.005);
                    if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                    {
                        adaptiveChk->toggle();
                        pumpEventsMs(20);
                        adaptiveChk->toggle();
                    }
                    reSolveDuringAnimOk = solve2Ok && animPanel->isEditing();
                }

                // 6. 压测：多面板轮切 + 面板编辑态直接删除实体（Body / Scenario）零悬垂闪退
                const auto driveIds = rec.drives.getAllIDs();
                if (!driveIds.empty())
                    MotionPanelHub::instance()->openEditDrive(driveIds.front());
                pumpEventsMs(20);
                MotionPanelHub::instance()->openEditScenario(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openCurvePanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openLoadExportPanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openNativeLoadExportPanel(scenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->openBodyBatch();
                pumpEventsMs(20);
                const bool panelSweepOk = true;

                MotionPanelHub::instance()->openNewBody();
                pumpEventsMs(20);
                const int tempBodyId = rec.bodies.getAllIDs().back();
                MotionPanelHub::instance()->notifyEntityAboutToBeDestroyed(MxFunctions::Physical_MotionBody, tempBodyId);
                rec.deleteMotionByID(MxFunctions::Physical_MotionBody, tempBodyId);
                pumpEventsMs(20);

                MotionPanelHub::instance()->openNewScenario();
                pumpEventsMs(20);
                const int tempScenId = rec.scenarios.getAllIDs().back();
                MotionPanelHub::instance()->openAnimation(tempScenId);
                pumpEventsMs(20);
                MotionPanelHub::instance()->notifyEntityAboutToBeDestroyed(MxFunctions::Physical_MotionScenario, tempScenId);
                rec.deleteMotionByID(MxFunctions::Physical_MotionScenario, tempScenId);
                pumpEventsMs(20);
                const bool deleteWhileOpenOk = true;

                std::cout << "[VERIFY-UI] hasRedundantEdit=" << hasRedundantEdit
                          << " treeOpenUsesPartBox=" << treeOpenUsesPartBox
                          << " pickNoCrashAndSynced=" << pickNoCrashAndSynced
                          << " pointPickerPartOk=" << pointPickerPartOk
                          << " toMnf1Ms=" << toMnf1Ms
                          << " fromMnf1Ms=" << fromMnf1Ms
                          << " toMnf2Ms=" << toMnf2Ms
                          << " solveOk=" << solveOk
                          << " fromAnim1Ms=" << fromAnim1Ms
                          << " toAnimReenterMs=" << toAnimReenterMs
                          << " fromAnim2Ms=" << fromAnim2Ms
                          << " reSolveDuringAnimOk=" << reSolveDuringAnimOk
                          << " panelSweepOk=" << panelSweepOk
                          << " deleteWhileOpenOk=" << deleteWhileOpenOk << std::endl;
                std::cout.flush();

                const bool allOk = (!hasRedundantEdit && treeOpenUsesPartBox && pickNoCrashAndSynced && pointPickerPartOk
                                    && solveOk && reSolveDuringAnimOk && panelSweepOk && deleteWhileOpenOk
                                    && toMnf1Ms < 80 && fromMnf1Ms < 80 && toAnimReenterMs < 80 && fromAnim2Ms < 80);
                std::_Exit(allOk ? 0 : 1);
            });
            return;
        }

        const int auditIdx = args.indexOf(QStringLiteral("--audit-example"));
        if (auditIdx >= 0 && auditIdx + 2 < args.size())
        {
            const QString auditOutDir = QDir(args[auditIdx + 1]).absolutePath();
            const QString auditJson = QFileInfo(args[auditIdx + 2]).absoluteFilePath();
            const int timeoutSec = (auditIdx + 3 < args.size()) ? args[auditIdx + 3].toInt() : 45;
            QDir().mkpath(auditOutDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, auditOutDir, auditJson, timeoutSec]() {
                runSingleExampleAudit(mainWindow, ribbonHost, setHideDisabledCallback, auditOutDir, auditJson, timeoutSec);
            });
            return;
        }

        const int demoSuiteIdx = args.indexOf(QStringLiteral("--audit-demo-suite"));
        if (demoSuiteIdx >= 0)
        {
            QString demoDir = (demoSuiteIdx + 1 < args.size() && !args[demoSuiteIdx + 1].startsWith(QLatin1String("--")))
                ? args[demoSuiteIdx + 1]
                : qEnvironmentVariable("MXMOTION_DEMO_DIR", QStringLiteral("C:/Users/admin/Downloads/多体演示算例"));
            QString outDir = (demoSuiteIdx + 2 < args.size() && !args[demoSuiteIdx + 2].startsWith(QLatin1String("--")))
                ? args[demoSuiteIdx + 2]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/demo_suite_audit"));
            demoDir = QDir(demoDir).absolutePath();
            outDir = QDir(outDir).absolutePath();
            QDir().mkpath(outDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, outDir, demoDir]() {
                const int fails = runExternalDemoSuiteAudit(mainWindow, ribbonHost, setHideDisabledCallback, outDir, demoDir);
                std::_Exit(fails == 0 ? 0 : 1);
            });
            return;
        }

        const int qaCoreIdx = args.indexOf(QStringLiteral("--motion-full-qa-core"));
        if (qaCoreIdx >= 0)
        {
            QString qaDir = (qaCoreIdx + 1 < args.size() && !args[qaCoreIdx + 1].startsWith(QLatin1String("--")))
                ? args[qaCoreIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/full_qa_out"));
            qaDir = QDir(qaDir).absolutePath();
            QDir().mkpath(qaDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, qaDir]() {
                runMotionFullQaSuite(mainWindow, ribbonHost, setHideDisabledCallback, qaDir);
            });
            return;
        }

        const int qaIdx = args.indexOf(QStringLiteral("--motion-full-qa"));
        if (qaIdx >= 0)
        {
            QString qaDir = (qaIdx + 1 < args.size() && !args[qaIdx + 1].startsWith(QLatin1String("--")))
                ? args[qaIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/full_qa_out"));
            qaDir = QDir(qaDir).absolutePath();
            QDir().mkpath(qaDir);

            const int demoDirFlag = args.indexOf(QStringLiteral("--demo-dir"));
            const QString demoDir = (demoDirFlag >= 0 && demoDirFlag + 1 < args.size())
                ? QDir(args[demoDirFlag + 1]).absolutePath()
                : QDir(qEnvironmentVariable("MXMOTION_DEMO_DIR", QStringLiteral("C:/Users/admin/Downloads/多体演示算例"))).absolutePath();
            const bool skipDemoSuite = args.contains(QStringLiteral("--skip-demo-suite")) || !QDir(demoDir).exists();

            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, qaDir, demoDir, skipDemoSuite]() {
                if (skipDemoSuite)
                {
                    runMotionFullQaSuite(mainWindow, ribbonHost, setHideDisabledCallback, qaDir);
                    return;
                }

                // 全量测试模式下：先在独立进程跑完 F01~F69 核心套件，再在本进程按共享 STEP 分组回归全部外部演示算例，并合并报告
                QProcess coreProc;
                coreProc.setProcessChannelMode(QProcess::ForwardedChannels);
                coreProc.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--motion-full-qa-core"), qaDir});
                coreProc.waitForFinished(-1);
                const int coreExit = (coreProc.exitStatus() == QProcess::NormalExit) ? coreProc.exitCode() : 1;

                const QString demoOutDir = qaDir + QStringLiteral("/demo_examples");
                const int demoFails = runExternalDemoSuiteAudit(mainWindow, ribbonHost, setHideDisabledCallback, demoOutDir, demoDir);

                // 将外部演示算例回归报告追加合并至主报告 qa_summary.md 与 qa_results.json
                QFile demoMd(demoOutDir + QStringLiteral("/demo_examples_summary.md"));
                QFile mainMd(qaDir + QStringLiteral("/qa_summary.md"));
                if (demoMd.open(QIODevice::ReadOnly | QIODevice::Text) && mainMd.open(QIODevice::Append | QIODevice::Text))
                {
                    mainMd.write("\n");
                    mainMd.write(demoMd.readAll());
                }
                QFile demoJsonFile(demoOutDir + QStringLiteral("/demo_examples_results.json"));
                QFile mainJsonFile(qaDir + QStringLiteral("/qa_results.json"));
                if (demoJsonFile.open(QIODevice::ReadOnly) && mainJsonFile.open(QIODevice::ReadOnly))
                {
                    const QJsonObject demoObj = QJsonDocument::fromJson(demoJsonFile.readAll()).object();
                    QJsonObject mainObj = QJsonDocument::fromJson(mainJsonFile.readAll()).object();
                    demoJsonFile.close();
                    mainJsonFile.close();
                    mainObj.insert(QStringLiteral("demoExamplesSuite"), demoObj);
                    if (mainJsonFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
                        mainJsonFile.write(QJsonDocument(mainObj).toJson(QJsonDocument::Indented));
                }

                std::_Exit((coreExit == 0 && demoFails == 0) ? 0 : 1);
            });
            return;
        }

        const int recIdx = args.indexOf(QStringLiteral("--record-fourbar-demos"));
        if (recIdx >= 0)
        {
            QString recDir = (recIdx + 1 < args.size() && !args[recIdx + 1].startsWith(QLatin1String("--")))
                ? args[recIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/fourbar_demos"));
            recDir = QDir(recDir).absolutePath();
            QDir().mkpath(recDir);
            qApp->setProperty("mxmotion_silent_ui", true);
            QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, recDir]() {
                runFourBarDemoRecording(mainWindow, ribbonHost, setHideDisabledCallback, recDir);
            });
            return;
        }

        const int manualShotIdx = args.indexOf(QStringLiteral("--capture-manual-shots"));
        if (manualShotIdx >= 0)
        {
            QString shotDir = (manualShotIdx + 1 < args.size() && !args[manualShotIdx + 1].startsWith(QLatin1String("--")))
                ? args[manualShotIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../../docs/images/workflows"));
            shotDir = QDir(shotDir).absolutePath();
            QDir().mkpath(shotDir);
            qApp->setProperty("mxmotion_silent_ui", true);

            QTimer::singleShot(400, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, shotDir]() {
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);
                if (mainWindow)
                {
                    mainWindow->showNormal();
                    const qreal dpr = std::max(1.0, mainWindow->devicePixelRatioF());
                    mainWindow->move(0, 0);
                    mainWindow->resize(qRound(2560.0 / dpr), qRound(1600.0 / dpr));
                    pumpEventsMs(400);
                }

                const auto applyIsoCameraAndCleanBar = [&]() {
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            pre->SetPerspective(mxr::Perspective::ISO1);
                            pumpEventsMs(650);
                            pre->SetRotateCenterToModelCenter();
                            pre->FitView();
                            pumpEventsMs(450);
                            pre->updatePaint();
                        }
                    }
                    if (mainWindow)
                    {
                        for (auto* pb : mainWindow->findChildren<QProgressBar*>())
                        {
                            pb->setValue(0);
                            pb->hide();
                        }
                    }
                };

                const auto saveExact2560 = [&](const QString& fileName) {
                    applyIsoCameraAndCleanBar();
                    pumpEventsMs(350);
                    QImage img = captureCompositeWindow(mainWindow);
                    if (img.size() != QSize(2560, 1600))
                        img = img.scaled(2560, 1600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                    img.setDotsPerMeterX(4724);
                    img.setDotsPerMeterY(4724);
                    img.save(shotDir + QLatin1Char('/') + fileName);
                };

                auto* hub = MotionPanelHub::instance();
                auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
                const QString flexCaseJson = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
                hub->importMotionJsonInteractive(flexCaseJson);
                pumpEventsMs(700);

                // 为右侧摇杆（bodyId=4）新建第二个自动柔性体（展示自适应网格尺寸 + 默认 0 连接半径自动搜寻最近接口节点）
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                hub->openNewAutoFlex(4);
                pumpEventsMs(250);
                if (QWidget* afPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                {
                    for (auto* b : afPanel->findChildren<QPushButton*>())
                    {
                        if (b->text().trimmed() == QStringLiteral("确定"))
                        {
                            b->click();
                            break;
                        }
                    }
                }
                // 等待后台体网格剖分完成
                for (int w = 0; w < 40; ++w)
                {
                    pumpEventsMs(200);
                    auto* md = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                    auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
                    if (rec.autoFlexes.getAllIDs().size() >= 2)
                        break;
                }
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                hub->openEditAutoFlex(2);
                pumpEventsMs(400);
                saveExact2560(QStringLiteral("autoflex.png"));

                // 求解双柔性体四连杆并截取“全部柔体统一量程”双柔体云图
                MotionSolverController::instance()->startSolve(1, mainWindow);
                for (int w = 0; w < 60; ++w)
                {
                    pumpEventsMs(250);
                    if (!MotionSolverController::instance()->isBusy())
                        break;
                }
                pumpEventsMs(300);
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                hub->openAnimation(1);
                pumpEventsMs(350);
                if (QWidget* animPanel = infoWin ? infoWin->currentMainWidget() : nullptr)
                {
                    if (auto* scopeCmb = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexScope")))
                    {
                        const int unifiedIdx = scopeCmb->findData(-1);
                        scopeCmb->setCurrentIndex(unifiedIdx >= 0 ? unifiedIdx : 0);
                    }
                    if (auto* slider = animPanel->findChild<QSlider*>())
                    {
                        if (slider->maximum() >= 10)
                            slider->setValue(std::min(12, slider->maximum()));
                    }
                }
                saveExact2560(QStringLiteral("dual-flex-contour.png"));
                std::_Exit(0);
            });
            return;
        }

        const int gearShotIdx = args.indexOf(QStringLiteral("--capture-gear-rack-shot"));
        if (gearShotIdx >= 0)
        {
            QString shotDir = (gearShotIdx + 1 < args.size() && !args[gearShotIdx + 1].startsWith(QLatin1String("--")))
                ? args[gearShotIdx + 1]
                : (QCoreApplication::applicationDirPath() + QStringLiteral("/../../docs/images/workflows"));
            shotDir = QDir(shotDir).absolutePath();
            QDir().mkpath(shotDir);
            qApp->setProperty("mxmotion_silent_ui", true);

            QTimer::singleShot(400, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, shotDir]() {
                if (setHideDisabledCallback)
                    setHideDisabledCallback(false);
                if (mainWindow)
                {
                    mainWindow->showNormal();
                    const qreal dpr = std::max(1.0, mainWindow->devicePixelRatioF());
                    mainWindow->move(0, 0);
                    mainWindow->resize(qRound(2560.0 / dpr), qRound(1600.0 / dpr));
                    pumpEventsMs(400);
                }
                const auto hideBars = [&]() {
                    if (!mainWindow)
                        return;
                    for (auto* pb : mainWindow->findChildren<QProgressBar*>())
                    {
                        pb->setValue(0);
                        pb->hide();
                    }
                };
                const auto saveShot = [&](mxr::Perspective persp, const QString& outPath) {
                    if (auto* vm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                    {
                        if (auto* pre = vm->getPreRenderWidget())
                        {
                            pre->SetPerspective(persp);
                            pumpEventsMs(650);
                            pre->SetRotateCenterToModelCenter();
                            pre->FitView();
                            pumpEventsMs(400);
                            pre->updatePaint();
                        }
                    }
                    hideBars();
                    pumpEventsMs(300);
                    QImage img = captureCompositeWindow(mainWindow);
                    if (img.size() != QSize(2560, 1600))
                        img = img.scaled(2560, 1600, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
                    img.setDotsPerMeterX(4724);
                    img.setDotsPerMeterY(4724);
                    img.save(outPath);
                };

                auto* hub = MotionPanelHub::instance();
                hub->importMotionJsonInteractive(
                    QStringLiteral("E:/codex/UG/mxmotion/机电液算例/03_两级齿轮齿条_比例阀控液压马达回路/gear-rack-hydraulic-motor.motion.json"));
                pumpEventsMs(700);
                if (ribbonHost)
                    ribbonHost->switchToPage(QStringLiteral("机电液"));
                hub->openEditExtendedEntity(QStringLiteral("hydraulicComponents"), 7);
                pumpEventsMs(350);
                if (auto* infoWin = MechMainWindow::mInfoWindow::getInstance())
                {
                    infoWin->setMinimumWidth(360);
                    for (QWidget* w = infoWin->parentWidget(); w && w != mainWindow; w = w->parentWidget())
                    {
                        if (w->width() > 0 && w->width() < 360)
                            w->setMinimumWidth(360);
                    }
                    pumpEventsMs(250);
                }

                saveShot(mxr::Perspective::Front, shotDir + QStringLiteral("/servo-valve.png"));
                saveShot(mxr::Perspective::ISO1, QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/gear-rack-iso-verify.png"));

                MotionSolverController::instance()->startSolve(1, mainWindow);
                for (int w = 0; w < 80; ++w)
                {
                    pumpEventsMs(250);
                    if (!MotionSolverController::instance()->isBusy())
                        break;
                }
                pumpEventsMs(300);

                auto* md = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                auto& rec = MotionModelStore::instance().ensure(md->getModelDataID());
                const auto resPtr = rec.solvedResults.count(1) ? rec.solvedResults.at(1) : nullptr;
                QFile vf(QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/gear_rack_hyd_verify.txt"));
                if (resPtr && vf.open(QIODevice::WriteOnly | QIODevice::Text))
                {
                    QTextStream ts(&vf);
                    ts << "frames=" << resPtr->frames.size() << "\n";
                    for (const auto& ch : resPtr->channels)
                    {
                        if ((ch.sourceType == QLatin1String("hydraulicMotors") && ch.sourceId == 1) ||
                            (ch.sourceType == QLatin1String("hydraulicComponents") && ch.sourceId == 7) ||
                            (ch.sourceType == QLatin1String("hydraulicNodes") && (ch.sourceId == 6 || ch.sourceId == 7)))
                        {
                            const double v200 = (ch.values.size() > 200) ? ch.values[200] : -999.0;
                            const double v600 = (ch.values.size() > 600) ? ch.values[600] : -999.0;
                            ts << ch.sourceType << ":" << ch.sourceId << ":" << ch.variable
                               << " @0.4s=" << v200 << " @1.2s=" << v600 << "\n";
                        }
                    }
                }
                std::_Exit(0);
            });
            return;
        }

        const int flagIdx = args.indexOf(QStringLiteral("--motion-self-test"));
        if (flagIdx < 0)
            return;

        QString outDir = (flagIdx + 1 < args.size() && !args[flagIdx + 1].startsWith(QLatin1String("--")))
            ? args[flagIdx + 1]
            : (QCoreApplication::applicationDirPath() + QStringLiteral("/../WorkingDir/self_test_out"));
        outDir = QDir(outDir).absolutePath();
        QDir().mkpath(outDir);

        qApp->setProperty("mxmotion_silent_ui", true);

        QTimer::singleShot(350, mainWindow, [mainWindow, ribbonHost, setHideDisabledCallback, outDir]() {
            if (mainWindow)
            {
                mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
                mainWindow->showNormal();
                mainWindow->resize(1760, 1020);
                mainWindow->lower();
                pumpEventsMs(300);
            }
            QStringList logLines;
            int passCount = 0;
            int failCount = 0;

            auto* modalGuard = new QTimer(qApp);
            QObject::connect(modalGuard, &QTimer::timeout, qApp, [&logLines]() {
                QWidget* activeModal = QApplication::activeModalWidget();
                if (auto* fmb = qobject_cast<MechMainWindow::mFramelessMessageBox*>(activeModal))
                {
                    const QString info = QStringLiteral("[INFO] [无边框消息框自动确认] %1").arg(fmb->windowTitle());
                    logLines << info;
                    std::cout << info.toUtf8().constData() << std::endl;
                    fmb->accept();
                }
                else if (auto* mb = qobject_cast<QMessageBox*>(activeModal))
                {
                    QString cleanText = mb->text();
                    cleanText.replace(QLatin1Char('\n'), QLatin1Char(' '));
                    const QString info = QStringLiteral("[INFO] [消息弹窗自动确认] %1: %2").arg(mb->windowTitle(), cleanText);
                    logLines << info;
                    std::cout << info.toUtf8().constData() << std::endl;
                    mb->accept();
                }
            });
            modalGuard->start(120);

            auto recordCheck = [&](bool ok, const QString& section, const QString& detail) {
                const QString line = QStringLiteral("[%1] [%2] %3")
                                         .arg(ok ? QStringLiteral("PASS") : QStringLiteral("FAIL"), section, detail);
                logLines << line;
                if (ok)
                {
                    ++passCount;
                    std::cout << line.toUtf8().constData() << std::endl;
                }
                else
                {
                    ++failCount;
                    std::cerr << line.toUtf8().constData() << std::endl;
                }
            };

            const QString exeFileName = QFileInfo(QCoreApplication::applicationFilePath()).fileName();
            recordCheck(exeFileName.compare(QStringLiteral("MxMotion.exe"), Qt::CaseInsensitive) == 0,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("当前真实运行进程 = %1, 标题 = %2").arg(exeFileName, mainWindow ? mainWindow->windowTitle() : QString()));
            recordCheck(mainWindow && mainWindow->windowTitle() == QStringLiteral("MxSim.Motion V1.0"),
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("主窗口软件名称 = %1").arg(mainWindow ? mainWindow->windowTitle() : QString()));

            const QString exeDir = QCoreApplication::applicationDirPath();
            const bool fontsDeployed = QFileInfo::exists(exeDir + QStringLiteral("/SourceHanSansSC-Normal.otf"))
                && QFileInfo::exists(exeDir + QStringLiteral("/SourceHanSansSC-Regular.otf"));
            recordCheck(fontsDeployed,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("exe目录字体文件齐全 (SourceHanSansSC-Normal.otf + SourceHanSansSC-Regular.otf)"));

            const bool webEngineDeployed = QFileInfo::exists(exeDir + QStringLiteral("/QtWebEngineProcess.exe"))
                && QFileInfo::exists(exeDir + QStringLiteral("/resources/icudtl.dat"))
                && QFileInfo::exists(exeDir + QStringLiteral("/resources/qtwebengine_resources.pak"));
            recordCheck(webEngineDeployed,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("QtWebEngineProcess.exe 与 Chromium PDF 资源齐全 (启动无 PDF 缺失报错)"));

            bool helpActionBoundToMotionManual = false;
            QString resolvedHelpManualPath;
            if (ribbonHost && ribbonHost->fileMenu())
            {
                for (QAction* act : ribbonHost->fileMenu()->actions())
                {
                    if (act && act->text().trimmed() == QStringLiteral("帮助文档"))
                    {
                        resolvedHelpManualPath = act->property("mxMotionManualPath").toString();
                        helpActionBoundToMotionManual = act->property("mxMotionManualBound").toBool()
                            && resolvedHelpManualPath.contains(QStringLiteral("MxSim_Motion_操作手册"))
                            && QFileInfo::exists(resolvedHelpManualPath);
                        break;
                    }
                }
            }
            recordCheck(helpActionBoundToMotionManual,
                        QStringLiteral("0.程序与字体"),
                        QStringLiteral("左上角文件菜单“帮助文档”已绑定多体操作手册 = %1").arg(resolvedHelpManualPath));

            // =========================================================================
            // 第一项：菜单栏（完整规划版 20 页签含“航空”等 + 禁用规划功能显隐判断开关）
            // =========================================================================
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            pumpEventsMs(150);

            const QStringList expectedPlannedTabs{
                QStringLiteral("主页"), QStringLiteral("几何"), QStringLiteral("体定义"), QStringLiteral("柔性体"),
                QStringLiteral("运动副与约束"), QStringLiteral("驱动"), QStringLiteral("连接与力元"), QStringLiteral("传感与控制"),
                QStringLiteral("机电液"), QStringLiteral("求解"), QStringLiteral("运动结果"),
                QStringLiteral("航空"), QStringLiteral("车辆"), QStringLiteral("传动"), QStringLiteral("机器人"),
                QStringLiteral("振动耐久"), QStringLiteral("设计分析"), QStringLiteral("自动化"),
                QStringLiteral("显示"), QStringLiteral("选择")
            };
            const QStringList actualPlannedTabs = ribbonHost->tabTexts();
            recordCheck(actualPlannedTabs == expectedPlannedTabs,
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("默认规划版页签(%1个) = %2").arg(actualPlannedTabs.size()).arg(actualPlannedTabs.join(QStringLiteral(" | "))));

            ribbonHost->switchToPage(QStringLiteral("航空"));
            pumpEventsMs(150);
            auto* aircraftPage = ribbonHost->createRibbonPage(QStringLiteral("航空"));
            const QStringList aircraftGroups = visibleGroupTitles(aircraftPage);
            recordCheck(aircraftGroups == QStringList({QStringLiteral("起落架"), QStringLiteral("着陆与滑行"), QStringLiteral("舱门"), QStringLiteral("报告")}),
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("航空页分组 = %1").arg(aircraftGroups.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/01a_ribbon_aircraft_planned.png"));

            // 测试代码显隐判断开关：开启隐藏禁用规划功能
            if (setHideDisabledCallback)
                setHideDisabledCallback(true);
            pumpEventsMs(150);
            const QStringList activeOnlyTabs = ribbonHost->tabTexts();
            const bool hidPurePlannedTabs = !activeOnlyTabs.contains(QStringLiteral("航空"))
                && !activeOnlyTabs.contains(QStringLiteral("车辆"))
                && !activeOnlyTabs.contains(QStringLiteral("机器人"))
                && !activeOnlyTabs.contains(QStringLiteral("振动耐久"))
                && !activeOnlyTabs.contains(QStringLiteral("设计分析"))
                && !activeOnlyTabs.contains(QStringLiteral("自动化"))
                && activeOnlyTabs.contains(QStringLiteral("体定义"))
                && activeOnlyTabs.contains(QStringLiteral("柔性体"))
                && activeOnlyTabs.contains(QStringLiteral("机电液"));
            recordCheck(hidPurePlannedTabs,
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("开启隐藏禁用规划功能后页签(%1个) = %2").arg(activeOnlyTabs.size()).arg(activeOnlyTabs.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/01b_ribbon_hide_disabled.png"));

            // 恢复默认完整规划形态
            if (setHideDisabledCallback)
                setHideDisabledCallback(false);
            ribbonHost->switchToPage(QStringLiteral("主页"));
            pumpEventsMs(150);

            const QStringList homeFileBtns = visibleButtonTexts(ribbonHost->homeGroup(0));
            const QStringList dispGroups = visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("显示")));
            const QStringList selGroups = visibleGroupTitles(ribbonHost->createRibbonPage(QStringLiteral("选择")));
            recordCheck(homeFileBtns.contains(QStringLiteral("导入运动数据"))
                            && homeFileBtns.contains(QStringLiteral("导出运动数据"))
                            && !homeFileBtns.contains(QStringLiteral("导入计算模型"))
                            && dispGroups == QStringList({QStringLiteral("视图"), QStringLiteral("模型")})
                            && selGroups == QStringList({QStringLiteral("扩展"), QStringLiteral("特征"), QStringLiteral("位置尺寸"), QStringLiteral("转换"), QStringLiteral("批量操作")}),
                        QStringLiteral("1.菜单栏"),
                        QStringLiteral("主页/显示/选择多体化精简无结构网格残留"));

            // =========================================================================
            // 第二项：模型树（单根多体动力学-N、仅保留部件+多体分类、新建与清空）
            // =========================================================================
            auto* treeView = MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
            auto* proxy = treeView ? treeView->model() : nullptr;
            const QStringList expectedTreeGroups{
                QStringLiteral("部件"), QStringLiteral("运动体"), QStringLiteral("柔性体"), QStringLiteral("运动副"),
                QStringLiteral("耦合副"), QStringLiteral("驱动"), QStringLiteral("弹簧"), QStringLiteral("力元"),
                QStringLiteral("传感器"), QStringLiteral("控制器"), QStringLiteral("标记点"), QStringLiteral("接触"),
                QStringLiteral("控制输入"), QStringLiteral("求解方案")
            };
            const QModelIndex root0 = proxy ? proxy->index(0, 0, QModelIndex()) : QModelIndex();
            const QString root0Title = root0.data(Qt::DisplayRole).toString();
            const QStringList groups0 = proxyChildrenTexts(proxy, root0);
            recordCheck(root0Title == QStringLiteral("多体动力学-1") && groups0 == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("初始单根 = %1, 一级分组 = %2").arg(root0Title, groups0.join(QStringLiteral(" | "))));
            mainWindow->grab().save(outDir + QStringLiteral("/02_model_tree.png"));

            MechMainWindow::mViewTreeFunction::newViewportModel();
            treeView->addModelBrowserTree();
            pumpEventsMs(180);
            const QModelIndex root1 = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
            const QString root1Title = root1.data(Qt::DisplayRole).toString();
            const QStringList groups1 = proxyChildrenTexts(proxy, root1);
            recordCheck(root1Title == QStringLiteral("多体动力学-2") && groups1 == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("新建模型根 = %1, 分组数 = %2").arg(root1Title).arg(groups1.size()));

            treeView->clearCurrentModelData();
            pumpEventsMs(180);
            const QModelIndex clearedRoot = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
            recordCheck(clearedRoot.data(Qt::DisplayRole).toString() == QStringLiteral("多体动力学-2")
                            && proxyChildrenTexts(proxy, clearedRoot) == expectedTreeGroups,
                        QStringLiteral("2.模型树"),
                        QStringLiteral("清空模型后保持多体动力学-2与14个干净分组"));

            // =========================================================================
            // 第三项：若干多体参数面板（体、运动副、齿轮耦合副、驱动、弹簧、接触、控制、机电液原理图、求解方案）
            // =========================================================================
            auto* hub = MotionPanelHub::instance();
            auto* infoWin = MechMainWindow::mInfoWindow::getInstance();
            int mountedPanelsOk = 0;
            const auto checkPanelMount = [&](const QString& label, std::function<void()> opener, const QString& shotFile = {}) {
                opener();
                pumpEventsMs(120);
                QWidget* cur = infoWin ? infoWin->currentMainWidget() : nullptr;
                if (cur && cur->isVisible())
                    ++mountedPanelsOk;
                else
                    logLines << QStringLiteral("  [WARN] 面板未正常挂载: %1").arg(label);
                if (!shotFile.isEmpty())
                    mainWindow->grab().save(outDir + QLatin1Char('/') + shotFile);
            };

            checkPanelMount(QStringLiteral("运动体面板"), [hub] { hub->openNewBody(); });
            checkPanelMount(QStringLiteral("旋转副面板"), [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); }, QStringLiteral("03a_panel_joint.png"));
            checkPanelMount(QStringLiteral("齿轮耦合副面板"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
            checkPanelMount(QStringLiteral("关节速度驱动面板"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
            checkPanelMount(QStringLiteral("六自由度体驱动面板"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
            checkPanelMount(QStringLiteral("体点弹簧面板"), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
            checkPanelMount(QStringLiteral("矢量力面板"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
            checkPanelMount(QStringLiteral("三维接触面板"), [hub] { hub->openNewContact(); });
            checkPanelMount(QStringLiteral("传感器面板"), [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); });
            checkPanelMount(QStringLiteral("PID控制器面板"), [hub] { hub->openNewController(); });
            checkPanelMount(QStringLiteral("液压缸面板"), [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
            checkPanelMount(QStringLiteral("求解方案面板"), [hub] { hub->openNewScenario(); });

            hub->showMultiphysicsSchematic(false);
            pumpEventsMs(180);
            const bool schemVisible = hub->activeSchematicDialog() && hub->activeSchematicDialog()->isVisible();
            bool schemQuickCreateAndDragOk = false;
            if (schemVisible)
            {
                auto* schemDlg = hub->activeSchematicDialog();
                auto* mdSchem = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
                const int midSchem = mdSchem->getModelDataID();
                auto& recSchem = MotionModelStore::instance().ensure(midSchem);
                const size_t bodiesBeforeDrag = recSchem.bodies.getAllIDs().size();
                const size_t jointsBeforeDrag = recSchem.joints.getAllIDs().size();
                const size_t drivesBeforeDrag = recSchem.drives.getAllIDs().size();
                const size_t scensBeforeDrag  = recSchem.scenarios.getAllIDs().size();

                // 1) 在原理图工具栏点击“+ 油箱”与“+ 液压泵”，验证二维图与模型树均正常显示且不清空已有模型
                if (auto* addTankBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddTankBtn")))
                    addTankBtn->click();
                pumpEventsMs(100);
                if (auto* addPumpBtn = schemDlg->findChild<QPushButton*>(QStringLiteral("schemAddPumpBtn")))
                    addPumpBtn->click();
                pumpEventsMs(120);

                const auto nodesAfterAdd = recSchem.extDoc.collection(QStringLiteral("hydraulicNodes"));
                const auto compsAfterAdd = recSchem.extDoc.collection(QStringLiteral("hydraulicComponents"));
                const int tankId = nodesAfterAdd.isEmpty() ? -1 : nodesAfterAdd.last().toObject().value("id").toInt(-1);
                const int pumpId = compsAfterAdd.isEmpty() ? -1 : compsAfterAdd.last().toObject().value("id").toInt(-1);
                const double pumpX0 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemX").toDouble(0.0);
                const double pumpY0 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemY").toDouble(0.0);

                // 2) 在原理图画布中真实拖拽刚刚创建的液压泵卡片，验证坐标写回且绝不清空模型树与原有刚体/运动副/方案
                bool dragMoved = false;
                if (auto* schemView = schemDlg->findChild<QGraphicsView*>(QStringLiteral("multiphysicsSchematicView")))
                {
                    if (schemView->scene() && schemView->viewport() && pumpId >= 0)
                    {
                        const QPoint vpStart = schemView->mapFromScene(QPointF(pumpX0, pumpY0));
                        const QPoint vpEnd = vpStart + QPoint(96, 48);
                        QMouseEvent pressEv(QEvent::MouseButtonPress, vpStart, schemView->viewport()->mapToGlobal(vpStart),
                                            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &pressEv);
                        pumpEventsMs(30);
                        QMouseEvent moveEv(QEvent::MouseMove, vpEnd, schemView->viewport()->mapToGlobal(vpEnd),
                                           Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &moveEv);
                        pumpEventsMs(30);
                        QMouseEvent relEv(QEvent::MouseButtonRelease, vpEnd, schemView->viewport()->mapToGlobal(vpEnd),
                                          Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                        QCoreApplication::sendEvent(schemView->viewport(), &relEv);
                        pumpEventsMs(100);

                        const double pumpX1 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemX").toDouble(0.0);
                        const double pumpY1 = recSchem.extDoc.entity(QStringLiteral("hydraulicComponents"), pumpId).value("schemY").toDouble(0.0);
                        dragMoved = (std::hypot(pumpX1 - pumpX0, pumpY1 - pumpY0) > 20.0);
                    }
                }

                // 3) 校验数据层与模型树节点全部完好保留（含运动体、运动副、求解方案、油箱节点、液压泵元件）
                bool treeIntact = false;
                auto* proxySchem = treeView ? qobject_cast<MechPreData::mTreeProxyModel*>(treeView->model()) : nullptr;
                auto* srcTreeSchem = proxySchem ? qobject_cast<MechPreData::mTreeModel*>(proxySchem->sourceModel())
                                                : (treeView ? qobject_cast<MechPreData::mTreeModel*>(treeView->model()) : nullptr);
                if (srcTreeSchem && tankId >= 0 && pumpId >= 0 && !recSchem.bodies.getAllIDs().empty())
                {
                    mItemKey bodyKey;
                    bodyKey._modelID = midSchem;
                    bodyKey._treeType = MxFunctions::Motion_MovingBodyChildItem;
                    bodyKey._phyID = recSchem.bodies.getAllIDs().front();

                    mItemKey tankKey;
                    tankKey._modelID = midSchem;
                    tankKey._treeType = 20015; // ExtTree_HydNodeChild
                    tankKey._phyID = tankId;

                    mItemKey pumpKey;
                    pumpKey._modelID = midSchem;
                    pumpKey._treeType = 20017; // ExtTree_HydCompChild
                    pumpKey._phyID = pumpId;
                    treeIntact = (srcTreeSchem->treeItemFromKey(bodyKey) != nullptr)
                              && (srcTreeSchem->treeItemFromKey(tankKey) != nullptr)
                              && (srcTreeSchem->treeItemFromKey(pumpKey) != nullptr);
                }

                schemQuickCreateAndDragOk = (tankId >= 0 && pumpId >= 0 && dragMoved && treeIntact
                                             && recSchem.bodies.getAllIDs().size() == bodiesBeforeDrag
                                             && recSchem.joints.getAllIDs().size() == jointsBeforeDrag
                                             && recSchem.drives.getAllIDs().size() == drivesBeforeDrag
                                             && recSchem.scenarios.getAllIDs().size() == scensBeforeDrag);

                schemDlg->grab().save(outDir + QStringLiteral("/03b_multiphysics_schematic.png"));
                schemDlg->close();
            }
            hub->uneditAll(false);
            pumpEventsMs(80);

            recordCheck(mountedPanelsOk == 12 && schemVisible && schemQuickCreateAndDragOk,
                        QStringLiteral("3.多体参数面板"),
                        QStringLiteral("已逐一打开并核验 %1/12 类参数面板 + 二维机电液回路原理图(可见=%2, 快捷新增与拖拽保树=%3)")
                            .arg(mountedPanelsOk).arg(schemVisible).arg(schemQuickCreateAndDragOk));

            // =========================================================================
            // 第四项：导入导出 JSON 功能（真实 CAD + 刚柔四杆 .motion.json 导入 -> 导出 -> 清空重导往返核验）
            // =========================================================================
            treeView->clearCurrentModelData();
            pumpEventsMs(150);

            const QString flexCaseJson = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/闭环四杆_原始CAD短算/fourbar-flex.motion.json");
            hub->importMotionJsonInteractive(flexCaseJson);
            pumpEventsMs(600);

            auto* md1 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
            auto& rec1 = MotionModelStore::instance().ensure(md1->getModelDataID());
            const size_t origBodies = rec1.bodies.getAllIDs().size();
            const size_t origJoints = rec1.joints.getAllIDs().size();
            const size_t origDrives = rec1.drives.getAllIDs().size();
            const size_t origFlex   = rec1.autoFlexes.getAllIDs().size();
            const size_t origScens  = rec1.scenarios.getAllIDs().size();

            // 导出 JSON（自动拷贝关联 STEP 到同一目录）并做完整清空重导往返测试
            const QString roundtripDir = outDir + QStringLiteral("/json_roundtrip");
            QDir(roundtripDir).removeRecursively();
            QDir().mkpath(roundtripDir);
            const QString exportedJson = roundtripDir + QStringLiteral("/roundtrip_fourbar.motion.json");
            hub->exportMotionJsonInteractive(exportedJson);
            pumpEventsMs(150);

            const bool jsonFileWritten = QFileInfo::exists(exportedJson) && QFileInfo(exportedJson).size() > 512;

            treeView->clearCurrentModelData();
            pumpEventsMs(150);
            hub->importMotionJsonInteractive(exportedJson);
            pumpEventsMs(600);

            auto* md2 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel()->getModelData();
            auto& rec2 = MotionModelStore::instance().ensure(md2->getModelDataID());
            const QStringList postClearTabs = ribbonHost->tabTexts();
            const bool roundtripMatch = jsonFileWritten
                && origBodies >= 4
                && rec2.bodies.getAllIDs().size() == origBodies
                && rec2.joints.getAllIDs().size() == origJoints
                && rec2.drives.getAllIDs().size() == origDrives
                && rec2.autoFlexes.getAllIDs().size() == origFlex
                && rec2.scenarios.getAllIDs().size() == origScens
                && postClearTabs.contains(QStringLiteral("体定义"))
                && !postClearTabs.contains(QStringLiteral("云图"));
            recordCheck(roundtripMatch,
                        QStringLiteral("4.导入导出JSON"),
                        QStringLiteral("往返一致性: bodies=%1/%2, joints=%3/%4, drives=%5/%6, autoFlex=%7/%8, scenarios=%9/%10")
                            .arg(rec2.bodies.getAllIDs().size()).arg(origBodies)
                            .arg(rec2.joints.getAllIDs().size()).arg(origJoints)
                            .arg(rec2.drives.getAllIDs().size()).arg(origDrives)
                            .arg(rec2.autoFlexes.getAllIDs().size()).arg(origFlex)
                            .arg(rec2.scenarios.getAllIDs().size()).arg(origScens));
            mainWindow->grab().save(outDir + QStringLiteral("/04_json_roundtrip.png"));

            // =========================================================================
            // 第六项（前置核验）：自动柔性体面板与真实模态检查器
            // =========================================================================
            const auto autoFlexIds = rec2.autoFlexes.getAllIDs();
            const int autoFlexId = autoFlexIds.empty() ? -1 : autoFlexIds.front();
            bool autoFlexPanelOk = false;
            bool modeInspectorOk = false;
            if (autoFlexId >= 0)
            {
                hub->openEditAutoFlex(autoFlexId);
                pumpEventsMs(200);
                QWidget* afPanel = infoWin->currentMainWidget();
                autoFlexPanelOk = (afPanel != nullptr && afPanel->isVisible());
                mainWindow->grab().save(outDir + QStringLiteral("/06a_autoflex_panel.png"));

                inspectAutoFlexModesInteractive(mainWindow, autoFlexId);
                pumpEventsMs(350);
                for (QWidget* w : QApplication::topLevelWidgets())
                {
                    if (auto* dlg = qobject_cast<QDialog*>(w))
                    {
                        if (dlg->isVisible() && dlg->windowTitle().contains(QStringLiteral("模态")))
                        {
                            modeInspectorOk = !rec2.inspectedModes[autoFlexId].modalBasis.frequenciesHz.empty();
                            dlg->grab().save(outDir + QStringLiteral("/06b_autoflex_mode_inspector.png"));
                            dlg->close();
                            break;
                        }
                    }
                }
                pumpEventsMs(100);
            }
            recordCheck(autoFlexPanelOk && modeInspectorOk,
                        QStringLiteral("6.自动柔性体功能"),
                        QStringLiteral("自动柔性体参数面板=%1, 真实模态振型检查器=%2 (阶数=%3)")
                            .arg(autoFlexPanelOk)
                            .arg(modeInspectorOk)
                            .arg(autoFlexId >= 0 ? rec2.inspectedModes[autoFlexId].modalBasis.frequenciesHz.size() : 0));

            // =========================================================================
            // 第五项：刚柔耦合求解与动画播放功能（重点核验柔性体弹性变形云图与多帧真实运动渲染）
            // =========================================================================
            const auto scenIds = rec2.scenarios.getAllIDs();
            const int scenId = scenIds.empty() ? -1 : scenIds.front();
            bool rigidFlexSolveOk = false;
            bool rigidFlexAnimOk = false;
            int totalFrames = 0;
            double maxElasticMm = 0.0;
            qint64 glDiffPixels = 0;

            if (scenId >= 0)
            {
                MotionSolverController::instance()->startSolve(scenId, mainWindow);
                QElapsedTimer solveWait;
                solveWait.start();
                while (MotionSolverController::instance()->isBusy() && solveWait.elapsed() < 90000)
                {
                    pumpEventsMs(200);
                }
                pumpEventsMs(300);

                auto* scen = rec2.scenarios.getData(scenId);
                auto* resData = scen ? scen->getResult() : nullptr;
                if (resData && resData->getFrameCount() >= 2 && !resData->m_flexBodies.isEmpty())
                {
                    rigidFlexSolveOk = true;
                    totalFrames = resData->getFrameCount();
                    const auto& fb = resData->m_flexBodies.front();
                    double maxModalAmp = 0.0;
                    const int mTotal = 6 * fb.m_nInterfaces + fb.m_nModes;
                    const int nCoords = fb.m_nodeX0.size();
                    const int nNodes = nCoords / 3;
                    const bool canExpandPsi = (mTotal > 0 && fb.m_nModes > 0 && nCoords >= 3 && fb.m_psi.size() == nCoords * mTotal);
                    const bool hasRefPose0 = (fb.m_interfacePose0.size() >= 7);
                    const QVector3D bodyPos0 = hasRefPose0
                        ? QVector3D(fb.m_interfacePose0[0], fb.m_interfacePose0[1], fb.m_interfacePose0[2])
                        : QVector3D();
                    const QQuaternion bodyQuat0 = hasRefPose0
                        ? QQuaternion(fb.m_interfacePose0[3], fb.m_interfacePose0[4], fb.m_interfacePose0[5], fb.m_interfacePose0[6])
                        : QQuaternion();
                    for (const auto& ff : fb.m_frames)
                    {
                        for (double qv : ff.m_modalQ)
                            maxModalAmp = std::max(maxModalAmp, std::abs(qv));
                        if (canExpandPsi && ff.m_modalQ.size() == fb.m_nModes)
                        {
                            for (int ni = 0; ni < nNodes; ++ni)
                            {
                                double ux = 0.0, uy = 0.0, uz = 0.0;
                                const int baseX = (3 * ni + 0) * mTotal + 6 * fb.m_nInterfaces;
                                const int baseY = (3 * ni + 1) * mTotal + 6 * fb.m_nInterfaces;
                                const int baseZ = (3 * ni + 2) * mTotal + 6 * fb.m_nInterfaces;
                                for (int m = 0; m < fb.m_nModes; ++m)
                                {
                                    const double qm = ff.m_modalQ[m];
                                    ux += fb.m_psi[baseX + m] * qm;
                                    uy += fb.m_psi[baseY + m] * qm;
                                    uz += fb.m_psi[baseZ + m] * qm;
                                }
                                maxElasticMm = std::max(maxElasticMm, std::sqrt(ux * ux + uy * uy + uz * uz));
                            }
                        }
                        else if (hasRefPose0 && ff.m_interfacePose.size() >= 7 && ff.m_nodePositions.size() == nCoords)
                        {
                            const QVector3D bodyPosT(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                            const QQuaternion bodyQuatT(ff.m_interfacePose[3], ff.m_interfacePose[4], ff.m_interfacePose[5], ff.m_interfacePose[6]);
                            const QQuaternion dq = bodyQuatT * bodyQuat0.conjugated();
                            for (int ni = 0; ni < nNodes; ++ni)
                            {
                                const QVector3D x0(fb.m_nodeX0[3 * ni], fb.m_nodeX0[3 * ni + 1], fb.m_nodeX0[3 * ni + 2]);
                                const QVector3D xt(ff.m_nodePositions[3 * ni], ff.m_nodePositions[3 * ni + 1], ff.m_nodePositions[3 * ni + 2]);
                                const QVector3D rigid = dq.rotatedVector(x0 - bodyPos0) + bodyPosT;
                                maxElasticMm = std::max(maxElasticMm, static_cast<double>((xt - rigid).length()));
                            }
                        }
                    }
                    if (maxElasticMm <= 0.0)
                        maxElasticMm = maxModalAmp;

                    ribbonHost->switchToPage(QStringLiteral("运动结果"));
                    hub->openAnimation(scenId);
                    pumpEventsMs(250);
                    auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget());
                    if (animPanel)
                    {
                        auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour"));
                        auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale"));
                        const bool animDefaultsOk = (contourCombo && contourCombo->currentIndex() == 1)
                                                 && (adaptiveChk && adaptiveChk->isChecked());
                        animPanel->setCurrentTime(resData->m_frames.front().m_time);
                        pumpEventsMs(250);
                        const QImage fb0 = captureActiveOpenGLFramebuffer();
                        fb0.save(outDir + QStringLiteral("/05a_rigid_flex_gl_frame0.png"));
                        mainWindow->grab().save(outDir + QStringLiteral("/05a_rigid_flex_window_frame0.png"));

                        // 真实点击“播放”按钮运行一段定时器动画，再定格到中后段变形显著帧对比像素
                        QPushButton* playBtn = nullptr;
                        QPushButton* pauseBtn = nullptr;
                        for (auto* b : animPanel->findChildren<QPushButton*>())
                        {
                            if (b->text().trimmed() == QStringLiteral("播放")) playBtn = b;
                            else if (b->text().trimmed() == QStringLiteral("暂停")) pauseBtn = b;
                        }
                        if (playBtn && playBtn->isEnabled())
                        {
                            playBtn->click();
                            pumpEventsMs(450);
                            if (pauseBtn && pauseBtn->isEnabled())
                                pauseBtn->click();
                        }

                        const int targetFrame = std::max(1, (totalFrames * 2) / 3);
                        animPanel->setCurrentTime(resData->m_frames[targetFrame].m_time);
                        pumpEventsMs(250);
                        const QImage fbMid = captureActiveOpenGLFramebuffer();
                        fbMid.save(outDir + QStringLiteral("/05b_rigid_flex_gl_deformed.png"));
                        mainWindow->grab().save(outDir + QStringLiteral("/05b_rigid_flex_window_deformed.png"));

                        glDiffPixels = countDiffPixels(fb0, fbMid);
                        rigidFlexAnimOk = (!fb0.isNull() && !fbMid.isNull() && glDiffPixels > 500 && maxElasticMm > 0.0 && animDefaultsOk);

                        hub->uneditAll(false);
                        pumpEventsMs(120);
                    }
                }
            }
            const int flexBodyCount = (scenId >= 0 && rec2.scenarios.getData(scenId) && rec2.scenarios.getData(scenId)->getResult())
                ? rec2.scenarios.getData(scenId)->getResult()->m_flexBodies.size()
                : 0;
            recordCheck(rigidFlexSolveOk && rigidFlexAnimOk,
                        QStringLiteral("5.动画播放(刚柔耦合)"),
                        QStringLiteral("刚柔耦合帧数=%1, 柔体数=%2, 弹性变形最大幅值=%3 mm, OpenGL帧间变化像素=%4")
                            .arg(totalFrames)
                            .arg(flexBodyCount)
                            .arg(maxElasticMm, 0, 'g', 5)
                            .arg(glDiffPixels));

            // =========================================================================
            // 第七项：导出 MNF 功能（面板点击“导出mnf”调用 bin/mxlibi/MxSim.exe 生成真实 .mnf）
            // =========================================================================
            const QString workDir = MAppConfiguration::mAppConfiguration::getInstance()->_workingDir;
            QDir().mkpath(workDir);
            for (const QFileInfo& oldMnf : QDir(workDir).entryInfoList({QStringLiteral("*.mnf")}, QDir::Files))
                QFile::remove(oldMnf.absoluteFilePath());

            QString generatedMnf;
            if (autoFlexId >= 0)
            {
                hub->openEditAutoFlex(autoFlexId);
                pumpEventsMs(200);
                QWidget* afPanel = infoWin->currentMainWidget();
                QPushButton* exportMnfBtn = nullptr;
                if (afPanel)
                {
                    for (auto* b : afPanel->findChildren<QPushButton*>())
                    {
                        if (b && b->text().contains(QStringLiteral("MNF"), Qt::CaseInsensitive))
                        {
                            exportMnfBtn = b;
                            break;
                        }
                    }
                }
                if (exportMnfBtn)
                {
                    exportMnfBtn->click();
                    QElapsedTimer waitMnf;
                    waitMnf.start();
                    while (waitMnf.elapsed() < 60000)
                    {
                        pumpEventsMs(200);
                        const auto mnfEntries = QDir(workDir).entryInfoList({QStringLiteral("*.mnf")}, QDir::Files, QDir::Time);
                        if (!mnfEntries.isEmpty() && mnfEntries.first().size() > 1024)
                        {
                            bool procRunning = false;
                            for (auto* p : afPanel->findChildren<QProcess*>())
                            {
                                if (p && p->state() != QProcess::NotRunning)
                                    procRunning = true;
                            }
                            if (!procRunning)
                            {
                                generatedMnf = mnfEntries.first().absoluteFilePath();
                                break;
                            }
                        }
                    }
                    pumpEventsMs(220);
                }
                mainWindow->grab().save(outDir + QStringLiteral("/07_export_mnf_done.png"));
            }
            recordCheck(!generatedMnf.isEmpty() && QFileInfo(generatedMnf).size() > 10000,
                        QStringLiteral("7.导出MNF功能"),
                        QStringLiteral("MxSim.exe 模态缩聚生成 MNF = %1 (%2 bytes)")
                            .arg(generatedMnf)
                            .arg(generatedMnf.isEmpty() ? 0 : QFileInfo(generatedMnf).size()));

            // =========================================================================
            // 第八项：导入 MNF 功能（打开 MNF 振型检查器 -> 绑定接口转动副 -> 挂入模型树“柔性体”与编辑面板）
            // =========================================================================
            bool mnfImportedAndBound = false;
            MotionOcc::RigidFlexResult mnfPreview;
            QString mnfErr;
            if (!generatedMnf.isEmpty() && MotionOcc::readMnfModePreview(generatedMnf, mnfPreview, mnfErr))
            {
                hub->importMnf(generatedMnf);
                pumpEventsMs(250);

                QDialog* inspectorDlg = nullptr;
                for (QWidget* w : QApplication::topLevelWidgets())
                {
                    if (auto* d = qobject_cast<QDialog*>(w))
                    {
                        if (d->isVisible() && d->windowTitle().contains(QStringLiteral("MNF 振型检查器")))
                        {
                            inspectorDlg = d;
                            break;
                        }
                    }
                }
                if (inspectorDlg)
                {
                    inspectorDlg->grab().save(outDir + QStringLiteral("/08a_import_mnf_inspector.png"));
                    QPushButton* bindBtn = nullptr;
                    for (auto* b : inspectorDlg->findChildren<QPushButton*>())
                    {
                        if (b && b->text().contains(QStringLiteral("绑定")))
                        {
                            bindBtn = b;
                            break;
                        }
                    }
                    if (bindBtn)
                    {
                        // 模态绑定对话框弹出后自动选择“上跨柔性连杆”、截图并确认提交
                        QTimer::singleShot(180, mainWindow, [outDir]() {
                            for (QWidget* tw : QApplication::topLevelWidgets())
                            {
                                if (auto* modalDlg = qobject_cast<QDialog*>(tw))
                                {
                                    if (modalDlg->isVisible() && modalDlg->windowTitle().contains(QStringLiteral("绑定 MNF")))
                                    {
                                        for (auto* cb : modalDlg->findChildren<QComboBox*>())
                                        {
                                            for (int i = 0; i < cb->count(); ++i)
                                            {
                                                if (cb->itemText(i).contains(QStringLiteral("连杆")))
                                                {
                                                    cb->setCurrentIndex(i);
                                                    break;
                                                }
                                            }
                                            break;
                                        }
                                        pumpEventsMs(120);
                                        modalDlg->grab().save(outDir + QStringLiteral("/08b_import_mnf_bind_dialog.png"));
                                        if (auto* box = modalDlg->findChild<QDialogButtonBox*>())
                                        {
                                            if (auto* okBtn = box->button(QDialogButtonBox::Ok))
                                                okBtn->click();
                                        }
                                        break;
                                    }
                                }
                            }
                        });
                        bindBtn->click();
                        pumpEventsMs(250);
                    }
                    inspectorDlg->close();
                    pumpEventsMs(150);
                }

                const QJsonArray importedMnfArr = rec2.extDoc.collection(QStringLiteral("importedMnfBodies"));
                if (!importedMnfArr.isEmpty())
                {
                    const QJsonObject mnfObj = importedMnfArr.first().toObject();
                    const int mnfEntityId = mnfObj.value(QStringLiteral("id")).toInt(-1);
                    const int boundJointCount = mnfObj.value(QStringLiteral("jointBindings")).toObject().size();
                    ribbonHost->switchToPage(QStringLiteral("柔性体"));
                    hub->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), mnfEntityId);
                    pumpEventsMs(200);
                    mainWindow->grab().save(outDir + QStringLiteral("/08c_import_mnf_tree_and_panel.png"));
                    mnfImportedAndBound = (mnfEntityId >= 0 && boundJointCount >= 2 && infoWin->currentMainWidget() != nullptr);
                }
            }
            recordCheck(mnfImportedAndBound && !mnfPreview.referenceNodes.empty() && !mnfPreview.modalBasis.frequenciesHz.empty(),
                        QStringLiteral("8.导入MNF功能"),
                        QStringLiteral("MNF 导入并完成转动副接口绑定: nodes=%1, modes=%2, tris=%3, f1=%4 Hz")
                            .arg(mnfPreview.referenceNodes.size() / 3)
                            .arg(mnfPreview.modalBasis.frequenciesHz.size())
                            .arg(mnfPreview.surfaceTriangles.size() / 3)
                            .arg(mnfPreview.modalBasis.frequenciesHz.empty() ? 0.0 : mnfPreview.modalBasis.frequenciesHz.front()));

            // =========================================================================
            // 第九项：用户手测交互回归（STEP导入 -> 一键建运动体 -> 点击运动体三维部件高亮 -> 建运动副选体不白屏 -> 二次点进运动副及父节点3D符号渲染）
            // =========================================================================
            {
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                auto* vm9 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md9 = vm9 ? vm9->getModelData() : nullptr;
                auto* pre9 = vm9 ? vm9->getPreRenderWidget() : nullptr;
                const QString stepPath9 = QStringLiteral("E:/codex/UG/mxmotion/刚柔算例/回转机械臂刚柔联动/rotary-arm.step");

                bool stepImported9 = false;
                if (md9 && md9->getGeoManager() && QFileInfo::exists(stepPath9))
                {
                    md9->getGeoManager()->slotImportGeoFiles(stepPath9);
                    for (int waitIter = 0; waitIter < 120; ++waitIter)
                    {
                        pumpEventsMs(50);
                        if (md9->getMeshData() && md9->getMeshData()->getAllPartNames().size() >= 2)
                        {
                            stepImported9 = true;
                            break;
                        }
                    }
                    pumpEventsMs(250);
                    if (pre9)
                        pre9->FitView();
                    pumpEventsMs(150);
                }

                // 一键创建运动体
                hub->createBodiesOneKey(false);
                pumpEventsMs(250);

                const QModelIndex root9 = proxy->index(proxy->rowCount(QModelIndex()) - 1, 0, QModelIndex());
                auto findGroupIdx = [&](const QString& groupTitle) -> QModelIndex {
                    const int n = proxy->rowCount(root9);
                    for (int i = 0; i < n; ++i)
                    {
                        const QModelIndex idx = proxy->index(i, 0, root9);
                        if (idx.data(Qt::DisplayRole).toString() == groupTitle)
                            return idx;
                    }
                    return QModelIndex();
                };
                auto clickTreeIdx = [&](const QModelIndex& idx) {
                    if (!idx.isValid() || !treeView->selectionModel())
                        return;
                    if (idx.parent().isValid())
                        treeView->expand(idx.parent());
                    treeView->scrollTo(idx, QAbstractItemView::PositionAtCenter);
                    treeView->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
                    treeView->selectionModel()->select(idx, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                    pumpEventsMs(250);
                };

                const QModelIndex bodyGroupIdx = findGroupIdx(QStringLiteral("运动体"));
                const QModelIndex jointGroupIdx = findGroupIdx(QStringLiteral("运动副"));
                const int bodyCount9 = proxy->rowCount(bodyGroupIdx);

                // 9a) 先点击“运动体”父节点清空高亮截基准图，再点击第一个运动体子节点验证部件列表与三维视口高亮
                clickTreeIdx(bodyGroupIdx);
                const QImage imgBodyUnselected = captureActiveOpenGLFramebuffer();

                const QModelIndex body0Idx = proxy->index(0, 0, bodyGroupIdx);
                clickTreeIdx(body0Idx);
                const QImage imgBodySelected = captureActiveOpenGLFramebuffer();
                mainWindow->grab().save(outDir + QStringLiteral("/09a_body_part_highlighted.png"));

                int assignedListCount = 0;
                if (QWidget* w = infoWin->currentMainWidget())
                {
                    if (auto* lw = w->findChild<QListWidget*>())
                        assignedListCount = lw->count();
                }
                const std::vector<int> selectedPartIds9 = pre9 ? MechPreData::getPreWidgetSelectPartID(pre9) : std::vector<int>{};
                const qint64 bodyHighlightDiff = countDiffPixels(imgBodySelected, imgBodyUnselected);
                recordCheck(stepImported9 && bodyCount9 >= 2 && assignedListCount >= 1
                                && !selectedPartIds9.empty() && bodyHighlightDiff > 200,
                            QStringLiteral("9.手测回归-运动体高亮"),
                            QStringLiteral("STEP一键建体=%1个, 列表部件数=%2, 视口高亮部件数=%3, 高亮像素差=%4")
                                .arg(bodyCount9)
                                .arg(assignedListCount)
                                .arg(selectedPartIds9.size())
                                .arg(bodyHighlightDiff));

                // 9b) 新建旋转副 -> 选择第一个运动体与第二个运动体 -> 验证参数面板始终挂载可见不白屏
                ribbonHost->switchToPage(QStringLiteral("运动副与约束"));
                hub->openNewJoint(MxFunctions::JointType::Revolute);
                pumpEventsMs(220);

                QWidget* jointPanelWidget = infoWin->currentMainWidget();
                QList<QComboBox*> jointCombos = jointPanelWidget ? jointPanelWidget->findChildren<QComboBox*>() : QList<QComboBox*>{};
                // mMotionJointPanel 中第0个下拉框为运动副类型，第1个为动作体(1)，第2个为基本体(2)
                QComboBox* actionCombo = (jointCombos.size() >= 3) ? jointCombos[1] : nullptr;
                QComboBox* baseCombo = (jointCombos.size() >= 3) ? jointCombos[2] : nullptr;
                const int actionComboCount = actionCombo ? actionCombo->count() : 0;
                if (actionCombo && actionCombo->count() >= 2)
                    actionCombo->setCurrentIndex(1);
                pumpEventsMs(250);
                const bool panelAliveAfterFirstBody = (infoWin->currentMainWidget() == jointPanelWidget
                                                       && jointPanelWidget != nullptr
                                                       && jointPanelWidget->isVisible());

                if (baseCombo && baseCombo->count() >= 3)
                    baseCombo->setCurrentIndex(2);
                pumpEventsMs(250);
                const bool panelAliveAfterSecondBody = (infoWin->currentMainWidget() == jointPanelWidget
                                                        && jointPanelWidget != nullptr
                                                        && jointPanelWidget->isVisible());
                mainWindow->grab().save(outDir + QStringLiteral("/09b_joint_panel_after_select_body.png"));

                recordCheck(actionComboCount >= 3 && panelAliveAfterFirstBody && panelAliveAfterSecondBody,
                            QStringLiteral("9.手测回归-运动副选体不白屏"),
                            QStringLiteral("运动体候选数=%1, 选第1体后面板存活=%2, 选第2体后面板存活=%3")
                                .arg(actionComboCount)
                                .arg(panelAliveAfterFirstBody)
                                .arg(panelAliveAfterSecondBody));

                // 9c) 切走再第二次点进运动副子节点 -> 验证 3D 运动副符号存在且 _showState == true
                clickTreeIdx(bodyGroupIdx);
                const QImage imgNoSymbols = captureActiveOpenGLFramebuffer();

                const QModelIndex joint0Idx = proxy->index(0, 0, jointGroupIdx);
                clickTreeIdx(joint0Idx);
                auto* symCtrl9 = pre9 ? pre9->GetSymbolController() : nullptr;
                auto& rec9 = MotionModelStore::instance().ensure(md9 ? md9->getModelDataID() : 0);
                const auto allJointIds9 = rec9.joints.getAllIDs();
                const int jointId9 = allJointIds9.empty() ? 1 : allJointIds9.front();
                const QString jointSymName9 = QStringLiteral("motionJoint_%1").arg(jointId9);
                const bool reenterSymExists = symCtrl9 && symCtrl9->isExistSymbol(jointSymName9);
                const bool reenterSymVisible = reenterSymExists
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(jointSymName9)->_showState;
                const QImage imgJointChild = captureActiveOpenGLFramebuffer();
                const qint64 reenterSymDiff = countDiffPixels(imgJointChild, imgNoSymbols);
                mainWindow->grab().save(outDir + QStringLiteral("/09c_joint_reenter_symbol.png"));

                recordCheck(reenterSymExists && reenterSymVisible && reenterSymDiff > 30,
                            QStringLiteral("9.手测回归-二次进入运动副符号"),
                            QStringLiteral("符号=%1, 存在=%2, _showState=%3, 视口渲染像素差=%4")
                                .arg(jointSymName9)
                                .arg(reenterSymExists)
                                .arg(reenterSymVisible)
                                .arg(reenterSymDiff));

                // 9d) 点击“运动副”父节点 -> 验证全部子运动副 3D 符号保持渲染可见
                clickTreeIdx(jointGroupIdx);
                const bool parentSymExists = symCtrl9 && symCtrl9->isExistSymbol(jointSymName9);
                const bool parentSymVisible = parentSymExists
                    && symCtrl9->getOrCreateSymbolData<mxr::SymbolDescription>(jointSymName9)->_showState;
                const QImage imgJointParent = captureActiveOpenGLFramebuffer();
                const qint64 parentSymDiff = countDiffPixels(imgJointParent, imgNoSymbols);
                mainWindow->grab().save(outDir + QStringLiteral("/09d_joint_parent_symbol.png"));

                recordCheck(parentSymExists && parentSymVisible && parentSymDiff > 30,
                            QStringLiteral("9.手测回归-父节点符号渲染"),
                            QStringLiteral("点击运动副父节点后 %1 _showState=%2, 视口渲染像素差=%3")
                                .arg(jointSymName9)
                                .arg(parentSymVisible)
                                .arg(parentSymDiff));
            }

            // =========================================================================
            // 第十项：五缸星形发动机(MNF云图+0.9透明+导入自适应视图与耗时测算) + 同进程多模型闭环四杆(0.084s)刚柔耦合回归
            // =========================================================================
            const QString engineJsonPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/engine-e19.motion.json");
            const QString engineMxPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/透明装配演示/E19_透明装配.mxmotion");
            const QString engineStepPath = QStringLiteral("E:/codex/UG/mxmotion/航空算例/五缸星形发动机_刚柔耦合/source-engine.step");
            const QString fourbar09JsonPath = QStringLiteral("E:/codex/UG/mxmotion/UG算例/闭链四杆_双接口刚柔对标/自动柔性体.motion.json");

            if (QFileInfo::exists(engineJsonPath) && QFileInfo::exists(engineStepPath))
            {
                // 10a) 实测内嵌几何 .mxmotion 解析解码耗时 vs JSON+独立 STEP 导入耗时 + 自适应视图核验
                qint64 mxParseMs = -1;
                qint64 mxCadDecodeMs = -1;
                qint64 mxTotalDecodedBytes = 0;
                if (QFileInfo::exists(engineMxPath))
                {
                    QElapsedTimer tMx;
                    tMx.start();
                    MotionOcc::NativeMotionDocument mxDoc;
                    QString mxErr;
                    const bool mxParsedOk = MotionOcc::readNativeMotionDocument(engineMxPath, mxDoc, mxErr);
                    mxParseMs = tMx.elapsed();
                    if (mxParsedOk)
                    {
                        QElapsedTimer tDec;
                        tDec.start();
                        const QJsonArray mxPartsArr = mxDoc.root.value(QStringLiteral("_mxmotionParts")).toArray();
                        for (const auto& pv : mxPartsArr)
                        {
                            const QJsonObject cadObj = pv.toObject().value(QStringLiteral("cad")).toObject();
                            const QByteArray raw = QByteArray::fromBase64(cadObj.value(QStringLiteral("data")).toString().toLatin1());
                            mxTotalDecodedBytes += raw.size();
                        }
                        mxCadDecodeMs = tDec.elapsed();
                    }
                }

                // 新建多模型槽位 A：五缸星形发动机（JSON 自动拉取 source-engine.step + FitView）
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);
                const QImage imgBeforeEngineImport = captureActiveOpenGLFramebuffer();

                QElapsedTimer tJsonImport;
                tJsonImport.start();
                hub->importMotionJsonInteractive(engineJsonPath);
                const qint64 engineJsonStepImportMs = tJsonImport.elapsed();
                pumpEventsMs(300);

                const QImage imgAfterEngineImport = captureActiveOpenGLFramebuffer();
                imgAfterEngineImport.save(outDir + QStringLiteral("/10a_engine_json_autofit.png"));
                mainWindow->grab().save(outDir + QStringLiteral("/10a_engine_json_autofit_window.png"));
                const qint64 autoFitDiff = countDiffPixels(imgAfterEngineImport, imgBeforeEngineImport);

                auto* vmEng = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdEng = vmEng ? vmEng->getModelData() : nullptr;
                auto& recEng = MotionModelStore::instance().ensure(mdEng ? mdEng->getModelDataID() : 0);

                // 核对第3缸副连杆 (bodyId=54) 精确绑定到 "03-Connecting Rod_3" 等部件而非旧 XCAF 错位部件
                QStringList body54PartNames;
                for (int pid : recEng.extDoc.bodyPartBindings.value(54))
                    body54PartNames << mdEng->getNameByPhyID(MxFunctions::Physical_Part, pid);
                const bool body54BoundRight = body54PartNames.contains(QStringLiteral("03-Connecting Rod_3"));

                logLines << QStringLiteral("[BENCH] 五缸星形发动机: JSON+独立STEP整包导入+FitView=%1 ms; .mxmotion(91.9MB) JSON解析+MNF解包=%2 ms, 264个内嵌Base64几何解码=%3 ms (解码后STEP字节=%4)")
                                .arg(engineJsonStepImportMs)
                                .arg(mxParseMs)
                                .arg(mxCadDecodeMs)
                                .arg(mxTotalDecodedBytes);
                std::cout << logLines.last().toUtf8().constData() << std::endl;

                const qint64 vpArea10a = qint64(imgAfterEngineImport.width()) * qint64(imgAfterEngineImport.height());
                const qint64 minFitPixels = std::clamp<qint64>(vpArea10a / 150, 1500, 5000);
                recordCheck(autoFitDiff > minFitPixels && body54BoundRight,
                            QStringLiteral("10.星形发动机导入自适应与绑定"),
                            QStringLiteral("导入耗时=%1 ms, 自适应视图像素=%2, 3缸副连杆绑定部件=[%3]")
                                .arg(engineJsonStepImportMs)
                                .arg(autoFitDiff)
                                .arg(body54PartNames.join(QStringLiteral(", "))));

                // 10b) 短算星形发动机 (0.04s, 0.001s步长) -> 全部件设0.9透明度 -> 验证MNF柔性连杆云图真实渲染且运动
                const auto engScenIds = recEng.scenarios.getAllIDs();
                const int engScenId = engScenIds.empty() ? -1 : engScenIds.front();
                bool engMnfAnimOk = false;
                double engMaxElastic = 0.0;
                qint64 engFlexMeshPixels = 0;
                if (engScenId >= 0)
                {
                    if (auto* engScen = recEng.scenarios.getData(engScenId))
                    {
                        engScen->setEndTime(0.04);
                        engScen->setStepSize(0.001);
                    }
                    syncRecordToDocument(mdEng, recEng);
                    MotionSolverController::instance()->startSolve(engScenId, mainWindow);
                    QElapsedTimer waitEng;
                    waitEng.start();
                    while (MotionSolverController::instance()->isBusy() && waitEng.elapsed() < 120000)
                        pumpEventsMs(200);
                    pumpEventsMs(300);

                    auto* engRes = recEng.scenarios.getData(engScenId) ? recEng.scenarios.getData(engScenId)->getResult() : nullptr;
                    if (engRes && engRes->getFrameCount() >= 10 && !engRes->m_flexBodies.isEmpty())
                    {
                        // 按用户手测操作：将所有部件设置为 0.9 透明度 (alpha = 255 * 0.1 = 26)，并切换后轴视角观察内部连杆与曲轴
                        std::vector<int> allEngPids = mdEng->getMeshData()->getAllPartIds();
                        for (int pid : allEngPids)
                        {
                            if (mPartData* p = mdEng->getMeshData()->getPartData(pid))
                                p->setPartAlpha(26);
                        }
                        vmEng->getPreRenderWidget()->getPreRender()->setTransparent(true, 1.0f);
                        vmEng->updatePartShowColor(vmEng->getPartType(), allEngPids);
                        vmEng->getPreRenderWidget()->SetPerspective(mxr::Perspective::Rear);
                        vmEng->getPreRenderWidget()->FitView();
                        if (auto cam = vmEng->getPreRenderWidget()->getCameraController())
                            cam->immediateToTargetState();
                        pumpEventsMs(200);

                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openAnimation(engScenId);
                        pumpEventsMs(250);
                        if (auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                        {
                            if (auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                            {
                                if (contourCombo->count() > 1)
                                    contourCombo->setCurrentIndex(1); // 弹性变形口径
                            }
                            if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                adaptiveChk->setChecked(true);

                            animPanel->setCurrentTime(0.0);
                            pumpEventsMs(200);
                            const QImage engF0 = captureActiveOpenGLFramebuffer();

                            animPanel->setCurrentTime(0.035);
                            pumpEventsMs(200);
                            const QImage engF35 = captureActiveOpenGLFramebuffer();
                            engF35.save(outDir + QStringLiteral("/10b_engine_transparent09_mnf_0035s.png"));
                            mainWindow->grab().save(outDir + QStringLiteral("/10b_engine_transparent09_mnf_window.png"));

                            // 临时清空 flexBodyRender 对比同帧像素差，直接证明 MNF 云图网格本身在 0.9 透明装配中清晰渲染！
                            auto* flexRend = vmEng->getPreRenderWidget()->getPreRender()->getFlexBodyRender();
                            flexRend->clear();
                            vmEng->getPreRenderWidget()->updatePaint();
                            const QImage engF35WithoutMnf = captureActiveOpenGLFramebuffer();
                            engFlexMeshPixels = countDiffPixels(engF35, engF35WithoutMnf);

                            // 再将全部部件恢复不透明 (alpha = 255, setTransparent=false)，在后轴视角验证不透明下 MNF 云图同样清晰存在
                            for (int pid : allEngPids)
                            {
                                if (mPartData* p = mdEng->getMeshData()->getPartData(pid))
                                    p->setPartAlpha(255);
                            }
                            vmEng->getPreRenderWidget()->getPreRender()->setTransparent(false, 1.0f);
                            vmEng->updatePartShowColor(vmEng->getPartType(), allEngPids);
                            hub->uneditAll(false);
                            pumpEventsMs(100);
                            hub->openAnimation(engScenId);
                            pumpEventsMs(200);
                            if (auto* animPanel2 = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                            {
                                if (auto* adaptiveChk2 = animPanel2->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                    adaptiveChk2->setChecked(true);
                                animPanel2->setCurrentTime(0.035);
                                pumpEventsMs(200);
                                captureActiveOpenGLFramebuffer().save(outDir + QStringLiteral("/10b_engine_opaque_mnf_0035s.png"));
                                mainWindow->grab().save(outDir + QStringLiteral("/10b_engine_opaque_mnf_window.png"));
                            }

                            const auto& mnfFb = engRes->m_flexBodies.front();
                            if (mnfFb.m_interfacePose0.size() >= 7)
                            {
                                const QVector3D p0(mnfFb.m_interfacePose0[0], mnfFb.m_interfacePose0[1], mnfFb.m_interfacePose0[2]);
                                const QQuaternion q0(mnfFb.m_interfacePose0[3], mnfFb.m_interfacePose0[4], mnfFb.m_interfacePose0[5], mnfFb.m_interfacePose0[6]);
                                const int nN = mnfFb.m_nodeX0.size() / 3;
                                for (const auto& ff : mnfFb.m_frames)
                                {
                                    if (ff.m_interfacePose.size() < 7 || ff.m_nodePositions.size() != 3 * nN)
                                        continue;
                                    const QVector3D pT(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                                    const QQuaternion qT(ff.m_interfacePose[3], ff.m_interfacePose[4], ff.m_interfacePose[5], ff.m_interfacePose[6]);
                                    const QQuaternion dq = qT * q0.conjugated();
                                    for (int r = 0; r < nN; ++r)
                                    {
                                        const QVector3D x0(mnfFb.m_nodeX0[3 * r], mnfFb.m_nodeX0[3 * r + 1], mnfFb.m_nodeX0[3 * r + 2]);
                                        const QVector3D xt(ff.m_nodePositions[3 * r], ff.m_nodePositions[3 * r + 1], ff.m_nodePositions[3 * r + 2]);
                                        engMaxElastic = std::max(engMaxElastic, double((xt - (dq.rotatedVector(x0 - p0) + pT)).length()));
                                    }
                                }
                            }
                            const qint64 vpArea10b = qint64(engF35.width()) * qint64(engF35.height());
                            const qint64 minMnfPixels = std::clamp<qint64>(vpArea10b / 15000, 12, 40);
                            const qint64 minEngMotionPixels = std::clamp<qint64>(vpArea10b / 600, 150, 500);
                            engMnfAnimOk = (engFlexMeshPixels >= minMnfPixels && countDiffPixels(engF0, engF35) > minEngMotionPixels && engMaxElastic > 1e-6);
                        }
                    }
                }
                recordCheck(engMnfAnimOk,
                            QStringLiteral("10.星形发动机MNF刚柔动画"),
                            QStringLiteral("0.9透明下MNF连杆云图像素贡献=%1, 弹性变形峰值=%2 mm")
                                .arg(engFlexMeshPixels)
                                .arg(engMaxElastic, 0, 'g', 5));
            }

            if (QFileInfo::exists(fourbar09JsonPath))
            {
                // 10c) 在已加载星形发动机 (264+ 部件) 后的同一进程中新建第二个多体模型导入四连杆 (复现用户多模型场景)
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                hub->importMotionJsonInteractive(fourbar09JsonPath);
                pumpEventsMs(300);

                auto* vmFb = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* mdFb = vmFb ? vmFb->getModelData() : nullptr;
                auto& recFb = MotionModelStore::instance().ensure(mdFb ? mdFb->getModelDataID() : 0);

                auto boundPartName = [&](int bodyId) -> QString {
                    const auto pids = recFb.extDoc.bodyPartBindings.value(bodyId);
                    return pids.isEmpty() ? QString() : mdFb->getNameByPhyID(MxFunctions::Physical_Part, pids.front());
                };
                const QString b1Name = boundPartName(1);
                const QString b2Name = boundPartName(2);
                const QString b3Name = boundPartName(3);
                const QString b4Name = boundPartName(4);
                const bool exactFourbarBindings = (b1Name == QStringLiteral("MxMotion-Part-4")
                                                   && b2Name == QStringLiteral("MxMotion-Part-1")
                                                   && b3Name == QStringLiteral("MxMotion-Part-3")
                                                   && b4Name == QStringLiteral("MxMotion-Part-2"));

                bool fourbarMultiAnimOk = false;
                const auto fbScenIds = recFb.scenarios.getAllIDs();
                const int fbScenId = fbScenIds.empty() ? -1 : fbScenIds.front();
                if (fbScenId >= 0)
                {
                    MotionSolverController::instance()->startSolve(fbScenId, mainWindow);
                    QElapsedTimer waitFb;
                    waitFb.start();
                    while (MotionSolverController::instance()->isBusy() && waitFb.elapsed() < 120000)
                        pumpEventsMs(200);
                    pumpEventsMs(300);

                    auto* fbRes = recFb.scenarios.getData(fbScenId) ? recFb.scenarios.getData(fbScenId)->getResult() : nullptr;
                    if (fbRes && fbRes->getFrameCount() >= 50 && !fbRes->m_flexBodies.isEmpty())
                    {
                        ribbonHost->switchToPage(QStringLiteral("运动结果"));
                        hub->openAnimation(fbScenId);
                        pumpEventsMs(250);
                        if (auto* animPanel = qobject_cast<MechMainWindow::mMotionAnimationPanel*>(infoWin->currentMainWidget()))
                        {
                            if (auto* contourCombo = animPanel->findChild<QComboBox*>(QStringLiteral("originalMotionFlexContour")))
                            {
                                if (contourCombo->count() > 1)
                                    contourCombo->setCurrentIndex(1); // 弹性变形口径，与用户截图一致
                            }
                            if (auto* adaptiveChk = animPanel->findChild<QCheckBox*>(QStringLiteral("originalMotionFlexAdaptiveScale")))
                                adaptiveChk->setChecked(true);

                            // 绕 X 轴旋转以正向斜视观察 X-Z 平面四杆机构全貌（与用户截图视角一致）
                            vmFb->getPreRenderWidget()->slotSetRotate_ByButton(-75.0f, mxr::ModeGeomTransf::X_AXIS_PLUS);
                            vmFb->getPreRenderWidget()->slotSetRotate_ByButton(18.0f, mxr::ModeGeomTransf::Z_AXIS_PLUS);
                            vmFb->getPreRenderWidget()->FitView();
                            if (auto cam = vmFb->getPreRenderWidget()->getCameraController())
                                cam->immediateToTargetState();

                            animPanel->setCurrentTime(0.084);
                            pumpEventsMs(250);
                            const QImage imgFb084 = captureActiveOpenGLFramebuffer();
                            imgFb084.save(outDir + QStringLiteral("/10c_multimodel_fourbar_gl_0084s.png"));
                            mainWindow->grab().save(outDir + QStringLiteral("/10c_multimodel_fourbar_window_0084s.png"));

                            // 核验：上跨柔性连杆原刚体部件 (body 3) 的 mask 为 true (已隐藏)，右摇杆部件 (body 4) 的 mask 为 false (正常显示)
                            const int flexPartId = recFb.extDoc.bodyPartBindings.value(3).value(0, -1);
                            const int rightRockerPartId = recFb.extDoc.bodyPartBindings.value(4).value(0, -1);
                            const bool couplerHidden = flexPartId > 0 && mdFb->getMeshData()->getGeoPartMask(flexPartId);
                            const bool rightRockerVisible = rightRockerPartId > 0 && !mdFb->getMeshData()->getGeoPartMask(rightRockerPartId);
                            fourbarMultiAnimOk = (!imgFb084.isNull() && couplerHidden && rightRockerVisible);
                        }
                    }
                }
                recordCheck(exactFourbarBindings && fourbarMultiAnimOk,
                            QStringLiteral("10.多模型四连杆刚柔动画"),
                            QStringLiteral("多模型部件精确映射=[底座:%1, 左摇杆:%2, 柔连杆:%3, 右摇杆:%4], 0.084s刚体隐藏与右摇杆显示正常=%5")
                                .arg(b1Name, b2Name, b3Name, b4Name)
                                .arg(fourbarMultiAnimOk));
            }

            // =========================================================================
            // 第十一项：UI/UX规范统一与 P0/P1 缺陷修复闭环核验
            // =========================================================================
            {
                hub->uneditAll(false);
                MechMainWindow::mViewTreeFunction::newViewportModel();
                treeView->addModelBrowserTree();
                pumpEventsMs(200);

                auto* vm11 = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
                auto* md11 = vm11 ? vm11->getModelData() : nullptr;
                auto& rec11 = MotionModelStore::instance().ensure(md11 ? md11->getModelDataID() : 0);

                // 11a) 功能区跨页签去重核验
                const QStringList bodyTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("体定义")));
                const QStringList flexTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("柔性体")));
                const QStringList solveTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("求解")));
                const QStringList transTabBtns = visibleButtonTexts(ribbonHost->createRibbonPage(QStringLiteral("传动")));
                const bool ribbonDedupOk = !bodyTabBtns.contains(QStringLiteral("自动柔性体"))
                    && !bodyTabBtns.contains(QStringLiteral("导入 MNF…"))
                    && flexTabBtns.contains(QStringLiteral("自动柔性体"))
                    && flexTabBtns.contains(QStringLiteral("模态检查器"))
                    && !solveTabBtns.contains(QStringLiteral("模态检查器"))
                    && !transTabBtns.contains(QStringLiteral("齿轮副"));
                recordCheck(ribbonDedupOk,
                            QStringLiteral("11.功能区去重规范"),
                            QStringLiteral("体定义无柔体重复=%1, 求解无模态检查器重复=%2, 传动无齿轮副重复=%3")
                                .arg(!bodyTabBtns.contains(QStringLiteral("自动柔性体")))
                                .arg(!solveTabBtns.contains(QStringLiteral("模态检查器")))
                                .arg(!transTabBtns.contains(QStringLiteral("齿轮副"))));

                // 11b) 持久面板无保存/取消按钮且即时落库 + 关节驱动开放力/力矩模式
                hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders"));
                pumpEventsMs(180);
                QWidget* extW = infoWin->currentMainWidget();
                bool extHasSaveOrCancel = false;
                if (extW)
                {
                    for (auto* b : extW->findChildren<QPushButton*>())
                    {
                        const QString t = b ? b->text().trimmed() : QString();
                        if (t == QStringLiteral("保存") || t == QStringLiteral("确定") || t == QStringLiteral("取消"))
                            extHasSaveOrCancel = true;
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11a_extended_panel_live_sync.png"));
                }
                const bool extCreatedLive = !rec11.extDoc.collection(QStringLiteral("hydraulicCylinders")).isEmpty();

                hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force);
                pumpEventsMs(180);
                QWidget* drvW = infoWin->currentMainWidget();
                bool driveForceUnlocked = false;
                bool driveWidthFitsDock = false;
                if (drvW)
                {
                    for (auto* cb : drvW->findChildren<QComboBox*>())
                    {
                        if (cb->count() >= 4 && cb->findText(QStringLiteral("力")) >= 0 && cb->findText(QStringLiteral("力矩")) >= 0)
                        {
                            driveForceUnlocked = true;
                            break;
                        }
                    }
                    driveWidthFitsDock = (drvW->minimumSizeHint().width() <= infoWin->width());
                    mainWindow->grab().save(outDir + QStringLiteral("/11b_drive_force_mode_panel.png"));
                }
                recordCheck(!extHasSaveOrCancel && extCreatedLive && driveForceUnlocked && driveWidthFitsDock,
                            QStringLiteral("11.持久面板即时生效与力驱动"),
                            QStringLiteral("扩展面板无保存取消按钮=%1, 新建即时入库=%2, 关节驱动开放力/力矩=%3, 面板宽度无横向溢出=%4(%5<=%6)")
                                .arg(!extHasSaveOrCancel)
                                .arg(extCreatedLive)
                                .arg(driveForceUnlocked)
                                .arg(driveWidthFitsDock)
                                .arg(drvW ? drvW->minimumSizeHint().width() : -1)
                                .arg(infoWin ? infoWin->width() : -1));

                // 11c) 一次性批量建体与自动柔性体保留统一“确定/取消”，且自动柔性体取消不残留空树节点
                const size_t flexBeforeCancel = rec11.autoFlexes.getAllIDs().size();
                hub->openNewAutoFlex();
                pumpEventsMs(180);
                QWidget* afNewW = infoWin->currentMainWidget();
                QPushButton* afOkBtn = nullptr;
                QPushButton* afCancelBtn = nullptr;
                bool afHasLegacySaveText = false;
                bool afDefaultCb = false;
                bool afComboHasTooltip = false;
                bool afHasVerboseProse = false;
                if (afNewW)
                {
                    if (auto* cbMode = afNewW->findChild<QComboBox*>(QStringLiteral("mxAutoFlexInterfaceModeCombo")))
                    {
                        afDefaultCb = (cbMode->currentData().toString() == QLatin1String("Independent"));
                        afComboHasTooltip = !cbMode->toolTip().trimmed().isEmpty();
                    }
                    for (auto* lbl : afNewW->findChildren<QLabel*>())
                    {
                        if (lbl && lbl->isVisible() && lbl->wordWrap() && lbl->text().trimmed().size() > 20)
                            afHasVerboseProse = true;
                    }
                    for (auto* b : afNewW->findChildren<QPushButton*>())
                    {
                        const QString t = b ? b->text().trimmed() : QString();
                        if (t == QStringLiteral("确定")) afOkBtn = b;
                        else if (t == QStringLiteral("取消")) afCancelBtn = b;
                        else if (t == QStringLiteral("保存")) afHasLegacySaveText = true;
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11c_autoflex_ok_cancel.png"));
                }
                const size_t flexDuringDraft = rec11.autoFlexes.getAllIDs().size();
                if (afCancelBtn)
                    afCancelBtn->click();
                pumpEventsMs(150);
                const size_t flexAfterCancel = rec11.autoFlexes.getAllIDs().size();

                hub->openBodyBatch();
                pumpEventsMs(150);
                QWidget* batchW = infoWin->currentMainWidget();
                QPushButton* batchCancelBtn = nullptr;
                bool batchButtonsUnified = false;
                if (batchW)
                {
                    bool hasOk = false, hasCancel = false;
                    for (auto* b : batchW->findChildren<QPushButton*>())
                    {
                        if (b->text().trimmed() == QStringLiteral("确定")) hasOk = true;
                        if (b->text().trimmed() == QStringLiteral("取消")) { hasCancel = true; batchCancelBtn = b; }
                    }
                    batchButtonsUnified = hasOk && hasCancel;
                }
                if (batchCancelBtn)
                    batchCancelBtn->click();
                pumpEventsMs(120);

                recordCheck(afOkBtn != nullptr && afCancelBtn != nullptr && !afHasLegacySaveText && afDefaultCb
                                && afComboHasTooltip && !afHasVerboseProse
                                && flexDuringDraft == flexBeforeCancel && flexAfterCancel == flexBeforeCancel
                                && batchButtonsUnified,
                            QStringLiteral("11.确定取消统一与草稿零残留"),
                            QStringLiteral("自动柔性体确定/取消齐全无旧保存文案=%1, 草稿/取消后/初始柔体数=%2/%3/%4, 批量按钮=%5, 默认独立接口=%6, 有提示=%7, 无冗长段落=%8")
                                .arg(afOkBtn != nullptr && afCancelBtn != nullptr && !afHasLegacySaveText)
                                .arg(flexDuringDraft).arg(flexAfterCancel).arg(flexBeforeCancel)
                                .arg(batchButtonsUnified).arg(afDefaultCb).arg(afComboHasTooltip).arg(!afHasVerboseProse));

                // 11d) 采样表/查表粘贴与CSV工具栏 + 数学表达式输入求值核验
                hub->openNewControlInput();
                pumpEventsMs(180);
                QWidget* ciW = infoWin->currentMainWidget();
                int pastedSampleCount = 0;
                bool hasCsvBtns = false;
                if (ciW && QApplication::clipboard())
                {
                    if (auto* ciTypeCombo = ciW->findChild<QComboBox*>())
                    {
                        if (ciTypeCombo->count() >= 5)
                            ciTypeCombo->setCurrentIndex(4); // 自定义采样曲线
                    }
                    pumpEventsMs(100);

                    QPushButton* pasteBtn = nullptr;
                    bool hasImp = false, hasExp = false;
                    for (auto* b : ciW->findChildren<QPushButton*>())
                    {
                        const QString t = b->text().trimmed();
                        if (t == QStringLiteral("粘贴")) pasteBtn = b;
                        if (t.contains(QStringLiteral("导入CSV"))) hasImp = true;
                        if (t.contains(QStringLiteral("导出CSV"))) hasExp = true;
                    }
                    hasCsvBtns = hasImp && hasExp && (pasteBtn != nullptr);
                    if (auto* tbl = ciW->findChild<QTableWidget*>())
                        tbl->setRowCount(0);
                    QApplication::clipboard()->setText(QStringLiteral("0.0\t12.5\n0.5\t25.0\n1.0\t50/2"));
                    if (pasteBtn)
                        pasteBtn->click();
                    pumpEventsMs(150);
                    const auto ciIds = rec11.controlInputs.getAllIDs();
                    if (!ciIds.empty())
                    {
                        if (auto* ciData = rec11.controlInputs.getData(ciIds.back()))
                            pastedSampleCount = ciData->getCurvePoints().size();
                    }
                    mainWindow->grab().save(outDir + QStringLiteral("/11d_table_paste_csv_panel.png"));
                }
                double exprVal = 0.0;
                const bool exprEvalOk = evalMotionCalcText(QStringLiteral("100/4 + 2*2.5"), exprVal)
                    && std::abs(exprVal - 30.0) < 1e-9;
                recordCheck(hasCsvBtns && pastedSampleCount == 3 && exprEvalOk,
                            QStringLiteral("11.采样表粘贴CSV与表达式求值"),
                            QStringLiteral("CSV与粘贴按钮齐全=%1, 剪贴板粘贴行数=%2, 表达式求值(100/4+2*2.5)=%3")
                                .arg(hasCsvBtns)
                                .arg(pastedSampleCount)
                                .arg(exprVal));
            }

            // 写出完整测试报告并干净退出
            const QString summary = QStringLiteral("=== MXMOTION EXE SELF-TEST SUMMARY: pass=%1 fail=%2 ===")
                                        .arg(passCount).arg(failCount);
            logLines << summary;
            std::cout << summary.toUtf8().constData() << std::endl;
            std::cout.flush();

            QFile reportFile(outDir + QStringLiteral("/self_test_report.txt"));
            if (reportFile.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate))
            {
                QTextStream ts(&reportFile);
                ts.setCodec("UTF-8");
                for (const QString& l : logLines)
                    ts << l << "\n";
                reportFile.close();
            }

            std::_Exit(failCount == 0 ? 0 : 1);
        });
    }
} // namespace MxMotionExt
